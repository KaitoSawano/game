#!/usr/bin/env python3
"""Generates simple placeholder sound effects (16-bit mono WAV) for the game.

Output directory: app/src/main/assets/audio/
Replace any of these files with real recordings that use the same file name
(16-bit PCM WAV, mono or stereo, any sample rate) and the game will use them.
The parameters mirror the synthesized fallback inside SoundManager.cpp.
"""
import math
import random
import struct
import wave
from pathlib import Path

SAMPLE_RATE = 44100

# file name: (duration s, decay, noise mix, thump Hz, thump amp, lowpass, gain)
SPECS = {
    "step_0.wav": (0.12, 28.0, 0.6, 90.0, 0.8, 0.25, 0.5),
    "step_1.wav": (0.12, 24.0, 0.6, 110.0, 0.8, 0.30, 0.5),
    "shot_pistol.wav": (0.28, 14.0, 1.0, 120.0, 0.7, 0.55, 0.9),
    "shot_smg.wav": (0.20, 20.0, 1.0, 140.0, 0.5, 0.60, 0.8),
    "shot_rifle.wav": (0.36, 11.0, 1.0, 90.0, 0.9, 0.50, 1.0),
    "shot_sniper.wav": (0.70, 6.0, 1.0, 60.0, 1.0, 0.40, 1.0),
    "reload.wav": (0.25, 45.0, 0.8, 1800.0, 0.3, 0.80, 0.5),
}


def synthesize(spec, seed):
    duration, decay, noise_mix, thump_hz, thump_amp, lowpass, gain = spec
    rng = random.Random(seed)
    count = int(duration * SAMPLE_RATE)
    fade = int(0.005 * SAMPLE_RATE)
    lp = 0.0
    samples = []
    for i in range(count):
        t = i / SAMPLE_RATE
        noise = rng.uniform(-1.0, 1.0)
        lp += lowpass * (noise - lp)
        env = math.exp(-decay * t)
        tone = thump_amp * math.sin(2.0 * math.pi * thump_hz * t)
        sample = (noise_mix * lp * 2.5 + tone) * env * gain
        remaining = count - i
        if remaining < fade:
            sample *= remaining / fade
        samples.append(max(-1.0, min(1.0, sample)))
    return samples


def write_wav(path, samples):
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(SAMPLE_RATE)
        wav.writeframes(b"".join(struct.pack("<h", int(s * 32767)) for s in samples))


def main():
    out_dir = Path(__file__).resolve().parent.parent / "app" / "src" / "main" / "assets" / "audio"
    out_dir.mkdir(parents=True, exist_ok=True)
    for index, (name, spec) in enumerate(SPECS.items(), start=1):
        write_wav(out_dir / name, synthesize(spec, index))
        print(f"wrote {out_dir / name}")


if __name__ == "__main__":
    main()
