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

# ---- Renderer capability: the build, not a preference, selects the backend --------------------
python3 - "$ROOT" <<'PY3' || exit 1
import os, sys
root = sys.argv[1]
render = os.path.join(root, "GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render")
java = os.path.join(root, "android/app/src/main/java/com/ports/zerohourreforged")
backend = open(os.path.join(render, "GraphicsBackend.cpp"), encoding="utf-8").read()
cmake = open(os.path.join(root, "GeneralsMD/Code/CMakeLists.txt"), encoding="utf-8").read()
settings = open(os.path.join(java, "GraphicsSettings.java"), encoding="utf-8").read()
probe = open(os.path.join(java, "GraphicsProbeActivity.java"), encoding="utf-8").read()
engine = open(os.path.join(root, "GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp"), encoding="utf-8").read()
packages = open(os.path.join(root, "GeneralsMD/Code/Tools/android-packages.sh"), encoding="utf-8").read()

def need(text, needle, what):
    if needle not in text:
        print("FAIL " + what)
        sys.exit(1)

need(backend, '#if defined(ZH_RENDERER_GLES_ONLY)', "GraphicsBackend.cpp has no compile-time GLES branch")
need(backend, 'kCompiled = GraphicsBackendKind::GLES', "GraphicsBackend.cpp does not compile GLES in")
need(backend, 'kCompiled = GraphicsBackendKind::Vulkan', "GraphicsBackend.cpp does not compile Vulkan in")
need(backend, 'ZH_Compiled_Renderer', "GraphicsBackend.cpp has no package identity marker")
need(cmake, 'ZH_RENDERER_VULKAN_ONLY=1', "the Vulkan target does not define its build capability")
need(cmake, 'ZH_RENDERER_GLES_ONLY=1 ANDROID_RENDERER_BACKEND=GLES', "the GLES target does not define its build capability")
need(settings, 'BuildConfig.DEFAULT_GRAPHICS_BACKEND', "GraphicsSettings does not read the APK build capability")
need(settings, 'supportsBackend', "GraphicsSettings has no capability check")
# A unified APK carries both renderers, so the capability is the list the build packed.  The probe
# still gates on that capability - not on the player's saved preference - and still before
# super.onCreate, where SDL would create a window for whatever renderer this APK can start.
if 'GraphicsSettings.requestedBackend' in probe or 'GraphicsSettings.backend(this)' in probe:
    print("FAIL GraphicsProbeActivity gates on a preference instead of the APK capability")
    sys.exit(1)
need(probe, 'supportsBackend(this, backend)',
     "GraphicsProbeActivity does not gate on the APK capability")
need(settings, 'BuildConfig.GRAPHICS_BACKENDS',
     "GraphicsSettings does not read the renderers the APK contains")
if probe.index("supportsBackend(this, backend)") > probe.index("super.onCreate"):
    print("FAIL GraphicsProbeActivity can call super.onCreate before the capability check")
    sys.exit(1)
need(engine, 'Graphics_Backend_Validate', "SdlGameEngine does not validate the requested backend")
need(packages, 'ANDROID_RENDERER_BACKEND', "android-packages.sh does not read the CMake backend")
need(packages, 'BUILD_DIR=$(cd "$BUILD_DIR" && pwd)',
     "android-packages.sh keeps a relative build tree across its cd into android/")
need(packages, 'renderer-identity.txt', "android-packages.sh does not package a renderer identity")
need(packages, 'zh-renderer=', "android-packages.sh does not verify the native marker")

start = engine.index("Bool SdlGameEngine::createWindowAndroid( void )")
window = engine[start:]
if not (window.index("GRAPHICS_BACKEND") < window.index("if (!SDL_Init")
        < window.index("m_window = SDL_CreateWindow")):
    print("FAIL the backend is not decided before SDL_Init/SDL_CreateWindow")
    sys.exit(1)

from_name = backend[backend.index("GraphicsBackendKind Graphics_Backend_From_Name"):]
from_name = from_name[:from_name.index("\n}")]
if "return kCompiled" not in from_name or "strcasecmp" in from_name:
    print("FAIL Graphics_Backend_From_Name can still select a backend from a name")
    sys.exit(1)

posix = open(os.path.join(render, "PosixDirect3D9.cpp"), encoding="utf-8").read()
gles_calls = posix.count("Gles_Create_Direct3D9")
if gles_calls != 1 or posix.index("ZH_RENDERER_GLES_ONLY") > posix.index("Gles_Create_Direct3D9"):
    print("FAIL PosixDirect3D9 can reach the GLES adapter without the GLES build guard")
    sys.exit(1)
print("OK renderer capability is compile-time, checked before the window, and packaged as identity")
PY3

# Native capability behavior (Vulkan build refuses a GLES request).
"$HERE/run_graphics_backend_test.sh" || fail "graphics backend capability test failed"

# The game and the graphics probe must answer the same native start-up contract.  A missing
# getAppStoragePath/getUserDataPath/getLaunchElapsedNanos is what turned the :probe SIGSEGV into a
# crash before GRAPHICS_PROBE; this check fails on the source tree first.
"$HERE/run_android_jni_contract_test.sh" || fail "Android JNI start-up contract test failed"
