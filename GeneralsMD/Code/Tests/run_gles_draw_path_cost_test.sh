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

fail() { echo "FAIL: $*" >&2; exit 2; }

echo "== constant blocks are built only for the linked program's blocks"
DRAW_BODY=$(awk '/^RenderResult GlesDevice9::Gpu_Draw/,/^}/' "$RENDER/GlesDevice9.cpp")
[ -n "$DRAW_BODY" ] || fail "GlesDevice9::Gpu_Draw was not found"
PROGRAM_LINE=$(printf '%s\n' "$DRAW_BODY" | grep -n 'Shaders->Program(' | head -1 | cut -d: -f1)
BUILD_LINE=$(printf '%s\n' "$DRAW_BODY" | grep -n 'Build_Constants(' | head -1 | cut -d: -f1)
[ -n "$PROGRAM_LINE" ] || fail "Gpu_Draw does not look the program up"
[ -n "$BUILD_LINE" ] || fail "Gpu_Draw does not build constants"
[ "$PROGRAM_LINE" -lt "$BUILD_LINE" ] \
    || fail "Gpu_Draw builds constants before it knows which blocks the program reads"
printf '%s\n' "$DRAW_BODY" | grep -q 'buildVertexConstants' \
    || fail "Gpu_Draw does not skip the vertex block for an engine vertex program"
printf '%s\n' "$DRAW_BODY" | grep -q 'buildPixelConstants' \
    || fail "Gpu_Draw does not skip a program with no pixel block"
printf '%s\n' "$DRAW_BODY" | grep -q 'FrameWork.UniformBuilds' \
    || fail "Gpu_Draw does not count the blocks it builds"
printf '%s\n' "$DRAW_BODY" | grep -q 'FrameWork.UniformBuildSkips' \
    || fail "Gpu_Draw does not count the builds it skips"

BUILD_BODY=$(awk '/^void PosixDevice9::Build_Constants/,/^}/' "$RENDER/PosixDevice9Draw.cpp")
[ -n "$BUILD_BODY" ] || fail "PosixDevice9::Build_Constants was not found"
printf '%s\n' "$BUILD_BODY" | grep -q 'if (buildPixel)' \
    || fail "Build_Constants ignores its pixel-block flag"
printf '%s\n' "$BUILD_BODY" | grep -q 'if (!buildVertex)' \
    || fail "Build_Constants ignores its vertex-block flag"
grep -q 'Gles_Engine_Pixel_Block_Fill' "$RENDER/GlesDevice9.cpp" \
    || fail "the engine pixel block no longer uses the size-checked fill rule"
grep -q 'block.size() != declared' "$RENDER/GlesPixelBlockPolicy.h" \
    || fail "the engine pixel block is re-zeroed on every draw instead of only when its size changes"

echo "OK constant blocks follow the program and the sampler key avoids a map walk"
"$OUT/gles_draw_path_cost_test" || exit 2
