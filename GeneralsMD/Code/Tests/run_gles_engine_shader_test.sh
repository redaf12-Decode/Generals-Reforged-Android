#!/usr/bin/env bash
# Host validation for the GLES engine-shader pipeline.
#
# Every transcribed engine program is generated for VERTEX_SHADER_TARGET_GLES /
# COMBINER_SHADER_TARGET_GLES, compiled by glslang's HLSL front end to SPIR-V, translated by
# SPIRV-Cross to GLSL ES 3.10, and compiled again by glslangValidator.  The tools are required:
# a SKIP would let a program the phone refuses pass CI, which is the failure this test exists for.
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
VALIDATOR=${GLSLANG_VALIDATOR:-glslangValidator}
CROSS=${SPIRV_CROSS:-spirv-cross}

fail()
{
        echo "FAIL $1"
        exit 2
}

command -v "$VALIDATOR" >/dev/null 2>&1 || fail "glslangValidator is not installed; GLES shader validation may not be skipped"
command -v "$CROSS" >/dev/null 2>&1 || fail "spirv-cross is not installed; GLES shader validation may not be skipped"

"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -c "${INCLUDES[@]}" \
    "$HERE/gles_engine_shader_test.cpp" -o "$OUT/test.o" || fail "the test does not compile"
# The water headers are shared with the shipped tree and carry warnings of their own; this target
# compiles them without -Werror, as the project does, while the test itself stays under -Werror.
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wno-misleading-indentation -Wno-extra -Wno-format-truncation \
    -c "${INCLUDES[@]}" "$WW/WW3D2/engineshader.cpp" -o "$OUT/engineshader.o" \
    || fail "engineshader.cpp does not compile"
"$CXX" -std=c++17 -O2 -Wall -Wextra -Wno-misleading-indentation -Wno-extra -Wno-format-truncation \
    -c "${INCLUDES[@]}" "$WW/WW3D2/ffshader.cpp" -o "$OUT/ffshader.o" \
    || fail "ffshader.cpp does not compile"
"$CXX" "$OUT/test.o" "$OUT/engineshader.o" "$OUT/ffshader.o" -o "$OUT/gles_engine_shader_test" \
    || fail "the test does not link"

echo "== every transcribed engine program for the GLES target"
"$OUT/gles_engine_shader_test" "$OUT" || fail "the engine shader text checks failed"

echo "== the GLES target does not use SDL3's register spaces or sampler plan"
grep -q 'Shader_Retarget_GLES' "$WW/WW3D2/sdl3target.h" || fail "Shader_Retarget_GLES is missing"
grep -q 'VERTEX_SHADER_TARGET_GLES' "$RENDER/GlesShaders.cpp" || fail "GlesShaders does not ask for the GLES vertex target"
grep -q 'COMBINER_SHADER_TARGET_GLES' "$RENDER/GlesShaders.cpp" || fail "GlesShaders does not ask for the GLES pixel target"
if grep -q 'SDL3_Shader_Retarget' "$RENDER/GlesShaders.cpp"; then
        fail "GlesShaders still applies the SDL3-only retarget"
fi

echo "== the device finds the block the engine pixel programs declare"
grep -q 'const char \*pixelBlock = "CombinerConstants"' "$RENDER/GlesShaders.cpp" \
    || fail "GlesShaders does not introspect the engine pixel program's CombinerConstants block"
grep -q 'Gles_Engine_Pixel_Block_Fill' "$RENDER/GlesDevice9.cpp" \
    || fail "GlesDevice9 does not zero-pad the engine pixel constant block"
grep -q 'EnginePixelBlock' "$RENDER/GlesDevice9.cpp" \
    || fail "GlesDevice9 does not keep the engine pixel constant block"
grep -q 'Gles_Fixed_Pixel_Block_Upload' "$RENDER/GlesDevice9.cpp" \
    || fail "GlesDevice9 does not validate the fixed-function pixel block"
grep -q 'Gles_Fixed_Pixel_Block_Upload' "$RENDER/GlesShaders.cpp" \
    || fail "GlesShaders does not refuse an oversized fixed-function pixel block at build"
if grep -q 'program.PixelBlockBytes < bytes' "$RENDER/GlesDevice9.cpp"; then
        fail "GlesDevice9 still silently truncates an oversized fixed-function pixel block"
fi
grep -q 'SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_FLOAT_PRECISION_HIGHP' "$WW/WW3D2/sdl3shadercompile.cpp" \
    || fail "SPIRV-Cross still emits mediump as the default float precision"
grep -q 'SPVC_COMPILER_OPTION_FIXUP_DEPTH_CONVENTION' "$WW/WW3D2/sdl3shadercompile.cpp" \
    || fail "SPIRV-Cross does not convert D3D's [0,1] clip depth to GL's [-1,1]"

echo "== the program report names the engine shader and the refused reason"
grep -q 'engine=%s|%s' "$RENDER/GlesShaders.cpp" || fail "the program report does not name the engine shader"
grep -q 'GetAttribLocation' "$RENDER/GlesShaders.cpp" || fail "the program report does not introspect attribute locations"
grep -q 'refused.Refusal' "$RENDER/GlesShaders.cpp" || fail "the refusal report does not carry its reason"

echo "== every generated HLSL program compiles to SPIR-V, translates, and compiles as GLSL ES 3.10"
COUNT=0
for source in "$OUT"/*.vert.hlsl "$OUT"/*.frag.hlsl; do
        [ -f "$source" ] || continue
        case "$source" in
                *.vert.hlsl) stage=vert ;;
                *.frag.hlsl) stage=frag ;;
        esac
        base=${source%.hlsl}
        spv="$base.spv"
        glsl="$base.glsl"

        if ! "$VALIDATOR" -D -V --target-env vulkan1.0 -S "$stage" -e main -o "$spv" "$source" \
                > "$base.glslang.log" 2>&1; then
                cat "$base.glslang.log"
                fail "$(basename "$source") does not compile as HLSL"
        fi
        cross_args=(--version 310 --es --stage "$stage")
        [ "$stage" = vert ] && cross_args+=(--fixup-clipspace)
        if ! "$CROSS" "${cross_args[@]}" "$spv" > "$glsl" 2> "$base.cross.log"; then
                cat "$base.cross.log"
                fail "$(basename "$source") does not translate to GLSL ES"
        fi
        if ! "$VALIDATOR" -S "$stage" "$glsl" > "$base.validate.log" 2>&1; then
                cat "$base.validate.log"
                fail "$(basename "$source") does not compile as GLSL ES 3.10"
        fi
        COUNT=$((COUNT + 1))
done
[ "$COUNT" -ge 16 ] || fail "only $COUNT engine programs reached the validator"
echo "OK $COUNT engine programs compiled, translated and compiled again"

VERT=$(find "$OUT" -name '*.vert.glsl' | head -n 1)
[ -n "$VERT" ] || fail "no engine vertex program was translated"
grep -q 'gl_Position.z = 2.0 \* gl_Position.z - gl_Position.w;' "$VERT" \
    || fail "the translated vertex program still writes D3D's [0,1] clip depth"

echo "== the flat variant keeps its interpolation through SPIRV-Cross"
FLAT=$(find "$OUT" -name '*.flat.frag.glsl' | head -n 1)
[ -n "$FLAT" ] || fail "the flat engine-pixel variant was not translated"
grep -q 'flat ' "$FLAT" || fail "the flat variant lost its interpolation qualifier in translation"

# A refusal must stay a refusal, with the compiler's own log, rather than becoming an empty program.
cat > "$OUT/refused.frag.hlsl" <<'EOF'
float4 main() : SV_Target { return no_such_function(); }
EOF
if "$VALIDATOR" -D -V --target-env vulkan1.0 -S frag -e main -o "$OUT/refused.spv" \
        "$OUT/refused.frag.hlsl" > "$OUT/refused.log" 2>&1; then
        fail "the invalid HLSL was accepted, so the negative check proves nothing"
fi
grep -qi 'error' "$OUT/refused.log" || fail "the invalid HLSL failed without a diagnostic"
echo "OK an invalid program is refused with a diagnostic"
