#!/usr/bin/env bash
# Host tests for the GLES state cache and the upload bookkeeping that sits next to it.
#
# The cache is pure logic over the entry-point table in GlesApi.h - no GL, no SDL, no Android - so
# it runs anywhere a C++ compiler does, and "did a redundant draw reach the driver" is a counted
# number rather than an opinion.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
INCLUDE="$ROOT/GeneralsMD/Code/Libraries/Include"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$INCLUDE" \
    "$HERE/gles_state_test.cpp" "$RENDER/GlesState.cpp" "$HERE/gles_trace_stub.cpp" -o "$OUT/gles_state_test" || exit 2
"$OUT/gles_state_test" || exit 2
