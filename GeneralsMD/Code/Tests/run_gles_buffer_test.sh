#!/usr/bin/env bash
# Host regression test for dynamic vertex/index buffer updates and bounds.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$ROOT/GeneralsMD/Code/Libraries/Include" \
    "$HERE/gles_buffer_test.cpp" "$RENDER/GlesResources.cpp" "$RENDER/GlesState.cpp" \
    "$RENDER/GlesTexture.cpp" "$RENDER/PosixResources9.cpp" "$RENDER/PosixImage.cpp" "$RENDER/PosixPixelCodec.cpp" \
    -o "$OUT/gles_buffer_test" || exit 2
"$OUT/gles_buffer_test" || exit 2
