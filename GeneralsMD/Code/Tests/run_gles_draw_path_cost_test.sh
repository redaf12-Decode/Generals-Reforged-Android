#!/usr/bin/env bash
# Host measurements of the GLES draw path's per-draw CPU work.
#
# Three costs were paid once per draw whatever the driver did: the text that names a stage that had
# already been named, two clock reads to time a lookup nobody asked to have timed, and a walk of a
# vertex layout's attributes to answer a question one bit per location answers.  This measures the
# code as it was against the code as it is, on the same input, and checks that the mask agrees with
# the scan it replaced.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -I"$RENDER" \
    "$HERE/gles_draw_path_cost_test.cpp" "$RENDER/GlesMilestones.cpp" -o "$OUT/gles_draw_path_cost_test" || exit 2
"$OUT/gles_draw_path_cost_test" || exit 2
