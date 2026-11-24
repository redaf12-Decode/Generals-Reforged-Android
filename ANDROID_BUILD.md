# Zero Hour Reforged - Android Build Guide

This document describes how to build Zero Hour Reforged for Android (arm64-v8a).

## Prerequisites

- **Linux host** (Ubuntu 24.04 recommended)
- **Android NDK r26+** (`ANDROID_NDK_HOME` environment variable)
- **Android SDK** (`ANDROID_HOME` environment variable) with:
  - Platform tools (adb)
  - Build tools 34+
  - Platform android-34
  - CMake 3.29+
- **Gradle 8.5+**
- **JDK 17+**
- **Standard build tools**: cmake, ninja, python3, curl, unzip, tar, xz-utils

### Ubuntu 24.04 Setup

```bash
sudo apt-get update
sudo apt-get install -y \
  cmake ninja-build gradle openjdk-17-jdk \
  unzip curl tar xz-utils python3 pkg-config \
  libx11-dev libxext-dev libxcursor-dev libxi-dev \
  libxfixes-dev libxrandr-dev libxss-dev libxtst-dev \
  libwayland-dev libxkbcommon-dev wayland-protocols \
  libegl-dev libdrm-dev libgbm-dev libvulkan-dev \
  libfontconfig-dev lld unifdef

# Install Android SDK (command line tools)
# Download from https://developer.android.com/studio#command-tools
# Then:
export ANDROID_HOME=/opt/android-sdk
export PATH=$PATH:$ANDROID_HOME/cmdline-tools/latest/bin:$ANDROID_HOME/platform-tools
yes | sdkmanager --licenses
sdkmanager "platform-tools" "platforms;android-34" "build-tools;34.0.0" "cmake;3.29.2" "ndk;26.1.10909125"

# Set NDK path
export ANDROID_NDK_HOME=$ANDROID_HOME/ndk/26.1.10909125
```

## Building

### One-command build

```bash
./build-android.sh
```

This will:
1. Fetch third-party sources (SDL3, miniaudio, FreeType, FFmpeg, etc.)
2. Configure CMake with Android toolchain
3. Build the engine and game
4. Package APK via Gradle

Output: `build-android/apk/ZeroHourReforged.apk` (about 115 MB: the APK carries the fork's
whole overlay, Art included, and the native libraries are stripped first)

### Build options

```bash
./build-android.sh Debug          # Debug build
./build-android.sh Release test   # Build and run tests (requires emulator/device)
./build-android.sh clean          # Clean build directory
```

### Environment variables

| Variable | Default | Description |
|----------|---------|-------------|
| `ANDROID_NDK_HOME` | (required) | Path to Android NDK |
| `ANDROID_HOME` | (required) | Path to Android SDK |
| `BUILD` | `build-android` | Build directory |
| `ZH_BUILD_JOBS` | auto | Parallel build jobs |

## Running on Device/Emulator

### Install APK

```bash
adb install -r build-android/apk/ZeroHourReforged.apk
```

### Launch Game

```bash
adb shell am start \
  -n io.github.olcayseygan.ZeroHourReforged/.NativeActivity
```

### Command-line arguments (via intent extras)

```bash
adb shell am start \
  -n io.github.olcayseygan.ZeroHourReforged/.NativeActivity \
  --es "args" "-offscreen -xres 1920 -yres 1080 -headless"
```

Available arguments:
- `-offscreen` - Run without window (headless rendering)
- `-headless` - No rendering at all (for CI)
- `-xres <n>` `-yres <n>` - Set resolution
- `-nologo` `-novideo` `-noaudio` - Disable features
- `-writableRoot` - Allow writing to install root (testing only)

### First Launch: Choose Zero Hour Folder

On first launch, the game will prompt you to select your Zero Hour installation folder using Android's Storage Access Framework (SAF). Choose the folder containing `INIZH.big`. The original Generals folder (with `Textures.big`) will be asked for if not found beside Zero Hour.

The choice is persisted in `Registry.ini` in the app's internal storage.

## CI/CD

`.github/workflows/build-android.yml` ("Build Android APK") is the workflow that
builds this port: it vendors, configures, builds, packages, then validates the
APK (package name, launch activity, SDK levels, AArch64 ELF, every non-system
`DT_NEEDED` present) and uploads the APK, the validation report and the logs.

`.github/workflows/android-ci.yml` is the older workflow, with an emulator step
that has never run to completion.  See `docs/porting/android-status.md` for the
open work, including that one.

## What is still missing

See `docs/porting/android-status.md`.  In short: the APK builds, packages and
passes static validation, and has never been launched on a device or emulator.

## Architecture Overview

### Entry Point
- `Main/AndroidMain.cpp` - `android_main()` via SDL3's NativeActivity glue
- Handles Android lifecycle: `onResume`/`onPause`/`onDestroy`
- Runs game in a separate thread

### Platform Layer
- `GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp` - Android-specific window creation, input
- `GameEngineDevice/Source/PosixDevice/Install/PosixInstallRoot.cpp` - SAF folder picker for install root

### Renderer
- SDL3 GPU → Vulkan (via SDL3's GPU API)
- Shader pipeline: HLSL → SPIR-V (glslang) → Vulkan
- ASTC texture support (planned)

### Audio
- miniaudio → AAudio (primary) / OpenSL ES (fallback)
- Miles API layer unchanged

### Storage
- Internal storage (`/data/data/.../files`) for:
  - Game saves, replays, logs
  - Registry.ini
  - Extracted APK overlay assets
- The Zero Hour folder: chosen once with the system folder picker, stored in
  `Registry.ini` as a real path, and readable because the app holds "All files
  access"

### Networking
- LAN: UDP broadcast/multicast (Wi-Fi)
- Online: mbedTLS + curl (TLS/HTTPS)

## Troubleshooting

### Build fails with "NDK not found"
Ensure `ANDROID_NDK_HOME` points to NDK root (e.g., `/opt/android-ndk-r26d`)

### APK crashes on launch
Check logs: `adb logcat | grep ZeroHourReforged`
Common issues:
- Missing native libraries (check `jniLibs/arm64-v8a/`)
- SDL3 initialization failure
- Asset extraction failure

### Game can't find Zero Hour folder
- Ensure you selected the correct folder via SAF picker
- Folder must contain `INIZH.big`
- Original Generals folder must have `Textures.big` (or `ZH_Generals/Textures.big`)

### Vulkan validation errors
Set `VK_LAYER_PATH` and enable validation layers for debugging

## Known Limitations

The list lives in `docs/porting/android-status.md`, and is kept there so that it
does not drift out of date in two places.

## License

GPL-3.0-or-later. See LICENSE.md and NOTICE.md.