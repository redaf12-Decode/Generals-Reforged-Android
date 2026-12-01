#!/usr/bin/env bash
# Host regression test for the draw's texture units.
#
# Resolving a stage can create and upload a texture, and an upload binds its own texture to unit 0.
# A draw that bound each unit as it resolved it therefore lost unit 0 to the last stage that needed an
# upload, and a two-texture draw sampled the later texture twice.  The test drives both orders through
# a recording sink and asserts the final units: A/B/C with the two phases, C/B/C without them.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" \
    "$HERE/gles_stage_bindings_test.cpp" -o "$OUT/gles_stage_bindings_test" || exit 2

fail() { echo "FAIL: $*" >&2; exit 2; }

echo "== the device binds through the two phases, not per stage"
# Bind_Textures resolves every stage into the record and binds afterwards.  A State.BindTexture2D in
# the resolving loop would put the units back where they were: bound as each stage is resolved.
BIND=$(awk '/^void GlesDevice9::Bind_Textures/,/^}/' "$RENDER/GlesDevice9.cpp")
[ -n "$BIND" ] || fail "GlesDevice9::Bind_Textures was not found"
printf '%s\n' "$BIND" | grep -q 'StageBindings.Clear()' || fail "a draw does not start with an empty record"
printf '%s\n' "$BIND" | grep -q 'StageBindings.Set(' || fail "a resolved stage is never recorded"
printf '%s\n' "$BIND" | grep -q 'StageBindings.Apply(' || fail "the record is never applied to the units"
if printf '%s\n' "$BIND" | grep -q 'State.BindTexture2D('; then
        fail "Bind_Textures binds a unit while resolving, which is the defect"
fi
SET_LINE=$(printf '%s\n' "$BIND" | grep -n 'StageBindings.Set(' | head -1 | cut -d: -f1)
APPLY_LINE=$(printf '%s\n' "$BIND" | grep -n 'StageBindings.Apply(' | head -1 | cut -d: -f1)
[ "$SET_LINE" -lt "$APPLY_LINE" ] || fail "the record is applied before the stages are recorded"

echo "GLES stage binding checks OK: resolved first, bound second"
"$OUT/gles_stage_bindings_test" || exit 2
