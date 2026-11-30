# Native FPS (Android NDK + OpenGL ES 3.0)

CS:GO-inspired mobile FPS written in C++ with a thin Kotlin shell.

## Layout

| Path | Purpose |
|------|---------|
| `app/src/main/cpp/GameEngine.*` | Glue: input, simulation, bots, network sync, HUD data |
| `Weapon.*` | 4 weapons (PISTOL, SMG, RIFLE, SNIPER), ammo, fire rate, reload, switching |
| `Player.*` | Character state, movement, hitscan raycast |
| `World.*` | Arena, collision, spawn points |
| `NetworkClient.*`, `NetProtocol.h` | Non-blocking TCP lobby/matchmaking/relay client |
| `SoundManager.*` | Oboe audio: footsteps (0.42 s interval) and per-weapon gunshots |
| `Renderer.*` | GLES 3.0 renderer (arena, characters, first-person weapon) |
| `native-lib.cpp` | JNI bridge for `NativeBridge.kt` |
| `server/matchmaker.py` | Reference server for testing the lobby and matches |
| `tools/generate_audio.py` | Writes placeholder WAV files into `assets/audio/` |

## Build

CI: push to GitHub, the workflow `Build APK` uploads `nativefps-debug-apk`.
The workflow generates the Gradle wrapper when it is not committed.

Locally (JDK 17, Android SDK 34, NDK 26.1.10909125, CMake 3.22.1):

    gradle wrapper --gradle-version 8.9   # only once, creates ./gradlew
    python3 tools/generate_audio.py
    ./gradlew assembleDebug

## Try it

    python3 server/matchmaker.py --port 7777 --players 2

In the app enter `host:port` (emulator: `10.0.2.2:7777`, real device: your PC's LAN IP),
tap Connect, then Find Match. A match starts when two players are queued
(`--players 1` for a solo test). "Play Offline" starts a match against bots.

## Audio assets

`app/src/main/assets/audio/`: `step_0.wav`, `step_1.wav`, `shot_pistol.wav`,
`shot_smg.wav`, `shot_rifle.wav`, `shot_sniper.wav`, `reload.wav`
(16-bit PCM WAV). Missing files are replaced by synthesized sounds.

## Protocol

Frames: `u16 length | u8 type | payload`, little-endian. See `NetProtocol.h`.
