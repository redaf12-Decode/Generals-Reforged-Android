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
- **Gradle 8.5+** (the packaging script generates a Gradle 8.9 wrapper).  The launcher's Kotlin and
  Compose dependencies are fetched from Maven on the first package, so that step needs network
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

### Launch the app

The launcher is the entry point: it is where the game folder is chosen, and it starts the game
with that folder.

```bash
adb shell am start \
  -n io.github.olcayseygan.ZeroHourReforged/.SetupActivity
```

The game itself is `NativeActivity` (SDL3's `SDLActivity`, subclassed). It is normally started by
the launcher, not by hand. Started without a usable folder it sends you straight back to the
launcher.

### Command-line arguments (via intent extras)

For a developer run, start the game directly with the folder it is to be rooted at
(`-root` takes a real path holding `INIZH.big` - the staged copy, or any folder the app can read):

```bash
adb shell am start \
  -n io.github.olcayseygan.ZeroHourReforged/.NativeActivity \
  --es "args" "-root /data/user/0/io.github.olcayseygan.ZeroHourReforged/files/gamedata -offscreen -xres 1920 -yres 1080 -headless"
```

A `-root` given here wins over the stored one, and the activity still refuses to start the engine
when the stored folder does not validate (it sends you back to the launcher instead).

Available arguments:
- `-offscreen` - Run without window (headless rendering)
- `-headless` - No rendering at all (for CI)
- `-xres <n>` `-yres <n>` - Set resolution
- `-nologo` `-novideo` `-noaudio` - Disable features
- `-writableRoot` - Allow writing to install root (testing only)

### First Launch: Choose the Zero Hour Folder

The app declares **no storage permission**. The engine reads its archives by path
(`open`/`opendir`/`chdir`), and the system folder picker hands back a `content://` URI, so the
launcher copies the folder the player picks into the app's own internal storage and roots the
engine at that copy:

1. **Choose game folder** opens Android's Storage Access Framework picker
   (`ACTION_OPEN_DOCUMENT_TREE`). The read grant is taken as a persistable one, so it survives a
   restart and the picker runs once.
2. Pick the Zero Hour folder (the one holding `INIZH.big`), or the folder that holds both games -
   Steam installs Zero Hour and the original Generals as siblings, and both layouts are accepted.
3. What the tree holds is read first and validated: a folder with no `INIZH.big` is refused
   before anything is copied. The copy itself is incremental (`GameDataStaging`), so the first run
   copies the installation into `<files>/gamedata` and later runs copy only what changed. A
   progress bar shows the megabytes; an interrupted copy resumes rather than restarting, and a
   copy that would not fit is refused with the free space named.
4. The staged copy is checked for Zero Hour and for the original Generals' `Textures.big` (in the
   folder, in `ZH_Generals/`, in a sibling Generals folder, or in a First Decade subfolder). If
   Generals is installed somewhere else entirely, **Choose the original Generals folder** stages it
   into `ZH_Generals/` inside the Zero Hour copy, which is where the engine looks.
5. **Launch game** runs `GameBootstrap` (staged folder present, packaged defaults deployed, user
   data directories writable) and only then starts the game.

The picked trees are recorded in `game_folder` preferences in the app's files directory, and the
staged copy lives in `<files>/gamedata`. If the folder is moved, deleted or its grant is revoked,
the setup screen says so and asks for it again. **Forget folder and remove its copy** releases the
grant and deletes the staged copy, so the space comes back.

The player's installation is only ever read: the SAF grant is read-only, and everything the app
writes (the staged copy, the packaged defaults, saves, replays, `Options.ini`, `Registry.ini`)
goes into its own internal storage.

## CI/CD

`.github/workflows/build-android.yml` ("Build Android APK") is the workflow that
builds this port: it vendors, configures, builds, packages, then validates the
APK (package name, launch activity, SDK levels, arm64-v8a only, AArch64 ELF for
every packaged library, only the engine's libraries packaged, every non-system
`DT_NEEDED` present, and the theme/manifest contract) and uploads the APK, the
validation report and the logs.

### Kotlin and Compose dependencies

The APK's launcher is Compose, so the Gradle step downloads Kotlin, the Compose
BOM and the AndroidX artifacts the first time a dependency version changes.
Versions are all explicit and pinned (`app/build.gradle.kts` in
`Tools/android-packages.sh`: AGP 8.5.0, Gradle 8.9 pinned by distribution
checksum, Kotlin 2.1.0, Compose BOM 2024.09.03), and the repositories are
declared once, in `settings.gradle.kts` (`google()`, `mavenCentral()`,
`gradlePluginPortal()`, with `FAIL_ON_PROJECT_REPOS`).

Between runs, `gradle/actions/setup-gradle` restores the Gradle home, so the
artifacts are downloaded once per change instead of once per run; entries no
build has touched for a week are pruned.  The workflow then proves the cache is
complete by re-resolving the release runtime classpath and recompiling the
Kotlin with `--offline`:

```bash
cd android
./gradlew --offline :app:dependencies --configuration releaseRuntimeClasspath
./gradlew --offline :app:compileReleaseKotlin
```

The same two commands work locally once a build has run, and fail (as they
should) on a cold Gradle home.

### Fonts

The APK ships no font.  Android has no fontconfig, so
`GeneralsMD/Code/Main/AndroidMain.cpp` registers the device's own
`/system/fonts` faces (`registerSystemFonts`) when the overlay carries none;
bundled fonts in `Main/res/fonts` are registered first and win, so adding one is
a drop-in change.  `android-packages.sh` says so instead of warning, and fails
the build if a future change removes that engine fallback while no font is
bundled - the only case in which the game would draw no text.

### Compose's native backport

`androidx.graphics:graphics-path` (pulled in by Compose's `ui-graphics`) ships
`libandroidx.graphics.path.so`, the native half of the `PathIterator` backport.
It is excluded from the APK because it is unreachable: from API 34 Compose
iterates paths with the platform `android.graphics.PathIterator`, `minSdk` is
34, and no screen here uses `androidx.compose.ui.graphics.Path`.
`ComposePathUsageTest` fails if either premise changes; the APK validation
accepts the library as an allowed optional one (and still requires it to be
AArch64), so re-enabling it needs no change to the workflow.

`.github/workflows/android-ci.yml` is the older workflow, with an emulator step
that has never run to completion.  See `docs/porting/android-status.md` for the
open work, including that one.

## What is still missing

See `docs/porting/android-status.md`.  In short: the APK builds, packages and
passes static validation, and has never been launched on a device or emulator.

## Architecture Overview

### Entry Point
- `Main/java/io/github/olcayseygan/ZeroHourReforged/SetupActivity.java` - the launcher: folder
  choice, validation, and the transition into the game.  It is a `ComponentActivity` that hosts the
  Compose screen through `ui/LauncherHost.kt`; every decision stays in the Java class
- `Main/kotlin/io/github/olcayseygan/ZeroHourReforged/ui/` - the launcher's UI: Jetpack Compose with
  Material 3.  `ui/theme` is the design system (brand palette, type, shape, spacing, light/dark and
  wallpaper-colour handling, edge-to-edge window appearance), `ui/components` the shared widgets,
  `ui/screens/launcher` the launcher screen and its state, `ui/screens/compatibility` the system
  requirements screen
- `Main/java/io/github/olcayseygan/ZeroHourReforged/CompatibilityActivity.java` - the System
  Requirements & Device Compatibility screen, opened from the launcher; the verdict comes from the
  pure classes `DeviceCapabilities`/`DeviceCapabilitiesReader`, `CompatibilityEvaluator` and
  `AndroidRequirements`
- `Main/res/values{,‑night}/` - the strings, window colours and window themes the launcher draws from.
  `android-packages.sh` stages them into the generated Gradle project, so the repository is the one
  place they are edited
- `Main/java/io/github/olcayseygan/ZeroHourReforged/NativeActivity.java` - SDL3's `SDLActivity`,
  subclassed: loads `libgenerals.so`, calls `SDL_main`, and owns the Android lifecycle
  (`onCreate`/`onStart`/`onResume`/`onPause`/`onStop`/`onDestroy`, audio focus, surface and window
  focus, state restoration)
- `Main/AndroidMain.cpp` - the engine's start-up, run on SDL's thread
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
Everything lives under the app's internal files directory, the one place it may always write with
no permission:

- `<files>/gamedata/` - the staged copy of the folder the player picked through the system folder
  picker (`SafTreeStager`, `GameDataStaging`), which is what the engine is rooted at (`-root`)
- `<files>/gamedata/ZH_Generals/` - a separately chosen original Generals folder, when the two games
  are not siblings
- `<files>/Command and Conquer Generals Zero Hour Data/` - the engine's user data: `Save/`,
  `Replays/`, `ArchivedReplays/`, `Logs/`, `Options.ini`, `Registry.ini`. `AndroidMain.cpp` names it
  to the engine as `ZH_USER_DATA_DIR` before the engine starts, so the engine and
  `InternalStorageLayout` agree by construction (`Android` has no `HOME`)
- `<files>/overlay/` - the fork's own data, extracted from `assets/overlay` once
- `<files>/deployed-assets.txt` - what `AssetDeployer` wrote into the game root, so a packaged
  default is updated only when the app wrote it and nobody edited it since

No storage permission is declared: the folder the player picks is read through the picker's grant
and copied, never opened by path.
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
- Choose the folder again in the setup screen; it says what is missing
- Folder must contain `INIZH.big`
- Original Generals folder must have `Textures.big` (or `ZH_Generals/Textures.big`)
- If the picker's grant was revoked (the folder moved, or the app's data was cleared), the screen
  says "Access to the folder was lost": choose it again
- `adb logcat -s ZeroHourReforged` shows the staging and launch decisions; the staged copy is under
  `/data/user/0/io.github.olcayseygan.ZeroHourReforged/files/gamedata`

### Vulkan validation errors
Set `VK_LAYER_PATH` and enable validation layers for debugging

## Known Limitations

The list lives in `docs/porting/android-status.md`, and is kept there so that it
does not drift out of date in two places.

## License

GPL-3.0-or-later. See LICENSE.md and NOTICE.md.

## Testing the launcher

`android-packages.sh` generates a Gradle module; its tests run on the build host:

```bash
cd android && ./gradlew :app:testReleaseUnitTest
```

Most of them are pure Kotlin (`AppearanceAndToneTest`, `CompatibilityPresentationTest`,
`LayoutRulesTest`, `WcagContrastTest`, `ComposePathUsageTest`, `ComposeResourceLoadTest`,
`ThemeContractTest`).  `LauncherStartupTest` is different: it uses Robolectric to build the real
`SetupActivity` and `CompatibilityActivity` against the packaged manifest, resources and Compose
tree, so a launcher that throws while composing fails here instead of on a device.  It covers a cold
start, background/foreground, and recreation from a saved bundle.

The APK records the commit it was built from (`BuildConfig.SOURCE_COMMIT`, exported by the workflow
as `ZH_SOURCE_COMMIT`); `NativeApplication` logs it as its first line:

```bash
adb logcat -s ZeroHourReforged | head -3
```
