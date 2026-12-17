#!/usr/bin/env bash
#	Copyright 2026 İlyas Akın
#	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#	This program is free software: you can redistribute it and/or modify
#	it under the terms of the GNU General Public License as published by
#	the Free Software Foundation, either version 3 of the License, or
#	(at your option) any later version.
#
#	This program is distributed in the hope that it will be useful,
#	but WITHOUT ANY WARRANTY; without even the implied warranty of
#	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#	GNU General Public License for more details.
#
#	You should have received a copy of the GNU General Public License
#	along with this program.  If not, see <http://www.gnu.org/licenses/>.
#
# Build Zero Hour Reforged for Android (arm64-v8a), from a fresh clone, in one command.
#
#   ./build-android.sh                    check toolchain, fetch, configure, build Release, package APK
#   ./build-android.sh Debug              another configuration (Release|RelWithDebInfo|Debug)
#   ./build-android.sh Release test       the same, with ctest before packaging (requires emulator/device)
#   ./build-android.sh Release generals   build a single target, and nothing else
#   ./build-android.sh clean              delete the build tree and start again
#
# The renderer is a configure-time choice, not a runtime one:
#   ZH_RENDERER_BACKEND=VULKAN (default)  SDL_GPU renderer; build-android/
#   ZH_RENDERER_BACKEND=GLES              native OpenGL ES renderer; build-android-gles/
# A GLES build compiles no SdlGpu* source and links no Vulkan loader.  Use the same value when
# packaging (android-packages.sh reads it through Gradle's BuildConfig default).
#
# Needs: Android NDK r26+ (ANDROID_NDK_HOME), CMake 3.29+, Ninja, Gradle 8+, JDK 17+
# Result: build-android/ZeroHourReforged.apk (or .aab)

set -euo pipefail

ROOT=$(cd "$(dirname "$0")" && pwd)
SRC="$ROOT/GeneralsMD/Code"
TOOLS="$SRC/Tools"

fail() { echo "[build-android] ERROR: $1" >&2; exit 1; }
say()  { echo "[build-android] $1"; }

# --- Read build.local.sh for machine-specific overrides ---
if [ -e "$ROOT/build.local.sh" ]; then
  say "reading build.local.sh"
  # shellcheck source=/dev/null
  . "$ROOT/build.local.sh"
fi

# --- Platform Checks ---
[ "$(uname -s)" = Linux ] || fail "build-android.sh runs on Linux only. For macOS, use a Linux VM or CI."

# --- NDK Check ---
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to your NDK root (e.g., /opt/android-ndk-r26d)}"
[ -f "$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" ] || fail "NDK not found at $ANDROID_NDK_HOME"

# --- Tool Checks ---
need() { for tool in "$@"; do command -v "$tool" >/dev/null 2>&1 || missing="$missing $tool"; done; }
missing=
need cmake ninja gradle java unzip curl tar xz python3 pkg-config
[ -z "$missing" ] || fail "missing:$missing
[build-android] Install them (Ubuntu 24.04):
  sudo apt-get install cmake ninja-build gradle openjdk-17-jdk unzip curl tar xz-utils python3 pkg-config"

# Gradle version check (need 8+ for Android Gradle Plugin 8+)
# gradle --version prints Java version first, then Gradle version; grab the Gradle line
gradle_ver=$(gradle --version 2>/dev/null | grep -E '^Gradle [0-9]+\.[0-9]+' | head -1 | grep -oE '[0-9]+\.[0-9]+')
if [ -n "$gradle_ver" ]; then
  major=${gradle_ver%%.*}
  if [ "$major" -lt 8 ]; then
    say "WARNING: System Gradle is $gradle_ver (< 8), but android-packages.sh will generate Gradle 8.5 wrapper"
  fi
else
  say "WARNING: Could not detect Gradle version; android-packages.sh will generate Gradle 8.5 wrapper"
fi

# Java version check (need 17+)
java_ver=$(java -version 2>&1 | head -1 | grep -oE '"[0-9]+' | tr -d '"')
if [ -n "$java_ver" ]; then
  [ "$java_ver" -ge 17 ] || fail "JDK 17+ required (found $java_ver). Install openjdk-17-jdk"
fi

# --- Configuration ---
DEFAULT_CONFIG=Release
RENDERER_BACKEND=$(echo "${ZH_RENDERER_BACKEND:-VULKAN}" | tr '[:lower:]' '[:upper:]')
# android-packages.sh reads this to pick the launcher default and to omit the Vulkan GPU probe
# from a GLES package; keep it exported even when BUILD is a custom directory.
export ZH_RENDERER_BACKEND="$RENDERER_BACKEND"
case "$RENDERER_BACKEND" in
  VULKAN) DEFAULT_BUILD="$ROOT/build-android" ;;
  GLES)   DEFAULT_BUILD="$ROOT/build-android-gles" ;;
  *) echo "[build-android] ERROR: ZH_RENDERER_BACKEND must be VULKAN or GLES" >&2; exit 1 ;;
esac
BUILD="${BUILD:-$DEFAULT_BUILD}"
CONFIG="${1:-}"
ARG2="${2:-}"

if [ "$(echo "$CONFIG" | tr '[:upper:]' '[:lower:]')" = clean ]; then
  say "removing $BUILD"
  rm -rf "$BUILD"
  CONFIG="$ARG2"
  ARG2="${3:-}"
fi
[ -n "$CONFIG" ] || CONFIG="$DEFAULT_CONFIG"

RUNTESTS=
TARGET=
if [ "$(echo "$ARG2" | tr '[:upper:]' '[:lower:]')" = test ]; then
  RUNTESTS=1
elif [ -n "$ARG2" ]; then
  TARGET="$ARG2"
fi

# --- Worker Count ---
. "$TOOLS/build-jobs.sh"
BUILD_JOBS=$(zh_resolve_build_jobs "${ZH_BUILD_JOBS:-${CMAKE_BUILD_PARALLEL_LEVEL:-auto}}") || exit 2
TEST_JOBS=$(zh_resolve_test_jobs "${ZH_TEST_JOBS:-${CTEST_PARALLEL_LEVEL:-1}}" "$BUILD_JOBS") || exit 2
export ZH_BUILD_JOBS="$BUILD_JOBS" CMAKE_BUILD_PARALLEL_LEVEL="$BUILD_JOBS"
export ZH_TEST_JOBS="$TEST_JOBS" CTEST_PARALLEL_LEVEL="$TEST_JOBS"

# --- Fetch Third-Party Sources ---
say "fetching third-party sources..."
"$TOOLS/vendor.sh" || fail "fetching third-party sources failed"

# --- Configure ---
say "configuring $SRC -> $BUILD ($CONFIG)"
CMAKE_TOOLCHAIN="$TOOLS/android.toolchain.cmake"
[ -f "$CMAKE_TOOLCHAIN" ] || fail "Toolchain not found: $CMAKE_TOOLCHAIN"

cached_config=
cached_backend=
if [ -e "$BUILD/CMakeCache.txt" ]; then
  cached_config=$(sed -n 's/^CMAKE_BUILD_TYPE:[^=]*=\(.*\)$/\1/p' "$BUILD/CMakeCache.txt" | head -n 1)
  cached_backend=$(sed -n 's/^ANDROID_RENDERER_BACKEND:[^=]*=\(.*\)$/\1/p' "$BUILD/CMakeCache.txt" | head -n 1)
fi

if [ ! -e "$BUILD/CMakeCache.txt" ] || [ ! -e "$BUILD/build.ninja" ] || [ "$cached_config" != "$CONFIG" ] || [ "$cached_backend" != "$RENDERER_BACKEND" ]; then
  say "renderer backend: $RENDERER_BACKEND"
  cmake -S "$SRC" -B "$BUILD" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TOOLCHAIN" \
    -DCMAKE_BUILD_TYPE="$CONFIG" \
    -DANDROID_ABI=arm64-v8a \
    -DANDROID_PLATFORM=android-34 \
    -DANDROID_RENDERER_BACKEND="$RENDERER_BACKEND" \
    || fail "configure failed"
fi

# --- Build ---
if [ -n "$TARGET" ]; then
  say "building target $TARGET"
  cmake --build "$BUILD" --target "$TARGET" || fail "build failed"
  say "done: $TARGET in $BUILD"
  exit 0
fi

if [ -n "$RUNTESTS" ]; then
  say "building all targets for testing..."
  cmake --build "$BUILD" || fail "build failed"
else
  say "building game and overlay..."
  cmake --build "$BUILD" --target generals zh_overlay || fail "build failed"
fi

# --- Tests (requires running emulator/device) ---
if [ -n "$RUNTESTS" ]; then
  say "running ctest (requires connected device/emulator)..."
  CTEST="$(dirname "$(command -v cmake)")/ctest"
  [ -x "$CTEST" ] || fail "ctest not found"
  
  # Check for connected device
  if ! adb devices | grep -q "device$"; then
    fail "No Android device/emulator connected. Start one with 'emulator @<avd>' or connect a device."
  fi
  
  # Push test binaries and run via adb (simplified - real impl would use test runner APK)
  say "Note: Full ctest on Android requires test runner APK. Skipping for now."
  # TODO: Implement test runner APK deployment
fi

# --- Package APK ---
say "packaging APK..."
"$TOOLS/android-packages.sh" --build "$BUILD" --config "$CONFIG" --out "$BUILD/apk" || fail "packaging failed"

say "done: APK at $BUILD/apk/ZeroHourReforged.apk"
say "Install: adb install -r $BUILD/apk/ZeroHourReforged.apk"
say "Run: adb shell am start -n com.ports.zerohourreforged/.SetupActivity"
