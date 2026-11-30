#include "GameEngine.h"

#include <algorithm>
#include <cmath>

#include "Log.h"

using math::Vec3;

namespace {

constexpr float kLookSensitivity = 0.0035f;  // Radians per touch pixel.
constexpr float kRespawnDelay = 3.0f;
constexpr float kStateSendInterval = 0.05f;  // 20 Hz position updates.
constexpr float kRecoilRecoveryRate = 1.6f;  // Radians per second.
constexpr float kRecoilRecoveryDelay = 0.12f;
constexpr float kBotSightRange = 30.0f;
constexpr float kBotTurnRate = 2.5f;
constexpr int kBotCount = 4;
constexpr uint32_t kOfflineLocalId = 1;
constexpr uint32_t kBotIdBase = 1000;

// Yaw that makes something at "from" face "to" on the ground plane.
float yawToward(const Vec3& from, const Vec3& to) {
  return std::atan2(to.x - from.x, -(to.z - from.z));
}

}  // namespace

GameEngine::GameEngine()
    : lastFrame_(std::chrono::steady_clock::now()), rng_(std::random_device{}()) {
  local_ = std::make_unique<Player>(kOfflineLocalId, true, false);
  respawnLocal();
}

GameEngine::~GameEngine() {
  net_.disconnect();
  sound_.shutdown();
}

bool GameEngine::initAudio(AAssetManager* assets) { return sound_.init(assets); }

// ---------------------------------------------------------------------------
// GL thread callbacks
// ---------------------------------------------------------------------------

void GameEngine::onSurfaceCreated() {
  if (!renderer_.init()) LOGE("Renderer initialisation failed");
  lastFrame_ = std::chrono::steady_clock::now();
}

void GameEngine::onSurfaceChanged(int width, int height) { renderer_.resize(width, height); }

void GameEngine::onDrawFrame() {
  const auto now = std::chrono::steady_clock::now();
  float dt = std::chrono::duration<float>(now - lastFrame_).count();
  lastFrame_ = now;
  dt = math::clampf(dt, 0.0f, 0.05f);

  processCommands();
  processNetworkEvents();

  if (mode_.load() == Mode::Menu) {
    updateMenu(dt);
  } else {
    updateGameplay(dt);
  }
  sound_.update();

  renderer_.render(buildScene());
  publishHud();
}

void GameEngine::onPause() {
  {
    std::lock_guard<std::mutex> lock(inputMutex_);
    input_ = InputState();
  }
  sound_.pause();
}

void GameEngine::onResume() {
  lastFrame_ = std::chrono::steady_clock::now();
  sound_.resume();
}

// ---------------------------------------------------------------------------
// Input from the UI thread
// ---------------------------------------------------------------------------

void GameEngine::setMoveInput(float strafe, float forward) {
  std::lock_guard<std::mutex> lock(inputMutex_);
  input_.moveX = math::clampf(strafe, -1.0f, 1.0f);
  input_.moveY = math::clampf(forward, -1.0f, 1.0f);
}

void GameEngine::addLookInput(float dxPixels, float dyPixels) {
  std::lock_guard<std::mutex> lock(inputMutex_);
  input_.lookDx += dxPixels;
  input_.lookDy += dyPixels;
}

void GameEngine::setFireHeld(bool held) {
  std::lock_guard<std::mutex> lock(inputMutex_);
  input_.fireHeld = held;
}

void GameEngine::requestReload() {
  std::lock_guard<std::mutex> lock(inputMutex_);
  input_.reloadRequested = true;
}

void GameEngine::requestSwitchWeapon(int weaponId) {
  std::lock_guard<std::mutex> lock(inputMutex_);
  input_.switchTo = weaponId;
}

void GameEngine::requestNextWeapon() {
  std::lock_guard<std::mutex> lock(inputMutex_);
  input_.nextWeapon = true;
}

GameEngine::InputSnapshot GameEngine::consumeInput() {
  std::lock_guard<std::mutex> lock(inputMutex_);
  InputSnapshot snapshot = input_;
  // One-shot values are cleared; held values (move, fire) persist.
  input_.lookDx = 0.0f;
  input_.lookDy = 0.0f;
  input_.reloadRequested = false;
  input_.nextWeapon = false;
  input_.switchTo = -1;
  return snapshot;
}

// ---------------------------------------------------------------------------
// Lobby and session control
// ---------------------------------------------------------------------------

bool GameEngine::connectToLobby(const std::string& host, int port, const std::string& nickname) {
  if (port <= 0 || port > 65535) return false;
  return net_.connectToMatchmaker(host, static_cast<uint16_t>(port), nickname);
}

bool GameEngine::startMatchmaking() { return net_.startMatchmaking(); }

bool GameEngine::cancelMatchmaking() { return net_.cancelMatchmaking(); }

void GameEngine::disconnectFromLobby() { net_.disconnect(); }

void GameEngine::startOffline(const std::string& nickname) {
  {
    std::lock_guard<std::mutex> lock(commandMutex_);
    pendingNickname_ = nickname;
  }
  pendingCommand_.store(kCmdStartOffline);
}

void GameEngine::leaveMatch() { pendingCommand_.store(kCmdLeaveMatch); }

GameEngine::HudInfo GameEngine::hud() const {
  std::lock_guard<std::mutex> lock(hudMutex_);
  return hud_;
}

void GameEngine::publishHud() {
  HudInfo h;
  h.hp = local_->hp;
  h.ammoInMag = local_->weapons.ammoInMag();
  h.ammoReserve = local_->weapons.ammoReserve();
  h.weaponId = local_->weapons.currentId();
  h.reloading = local_->weapons.isReloading();
  h.alive = local_->isAlive;
  h.mode = static_cast<int>(mode_.load());
  std::lock_guard<std::mutex> lock(hudMutex_);
  hud_ = h;
}

void GameEngine::processCommands() {
  const int cmd = pendingCommand_.exchange(kCmdNone);
  if (cmd == kCmdStartOffline) {
    std::string nickname;
    {
      std::lock_guard<std::mutex> lock(commandMutex_);
      nickname = pendingNickname_;
    }
    beginOffline(nickname);
  } else if (cmd == kCmdLeaveMatch) {
    endSession();
  }
}

// ---------------------------------------------------------------------------
// Network events
// ---------------------------------------------------------------------------

void GameEngine::processNetworkEvents() {
  NetEvent ev;
  while (net_.pollEvent(ev)) {
    switch (ev.type) {
      case NetEvent::Type::MatchFound:
        beginOnlineMatch(ev);
        break;
      case NetEvent::Type::PlayerState:
        if (mode_.load() == Mode::Online) applyRemoteState(ev);
        break;
      case NetEvent::Type::PlayerFire:
        if (mode_.load() == Mode::Online) applyRemoteFire(ev);
        break;
      case NetEvent::Type::PlayerLeft:
        if (mode_.load() == Mode::Online) removePlayer(ev.playerId);
        break;
      case NetEvent::Type::Disconnected:
        if (mode_.load() == Mode::Online) {
          resetSession();
          mode_.store(Mode::Menu);
        }
        break;
      default:
        break;  // Welcome / queue status are reflected through NetworkClient::statusText().
    }
  }
}

void GameEngine::beginOnlineMatch(const NetEvent& ev) {
  resetSession();
  const uint32_t myId = net_.localPlayerId();
  local_ = std::make_unique<Player>(myId, true, false);

  const auto& spawns = world_.spawnPoints();
  for (const net::MatchPlayerInfo& info : ev.players) {
    const Vec3 spawn = spawns[info.spawnIndex % spawns.size()];
    if (info.id == myId) {
      local_->name = info.nickname;
      local_->respawn(spawn, yawToward(spawn, Vec3()));
    } else {
      auto remote = std::make_unique<Player>(info.id, false, false);
      remote->name = info.nickname;
      remote->respawn(spawn, yawToward(spawn, Vec3()));
      others_.push_back(std::move(remote));
    }
  }
  mode_.store(Mode::Online);
  LOGI("Online match %u started with %zu players", ev.matchId, ev.players.size());
}

void GameEngine::applyRemoteState(const NetEvent& ev) {
  Player* p = findPlayer(ev.playerId);
  if (p == nullptr || p == local_.get()) return;

  const net::PlayerStateMsg& s = ev.state;
  const bool alive = (s.flags & net::kFlagAlive) != 0;
  const bool wasAlive = p->isAlive;

  p->targetPosition = Vec3(s.x, s.y, s.z);
  p->targetYaw = s.yaw;
  p->targetPitch = s.pitch;
  p->isMoving = alive && (s.flags & net::kFlagMoving) != 0;
  p->hp = s.hp;
  p->isAlive = alive;
  if (!wasAlive && alive) {
    p->position = p->targetPosition;
    p->yaw = s.yaw;
    p->pitch = s.pitch;
  }
  if (s.weaponId != p->weapons.currentId()) p->weapons.switchWeapon(s.weaponId);
}

void GameEngine::applyRemoteFire(const NetEvent& ev) {
  Player* p = findPlayer(ev.playerId);
  if (p == nullptr || p == local_.get()) return;

  sound_.playGunshot(ev.fire.weaponId, p->position, false);
  if (ev.fire.hitPlayerId == local_->id && local_->isAlive) {
    damageLocal(ev.fire.damage);
  }
}

void GameEngine::removePlayer(uint32_t id) {
  sound_.forgetSource(id);
  others_.erase(std::remove_if(others_.begin(), others_.end(),
                               [id](const std::unique_ptr<Player>& p) { return p->id == id; }),
                others_.end());
}

Player* GameEngine::findPlayer(uint32_t id) {
  if (local_->id == id) return local_.get();
  for (auto& p : others_) {
    if (p->id == id) return p.get();
  }
  return nullptr;
}

// ---------------------------------------------------------------------------
// Session management
// ---------------------------------------------------------------------------

void GameEngine::resetSession() {
  others_.clear();
  brains_.clear();
  sound_.clearSources();
  firePrevHeld_ = false;
  respawnTimer_ = 0.0f;
  stateTimer_ = 0.0f;
  viewKick_ = 0.0f;
  muzzleFlash_ = 0.0f;
  recoilPitch_ = 0.0f;
}

void GameEngine::endSession() {
  if (mode_.load() == Mode::Online) net_.disconnect();
  resetSession();
  mode_.store(Mode::Menu);
}

void GameEngine::beginOffline(const std::string& nickname) {
  resetSession();
  local_ = std::make_unique<Player>(kOfflineLocalId, true, false);
  local_->name = nickname.empty() ? "Player" : nickname;
  respawnLocal();

  for (int i = 0; i < kBotCount; ++i) {
    auto bot = std::make_unique<Player>(kBotIdBase + static_cast<uint32_t>(i), false, true);
    bot->name = "Bot " + std::to_string(i + 1);
    bot->weapons.switchWeapon(randInt(0, kWeaponCount - 1));
    respawnBot(*bot);
    brains_[bot->id] = BotBrain();
    others_.push_back(std::move(bot));
  }
  mode_.store(Mode::Offline);
}

Vec3 GameEngine::pickSpawn(const Vec3* avoid, float minDistance) {
  const auto& spawns = world_.spawnPoints();
  Vec3 choice = spawns[static_cast<size_t>(randInt(0, static_cast<int>(spawns.size()) - 1))];
  for (int attempt = 0; attempt < 8; ++attempt) {
    choice = spawns[static_cast<size_t>(randInt(0, static_cast<int>(spawns.size()) - 1))];
    if (avoid == nullptr || math::flatDistance(choice, *avoid) > minDistance) break;
  }
  return choice;
}

void GameEngine::respawnLocal() {
  const Vec3 spawn = pickSpawn(nullptr, 0.0f);
  local_->respawn(spawn, yawToward(spawn, Vec3()));
  firePrevHeld_ = false;
  recoilPitch_ = 0.0f;
}

void GameEngine::respawnBot(Player& bot) {
  const Vec3 spawn = pickSpawn(&local_->position, 12.0f);
  bot.respawn(spawn, yawToward(spawn, Vec3()));
  BotBrain& brain = brains_[bot.id];
  brain = BotBrain();
  brain.waypoint = spawn;
}

float GameEngine::randFloat(float lo, float hi) {
  return std::uniform_real_distribution<float>(lo, hi)(rng_);
}

int GameEngine::randInt(int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng_); }

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------

void GameEngine::updateMenu(float dt) {
  menuAngle_ += dt * 0.15f;
  sound_.setListener(Vec3(0.0f, 2.0f, 0.0f), 0.0f);
}

void GameEngine::updateGameplay(float dt) {
  const InputSnapshot input = consumeInput();
  updateLocal(input, dt);

  if (mode_.load() == Mode::Offline) {
    updateBots(dt);
  } else {
    updateRemotePlayers(dt);
    sendLocalState(dt);
  }

  viewKick_ = std::max(0.0f, viewKick_ - dt * 8.0f);
  muzzleFlash_ = std::max(0.0f, muzzleFlash_ - dt);
  if (local_->isMoving) bobPhase_ += dt * 9.0f;
}

void GameEngine::updateLocal(const InputSnapshot& in, float dt) {
  Player& me = *local_;

  if (!me.isAlive) {
    me.isMoving = false;
    firePrevHeld_ = in.fireHeld;
    respawnTimer_ -= dt;
    if (respawnTimer_ <= 0.0f) respawnLocal();
  } else {
    me.rotate(in.lookDx * kLookSensitivity, -in.lookDy * kLookSensitivity);
    me.move(in.moveX, in.moveY, 1.0f, dt, world_);
    me.weapons.update(dt);

    if (in.switchTo >= 0) {
      me.weapons.switchWeapon(in.switchTo);
    } else if (in.nextWeapon) {
      me.weapons.switchWeapon((me.weapons.currentId() + 1) % kWeaponCount);
    }
    if (in.reloadRequested) startLocalReload();

    // Semi-automatic weapons need a fresh trigger press for every shot.
    const bool triggerEdge = in.fireHeld && !firePrevHeld_;
    const bool wantFire = in.fireHeld && (me.weapons.current().isAutomatic || triggerEdge);
    firePrevHeld_ = in.fireHeld;
    if (wantFire) {
      if (me.weapons.ammoInMag() == 0 && !me.weapons.isReloading()) {
        startLocalReload();
      } else if (me.weapons.canFire()) {
        fireLocal();
      }
    }

    // Recoil recovery: the view settles back down shortly after the last shot.
    sinceLastShot_ += dt;
    if (recoilPitch_ > 0.0f && sinceLastShot_ > kRecoilRecoveryDelay) {
      const float recover = std::min(recoilPitch_, kRecoilRecoveryRate * dt);
      me.pitch -= recover;
      recoilPitch_ -= recover;
    }
  }

  sound_.setListener(me.eyePosition(), me.yaw);
  sound_.updateFootsteps(me.id, me.isAlive && me.isMoving, true, me.position, dt);
}

void GameEngine::startLocalReload() {
  if (local_->weapons.reload()) sound_.playReload(true, local_->position);
}

void GameEngine::fireLocal() {
  Player& me = *local_;
  const WeaponDef& def = me.weapons.current();
  if (!me.weapons.consumeAmmo()) return;

  // Moving makes the shot less accurate.
  const float spread = def.spread * (me.isMoving ? 2.5f : 1.0f);
  const Vec3 dir = math::normalize(math::forwardFromAngles(
      me.yaw + randFloat(-spread, spread), me.pitch + randFloat(-spread, spread)));
  const Vec3 origin = me.eyePosition();

  std::vector<Player*> targets;
  for (auto& p : others_) {
    if (p->isAlive) targets.push_back(p.get());
  }
  const HitResult hit = Player::castRay(origin, dir, def.range, world_, targets, me.id);

  int damage = 0;
  uint32_t hitId = 0;
  if (hit.hit) {
    damage = def.damage * (hit.headshot ? 2 : 1);
    hitId = hit.playerId;
    if (mode_.load() == Mode::Offline) {
      if (Player* victim = findPlayer(hitId)) {
        victim->takeDamage(damage);
        if (!victim->isAlive) brains_[victim->id].respawnTimer = kRespawnDelay;
      }
    }
  }

  sound_.playGunshot(def.id, me.position, true);

  // Visual and aim kick.
  muzzleFlash_ = 0.06f;
  viewKick_ = 1.0f;
  sinceLastShot_ = 0.0f;
  const float kick = def.recoil * math::kDegToRad;
  me.pitch = math::clampf(me.pitch + kick, -Player::kMaxPitch, Player::kMaxPitch);
  me.yaw = math::wrapAngle(me.yaw + randFloat(-0.4f, 0.4f) * kick);
  recoilPitch_ += kick;

  if (mode_.load() == Mode::Online) {
    net::FireMsg msg;
    msg.originX = origin.x;
    msg.originY = origin.y;
    msg.originZ = origin.z;
    msg.dirX = dir.x;
    msg.dirY = dir.y;
    msg.dirZ = dir.z;
    msg.weaponId = static_cast<uint8_t>(def.id);
    msg.hitPlayerId = hitId;
    msg.damage = static_cast<uint16_t>(std::min(damage, 65535));
    net_.sendFire(msg);
  }
}

void GameEngine::damageLocal(int amount) {
  local_->takeDamage(amount);
  if (!local_->isAlive) respawnTimer_ = kRespawnDelay;
}

// ---------------------------------------------------------------------------
// Bots (offline practice)
// ---------------------------------------------------------------------------

void GameEngine::updateBots(float dt) {
  Player& me = *local_;

  for (auto& botPtr : others_) {
    Player& bot = *botPtr;
    BotBrain& brain = brains_[bot.id];

    if (!bot.isAlive) {
      bot.isMoving = false;
      brain.respawnTimer -= dt;
      if (brain.respawnTimer <= 0.0f) respawnBot(bot);
      sound_.updateFootsteps(bot.id, false, false, bot.position, dt);
      continue;
    }

    bot.weapons.update(dt);
    if (bot.weapons.ammoInMag() == 0) bot.weapons.reload();

    const Vec3 eye = bot.eyePosition();
    const Vec3 aimPoint(me.position.x, me.position.y + 1.2f, me.position.z);
    const Vec3 toTarget = aimPoint - eye;
    const float dist = math::length(toTarget);

    bool visible = me.isAlive && dist < kBotSightRange && dist > 0.01f;
    if (visible) {
      float wallDist = 0.0f;
      if (world_.raycast(eye, toTarget * (1.0f / dist), dist - 0.3f, wallDist)) visible = false;
    }

    if (visible) {
      updateBotCombat(bot, brain, dist, toTarget, dt);
    } else {
      brain.alertTime = 0.0f;
      updateBotWander(bot, brain, dt);
    }

    sound_.updateFootsteps(bot.id, bot.isMoving, false, bot.position, dt);
  }
}

void GameEngine::updateBotCombat(Player& bot, BotBrain& brain, float dist, const Vec3& toTarget,
                                 float dt) {
  const float desiredYaw = std::atan2(toTarget.x, -toTarget.z);
  const float maxTurn = kBotTurnRate * dt;
  const float yawDiff = math::wrapAngle(desiredYaw - bot.yaw);
  bot.yaw = math::wrapAngle(bot.yaw + math::clampf(yawDiff, -maxTurn, maxTurn));

  // Close the distance slowly if far away, otherwise hold position.
  if (dist > 14.0f) {
    bot.move(0.0f, 1.0f, 0.5f, dt, world_);
  } else {
    bot.isMoving = false;
  }

  brain.alertTime += dt;
  brain.fireCooldown -= dt;
  const bool aimed = std::fabs(math::wrapAngle(desiredYaw - bot.yaw)) < 0.12f;
  if (aimed && brain.alertTime > 0.4f && brain.fireCooldown <= 0.0f && bot.weapons.canFire()) {
    botFire(bot, dist);
    if (--brain.burstLeft <= 0) {
      brain.burstLeft = randInt(2, 5);
      brain.fireCooldown = randFloat(0.7f, 1.5f);
    }
  }
}

void GameEngine::updateBotWander(Player& bot, BotBrain& brain, float dt) {
  brain.repathTimer -= dt;
  if (math::flatDistance(bot.position, brain.waypoint) < 1.0f || brain.repathTimer <= 0.0f ||
      brain.stuckTimer > 0.5f) {
    const float limit = world_.halfSize() - 3.0f;
    for (int attempt = 0; attempt < 10; ++attempt) {
      const Vec3 candidate(randFloat(-limit, limit), 0.0f, randFloat(-limit, limit));
      if (!world_.isBlocked(candidate, Player::kRadius + 0.3f)) {
        brain.waypoint = candidate;
        break;
      }
    }
    brain.repathTimer = randFloat(4.0f, 8.0f);
    brain.stuckTimer = 0.0f;
  }

  const float desiredYaw = yawToward(bot.position, brain.waypoint);
  const float diff = math::wrapAngle(desiredYaw - bot.yaw);
  const float maxTurn = 3.0f * dt;
  bot.yaw = math::wrapAngle(bot.yaw + math::clampf(diff, -maxTurn, maxTurn));

  if (std::fabs(diff) < 0.6f) {
    const Vec3 before = bot.position;
    bot.move(0.0f, 1.0f, 0.6f, dt, world_);
    const float expected = bot.moveSpeed * 0.6f * dt;
    if (math::flatDistance(before, bot.position) < expected * 0.2f) {
      brain.stuckTimer += dt;
    } else {
      brain.stuckTimer = 0.0f;
    }
  } else {
    bot.isMoving = false;
  }
}

void GameEngine::botFire(Player& bot, float distance) {
  if (!bot.weapons.consumeAmmo()) return;
  const WeaponDef& def = bot.weapons.current();
  sound_.playGunshot(def.id, bot.position, false);

  // Bots are deliberately inaccurate at range and deal reduced damage.
  const float hitChance = math::clampf(0.7f - distance * 0.02f, 0.12f, 0.7f);
  if (local_->isAlive && randFloat(0.0f, 1.0f) < hitChance) {
    damageLocal(std::max(1, def.damage / 2));
  }
}

// ---------------------------------------------------------------------------
// Online helpers
// ---------------------------------------------------------------------------

void GameEngine::updateRemotePlayers(float dt) {
  for (auto& p : others_) {
    p->updateRemote(dt);
    sound_.updateFootsteps(p->id, p->isAlive && p->isMoving, false, p->position, dt);
  }
}

void GameEngine::sendLocalState(float dt) {
  stateTimer_ += dt;
  if (stateTimer_ < kStateSendInterval) return;
  stateTimer_ = 0.0f;

  const Player& me = *local_;
  net::PlayerStateMsg msg;
  msg.x = me.position.x;
  msg.y = me.position.y;
  msg.z = me.position.z;
  msg.yaw = me.yaw;
  msg.pitch = me.pitch;
  msg.weaponId = static_cast<uint8_t>(me.weapons.currentId());
  msg.hp = static_cast<uint8_t>(math::clampf(static_cast<float>(me.hp), 0.0f, 255.0f));
  msg.flags = static_cast<uint8_t>((me.isMoving ? net::kFlagMoving : 0) |
                                   (me.isAlive ? net::kFlagAlive : 0));
  net_.sendPlayerState(msg);
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

RenderScene GameEngine::buildScene() const {
  RenderScene scene;
  scene.world = &world_;

  if (mode_.load() == Mode::Menu) {
    // Slow orbit around the arena behind the lobby panel.
    const Vec3 pos(std::cos(menuAngle_) * 15.0f, 7.0f, std::sin(menuAngle_) * 15.0f);
    const Vec3 dir = math::normalize(Vec3(0.0f, 1.5f, 0.0f) - pos);
    scene.cameraPosition = pos;
    scene.cameraYaw = std::atan2(dir.x, -dir.z);
    scene.cameraPitch = std::asin(dir.y);
    return scene;
  }

  const Player& me = *local_;
  scene.cameraPosition = me.eyePosition();
  if (!me.isAlive) scene.cameraPosition.y = 0.5f;  // Simple "fallen" camera.
  scene.cameraYaw = me.yaw;
  scene.cameraPitch = me.pitch;

  scene.viewModel.visible = me.isAlive;
  scene.viewModel.weaponId = me.weapons.currentId();
  scene.viewModel.kick = viewKick_;
  scene.viewModel.flash = muzzleFlash_ > 0.0f ? 1.0f : 0.0f;
  scene.viewModel.bob = bobPhase_;
  scene.viewModel.bobAmount = me.isMoving ? 1.0f : 0.0f;

  for (const auto& p : others_) {
    if (!p->isAlive) continue;
    RenderPlayer rp;
    rp.position = p->position;
    rp.yaw = p->yaw;
    rp.weaponId = p->weapons.currentId();
    rp.moving = p->isMoving;
    rp.walkPhase = p->walkPhase;
    rp.teamColor = p->isBot ? Vec3(0.85f, 0.28f, 0.22f) : Vec3(0.25f, 0.5f, 0.9f);
    scene.players.push_back(rp);
  }
  return scene;
}
