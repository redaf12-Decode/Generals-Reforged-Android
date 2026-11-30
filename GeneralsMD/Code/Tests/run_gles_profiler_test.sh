#!/usr/bin/env bash
# Host tests for the GLES profiler's bookkeeping.
#
# The profiler is what makes "measure before optimizing" possible: it separates the cold start from
# the first frame from the loop, names the slowest single program build, and accumulates the work
# that produced the first picture.  All of that is arithmetic over counters, so it is checked here
# rather than trusted from a phone's log.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" \
    "$HERE/gles_profiler_test.cpp" -o "$OUT/gles_profiler_test" || exit 2
"$OUT/gles_profiler_test" || exit 2
