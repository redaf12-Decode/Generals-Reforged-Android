#!/usr/bin/env bash
# Host regression test for the terrain geometry, indices and layout the GLES draw path consumes.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -Wno-misleading-indentation \
    -I"$RENDER" -I"$ROOT/GeneralsMD/Code/Libraries/Include" \
    -I"$ROOT/GeneralsMD/Code/GameEngine/Include" \
    -I"$ROOT/GeneralsMD/Code/GameEngineDevice/Include" \
    "$HERE/gles_terrain_render_test.cpp" "$RENDER/GlesResources.cpp" "$RENDER/GlesState.cpp" "$HERE/gles_trace_stub.cpp" \
    "$RENDER/GlesTexture.cpp" "$RENDER/PosixResources9.cpp" "$RENDER/PosixImage.cpp" \
    "$RENDER/PosixPixelCodec.cpp" \
    -o "$OUT/gles_terrain_render_test" || exit 2
"$OUT/gles_terrain_render_test" || exit 2
