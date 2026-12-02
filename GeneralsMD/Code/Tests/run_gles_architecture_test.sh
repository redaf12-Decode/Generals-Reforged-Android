#!/usr/bin/env bash
# Host checks for the GLES/Vulkan architecture boundary.
#
# The separation is a build property, not a runtime hope: the gles_backend source list must not
# contain an SDL_GPU implementation file, and the shared Direct3D 9 front end must compile its
# SDL_GPU bodies out under ZH_RENDERER_GLES_ONLY.  These checks fail on the source tree before a
# long Android build can hide the mistake.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
CMAKE="$ROOT/GeneralsMD/Code/CMakeLists.txt"
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

fail()
{
        echo "FAIL $1"
        exit 1
}

ok()
{
        echo "OK $1"
}

# The gles_backend source list, between its set() and add_library().
python3 - "$CMAKE" <<'PY' || exit 1
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
match = re.search(r"set\(GLSE_BACKEND_SOURCES(.*?)\)\s*\n\s*add_library\(gles_backend", text, re.S)
if not match:
    print("FAIL cannot find the GLSE_BACKEND_SOURCES list")
    sys.exit(1)
sources = match.group(1)
for forbidden in ("SdlGpuFrame", "SdlPipelineCache", "SdlProgramCache", "SdlResourceMirror",
                  "PosixDevice9Post", "PosixDevice9SunShadow", "PosixDevice9Capture",
                  "PosixDevice9Timing", "ParticleGpuShader"):
    if forbidden in sources:
        print("FAIL gles_backend compiles %s" % forbidden)
        sys.exit(1)
for required in ("GlesDevice9.cpp", "GlesContext.cpp", "GlesShaders.cpp", "GlesResources.cpp",
                 "GlesCreationLog.cpp", "GlesEffectStubs.cpp", "PosixDevice9.cpp",
                 "PosixDevice9Draw.cpp",
                 "PosixDirect3D9.cpp"):
    if required not in sources:
        print("FAIL gles_backend is missing %s" % required)
        sys.exit(1)
link = re.search(r"target_link_libraries\(gles_backend[^)]*\)", text, re.S)
if not link or "posixd3d9" in link.group(0) or "postprocess" in link.group(0):
    print("FAIL gles_backend links the Vulkan backend or its post-processing")
    sys.exit(1)
if "ffvertex" not in link.group(0):
    print("FAIL gles_backend does not link ffvertex (VertexShader_Key is undefined)")
    sys.exit(1)
print("OK gles_backend has no SDL_GPU/Vulkan source and does not link posixd3d9")
PY

grep -q 'ZH_RENDERER_GLES_ONLY' "$RENDER/PosixDevice9.cpp" \
        || fail "PosixDevice9.cpp has no GLES-only compile guard"
grep -q 'ZH_RENDERER_GLES_ONLY' "$RENDER/PosixDevice9Draw.cpp" \
        || fail "PosixDevice9Draw.cpp has no GLES-only compile guard"
grep -q 'ZH_RENDERER_GLES_ONLY' "$RENDER/PosixDirect3D9.cpp" \
        || fail "PosixDirect3D9.cpp has no GLES-only compile guard"
grep -q 'GlesWaterFactories.cpp' "$CMAKE" \
        || fail "the GLES build has no backend-neutral hazard cloud factory"
grep -q 'if(NOT ZH_RENDERER_GLES_ONLY)' "$CMAKE" \
        || fail "the SDL_GPU W3DDevice sources are not guarded from GLES"
ok "the shared front end compiles its SDL_GPU bodies out under ZH_RENDERER_GLES_ONLY"

if grep -R -n -E 'SDL_CreateGPUDevice|SDL_CreateGPUShader|SDL_GPUTexture|SDL_GPUDevice' \
        "$RENDER"/Gles*.cpp "$RENDER"/Gles*.h >/dev/null; then
        fail "a Gles* file still names an SDL_GPU object"
fi
ok "no Gles* file names SDL_GPU objects"

# The GLES backend still compiles HLSL to SPIR-V and SPIR-V to GLSL ES through the shared shader
# source.  That source also contains the SDL_GPU shader-object path for the Vulkan build; under
# ZH_RENDERER_GLES_ONLY that path must be compiled out so linking the compiler does not pull in
# SDL_GPU objects or a Vulkan loader.
SHADER_COMPILE="$ROOT/GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/sdl3shadercompile.cpp"
grep -q 'ZH_RENDERER_GLES_ONLY' "$SHADER_COMPILE" \
        || fail "sdl3shadercompile.cpp has no GLES-only compile guard"
grep -q 'SDL3_Translate_SPIRV_To_GLSL_ES' "$SHADER_COMPILE" \
        || fail "sdl3shadercompile.cpp lost the GLES GLSL emitter"
grep -q 'target_compile_definitions(sdl3shadercompile PUBLIC ZH_RENDERER_GLES_ONLY=1)' "$CMAKE" \
        || fail "the GLES shader compiler target does not define ZH_RENDERER_GLES_ONLY"
grep -q 'set(SDL_VULKAN OFF' "$CMAKE" \
        || fail "the GLES SDL configuration does not disable SDL_VULKAN"
python3 - "$CMAKE" <<'PY2' || exit 1
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
if not re.search(r"if\(NOT ZH_RENDERER_GLES_ONLY\)\s*\n\s*add_library\(sdl3_shadercross", text):
    print("FAIL the GLES build still declares the SDL_shadercross target")
    sys.exit(1)
PY2
grep -q 'Skipping libgpuinfo.so' "$ROOT/GeneralsMD/Code/Tools/android-packages.sh" \
        || fail "the GLES packaging path does not omit the Vulkan GPU probe"
if grep -q 'add_library(d3d8to9' "$CMAKE"; then
        fail "CMake still builds a DXVK/d3d8to9 target"
fi
ok "the GLES shader compiler keeps its compilers and excludes SDL_GPU/Vulkan objects"

grep -q 'SDL_GL_CONTEXT_PROFILE_ES' "$RENDER/GlesContext.cpp" \
        || fail "GlesContext does not request the ES profile"
grep -q 'SDL_GL_CreateContext' "$RENDER/GlesContext.cpp" \
        || fail "GlesContext does not create an SDL GL context"
ok "GlesContext requests an OpenGL ES context"

grep -q 'ANDROID_RENDERER_BACKEND' "$ROOT/build-android.sh" \
        || fail "build-android.sh cannot select the backend"
grep -q 'DEFAULT_GRAPHICS_BACKEND' "$ROOT/android/app/src/main/java/com/ports/zerohourreforged/GraphicsSettings.java" \
        || fail "the launcher does not know the APK's backend"
ok "the build script and launcher carry the backend choice"
