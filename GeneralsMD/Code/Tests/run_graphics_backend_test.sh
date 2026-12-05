#!/usr/bin/env bash
# Host test for the build-time renderer capability.
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror \
    -I"$ROOT/GeneralsMD/Code/GameEngineDevice/Include" \
    -I"$HERE/sdl_stub" \
    "$HERE/graphics_backend_test.cpp" \
    "$RENDER/GraphicsBackend.cpp" -o "$OUT/graphics_backend_test" || exit 2
"$OUT/graphics_backend_test" || exit 2
echo "OK graphics backend capability test"
