#!/usr/bin/env bash
# Reproducible host validation for the GLES scenes RAW 5 names.
#
# The shipping GLES decision code runs here: the fixed-function GLSL generators, the state cache,
# the resource mirror, the render-target cache and the diagnostic formatter.  The 2D scenes are
# software reference images, so a composition change is checked without a phone.  This does not
# prove an Adreno frame; the device-only items are in docs/android-port/GLES-RENDERING-VALIDATION.md.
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
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror "${INCLUDES[@]}" \
    "$HERE/gles_validation_test.cpp" \
    "$RENDER/GlesResources.cpp" "$RENDER/GlesState.cpp" "$HERE/gles_trace_stub.cpp" "$RENDER/GlesTexture.cpp" \
    "$RENDER/GlesProgramText.cpp" "$RENDER/GlesProbe2D.cpp" "$RENDER/GlesDiagnostics.cpp" "$RENDER/GlesMilestones.cpp" \
    "$RENDER/PosixResources9.cpp" "$RENDER/PosixImage.cpp" "$RENDER/PosixPixelCodec.cpp" \
    -o "$OUT/gles_validation_test" || exit 2

"$OUT/gles_validation_test" "$OUT" || exit 2

VALIDATOR=${GLSLANG_VALIDATOR:-glslangValidator}
if ! command -v "$VALIDATOR" >/dev/null 2>&1; then
        echo "FAIL glslangValidator is not installed; GLES shader validation may not be skipped"
        exit 2
else
        COUNT=0
        for program in "$OUT"/scene*.vert "$OUT"/scene*.frag; do
                [ -f "$program" ] || continue
                case "$program" in
                        *.vert) stage=vert ;;
                        *.frag) stage=frag ;;
                esac
                if ! "$VALIDATOR" -S "$stage" "$program" > "$OUT/validator.log" 2>&1; then
                        cat "$OUT/validator.log"
                        echo "FAIL $(basename "$program") does not compile"
                        exit 2
                fi
                COUNT=$((COUNT + 1))
        done
        [ "$COUNT" -ge 24 ] || {
                echo "FAIL only $COUNT scene programs reached the validator"
                exit 2
        }
        echo "OK $COUNT scene programs compiled as GLSL ES 3.10"
fi

# The diagnostic record is only useful if the device actually calls it.  A host build cannot
# instantiate SDL/GlesDevice9, so this check pins the two integration points the Android build uses.
grep -q 'ZH_GLES_DIAGNOSTICS' "$RENDER/GlesDiagnostics.cpp" || {
        echo "FAIL: the diagnostic mode does not read ZH_GLES_DIAGNOSTICS"
        exit 2
}
grep -q 'Report_Diagnostics("present")' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: GlesDevice9::Present does not emit the diagnostic record"
        exit 2
}
grep -q 'Report_Diagnostics("shutdown")' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: GlesDevice9 does not emit a shutdown diagnostic record"
        exit 2
}
echo "OK diagnostic integration points are present"

# A depth attachment must match its colour attachment, while the engine binds a depth surface larger
# than the target (Set_Render_Target(surface, true) attaches the 800x600 back-buffer depth to a
# 512x512 target).  The renderbuffer is therefore keyed by the target size, and the surface's own
# size is no longer a refusal.
grep -q 'struct Gles_Depth_Key' "$RENDER/GlesResources.h" || {
        echo "FAIL: GlesResources.h has no size-aware depth key"
        exit 2
}
grep -q 'Gles_Depth_Key_Of' "$RENDER/GlesResources.cpp" || {
        echo "FAIL: GlesResources does not build the size-aware depth key"
        exit 2
}
grep -q 'Gles_Depth_Key_Of( depth, backWidth, backHeight )' "$RENDER/GlesDevice9.cpp" \
        || grep -q 'Gles_Depth_Key_Of(depth, backWidth, backHeight)' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: the back-buffer target does not key its depth by its own size"
        exit 2
}
if grep -q 'GLES cannot attach a depth surface of a different size' "$RENDER/GlesResources.cpp"; then
        echo "FAIL: the depth dimension refusal is still present"
        exit 2
fi
echo "OK depth attachments are keyed by the target size"

# The flat-shading and dither paths are device calls a host build cannot execute, but a source
# assertion still catches an accidental disconnect between the helper and Gpu_Draw/Apply_State.
grep -q 'GlesPrimitiveOrder::Rewrite' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: Gpu_Draw does not invoke the flat primitive-order rewrite"
        exit 2
}
grep -qF 'Gles_Translate_Cull(state[D3DRS_CULLMODE], ReversedPrimitiveOrder' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: Apply_State does not translate the cull mode with the flat reversal"
        exit 2
}
grep -qF 'State.FrontFace(frontFace)' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: Apply_State does not apply the translated front face"
        exit 2
}
grep -qF 'GlesPrimitiveOrder::GL_Mode(call.Type' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: Gpu_Draw does not validate the primitive against GLES modes"
        exit 2
}
grep -qF 'Size_Multiply(reads, stride' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: a streaming draw uploads a count other than the vertices it reads"
        exit 2
}
if grep -qF 'Size_Multiply(call.PrimitiveCount, 3' "$RENDER/GlesDevice9.cpp"; then
        echo "FAIL: a streaming draw still assumes three vertices per primitive"
        exit 2
fi
grep -qF 'State.Dither(state[D3DRS_DITHERENABLE]' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: Apply_State does not translate D3DRS_DITHERENABLE"
        exit 2
}
grep -q 'combiner.FlatShading = false' "$RENDER/GlesDevice9.cpp" || {
        echo "FAIL: an engine vertex shader does not suppress the fixed-function flat qualifier"
        exit 2
}
echo "OK flat-shading, dither and engine-vertex integration points are present"
