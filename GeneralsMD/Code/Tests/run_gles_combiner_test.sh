#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
# The fixed-function combiner as text: D3D9's texture-stage operations read back from the generated
# GLSL ES.  No device and no compiler are needed; the tool-gated tests own the GLSL front end.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
WW="$ROOT/GeneralsMD/Code/Libraries/Source/WWVegas"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$WW/WW3D2" \
    -I"$ROOT/GeneralsMD/Code/Libraries/Include" \
    "$HERE/gles_combiner_test.cpp" "$RENDER/GlesProgramText.cpp" -o "$OUT/gles_combiner_test" || exit 2
"$OUT/gles_combiner_test"
