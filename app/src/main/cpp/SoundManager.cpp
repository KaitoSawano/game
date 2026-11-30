#include "SoundManager.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "Log.h"

namespace {

// Description of one effect: asset file name plus parameters for the
// synthesized fallback (decaying noise burst plus a low "thump" tone).
struct SoundSpec {
  const char* file;
  float duration;
  float decay;
  float noiseMix;
  float thumpHz;
  float thumpAmp;
  float lowpass;
  float gain;
};

// Must stay in the same order as SoundManager::SoundId.
const SoundSpec kSpecs[] = {
    {"step_0.wav", 0.12f, 28.0f, 0.6f, 90.0f, 0.8f, 0.25f, 0.5f},
    {"step_1.wav", 0.12f, 24.0f, 0.6f, 110.0f, 0.8f, 0.30f, 0.5f},
    {"shot_pistol.wav", 0.28f, 14.0f, 1.0f, 120.0f, 0.7f, 0.55f, 0.9f},
    {"shot_smg.wav", 0.20f, 20.0f, 1.0f, 140.0f, 0.5f, 0.60f, 0.8f},
    {"shot_rifle.wav", 0.36f, 11.0f, 1.0f, 90.0f, 0.9f, 0.50f, 1.0f},
    {"shot_sniper.wav", 0.70f, 6.0f, 1.0f, 60.0f, 1.0f, 0.40f, 1.0f},
    {"reload.wav", 0.25f, 45.0f, 0.8f, 1800.0f, 0.3f, 0.80f, 0.5f},
};

constexpr float kPi = 3.14159265358979f;
constexpr float kLocalStepVolume = 0.45f;
constexpr float kStepMaxDistance = 18.0f;
constexpr float kShotMaxDistance = 60.0f;
constexpr float kPanNormalizer = 1.41421356f;

// Generates a procedural effect so the game is never silent when assets are missing.
std::vector<float> synthesize(const SoundSpec& spec, int sampleRate, uint32_t seed) {
  const size_t count = static_cast<size_t>(spec.duration * static_cast<float>(sampleRate));
  const size_t fade = static_cast<size_t>(0.005f * static_cast<float>(sampleRate));
  std::vector<float> out(count);
  uint32_t state = seed * 2654435761u + 12345u;
  float lp = 0.0f;
  for (size_t i = 0; i < count; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
    state = state * 1664525u + 1013904223u;
    const float noise = (static_cast<float>(state >> 8) / 8388608.0f) - 1.0f;
    lp += spec.lowpass * (noise - lp);
    const float env = std::exp(-spec.decay * t);
    const float tone = spec.thumpAmp * std::sin(2.0f * kPi * spec.thumpHz * t);
    float sample = (spec.noiseMix * lp * 2.5f + tone) * env * spec.gain;
    const size_t remaining = count - i;
    if (remaining < fade) sample *= static_cast<float>(remaining) / static_cast<float>(fade);
    out[i] = math::clampf(sample, -1.0f, 1.0f);
  }
  return out;
}

uint32_t readU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t readU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

// Linear-interpolation resampler for short effects.
std::vector<float> resample(const std::vector<float>& in, int srcRate, int dstRate) {
  if (srcRate == dstRate || in.empty()) return in;
  const double ratio = static_cast<double>(srcRate) / static_cast<double>(dstRate);
  const size_t outCount = static_cast<size_t>(static_cast<double>(in.size()) / ratio);
  std::vector<float> out(outCount);
  for (size_t i = 0; i < outCount; ++i) {
    const double pos = static_cast<double>(i) * ratio;
    const size_t idx = static_cast<size_t>(pos);
    const float frac = static_cast<float>(pos - static_cast<double>(idx));
    const float a = in[std::min(idx, in.size() - 1)];
    const float b = in[std::min(idx + 1, in.size() - 1)];
    out[i] = a + (b - a) * frac;
  }
  return out;
}

// Decodes 16-bit PCM WAV data into mono floats at dstRate.
bool decodeWav(const uint8_t* data, size_t size, int dstRate, std::vector<float>& out) {
  if (size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) {
    return false;
  }
  uint16_t format = 0;
  uint16_t channels = 0;
  uint16_t bits = 0;
  uint32_t rate = 0;
  const uint8_t* pcm = nullptr;
  size_t pcmSize = 0;

  size_t offset = 12;
  while (offset + 8 <= size) {
    const uint32_t chunkSize = readU32(data + offset + 4);
    const uint8_t* body = data + offset + 8;
    const size_t available = size - (offset + 8);
    if (std::memcmp(data + offset, "fmt ", 4) == 0 && chunkSize >= 16 && available >= 16) {
      format = readU16(body);
      channels = readU16(body + 2);
      rate = readU32(body + 4);
      bits = readU16(body + 14);
    } else if (std::memcmp(data + offset, "data", 4) == 0) {
      pcm = body;
      pcmSize = std::min<size_t>(chunkSize, available);
      break;
    }
    offset += 8 + chunkSize + (chunkSize & 1u);  // Chunks are padded to even sizes.
  }

  if (pcm == nullptr || format != 1 || bits != 16 || channels == 0 || rate == 0) return false;

  const size_t frames = pcmSize / (2u * channels);
  std::vector<float> mono(frames);
  for (size_t i = 0; i < frames; ++i) {
    float sum = 0.0f;
    for (uint16_t c = 0; c < channels; ++c) {
      const int16_t s = static_cast<int16_t>(readU16(pcm + (i * channels + c) * 2));
      sum += static_cast<float>(s) / 32768.0f;
    }
    mono[i] = sum / static_cast<float>(channels);
  }
  out = resample(mono, static_cast<int>(rate), dstRate);
  return !out.empty();
}

}  // namespace

// Oboe callback object. Kept separate so the SoundManager header does not leak
// the callback interface.
class SoundManager::AudioCallback : public oboe::AudioStreamDataCallback,
                                    public oboe::AudioStreamErrorCallback {
 public:
  explicit AudioCallback(SoundManager* owner) : owner_(owner) {}

  oboe::DataCallbackResult onAudioReady(oboe::AudioStream* /*stream*/, void* audioData,
                                        int32_t numFrames) override {
    owner_->mix(static_cast<float*>(audioData), numFrames);
    return oboe::DataCallbackResult::Continue;
  }

  // The device went away (e.g. headphones unplugged). The game thread reopens the stream.
  void onErrorAfterClose(oboe::AudioStream* /*stream*/, oboe::Result /*error*/) override {
    owner_->needsRestart_.store(true);
  }

 private:
  SoundManager* owner_;
};

SoundManager::SoundManager() = default;

SoundManager::~SoundManager() { shutdown(); }

bool SoundManager::init(AAssetManager* assets) {
  if (initialized_) return true;
  assets_ = assets;
  loadAllSounds();
  callback_ = std::make_shared<AudioCallback>(this);
  initialized_ = true;

  std::lock_guard<std::mutex> lock(streamMutex_);
  return openStream();
}

void SoundManager::shutdown() {
  std::lock_guard<std::mutex> lock(streamMutex_);
  closeStream();
  initialized_ = false;
}

void SoundManager::pause() {
  paused_.store(true);
  std::lock_guard<std::mutex> lock(streamMutex_);
  if (stream_) stream_->requestStop();
}

void SoundManager::resume() {
  paused_.store(false);
  std::lock_guard<std::mutex> lock(streamMutex_);
  if (stream_) stream_->requestStart();
}

void SoundManager::update() {
  if (!initialized_ || paused_.load()) return;
  if (needsRestart_.exchange(false)) {
    std::lock_guard<std::mutex> lock(streamMutex_);
    closeStream();
    LOGW("Audio stream lost, reopening");
    openStream();
  }
}

bool SoundManager::loadAllSounds() {
  bool allFromAssets = true;
  for (int i = 0; i < kSoundCount; ++i) {
    std::vector<float> samples;
    if (loadFromAssets(kSpecs[i].file, samples)) {
      sounds_[i].samples = std::move(samples);
    } else {
      LOGW("Audio asset %s missing, using synthesized fallback", kSpecs[i].file);
      sounds_[i].samples = synthesize(kSpecs[i], kSampleRate, static_cast<uint32_t>(i + 1));
      allFromAssets = false;
    }
  }
  return allFromAssets;
}

bool SoundManager::loadFromAssets(const char* fileName, std::vector<float>& out) {
  if (assets_ == nullptr) return false;
  const std::string path = std::string("audio/") + fileName;
  AAsset* asset = AAssetManager_open(assets_, path.c_str(), AASSET_MODE_BUFFER);
  if (asset == nullptr) return false;

  const void* buffer = AAsset_getBuffer(asset);
  const off_t length = AAsset_getLength(asset);
  bool ok = false;
  if (buffer != nullptr && length > 0) {
    ok = decodeWav(static_cast<const uint8_t*>(buffer), static_cast<size_t>(length), kSampleRate,
                   out);
  }
  AAsset_close(asset);
  return ok;
}

bool SoundManager::openStream() {
  oboe::AudioStreamBuilder builder;
  builder.setDirection(oboe::Direction::Output)
      ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
      ->setSharingMode(oboe::SharingMode::Shared)
      ->setFormat(oboe::AudioFormat::Float)
      ->setChannelCount(oboe::ChannelCount::Stereo)
      ->setSampleRate(kSampleRate)
      ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)
      ->setFormatConversionAllowed(true)
      ->setChannelConversionAllowed(true)
      ->setUsage(oboe::Usage::Game)
      ->setDataCallback(callback_)
      ->setErrorCallback(callback_);

  const oboe::Result result = builder.openStream(stream_);
  if (result != oboe::Result::OK) {
    LOGE("Failed to open audio stream: %s", oboe::convertToText(result));
    stream_.reset();
    return false;
  }
  channelCount_ = stream_->getChannelCount();

  if (!paused_.load()) {
    const oboe::Result startResult = stream_->requestStart();
    if (startResult != oboe::Result::OK) {
      LOGE("Failed to start audio stream: %s", oboe::convertToText(startResult));
      return false;
    }
  }
  return true;
}

void SoundManager::closeStream() {
  if (stream_) {
    stream_->close();
    stream_.reset();
  }
}

// Runs on the audio thread: no locks, no allocation.
void SoundManager::mix(float* out, int32_t numFrames) {
  const int channels = std::max(1, channelCount_);
  std::fill(out, out + static_cast<size_t>(numFrames) * channels, 0.0f);

  for (Voice& voice : voices_) {
    if (!voice.active.load(std::memory_order_acquire)) continue;

    const std::vector<float>& samples = voice.sound->samples;
    const size_t start = voice.position;
    const size_t count = std::min<size_t>(static_cast<size_t>(numFrames), samples.size() - start);
    for (size_t i = 0; i < count; ++i) {
      const float s = samples[start + i];
      const float left = s * voice.gainLeft;
      const float right = s * voice.gainRight;
      if (channels >= 2) {
        out[i * channels] += left;
        out[i * channels + 1] += right;
      } else {
        out[i] += 0.5f * (left + right);
      }
    }
    voice.position = start + count;
    if (voice.position >= samples.size()) voice.active.store(false, std::memory_order_release);
  }

  const size_t total = static_cast<size_t>(numFrames) * channels;
  for (size_t i = 0; i < total; ++i) out[i] = std::max(-1.0f, std::min(1.0f, out[i]));
}

void SoundManager::setListener(const math::Vec3& position, float yaw) {
  listenerPosition_ = position;
  listenerYaw_ = yaw;
}

bool SoundManager::spatialize(const math::Vec3& position, float maxDistance, float& volume,
                              float& pan) const {
  const math::Vec3 delta = position - listenerPosition_;
  const float dist = math::length(delta);
  if (dist >= maxDistance) return false;

  const float falloff = 1.0f - dist / maxDistance;
  volume = falloff * falloff;

  // Pan from the horizontal direction relative to where the listener looks.
  const math::Vec3 flat(delta.x, 0.0f, delta.z);
  const float flatLen = math::length(flat);
  pan = 0.0f;
  if (flatLen > 0.001f) {
    pan = math::dot(flat * (1.0f / flatLen), math::rightFromYaw(listenerYaw_));
    pan *= std::min(1.0f, dist / 1.5f);  // Avoid hard panning for very close sources.
  }
  return volume > 0.002f;
}

void SoundManager::startVoice(int soundId, float volume, float pan) {
  if (!initialized_ || soundId < 0 || soundId >= kSoundCount) return;
  if (sounds_[soundId].samples.empty()) return;

  for (Voice& voice : voices_) {
    if (voice.active.load(std::memory_order_acquire)) continue;
    // The voice is idle, so the audio thread no longer touches these fields.
    const float angle = (math::clampf(pan, -1.0f, 1.0f) + 1.0f) * kPi * 0.25f;
    voice.sound = &sounds_[soundId];
    voice.position = 0;
    voice.gainLeft = volume * std::cos(angle) * kPanNormalizer;
    voice.gainRight = volume * std::sin(angle) * kPanNormalizer;
    voice.active.store(true, std::memory_order_release);
    return;
  }
  // All voices busy: drop the sound rather than blocking.
}

void SoundManager::updateFootsteps(uint32_t sourceId, bool isMoving, bool isLocal,
                                   const math::Vec3& position, float dt) {
  FootstepState& st = footsteps_[sourceId];
  if (!isMoving) {
    st.moving = false;
    return;
  }
  if (!st.moving) {
    st.moving = true;
    st.timer = kFirstStepDelay;
  }

  st.timer -= dt;
  if (st.timer > 0.0f) return;

  st.timer += kStepInterval;
  if (st.timer <= 0.0f) st.timer = kStepInterval;  // Frame hitch: do not burst steps.

  float volume = kLocalStepVolume;
  float pan = 0.0f;
  if (!isLocal && !spatialize(position, kStepMaxDistance, volume, pan)) {
    st.variant ^= 1;
    return;
  }
  startVoice(kStep0 + st.variant, volume, pan);
  st.variant ^= 1;
}

void SoundManager::forgetSource(uint32_t sourceId) { footsteps_.erase(sourceId); }

void SoundManager::clearSources() { footsteps_.clear(); }

void SoundManager::playGunshot(int weaponId, const math::Vec3& position, bool isLocal) {
  const int index = std::max(0, std::min(weaponId, kWeaponCount - 1));
  float volume = 1.0f;
  float pan = 0.0f;
  if (!isLocal && !spatialize(position, kShotMaxDistance, volume, pan)) return;
  startVoice(kShotPistol + index, volume, pan);
}

void SoundManager::playReload(bool isLocal, const math::Vec3& position) {
  float volume = 0.8f;
  float pan = 0.0f;
  if (!isLocal && !spatialize(position, kStepMaxDistance, volume, pan)) return;
  startVoice(kReload, volume, pan);
}
