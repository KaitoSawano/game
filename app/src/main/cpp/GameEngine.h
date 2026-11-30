#pragma once

#include <android/asset_manager.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "Math3D.h"
#include "NetworkClient.h"
#include "Player.h"
#include "Renderer.h"
#include "SoundManager.h"
#include "World.h"

// Ties every module together: input -> simulation -> network/audio -> rendering.
//
// Threads:
//   * GL thread:  onSurfaceCreated/onSurfaceChanged/onDrawFrame run the whole simulation.
//   * UI thread:  input setters, lobby calls and HUD/status getters (all thread-safe).
//   * Net thread: owned by NetworkClient; talks to the engine only through its event queue.
class GameEngine {
 public:
  enum class Mode : int { Menu = 0, Offline = 1, Online = 2 };

  // Snapshot of the values shown on the HUD.
  struct HudInfo {
    int hp = 100;
    int ammoInMag = 0;
    int ammoReserve = 0;
    int weaponId = 0;
    bool reloading = false;
    bool alive = true;
    int mode = 0;
  };

  GameEngine();
  ~GameEngine();

  GameEngine(const GameEngine&) = delete;
  GameEngine& operator=(const GameEngine&) = delete;

  bool initAudio(AAssetManager* assets);

  // GL thread callbacks.
  void onSurfaceCreated();
  void onSurfaceChanged(int width, int height);
  void onDrawFrame();

  // Activity lifecycle.
  void onPause();
  void onResume();

  // Touch input (thread-safe).
  void setMoveInput(float strafe, float forward);
  void addLookInput(float dxPixels, float dyPixels);
  void setFireHeld(bool held);
  void requestReload();
  void requestSwitchWeapon(int weaponId);
  void requestNextWeapon();

  // Lobby and session control (thread-safe).
  bool connectToLobby(const std::string& host, int port, const std::string& nickname);
  bool startMatchmaking();
  bool cancelMatchmaking();
  void disconnectFromLobby();
  void startOffline(const std::string& nickname);
  void leaveMatch();

  // Status for the UI (thread-safe).
  Mode mode() const { return mode_.load(); }
  NetState netState() const { return net_.state(); }
  std::string statusText() const { return net_.statusText(); }
  HudInfo hud() const;

 private:
  struct InputState {
    float moveX = 0.0f;
    float moveY = 0.0f;
    float lookDx = 0.0f;
    float lookDy = 0.0f;
    bool fireHeld = false;
    bool reloadRequested = false;
    bool nextWeapon = false;
    int switchTo = -1;
  };

  // Per-frame copy of the input so the simulation does not hold the mutex.
  using InputSnapshot = InputState;

  // Behaviour state of one bot.
  struct BotBrain {
    math::Vec3 waypoint;
    float repathTimer = 0.0f;
    float stuckTimer = 0.0f;
    float fireCooldown = 0.5f;
    float alertTime = 0.0f;
    int burstLeft = 3;
    float respawnTimer = 0.0f;
  };

  enum Command { kCmdNone = 0, kCmdStartOffline = 1, kCmdLeaveMatch = 2 };

  void processCommands();
  void processNetworkEvents();
  InputSnapshot consumeInput();

  void updateMenu(float dt);
  void updateGameplay(float dt);
  void updateLocal(const InputSnapshot& in, float dt);
  void fireLocal();
  void startLocalReload();
  void damageLocal(int amount);

  void updateBots(float dt);
  void updateBotCombat(Player& bot, BotBrain& brain, float dist, const math::Vec3& toTarget,
                       float dt);
  void updateBotWander(Player& bot, BotBrain& brain, float dt);
  void botFire(Player& bot, float distance);

  void updateRemotePlayers(float dt);
  void sendLocalState(float dt);
  void applyRemoteState(const NetEvent& ev);
  void applyRemoteFire(const NetEvent& ev);
  void removePlayer(uint32_t id);

  void beginOffline(const std::string& nickname);
  void beginOnlineMatch(const NetEvent& ev);
  void endSession();
  void resetSession();
  void respawnLocal();
  void respawnBot(Player& bot);
  math::Vec3 pickSpawn(const math::Vec3* avoid, float minDistance);

  Player* findPlayer(uint32_t id);
  RenderScene buildScene() const;
  void publishHud();

  float randFloat(float lo, float hi);
  int randInt(int lo, int hi);

  World world_;
  Renderer renderer_;
  SoundManager sound_;
  NetworkClient net_;

  std::unique_ptr<Player> local_;
  std::vector<std::unique_ptr<Player>> others_;  // Bots (offline) or remote players (online).
  std::unordered_map<uint32_t, BotBrain> brains_;

  std::atomic<Mode> mode_{Mode::Menu};
  std::chrono::steady_clock::time_point lastFrame_;
  std::mt19937 rng_;

  std::mutex inputMutex_;
  InputState input_;

  std::atomic<int> pendingCommand_{kCmdNone};
  std::mutex commandMutex_;
  std::string pendingNickname_;

  mutable std::mutex hudMutex_;
  HudInfo hud_;

  // Gameplay timers and view effects (GL thread only).
  bool firePrevHeld_ = false;
  float respawnTimer_ = 0.0f;
  float stateTimer_ = 0.0f;
  float viewKick_ = 0.0f;
  float muzzleFlash_ = 0.0f;
  float bobPhase_ = 0.0f;
  float recoilPitch_ = 0.0f;
  float sinceLastShot_ = 10.0f;
  float menuAngle_ = 0.0f;
};
