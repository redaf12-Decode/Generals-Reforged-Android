#!/usr/bin/env bash
# Host tests for the D3D9 texture formats and mip chains as GLES storage.
#
# GlesTexture is pure decision-making over bytes - which GL internal format holds a D3D9 format, how the
# channels are laid out, how far a chain reaches, what a DXT block decodes to - so it compiles anywhere
# and the answers are read instead of looked at on a phone.  No GL, no SDL, no Android.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
INCLUDE="$ROOT/GeneralsMD/Code/Libraries/Include"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$INCLUDE" \
    "$HERE/gles_texture_test.cpp" "$RENDER/GlesTexture.cpp" "$RENDER/PosixImage.cpp" \
    "$RENDER/PosixPixelCodec.cpp" -o "$OUT/gles_texture_test" || exit 2
"$OUT/gles_texture_test" || exit 2
