#!/usr/bin/env bash
# Host tests for the 2D cases the graphics test draws.
#
# The plan and its verdict are pure geometry and arithmetic over a pixel buffer: which pixels a
# filled progress bar promises, where an outline is and is not, what a half-transparent quad blends
# to, and which pixel a failed read-back names.  Checking them here means the device run is a
# confirmation, not the only evidence.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" \
    "$HERE/gles_probe2d_test.cpp" "$RENDER/GlesProbe2D.cpp" -o "$OUT/gles_probe2d_test" || exit 2
"$OUT/gles_probe2d_test" || exit 2
