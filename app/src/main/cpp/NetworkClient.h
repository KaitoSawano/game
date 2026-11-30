#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "NetProtocol.h"

enum class NetState : int {
  Disconnected = 0,
  Connecting = 1,
  Lobby = 2,       // Connected and identified, not searching.
  Queueing = 3,    // Waiting in the matchmaking queue.
  MatchFound = 4,  // A match was assigned; gameplay packets flow.
};

// Something that happened on the network thread that the game must react to.
struct NetEvent {
  enum class Type {
    Connected,
    Disconnected,
    Welcome,
    QueueStatus,
    MatchFound,
    PlayerState,
    PlayerFire,
    PlayerLeft,
    ServerError,
  };

  Type type = Type::Disconnected;
  uint32_t playerId = 0;
  uint32_t matchId = 0;
  int queueCount = 0;
  int queueNeeded = 0;
  net::PlayerStateMsg state;
  net::FireMsg fire;
  std::vector<net::MatchPlayerInfo> players;
  std::string text;
};

// Non-blocking TCP client for the lobby/matchmaking server and in-match relay.
//
// All socket work happens on one background thread using poll(). The game
// thread only enqueues outgoing frames and drains incoming events, so no call
// here ever blocks on the network.
class NetworkClient {
 public:
  NetworkClient();
  ~NetworkClient();

  NetworkClient(const NetworkClient&) = delete;
  NetworkClient& operator=(const NetworkClient&) = delete;

  // Starts connecting in the background and sends the nickname as soon as the
  // connection is established. Returns false only if the client could not even start.
  bool connectToMatchmaker(const std::string& host, uint16_t port, const std::string& nickname);

  // Closes the connection and stops the network thread. Safe to call at any time.
  void disconnect();

  // Enters / leaves the matchmaking queue. Only valid while in the lobby / queue.
  bool startMatchmaking();
  bool cancelMatchmaking();

  // In-match traffic. Only valid once a match was found.
  bool sendPlayerState(const net::PlayerStateMsg& state);
  bool sendFire(const net::FireMsg& fire);

  // Pops the next pending event. Returns false when the queue is empty.
  bool pollEvent(NetEvent& out);

  NetState state() const { return static_cast<NetState>(state_.load()); }
  std::string statusText() const;
  uint32_t localPlayerId() const { return localId_.load(); }

 private:
  void ioThreadMain(std::string host, uint16_t port, std::string nickname);
  int openConnection(const std::string& host, uint16_t port, std::string& error);
  bool flushOutgoing(int fd);
  bool readIncoming(int fd);
  bool parseFrames();
  void handlePacket(uint8_t type, const uint8_t* payload, size_t size);

  bool enqueueFrame(const std::vector<uint8_t>& frame);
  void wakeIoThread();
  void wakeLocked();
  void pushEvent(NetEvent&& event);
  void setState(NetState s) { state_.store(static_cast<int>(s)); }
  void setStatus(const std::string& text);

  std::thread ioThread_;
  std::atomic<bool> stopRequested_{false};
  std::atomic<int> state_{static_cast<int>(NetState::Disconnected)};
  std::atomic<uint32_t> localId_{0};

  // Self-pipe used to wake poll() when the game thread queues data or asks to stop.
  int wakePipe_[2] = {-1, -1};

  std::mutex outMutex_;  // Guards outBuffer_ and the write end of wakePipe_.
  std::vector<uint8_t> outBuffer_;

  std::mutex eventMutex_;
  std::deque<NetEvent> events_;

  mutable std::mutex statusMutex_;
  std::string status_ = "Not connected";

  std::vector<uint8_t> inBuffer_;  // Only touched by the network thread.
};
