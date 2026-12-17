#!/usr/bin/env bash
# Host regression test for per-level mipmap invalidation.
#
# Each mip level of a texture is its own CPU image with its own write counter, and LockRect takes a
# level, so a level 1 rewritten while level 0 stands still is a change the GL mirror has to see.  The
# real GlesResources runs against a recording GLES: every TexImage2D is logged with its level.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$ROOT/GeneralsMD/Code/Libraries/Include" \
    "$HERE/gles_texture_levels_test.cpp" "$RENDER/GlesResources.cpp" "$RENDER/GlesState.cpp" "$HERE/gles_trace_stub.cpp" \
    "$RENDER/GlesTexture.cpp" "$RENDER/PosixResources9.cpp" "$RENDER/PosixImage.cpp" "$RENDER/PosixPixelCodec.cpp" \
    -o "$OUT/gles_texture_levels_test" || exit 2
"$OUT/gles_texture_levels_test" || exit 2
