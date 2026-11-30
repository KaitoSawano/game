#include "NetworkClient.h"

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "Log.h"

namespace {

constexpr int kConnectTimeoutMs = 5000;
constexpr int kPollSliceMs = 100;
constexpr size_t kMaxQueuedEvents = 2048;
constexpr size_t kMaxOutBufferBytes = 1 << 20;

void setNonBlocking(int fd) {
  const int flags = ::fcntl(fd, F_GETFL, 0);
  if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

}  // namespace

NetworkClient::NetworkClient() = default;

NetworkClient::~NetworkClient() { disconnect(); }

bool NetworkClient::connectToMatchmaker(const std::string& host, uint16_t port,
                                        const std::string& nickname) {
  disconnect();

  if (::pipe(wakePipe_) != 0) {
    setStatus("Could not create wake pipe");
    return false;
  }
  setNonBlocking(wakePipe_[0]);
  setNonBlocking(wakePipe_[1]);

  stopRequested_.store(false);
  localId_.store(0);
  {
    std::lock_guard<std::mutex> lock(eventMutex_);
    events_.clear();
  }
  {
    std::lock_guard<std::mutex> lock(outMutex_);
    outBuffer_.clear();
  }
  inBuffer_.clear();

  setState(NetState::Connecting);
  setStatus("Connecting to " + host + ":" + std::to_string(port) + "...");
  ioThread_ = std::thread(&NetworkClient::ioThreadMain, this, host, port, nickname);
  return true;
}

void NetworkClient::disconnect() {
  if (ioThread_.joinable()) {
    stopRequested_.store(true);
    wakeIoThread();
    ioThread_.join();
    setStatus("Disconnected");
  }
  {
    std::lock_guard<std::mutex> lock(outMutex_);
    for (int& fd : wakePipe_) {
      if (fd >= 0) {
        ::close(fd);
        fd = -1;
      }
    }
    outBuffer_.clear();
  }
  setState(NetState::Disconnected);
}

bool NetworkClient::startMatchmaking() {
  if (state() != NetState::Lobby) return false;
  if (!enqueueFrame(net::buildFrame(net::PacketType::ClientQueue, net::ByteWriter()))) return false;
  setState(NetState::Queueing);
  setStatus("Searching for a match...");
  return true;
}

bool NetworkClient::cancelMatchmaking() {
  if (state() != NetState::Queueing) return false;
  if (!enqueueFrame(net::buildFrame(net::PacketType::ClientCancelQueue, net::ByteWriter()))) {
    return false;
  }
  setState(NetState::Lobby);
  setStatus("Matchmaking cancelled");
  return true;
}

bool NetworkClient::sendPlayerState(const net::PlayerStateMsg& stateMsg) {
  if (state() != NetState::MatchFound) return false;
  net::ByteWriter w;
  net::writeState(w, stateMsg);
  return enqueueFrame(net::buildFrame(net::PacketType::ClientState, w));
}

bool NetworkClient::sendFire(const net::FireMsg& fire) {
  if (state() != NetState::MatchFound) return false;
  net::ByteWriter w;
  net::writeFire(w, fire);
  return enqueueFrame(net::buildFrame(net::PacketType::ClientFire, w));
}

bool NetworkClient::pollEvent(NetEvent& out) {
  std::lock_guard<std::mutex> lock(eventMutex_);
  if (events_.empty()) return false;
  out = std::move(events_.front());
  events_.pop_front();
  return true;
}

std::string NetworkClient::statusText() const {
  std::lock_guard<std::mutex> lock(statusMutex_);
  return status_;
}

void NetworkClient::setStatus(const std::string& text) {
  std::lock_guard<std::mutex> lock(statusMutex_);
  status_ = text;
}

void NetworkClient::pushEvent(NetEvent&& event) {
  std::lock_guard<std::mutex> lock(eventMutex_);
  if (events_.size() >= kMaxQueuedEvents) events_.pop_front();
  events_.push_back(std::move(event));
}

bool NetworkClient::enqueueFrame(const std::vector<uint8_t>& frame) {
  std::lock_guard<std::mutex> lock(outMutex_);
  if (wakePipe_[1] < 0 || outBuffer_.size() + frame.size() > kMaxOutBufferBytes) return false;
  outBuffer_.insert(outBuffer_.end(), frame.begin(), frame.end());
  wakeLocked();
  return true;
}

void NetworkClient::wakeIoThread() {
  std::lock_guard<std::mutex> lock(outMutex_);
  wakeLocked();
}

void NetworkClient::wakeLocked() {
  if (wakePipe_[1] < 0) return;
  const char byte = 1;
  const ssize_t written = ::write(wakePipe_[1], &byte, 1);
  (void)written;  // A full pipe already guarantees a pending wake-up.
}

int NetworkClient::openConnection(const std::string& host, uint16_t port, std::string& error) {
  addrinfo hints;
  std::memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;

  addrinfo* result = nullptr;
  const std::string portText = std::to_string(port);
  const int gai = ::getaddrinfo(host.c_str(), portText.c_str(), &hints, &result);
  if (gai != 0) {
    error = ::gai_strerror(gai);
    return -1;
  }

  int connectedFd = -1;
  for (addrinfo* ai = result; ai != nullptr && !stopRequested_.load(); ai = ai->ai_next) {
    const int fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0) continue;
    setNonBlocking(fd);

    if (::connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
      connectedFd = fd;
      break;
    }
    if (errno != EINPROGRESS) {
      error = std::strerror(errno);
      ::close(fd);
      continue;
    }

    // Wait for the handshake in short slices so disconnect() can interrupt us.
    bool connected = false;
    for (int waited = 0; waited < kConnectTimeoutMs && !stopRequested_.load();
         waited += kPollSliceMs) {
      pollfd pfd;
      pfd.fd = fd;
      pfd.events = POLLOUT;
      pfd.revents = 0;
      const int rc = ::poll(&pfd, 1, kPollSliceMs);
      if (rc > 0) {
        int soError = 0;
        socklen_t len = sizeof(soError);
        ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soError, &len);
        connected = (soError == 0);
        if (!connected) error = std::strerror(soError);
        break;
      }
      if (rc < 0 && errno != EINTR) break;
    }
    if (connected) {
      connectedFd = fd;
      break;
    }
    ::close(fd);
  }
  ::freeaddrinfo(result);

  if (connectedFd >= 0) {
    const int one = 1;
    ::setsockopt(connectedFd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  } else if (error.empty()) {
    error = stopRequested_.load() ? "Cancelled" : "Timed out";
  }
  return connectedFd;
}

void NetworkClient::ioThreadMain(std::string host, uint16_t port, std::string nickname) {
  std::string error;
  const int fd = openConnection(host, port, error);
  if (fd < 0) {
    if (!stopRequested_.load()) {
      LOGW("Connection failed: %s", error.c_str());
      setState(NetState::Disconnected);
      setStatus("Connection failed: " + error);
      NetEvent ev;
      ev.type = NetEvent::Type::Disconnected;
      ev.text = error;
      pushEvent(std::move(ev));
    }
    return;
  }

  setState(NetState::Lobby);
  setStatus("Connected to lobby");
  {
    NetEvent ev;
    ev.type = NetEvent::Type::Connected;
    pushEvent(std::move(ev));
  }

  // The nickname goes out first so the server can identify us.
  {
    net::ByteWriter w;
    w.u8(net::kProtocolVersion);
    w.str(nickname);
    enqueueFrame(net::buildFrame(net::PacketType::ClientHello, w));
  }

  std::string reason = "Connection closed by server";
  while (!stopRequested_.load()) {
    pollfd fds[2];
    fds[0].fd = fd;
    fds[0].events = POLLIN;
    fds[0].revents = 0;
    {
      std::lock_guard<std::mutex> lock(outMutex_);
      if (!outBuffer_.empty()) fds[0].events |= POLLOUT;
    }
    fds[1].fd = wakePipe_[0];
    fds[1].events = POLLIN;
    fds[1].revents = 0;

    const int rc = ::poll(fds, 2, 1000);
    if (rc < 0) {
      if (errno == EINTR) continue;
      reason = std::strerror(errno);
      break;
    }

    if (fds[1].revents & POLLIN) {
      char drain[64];
      while (::read(wakePipe_[0], drain, sizeof(drain)) > 0) {
      }
    }

    if (fds[0].revents & POLLIN) {
      if (!readIncoming(fd)) break;
    } else if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
      reason = "Connection lost";
      break;
    }

    if (!flushOutgoing(fd)) {
      reason = "Send failed";
      break;
    }
  }

  ::close(fd);

  if (!stopRequested_.load()) {
    LOGW("Network thread ended: %s", reason.c_str());
    setState(NetState::Disconnected);
    setStatus("Disconnected: " + reason);
    NetEvent ev;
    ev.type = NetEvent::Type::Disconnected;
    ev.text = reason;
    pushEvent(std::move(ev));
  }
}

bool NetworkClient::flushOutgoing(int fd) {
  std::lock_guard<std::mutex> lock(outMutex_);
  while (!outBuffer_.empty()) {
    const ssize_t n = ::send(fd, outBuffer_.data(), outBuffer_.size(), MSG_NOSIGNAL);
    if (n > 0) {
      outBuffer_.erase(outBuffer_.begin(), outBuffer_.begin() + n);
    } else if (n < 0 && errno == EINTR) {
      continue;
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      break;
    } else {
      return false;
    }
  }
  return true;
}

bool NetworkClient::readIncoming(int fd) {
  uint8_t chunk[4096];
  while (true) {
    const ssize_t n = ::recv(fd, chunk, sizeof(chunk), 0);
    if (n > 0) {
      inBuffer_.insert(inBuffer_.end(), chunk, chunk + n);
      if (!parseFrames()) return false;
      if (static_cast<size_t>(n) < sizeof(chunk)) return true;
    } else if (n == 0) {
      return false;  // Orderly shutdown by the server.
    } else if (errno == EINTR) {
      continue;
    } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return true;
    } else {
      return false;
    }
  }
}

bool NetworkClient::parseFrames() {
  size_t offset = 0;
  while (inBuffer_.size() - offset >= 2) {
    const size_t len = static_cast<size_t>(inBuffer_[offset]) |
                       (static_cast<size_t>(inBuffer_[offset + 1]) << 8);
    if (len == 0 || len > net::kMaxPacketSize) {
      setStatus("Protocol error: bad frame length");
      return false;
    }
    if (inBuffer_.size() - offset < 2 + len) break;
    handlePacket(inBuffer_[offset + 2], inBuffer_.data() + offset + 3, len - 1);
    offset += 2 + len;
  }
  inBuffer_.erase(inBuffer_.begin(), inBuffer_.begin() + static_cast<std::ptrdiff_t>(offset));
  return true;
}

void NetworkClient::handlePacket(uint8_t type, const uint8_t* payload, size_t size) {
  net::ByteReader r(payload, size);

  switch (static_cast<net::PacketType>(type)) {
    case net::PacketType::ServerWelcome: {
      const uint32_t id = r.u32();
      if (!r.ok()) return;
      localId_.store(id);
      NetEvent ev;
      ev.type = NetEvent::Type::Welcome;
      ev.playerId = id;
      pushEvent(std::move(ev));
      break;
    }
    case net::PacketType::ServerQueueStatus: {
      const int count = r.u8();
      const int needed = r.u8();
      if (!r.ok()) return;
      if (state() == NetState::Queueing) {
        setStatus("Searching for a match... " + std::to_string(count) + "/" +
                  std::to_string(needed) + " players");
      }
      NetEvent ev;
      ev.type = NetEvent::Type::QueueStatus;
      ev.queueCount = count;
      ev.queueNeeded = needed;
      pushEvent(std::move(ev));
      break;
    }
    case net::PacketType::ServerMatchFound: {
      NetEvent ev;
      ev.type = NetEvent::Type::MatchFound;
      ev.matchId = r.u32();
      const size_t count = std::min<size_t>(r.u8(), net::kMaxPlayersPerMatch);
      for (size_t i = 0; i < count; ++i) {
        net::MatchPlayerInfo info;
        info.id = r.u32();
        info.nickname = r.str();
        info.spawnIndex = r.u8();
        ev.players.push_back(info);
      }
      if (!r.ok()) return;
      setState(NetState::MatchFound);
      setStatus("Match found! Players: " + std::to_string(ev.players.size()));
      pushEvent(std::move(ev));
      break;
    }
    case net::PacketType::ServerState: {
      NetEvent ev;
      ev.type = NetEvent::Type::PlayerState;
      ev.playerId = r.u32();
      ev.state = net::readState(r);
      if (!r.ok()) return;
      pushEvent(std::move(ev));
      break;
    }
    case net::PacketType::ServerFire: {
      NetEvent ev;
      ev.type = NetEvent::Type::PlayerFire;
      ev.playerId = r.u32();
      ev.fire = net::readFire(r);
      if (!r.ok()) return;
      pushEvent(std::move(ev));
      break;
    }
    case net::PacketType::ServerPlayerLeft: {
      NetEvent ev;
      ev.type = NetEvent::Type::PlayerLeft;
      ev.playerId = r.u32();
      if (!r.ok()) return;
      pushEvent(std::move(ev));
      break;
    }
    case net::PacketType::ServerError: {
      NetEvent ev;
      ev.type = NetEvent::Type::ServerError;
      ev.text = r.str();
      setStatus("Server: " + ev.text);
      pushEvent(std::move(ev));
      break;
    }
    default:
      LOGW("Ignoring unknown packet type %u", static_cast<unsigned>(type));
      break;
  }
}
