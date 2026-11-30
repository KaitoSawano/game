#pragma once

#include <android/asset_manager.h>
#include <oboe/Oboe.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "Math3D.h"
#include "Weapon.h"

// Native audio: loads short WAV effects from assets/audio, mixes them on an
// Oboe low-latency stream and schedules periodic footstep sounds.
//
// Threading: play*/updateFootsteps/update are called from the game (GL) thread,
// pause/resume from the UI thread. The audio callback reads voices lock-free.
class SoundManager {
 public:
  SoundManager();
  ~SoundManager();

  SoundManager(const SoundManager&) = delete;
  SoundManager& operator=(const SoundManager&) = delete;

  // Loads all sounds (falls back to synthesized ones) and starts the stream.
  bool init(AAssetManager* assets);
  void shutdown();
  void pause();
  void resume();

  // Per-frame housekeeping: recovers the stream after a device change.
  void update();

  // Listener used for distance attenuation and stereo panning of other players.
  void setListener(const math::Vec3& position, float yaw);

  // Plays a footstep every kStepInterval seconds while isMoving is true.
  void updateFootsteps(uint32_t sourceId, bool isMoving, bool isLocal, const math::Vec3& position,
                       float dt);
  void forgetSource(uint32_t sourceId);
  void clearSources();

  void playGunshot(int weaponId, const math::Vec3& position, bool isLocal);
  void playReload(bool isLocal, const math::Vec3& position);

 private:
  class AudioCallback;

  enum SoundId {
    kStep0 = 0,
    kStep1,
    kShotPistol,
    kShotSmg,
    kShotRifle,
    kShotSniper,
    kReload,
    kSoundCount
  };

  struct Sound {
    std::vector<float> samples;  // Mono, at kSampleRate.
  };

  struct Voice {
    std::atomic<bool> active{false};
    const Sound* sound = nullptr;
    size_t position = 0;
    float gainLeft = 0.0f;
    float gainRight = 0.0f;
  };

  struct FootstepState {
    bool moving = false;
    float timer = 0.0f;
    int variant = 0;
  };

  static constexpr int kSampleRate = 48000;
  static constexpr int kVoiceCount = 24;
  static constexpr float kStepInterval = 0.42f;
  static constexpr float kFirstStepDelay = 0.18f;

  bool loadAllSounds();
  bool loadFromAssets(const char* fileName, std::vector<float>& out);
  bool openStream();
  void closeStream();
  void mix(float* out, int32_t numFrames);

  // Computes volume and pan for a world position. Returns false if inaudible.
  bool spatialize(const math::Vec3& position, float maxDistance, float& volume, float& pan) const;
  void startVoice(int soundId, float volume, float pan);

  AAssetManager* assets_ = nullptr;
  std::array<Sound, kSoundCount> sounds_;
  std::array<Voice, kVoiceCount> voices_;
  std::unordered_map<uint32_t, FootstepState> footsteps_;

  math::Vec3 listenerPosition_;
  float listenerYaw_ = 0.0f;

  std::mutex streamMutex_;  // Guards stream_ against pause/resume/update races.
  std::shared_ptr<oboe::AudioStream> stream_;
  std::shared_ptr<AudioCallback> callback_;
  std::atomic<bool> needsRestart_{false};
  std::atomic<bool> paused_{false};
  int channelCount_ = 2;
  bool initialized_ = false;
};
