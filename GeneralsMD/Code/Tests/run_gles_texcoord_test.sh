#!/usr/bin/env bash
# Host tests for the fixed-function vertex program's texture coordinates.
#
# The generator is a string builder over the descriptions the engine fills in, and it touches no GL,
# so the whole of it runs here: every generation mode, every coordinate width, every transform, and
# the text itself through a GLSL ES 3.10 front end.  A device is not needed and would not help - what
# went wrong was the text, not the driver.
#
# glslangValidator is required: a missing validator is a failed test, not a skipped one.  A program
# that does not compile is caught here rather than on a phone.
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
        echo "FAIL glslangValidator is not installed; GLES shader validation may not be skipped"
        exit 2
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

echo "== the advertised caps and the vertex layout match the fixed-function generator"
CAPS="$RENDER/PosixD3D9Caps.cpp"
grep -qF '#ifdef ZH_RENDERER_GLES_ONLY' "$CAPS" || fail "the caps have no GLES branch"
for field in MaxTextureBlendStages MaxSimultaneousTextures MaxActiveLights; do
        grep -qF "caps->$field = 4;" "$CAPS" || fail "GLES does not advertise four $field"
done
grep -qF 'caps->MaxUserClipPlanes = 0;' "$CAPS" || fail "GLES advertises user clip planes"
grep -qF 'caps->MaxStreams = 1;' "$CAPS" || fail "GLES advertises more than one vertex stream"
grep -qF 'caps->MaxPointSize = 1.0f;' "$CAPS" || fail "GLES advertises point sprites it refuses"
grep -qF 'caps->StencilCaps = D3DSTENCILCAPS_KEEP' "$CAPS" \
    || fail "GLES does not advertise the stencil operations it executes"
grep -qF 'D3DSTENCILCAPS_TWOSIDED' "$CAPS" \
    || fail "GLES does not advertise two-sided stencil after implementing it"
grep -qF 'D3DPMISCCAPS_BLENDOP' "$CAPS" \
    || fail "GLES does not advertise blend equations it executes"
grep -qF 'D3DPMISCCAPS_SEPARATEALPHABLEND' "$CAPS" \
    || fail "GLES does not advertise separate alpha blending it executes"
grep -qF 'D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS' "$CAPS" \
    || fail "GLES does not advertise slope-scaled depth bias it executes"
grep -qF 'StencilFuncSeparate(GL_FRONT' "$RENDER/GlesDevice9.cpp" \
    || fail "the device does not apply the front-face stencil"
grep -qF 'StencilFuncSeparate(GL_BACK' "$RENDER/GlesDevice9.cpp" \
    || fail "the device does not apply the back-face stencil"
if grep -qF 'refusal = "two-sided stencil"' "$RENDER/GlesDevice9.cpp"; then
    fail "the device still refuses two-sided stencil"
fi
grep -q 'GlesTexCoord::Position_Refusal(fvf)' "$RENDER/GlesShaders.cpp" \
    || fail "the vertex layout does not use the shared position refusal"
grep -q 'GlesTexCoord::Position_Refusal(fvf)' "$RENDER/GlesProgramText.cpp" \
    || fail "the vertex generator does not use the shared position refusal"
grep -q 'D3DFVF_XYZW' "$RENDER/GlesTexCoord.h" \
    || fail "the explicit-w position is not named by the shared refusal"
grep -qF 'uniform vec4 GlesStageVFlip;' "$RENDER/GlesProgramText.cpp" \
    || fail "the vertex generator does not declare the render-target V flip"
grep -qF 'Resources->Target_Content(posix->level(0))' "$RENDER/GlesDevice9.cpp" \
    || fail "the device does not detect framebuffer-written texture content"
grep -qF 'StageVFlipLocation' "$RENDER/GlesShaders.cpp" \
    || fail "the program does not introspect the V-flip uniform"
grep -qF 'program.StageVFlipValue != mask' "$RENDER/GlesDevice9.cpp" \
    || fail "the device does not upload the V-flip only when the mask changes"
echo "OK caps and layout agree with the generator"
