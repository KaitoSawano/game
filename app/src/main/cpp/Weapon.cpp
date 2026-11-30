#include "Weapon.h"

#include <algorithm>

namespace {

constexpr float kSwitchTime = 0.4f;

const WeaponDef kWeaponDefs[kWeaponCount] = {
    //            type                id  name      dmg rate  mag rsv  recoil auto   reload range spread
    {WeaponType::PISTOL, 0, "Pistol", 30, 6.0f, 12, 48, 1.0f, false, 1.6f, 80.0f, 0.006f},
    {WeaponType::SMG, 1, "SMG", 20, 14.0f, 30, 120, 0.6f, true, 2.0f, 70.0f, 0.020f},
    {WeaponType::RIFLE, 2, "Rifle", 33, 10.0f, 30, 90, 1.1f, true, 2.4f, 120.0f, 0.010f},
    {WeaponType::SNIPER, 3, "Sniper", 100, 0.9f, 5, 20, 3.5f, false, 3.2f, 200.0f, 0.001f},
};

}  // namespace

const WeaponDef& getWeaponDef(int weaponId) {
  if (weaponId < 0 || weaponId >= kWeaponCount) return kWeaponDefs[0];
  return kWeaponDefs[weaponId];
}

const WeaponDef& getWeaponDef(WeaponType type) { return getWeaponDef(static_cast<int>(type)); }

WeaponSystem::WeaponSystem() { reset(); }

void WeaponSystem::reset() {
  for (int i = 0; i < kWeaponCount; ++i) {
    slots_[i].mag = kWeaponDefs[i].magSize;
    slots_[i].reserve = kWeaponDefs[i].reserveAmmo;
  }
  cooldown_ = 0.0f;
  reloadTimer_ = 0.0f;
  switchTimer_ = 0.0f;
}

void WeaponSystem::update(float dt) {
  cooldown_ = std::max(0.0f, cooldown_ - dt);
  switchTimer_ = std::max(0.0f, switchTimer_ - dt);

  if (reloadTimer_ > 0.0f) {
    reloadTimer_ -= dt;
    if (reloadTimer_ <= 0.0f) {
      reloadTimer_ = 0.0f;
      Slot& slot = slots_[currentId_];
      const int needed = current().magSize - slot.mag;
      const int taken = std::min(needed, slot.reserve);
      slot.mag += taken;
      slot.reserve -= taken;
    }
  }
}

bool WeaponSystem::switchWeapon(int weaponId) {
  if (weaponId < 0 || weaponId >= kWeaponCount || weaponId == currentId_) return false;
  currentId_ = weaponId;
  reloadTimer_ = 0.0f;
  switchTimer_ = kSwitchTime;
  return true;
}

bool WeaponSystem::canFire() const {
  return !isReloading() && !isSwitching() && cooldown_ <= 0.0f && slots_[currentId_].mag > 0;
}

bool WeaponSystem::consumeAmmo() {
  if (!canFire()) return false;
  slots_[currentId_].mag -= 1;
  cooldown_ = 1.0f / current().fireRate;
  return true;
}

bool WeaponSystem::reload() {
  const Slot& slot = slots_[currentId_];
  if (isReloading() || slot.mag >= current().magSize || slot.reserve <= 0) return false;
  reloadTimer_ = current().reloadTime;
  return true;
}

float WeaponSystem::reloadProgress() const {
  if (!isReloading()) return 0.0f;
  return 1.0f - reloadTimer_ / current().reloadTime;
}
