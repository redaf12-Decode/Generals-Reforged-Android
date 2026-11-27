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
# Cross-compile FFmpeg 8.1.2 for Android arm64-v8a
# Usage: ./ffmpeg-build-android.sh [--clean] [WORK_DIR] [INSTALL_DIR]
#        If WORK_DIR and INSTALL_DIR are provided, they override the defaults.
#        This allows CMake to control the build locations.
#
# Requires: Android NDK r26+, ANDROID_NDK_HOME set

set -euo pipefail

say()  { echo "[ffmpeg-android] $1"; }
fail() { echo "[ffmpeg-android] ERROR: $1" >&2; exit 1; }

# --- Parse arguments ---
CLEAN=false
WORK_DIR_OVERRIDE=""
INSTALL_DIR_OVERRIDE=""

# Check for --clean flag first
if [ "${1:-}" = "--clean" ]; then
    CLEAN=true
    shift
fi

# Then check for work/install dir overrides (passed by CMake)
if [ $# -ge 1 ]; then
    WORK_DIR_OVERRIDE="$1"
fi
if [ $# -ge 2 ]; then
    INSTALL_DIR_OVERRIDE="$2"
fi

# --- NDK Check ---
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to your NDK root}"
[ -d "$ANDROID_NDK_HOME" ] || fail "NDK not found at $ANDROID_NDK_HOME"

# --- Configuration ---
FFMPEG_VERSION="8.1.2"
FFMPEG_URL="https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz"
FFMPEG_SHA256="464beb5e7bf0c311e68b45ae2f04e9cc2af88851abb4082231742a74d97b524c"

ABI="arm64-v8a"
API_LEVEL="34"
TOOLCHAIN="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake"

# Use override directories if provided, otherwise use defaults
if [ -n "$WORK_DIR_OVERRIDE" ]; then
    WORK_DIR="$WORK_DIR_OVERRIDE"
else
    WORK_DIR=$(cd "$(dirname "$0")/../.." && pwd)/ffmpeg-android-build
fi

SRC_DIR="$WORK_DIR/ffmpeg-${FFMPEG_VERSION}"
BUILD_DIR="$WORK_DIR/build/${ABI}"

if [ -n "$INSTALL_DIR_OVERRIDE" ]; then
    INSTALL_DIR="$INSTALL_DIR_OVERRIDE"
else
    INSTALL_DIR="$WORK_DIR/install/${ABI}"
fi

# --- Clean if requested ---
if [ "$CLEAN" = true ]; then
    say "Cleaning build directories..."
    rm -rf "$WORK_DIR"
fi

mkdir -p "$WORK_DIR"
mkdir -p "$BUILD_DIR"
mkdir -p "$INSTALL_DIR"

# --- Download and verify FFmpeg ---
TARBALL="$WORK_DIR/ffmpeg-${FFMPEG_VERSION}.tar.xz"
if [ ! -f "$TARBALL" ]; then
    say "Downloading FFmpeg ${FFMPEG_VERSION}..."
    curl -fsSL "$FFMPEG_URL" -o "$TARBALL" || fail "Download failed"
fi

say "Verifying checksum..."
ACTUAL_SHA=$(sha256sum "$TARBALL" | cut -d' ' -f1)
if [ "$ACTUAL_SHA" != "$FFMPEG_SHA256" ]; then
    fail "Checksum mismatch: expected $FFMPEG_SHA256, got $ACTUAL_SHA"
fi

# --- Extract ---
if [ ! -d "$SRC_DIR" ]; then
    say "Extracting FFmpeg..."
    tar -xf "$TARBALL" -C "$WORK_DIR" || fail "Extraction failed"
fi

# --- Configure ---
say "Configuring FFmpeg for Android ${ABI}..."

cd "$SRC_DIR"

# NDK toolchain paths (NDK r26d: compiler is prefixed, other tools are not)
TOOLCHAIN_BIN="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin"
SYSROOT="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/sysroot"
CC_PREFIX="aarch64-linux-android${API_LEVEL}-"

REAL_CC="${TOOLCHAIN_BIN}/${CC_PREFIX}clang"
REAL_CXX="${TOOLCHAIN_BIN}/${CC_PREFIX}clang++"

# NOTE: FFmpeg's configure does NOT read $CC/$CXX from the environment. It uses
# --cc/--cxx (see set_default arch cc cxx in configure), defaulting to
# `${cross_prefix}clang`. With an empty cross-prefix and --target-os=android that
# resolves to the HOST clang, so every probe was compiled for x86_64 and
# -march=armv8-a was rejected with "unknown target CPU". The toolchain below is
# therefore passed explicitly on the configure command line.
for tool in "$REAL_CC" "$REAL_CXX" \
            "${TOOLCHAIN_BIN}/llvm-ar" \
            "${TOOLCHAIN_BIN}/llvm-nm" \
            "${TOOLCHAIN_BIN}/llvm-ranlib" \
            "${TOOLCHAIN_BIN}/llvm-strip"; do
    [ -x "$tool" ] || fail "Missing NDK tool: $tool"
done

# Compiler flags (sysroot is supplied by configure's --sysroot below)
export CFLAGS="-fPIC -O2 -pipe -fomit-frame-pointer"
export CXXFLAGS="-fPIC -O2 -pipe -fomit-frame-pointer"
export LDFLAGS="-Wl,-z,relro,-z,now"

# Sanity check the cross compiler really targets AArch64/Android before configure
say "Testing cross compiler: $REAL_CC"
"$REAL_CC" --version
cat > "$BUILD_DIR/conftest.c" <<'EOF'
#include <stdio.h>
int main(void){ printf("ok\n"); return 0; }
EOF
if ! "$REAL_CC" --sysroot="$SYSROOT" "$BUILD_DIR/conftest.c" -o "$BUILD_DIR/conftest.bin"; then
    fail "Cross compiler link test failed"
fi
file "$BUILD_DIR/conftest.bin"
file "$BUILD_DIR/conftest.bin" | grep -q "ARM aarch64" \
    || fail "Cross compiler did not produce an AArch64 binary"

./configure \
    --prefix="$INSTALL_DIR" \
    --target-os=android \
    --arch=aarch64 \
    --enable-cross-compile \
    --sysroot="$SYSROOT" \
    --cc="$REAL_CC" \
    --cxx="$REAL_CXX" \
    --ld="$REAL_CC" \
    --ar="${TOOLCHAIN_BIN}/llvm-ar" \
    --nm="${TOOLCHAIN_BIN}/llvm-nm" \
    --ranlib="${TOOLCHAIN_BIN}/llvm-ranlib" \
    --strip="${TOOLCHAIN_BIN}/llvm-strip" \
    --enable-pic \
    `# Static archives have no visibility flags of their own, so the tables tx_float_neon.S`\
    `# addresses with adrp+add stay global, and lld rejects that inside a .so.`\
    --extra-cflags=-fvisibility=hidden \
    --enable-static \
    --disable-shared \
    --disable-programs \
    --disable-doc \
    --disable-debug \
    --disable-stripping \
    --disable-ffplay \
    --disable-ffprobe \
    --disable-avdevice \
    --disable-symver \
    --enable-gpl \
    --enable-version3 \
    --enable-nonfree \
    --disable-libx264 \
    --disable-libx265 \
    --enable-decoder=bink \
    --enable-decoder=binkaudio_rdft \
    --enable-decoder=binkaudio_dct \
    --enable-parser=bink \
    --enable-demuxer=bink \
    --disable-everything \
    --enable-decoder=* \
    --enable-encoder=* \
    --enable-parser=* \
    --enable-demuxer=* \
    --enable-muxer=* \
    --enable-protocol=file \
    --enable-protocol=pipe \
    --enable-filter=scale \
    --enable-filter=format \
    --enable-hwaccel=* \
    --enable-jni \
    --enable-mediacodec \
    || { echo "=== ffbuild/config.log (tail) ==="; tail -80 ffbuild/config.log 2>/dev/null || true; fail "Configure failed"; }

# --- Build ---
say "Building FFmpeg (this may take a while)..."
make -j$(nproc) || fail "Build failed"
make install || fail "Install failed"

say "FFmpeg build complete!"
say "Libraries installed to: $INSTALL_DIR"
say ""
say "To use with CMake, set:"
say "  -DFFMPEG_ROOT=$INSTALL_DIR"
say "  -DFFMPEG_LIBRARIES=$INSTALL_DIR/lib"
say "  -DFFMPEG_INCLUDE_DIRS=$INSTALL_DIR/include"