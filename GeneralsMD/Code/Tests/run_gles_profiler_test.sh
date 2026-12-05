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

fail() { echo "FAIL: $*" >&2; exit 2; }

echo "== the device closes the first frame before describing it"
# The summary reads the cumulative counters, and End_Frame is what adds the frame to them.  Writing
# the summary first described the very frame it was called for as "0 frames, 0 draws".
PRESENT=$(awk '/^RenderResult GlesDevice9::Present/,/^}/' "$RENDER/GlesDevice9.cpp")
[ -n "$PRESENT" ] || fail "GlesDevice9::Present was not found"
END_LINE=$(printf '%s\n' "$PRESENT" | grep -n 'Profiler.End_Frame(' | head -1 | cut -d: -f1)
SUMMARY_LINE=$(printf '%s\n' "$PRESENT" | grep -n 'Write_Cold_Start(' | head -1 | cut -d: -f1)
[ -n "$END_LINE" ] || fail "Present never closes its frame with End_Frame"
[ -n "$SUMMARY_LINE" ] || fail "Present never writes the cold-start summary"
[ "$END_LINE" -lt "$SUMMARY_LINE" ] || fail "the cold-start summary is written before the frame is closed"
END_COUNT=$(printf '%s\n' "$PRESENT" | grep -c 'Profiler.End_Frame(')
[ "$END_COUNT" = 1 ] || fail "Present closes its frame $END_COUNT times; the frame must be counted once"

echo "== every phase the profiler has is one the device sets"
# FIRST_FRAME is the frame the first swap is waiting on: set where that present begins, before the
# frame is closed, and RUNNING once the summary has been written for it.  A phase nothing sets is a
# phase that quietly stays COLD_START.
FIRST_LINE=$(printf '%s\n' "$PRESENT" | grep -n 'Set_Phase(GlesProfiler::FIRST_FRAME)' | head -1 | cut -d: -f1)
[ -n "$FIRST_LINE" ] || fail "Present never enters the FIRST_FRAME phase"
[ "$FIRST_LINE" -lt "$END_LINE" ] || fail "FIRST_FRAME is entered after the frame it names was closed"
RUN_LINE=$(printf '%s\n' "$PRESENT" | grep -n 'Set_Phase(GlesProfiler::RUNNING)' | head -1 | cut -d: -f1)
[ -n "$RUN_LINE" ] || fail "Present never leaves the start for the loop"
[ "$RUN_LINE" -gt "$SUMMARY_LINE" ] || fail "the loop is named before the start's own summary is written"

echo "== the first swap is the one the summary is about"
printf '%s\n' "$PRESENT" | grep -q 'firstSwap = Milestones.Once(GlesStage::PresentReturned' \
    || fail "Present does not take the summary's trigger from the first returned swap"
printf '%s\n' "$PRESENT" | grep -q 'if (firstSwap && Profiler.Enabled())' \
    || fail "the cold-start summary is written for every swap, not the first one"

echo "GLES profiler checks OK: the phases, the order and the first swap agree"
"$OUT/gles_profiler_test" || exit 2
