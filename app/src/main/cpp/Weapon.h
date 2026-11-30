#pragma once

#include <array>

enum class WeaponType : int { PISTOL = 0, SMG = 1, RIFLE = 2, SNIPER = 3 };

constexpr int kWeaponCount = 4;

// Static description of one weapon model.
struct WeaponDef {
  WeaponType type;
  int id;
  const char* name;
  int damage;        // Damage per bullet at the body.
  float fireRate;    // Rounds per second.
  int magSize;       // Rounds per magazine.
  int reserveAmmo;   // Spare rounds carried in addition to the magazine.
  float recoil;      // Upward kick per shot, in degrees.
  bool isAutomatic;  // Holding the trigger keeps firing.
  float reloadTime;  // Seconds to reload.
  float range;       // Maximum effective distance in meters.
  float spread;      // Random aim error in radians when standing still.
};

const WeaponDef& getWeaponDef(int weaponId);
const WeaponDef& getWeaponDef(WeaponType type);

// Runtime ammo and timer state of one player's weapons.
class WeaponSystem {
 public:
  WeaponSystem();

  // Refills all ammo and clears timers; keeps the selected weapon.
  void reset();

  // Advances fire cooldown, reload and switch timers.
  void update(float dt);

  // Selects another weapon. Cancels a running reload.
  bool switchWeapon(int weaponId);

  // True when the current weapon can release a bullet right now.
  bool canFire() const;

  // Spends one bullet and starts the fire cooldown. Returns false if not possible.
  bool consumeAmmo();

  // Starts a reload. Returns false if already reloading, magazine is full or no reserve is left.
  bool reload();

  const WeaponDef& current() const { return getWeaponDef(currentId_); }
  int currentId() const { return currentId_; }
  int ammoInMag() const { return slots_[currentId_].mag; }
  int ammoReserve() const { return slots_[currentId_].reserve; }
  bool isReloading() const { return reloadTimer_ > 0.0f; }
  bool isSwitching() const { return switchTimer_ > 0.0f; }
  float reloadProgress() const;

 private:
  struct Slot {
    int mag = 0;
    int reserve = 0;
  };

  std::array<Slot, kWeaponCount> slots_;
  int currentId_ = 0;
  float cooldown_ = 0.0f;
  float reloadTimer_ = 0.0f;
  float switchTimer_ = 0.0f;
};
