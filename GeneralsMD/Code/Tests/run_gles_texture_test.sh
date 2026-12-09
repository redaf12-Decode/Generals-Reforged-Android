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

# The caps answers and the storage tables must stay one source.  A second switch in
# PosixD3D9Caps.cpp is how the two drifted apart in the first place.
grep -q 'Gles_Texture_Format_Supported' "$RENDER/PosixD3D9Caps.cpp" || {
    echo "FAIL PosixD3D9Caps.cpp does not use Gles_Texture_Format_Supported" >&2
    exit 2
}
grep -q 'Gles_Target_Format_Supported' "$RENDER/PosixD3D9Caps.cpp" || {
    echo "FAIL PosixD3D9Caps.cpp does not use Gles_Target_Format_Supported" >&2
    exit 2
}

# GL_UNSIGNED_SHORT_5_5_5_1 keeps alpha in bit 0; forcing an X1R5G5B5 texture opaque at bit 15
# brightens red instead (the same swapped-field bug the repack test now pins).
if ! grep -q 'word | 0x0001u' "$RENDER/GlesResources.cpp"; then
    echo "FAIL GlesResources.cpp does not force opaque alpha in GL's bit 0" >&2
    exit 2
fi
if grep -q 'word | 0x8000u' "$RENDER/GlesResources.cpp"; then
    echo "FAIL GlesResources.cpp forces opaque alpha in bit 15 (red's high bit)" >&2
    exit 2
fi
