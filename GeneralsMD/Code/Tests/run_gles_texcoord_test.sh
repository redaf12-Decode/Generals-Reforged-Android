#!/usr/bin/env bash
# Host tests for the fixed-function vertex program's texture coordinates.
#
# The generator is a string builder over the descriptions the engine fills in, and it touches no GL,
# so the whole of it runs here: every generation mode, every coordinate width, every transform, and
# the text itself through a GLSL ES 3.10 front end.  A device is not needed and would not help - what
# went wrong was the text, not the driver.
#
# glslangValidator is optional so the test still runs on a machine without it; CI installs it, so a
# program that does not compile is caught there rather than on a phone.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
WW="$ROOT/GeneralsMD/Code/Libraries/Source/WWVegas"
INCLUDES=(-I"$RENDER" -I"$WW/WW3D2" -I"$ROOT/GeneralsMD/Code/Libraries/Include"
          -I"$ROOT/GeneralsMD/Code/GameEngine/Include" -I"$ROOT/GeneralsMD/Code/GameEngineDevice/Include")

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}

fail()
{
        echo "FAIL $1"
        exit 2
}

# The test and the generator are held to -Werror: both are new code and neither has a warning.
"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -c "${INCLUDES[@]}" \
    "$HERE/gles_texcoord_test.cpp" -o "$OUT/test.o" || fail "the test does not compile"
"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -c "${INCLUDES[@]}" \
    "$RENDER/GlesProgramText.cpp" -o "$OUT/text.o" || fail "GlesProgramText.cpp does not compile"
"$CXX" "$OUT/test.o" "$OUT/text.o" -o "$OUT/gles_texcoord_test" || fail "the test does not link"

echo "== the coordinate rules, the padding and the generated text"
"$OUT/gles_texcoord_test" "$OUT" || fail "the texture-coordinate tests failed"

VALIDATOR=${GLSLANG_VALIDATOR:-glslangValidator}
if ! command -v "$VALIDATOR" >/dev/null 2>&1; then
        echo "SKIP glslangValidator is not installed: the generated GLSL was not compiled"
        exit 0
fi

echo "== the generated programs compile as GLSL ES 3.10"
COUNT=0
for program in "$OUT"/program*.vert "$OUT"/program*.frag; do
        [ -f "$program" ] || continue
        case "$program" in
                *.vert) stage=vert ;;
                *.frag) stage=frag ;;
        esac
        if ! "$VALIDATOR" -S "$stage" "$program" > "$OUT/validator.log" 2>&1; then
                cat "$OUT/validator.log"
                fail "$(basename "$program") does not compile"
        fi
        COUNT=$((COUNT + 1))
done
[ "$COUNT" -ge 7 ] || fail "only $COUNT programs reached the validator"
echo "OK $COUNT programs compiled"
