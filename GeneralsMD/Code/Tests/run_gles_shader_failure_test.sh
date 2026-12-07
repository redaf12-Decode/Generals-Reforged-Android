#!/usr/bin/env bash
# Host tests for the GLES shader-failure classification, the bounded log line and the Fixed
# Function fallback gate, plus source assertions that the device and the shader cache use them.
#
# The classification is pure logic, so it runs anywhere a C++ compiler does.  The device path
# (GlesDevice9::Gpu_Draw) cannot be stood up without EGL, so it is source-asserted here; the
# GLES arm64 build compiles it for real.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
INCLUDES=(-I"$RENDER")

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
CXX=${CXX:-c++}

fail()
{
        echo "FAIL $1"
        exit 2
}

"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror "${INCLUDES[@]}" \
    "$HERE/gles_shader_failure_test.cpp" "$RENDER/GlesShaderFailure.cpp" \
    -o "$OUT/gles_shader_failure_test" || fail "the shader-failure test does not compile"

echo "== classification, line and fallback gate"
"$OUT/gles_shader_failure_test" || fail "the shader-failure tests failed"

echo "== the program records the phase and the stage where it is refused"
for phase in GLES_PROGRAM_REFUSAL_KEY GLES_PROGRAM_REFUSAL_GENERATE GLES_PROGRAM_REFUSAL_TRANSLATE \
             GLES_PROGRAM_REFUSAL_COMPILE GLES_PROGRAM_REFUSAL_LINK GLES_PROGRAM_REFUSAL_POLICY; do
        grep -q "$phase" "$RENDER/GlesShaders.cpp" || fail "GlesShaders.cpp never sets $phase"
done
grep -q 'refused.RefusalPhase = refusalPhase' "$RENDER/GlesShaders.cpp" \
    || fail "the refusal copy does not carry the phase"
grep -q 'refused.RefusalStage = refusalStage' "$RENDER/GlesShaders.cpp" \
    || fail "the refusal copy does not carry the stage"

echo "== the device classifies and records the failure"
grep -q 'Gles_Shader_Status(program.RefusalPhase' "$RENDER/GlesDevice9.cpp" \
    || fail "Gpu_Draw does not classify the program refusal"
grep -q 'Gles_Shader_Program_Id(' "$RENDER/GlesDevice9.cpp" \
    || fail "the failure record does not identify the program"
grep -q 'Gles_Shader_Status_Name(status)' "$RENDER/GlesDevice9.cpp" \
    || fail "the refusal reason does not name the classification"
grep -q 'Record_Shader_Failure(GLES_SHADER_ENGINE_UNSUPPORTED' "$RENDER/GlesDevice9.cpp" \
    || fail "an untranscribed engine shader is not recorded"
grep -q 'Gles_Shader_Fallback_Decision(true, false)' "$RENDER/GlesDevice9.cpp" \
    || fail "the fallback gate is not consulted for a failed engine program"

echo "== a failed program is refused, never replaced by a second program"
python3 - "$RENDER/GlesDevice9.cpp" <<'PY'
import sys

text = open(sys.argv[1], encoding="utf-8").read()
start = text.index("if (program.Program == 0) {")
depth = 0
block = None
for index in range(start, len(text)):
    if text[index] == "{":
        depth += 1
    elif text[index] == "}":
        depth -= 1
        if depth == 0:
            block = text[start:index + 1]
            break
if block is None:
    raise SystemExit("FAIL the program.Program == 0 block is unterminated")
if "return D3DERR_NOTAVAILABLE;" not in block:
    raise SystemExit("FAIL the failed-program block does not refuse the draw")
if "Shaders->Program" in block:
    raise SystemExit("FAIL the failed-program block asks for a second program (an undeclared fallback)")
if "Programs.clear" in block or "Quick.Clear" in block:
    raise SystemExit("FAIL the failed-program block clears the cache to hide the failure")
PY

echo "== the bind-time record does not change the setter result"
grep -q 'PosixDevice9::SetVertexShader(shader)' "$RENDER/GlesDevice9.cpp" \
    || fail "SetVertexShader does not keep the base result"
grep -q 'PosixDevice9::SetPixelShader(shader)' "$RENDER/GlesDevice9.cpp" \
    || fail "SetPixelShader does not keep the base result"

echo "== the device exposes the record"
grep -q 'Last_Shader_Failure' "$RENDER/GlesDevice9.h" \
    || fail "the device does not expose the last shader failure"

echo "== GLES-VI-01: the mixed program refuses an unwritten texture coordinate"
grep -q 'Gles_Shader_Mixed_TexCoord_Refused(engine_vertex_texcoords(vertexEngine), combiner.StageCount)' "$RENDER/GlesShaders.cpp" \
    || fail "the shader cache does not refuse a fixed pixel half past the engine vertex half's coordinates"
grep -q 'case ENGINE_SHADER_TREES' "$RENDER/GlesShaders.cpp" \
    || fail "the engine vertex texcoord table does not name trees"
grep -q 'case ENGINE_SHADER_GRASS' "$RENDER/GlesShaders.cpp" \
    || fail "the engine vertex texcoord table does not name grass"

echo "GLES shader failure checks OK"
