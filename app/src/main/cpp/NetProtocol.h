#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// Binary wire protocol shared by the client (NetworkClient) and the reference
// server (server/matchmaker.py).
//
// Every packet is framed as:  u16 length | u8 type | payload
// where "length" counts the type byte plus the payload. All integers and
// floats are little-endian.
namespace net {

constexpr uint8_t kProtocolVersion = 1;
constexpr size_t kMaxPacketSize = 2048;
constexpr size_t kMaxPlayersPerMatch = 16;

// Bit flags inside PlayerStateMsg::flags.
constexpr uint8_t kFlagMoving = 1 << 0;
constexpr uint8_t kFlagAlive = 1 << 1;

enum class PacketType : uint8_t {
  // Client -> server.
  ClientHello = 1,        // u8 version, str nickname
  ClientQueue = 2,        // (empty) enter the matchmaking queue
  ClientCancelQueue = 3,  // (empty) leave the queue
  ClientState = 4,        // PlayerStateMsg
  ClientFire = 5,         // FireMsg

  // Server -> client.
  ServerWelcome = 101,      // u32 playerId
  ServerQueueStatus = 102,  // u8 playersInQueue, u8 playersNeeded
  ServerMatchFound = 103,   // u32 matchId, u8 count, count * (u32 id, str nickname, u8 spawnIndex)
  ServerState = 104,        // u32 playerId, PlayerStateMsg
  ServerFire = 105,         // u32 playerId, FireMsg
  ServerPlayerLeft = 106,   // u32 playerId
  ServerError = 107,        // str message
};

// Position, aim, active weapon and vitals of one player.
struct PlayerStateMsg {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
  float yaw = 0.0f;
  float pitch = 0.0f;
  uint8_t weaponId = 0;
  uint8_t hp = 100;
  uint8_t flags = 0;
};

// One fired bullet, including the (client reported) hit.
struct FireMsg {
  float originX = 0.0f;
  float originY = 0.0f;
  float originZ = 0.0f;
  float dirX = 0.0f;
  float dirY = 0.0f;
  float dirZ = 0.0f;
  uint8_t weaponId = 0;
  uint32_t hitPlayerId = 0;  // 0 means nobody was hit.
  uint16_t damage = 0;
};

struct MatchPlayerInfo {
  uint32_t id = 0;
  std::string nickname;
  uint8_t spawnIndex = 0;
};

class ByteWriter {
 public:
  void u8(uint8_t v) { buf_.push_back(v); }
  void u16(uint16_t v) {
    buf_.push_back(static_cast<uint8_t>(v & 0xFF));
    buf_.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  }
  void u32(uint32_t v) {
    for (int i = 0; i < 4; ++i) buf_.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
  }
  void f32(float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    u32(bits);
  }
  // Length-prefixed (u8) string, truncated to 255 bytes.
  void str(const std::string& s) {
    const size_t n = std::min<size_t>(s.size(), 255);
    u8(static_cast<uint8_t>(n));
    buf_.insert(buf_.end(), s.begin(), s.begin() + static_cast<std::ptrdiff_t>(n));
  }
  const std::vector<uint8_t>& data() const { return buf_; }

 private:
  std::vector<uint8_t> buf_;
};

// Bounds-checked reader. After any read past the end ok() turns false and all
// further reads return zero.
class ByteReader {
 public:
  ByteReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

  uint8_t u8() {
    if (!need(1)) return 0;
    return data_[pos_++];
  }
  uint16_t u16() {
    if (!need(2)) return 0;
    const uint16_t v = static_cast<uint16_t>(data_[pos_] | (data_[pos_ + 1] << 8));
    pos_ += 2;
    return v;
  }
  uint32_t u32() {
    if (!need(4)) return 0;
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(data_[pos_ + i]) << (8 * i);
    pos_ += 4;
    return v;
  }
  float f32() {
    const uint32_t bits = u32();
    float v = 0.0f;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
  }
  std::string str() {
    const size_t n = u8();
    if (!need(n)) return std::string();
    std::string s(reinterpret_cast<const char*>(data_ + pos_), n);
    pos_ += n;
    return s;
  }
  bool ok() const { return ok_; }

 private:
  bool need(size_t n) {
    if (!ok_ || size_ - pos_ < n) {
      ok_ = false;
      return false;
    }
    return true;
  }

  const uint8_t* data_;
  size_t size_;
  size_t pos_ = 0;
  bool ok_ = true;
};

inline std::vector<uint8_t> buildFrame(PacketType type, const ByteWriter& payload) {
  const uint16_t len = static_cast<uint16_t>(1 + payload.data().size());
  std::vector<uint8_t> frame;
  frame.reserve(2u + len);
  frame.push_back(static_cast<uint8_t>(len & 0xFF));
  frame.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
  frame.push_back(static_cast<uint8_t>(type));
  frame.insert(frame.end(), payload.data().begin(), payload.data().end());
  return frame;
}

inline void writeState(ByteWriter& w, const PlayerStateMsg& s) {
  w.f32(s.x);
  w.f32(s.y);
  w.f32(s.z);
  w.f32(s.yaw);
  w.f32(s.pitch);
  w.u8(s.weaponId);
  w.u8(s.hp);
  w.u8(s.flags);
}

inline PlayerStateMsg readState(ByteReader& r) {
  PlayerStateMsg s;
  s.x = r.f32();
  s.y = r.f32();
  s.z = r.f32();
  s.yaw = r.f32();
  s.pitch = r.f32();
  s.weaponId = r.u8();
  s.hp = r.u8();
  s.flags = r.u8();
  return s;
}

inline void writeFire(ByteWriter& w, const FireMsg& f) {
  w.f32(f.originX);
  w.f32(f.originY);
  w.f32(f.originZ);
  w.f32(f.dirX);
  w.f32(f.dirY);
  w.f32(f.dirZ);
  w.u8(f.weaponId);
  w.u32(f.hitPlayerId);
  w.u16(f.damage);
}

inline FireMsg readFire(ByteReader& r) {
  FireMsg f;
  f.originX = r.f32();
  f.originY = r.f32();
  f.originZ = r.f32();
  f.dirX = r.f32();
  f.dirY = r.f32();
  f.dirZ = r.f32();
  f.weaponId = r.u8();
  f.hitPlayerId = r.u32();
  f.damage = r.u16();
  return f;
}

}  // namespace net
