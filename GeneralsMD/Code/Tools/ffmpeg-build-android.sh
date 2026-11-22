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
# Usage: ./ffmpeg-build-android.sh [--clean]
#
# Requires: Android NDK r26+, ANDROID_NDK_HOME set

set -euo pipefail

say()  { echo "[ffmpeg-android] $1"; }
fail() { echo "[ffmpeg-android] ERROR: $1" >&2; exit 1; }

# --- Parse arguments ---
CLEAN=false
if [ "${1:-}" = "--clean" ]; then
    CLEAN=true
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

WORK_DIR=$(cd "$(dirname "$0")/../.." && pwd)/ffmpeg-android-build
SRC_DIR="$WORK_DIR/ffmpeg-${FFMPEG_VERSION}"
BUILD_DIR="$WORK_DIR/build/${ABI}"
INSTALL_DIR="$WORK_DIR/install/${ABI}"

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

# NDK toolchain paths
CROSS_PREFIX="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android${API_LEVEL}-"
SYSROOT="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/sysroot"

export CC="${CROSS_PREFIX}clang"
export CXX="${CROSS_PREFIX}clang++"
export AR="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-ar"
export NM="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm"
export STRIP="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip"
export RANLIB="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-ranlib"
export OBJDUMP="${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-objdump"
export PKG_CONFIG_LIBDIR="$INSTALL_DIR/lib/pkgconfig"

# Compiler flags
export CFLAGS="-fPIC -O2 -pipe -fomit-frame-pointer"
export LDFLAGS="-Wl,-z,relro,-z,now"

./configure \
    --prefix="$INSTALL_DIR" \
    --target-os=android \
    --arch=aarch64 \
    --cpu=armv8-a \
    --cross-prefix="${CROSS_PREFIX}" \
    --enable-cross-compile \
    --sysroot="$SYSROOT" \
    --enable-pic \
    --disable-static \
    --enable-shared \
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
    --enable-libx264 \
    --enable-libx265 \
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
    || fail "Configure failed"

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