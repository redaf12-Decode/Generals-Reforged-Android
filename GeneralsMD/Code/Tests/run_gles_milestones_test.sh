#!/usr/bin/env bash
# Host tests for the session's first-frame evidence.
#
# GlesMilestones is what the GLES device is told about its own start: which stages were reached,
# whether a draw was only asked for or actually submitted, whether a present was entered or its swap
# returned, and what a sampled frame contained.  It is pure logic over counters, so the answers are
# checked here rather than inferred from a phone's log.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" \
    "$HERE/gles_milestones_test.cpp" "$RENDER/GlesMilestones.cpp" -o "$OUT/gles_milestones_test" || exit 2
"$OUT/gles_milestones_test" || exit 2
