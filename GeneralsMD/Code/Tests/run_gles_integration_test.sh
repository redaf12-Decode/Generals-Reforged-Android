#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
# Source-level integration contract for the native GLES build.  This does not replace the Android
# ELF/APK verifier; it catches a target graph or workflow that drifted before a long native build.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
CMAKE="$ROOT/GeneralsMD/Code/CMakeLists.txt"
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
WORKFLOW="$ROOT/.github/workflows/build-android.yml"
PREPARE="$ROOT/.github/actions/prepare-android-build/action.yml"
ELF_VERIFY="$ROOT/Tools/android-verify-gles-elf.sh"
PACKAGES="$ROOT/GeneralsMD/Code/Tools/android-packages.sh"
VALIDATOR="$ROOT/GeneralsMD/Code/Tools/validate-android-apk.sh"

fail() { echo "FAIL $1" >&2; exit 1; }

python3 - "$CMAKE" "$RENDER" "$WORKFLOW" "$PREPARE" "$ELF_VERIFY" "$PACKAGES" "$VALIDATOR" <<'PY'
import os
import re
import sys

cmake_path, render, workflow_path, prepare_path, elf_verify_path, packages_path, validator_path = sys.argv[1:]
cmake = open(cmake_path, encoding="utf-8").read()
workflow = open(workflow_path, encoding="utf-8").read()
prepare = open(prepare_path, encoding="utf-8").read()
elf_verify = open(elf_verify_path, encoding="utf-8").read()
packages = open(packages_path, encoding="utf-8").read()
validator = open(validator_path, encoding="utf-8").read()
if os.path.exists(os.path.join(os.path.dirname(workflow_path), "build-android-gles.yml")):
    fail("the separate GLES workflow still exists; the unified matrix must own both backends")

def fail(message):
    print("FAIL " + message, file=sys.stderr)
    sys.exit(1)

def need(text, needle, what):
    if needle not in text:
        fail(what + ": missing " + needle)

match = re.search(r"set\(GLSE_BACKEND_SOURCES(.*?)\)\s*\n\s*add_library\(gles_backend", cmake, re.S)
if not match:
    fail("CMake has no GLSE_BACKEND_SOURCES list")
sources = match.group(1)

required = [
    "GlesApi.cpp", "GlesCapabilities.cpp", "GlesContext.cpp", "GlesDevice9.cpp",
    "GlesDiagnostics.cpp", "GlesDirect3D9.cpp", "GlesMilestones.cpp", "GlesProbe2D.cpp",
    "GlesProgramKey.cpp", "GlesProgramText.cpp", "GlesResources.cpp", "GlesShaders.cpp",
    "GlesShaderFailure.cpp",
    "GlesState.cpp", "GlesTexture.cpp", "GraphicsBackend.cpp", "GraphicsProbe.cpp",
    "PosixDirect3D9.cpp", "PosixDevice9.cpp", "PosixDevice9Draw.cpp",
    "PosixDevice9Lighting.cpp", "PosixDevice9Resources.cpp", "PosixD3D9Caps.cpp",
    "PosixImage.cpp", "PosixImageOps.cpp", "PosixPixelCodec.cpp", "PosixResources9.cpp",
    "GlesCreationLog.cpp", "GlesEffectStubs.cpp", "GlesWaterFactories.cpp",
]
for source in required:
    if source not in sources:
        fail("gles_backend is missing " + source)

for forbidden in [
    "SdlGpuFrame", "SdlPipelineCache", "SdlProgramCache", "SdlResourceMirror",
    "SdlReachOverlay", "SdlHazardCloud", "ParticleGpuShader", "PosixDevice9Post",
    "PosixDevice9SunShadow", "PosixDevice9Capture", "PosixDevice9Timing", "Vulkan",
    "Dxvk", "d3d8to9",
]:
    if forbidden in sources:
        fail("gles_backend compiles forbidden renderer object " + forbidden)

links = re.findall(r"target_link_libraries\(gles_backend(.*?)\)", cmake, re.S)
if not links:
    fail("gles_backend has no target_link_libraries")
link_text = "\n".join(links)
for required_link in ["SDL3::SDL3-static", "sdl3shadercompile", "engineshader", "ffshader", "ffvertex"]:
    if required_link not in link_text:
        fail("gles_backend does not link " + required_link)
for forbidden_link in ["posixd3d9", "postprocess", "sdl3_shadercross", "spirv-cross", "vulkan"]:
    if forbidden_link in link_text:
        fail("gles_backend links forbidden target " + forbidden_link)

if "target_link_libraries(gles_backend PUBLIC GLESv3 EGL android log)" not in cmake and \
   "target_link_libraries(gles_backend PRIVATE GLESv3 EGL android log)" not in cmake:
    fail("the Android GLES link block is missing GLESv3/EGL/android/log")

need(cmake, "list(FILTER POSIXD3D9_SOURCES EXCLUDE REGEX \"/Gles[A-Z][^/]*\\\\.cpp$\")",
     "the Vulkan target does not exclude Gles sources")
need(cmake, "target_link_libraries(d3d9_backend INTERFACE gles_backend)",
     "d3d9_backend does not select gles_backend in the GLES build")
need(cmake, "target_link_libraries(d3d9_backend INTERFACE posixd3d9)",
     "d3d9_backend does not select posixd3d9 in the Vulkan build")

for line in [
    "set(SDL_GPU OFF CACHE BOOL \"\" FORCE)",
    "set(SDL_VULKAN OFF CACHE BOOL \"\" FORCE)",
    "set(SDL_OPENGLES ON CACHE BOOL \"\" FORCE)",
    "set(SDL_GPU ON CACHE BOOL \"\" FORCE)",
    "set(SDL_VULKAN ON CACHE BOOL \"\" FORCE)",
    "set(SDL_OPENGLES OFF CACHE BOOL \"\" FORCE)",
]:
    need(cmake, line, "CMake lost a renderer/SDL separation switch")

need(cmake, "target_compile_definitions(gles_backend PUBLIC ZH_RENDERER_GLES_ONLY=1 ANDROID_RENDERER_BACKEND=GLES)",
     "gles_backend lost its compile-time identity")
need(cmake, "target_compile_definitions(sdl3shadercompile PUBLIC ZH_RENDERER_GLES_ONLY=1)",
     "the GLES shader compiler target lost its guard")
need(cmake, "target_link_libraries(sdl3shadercompile PUBLIC SDL3::SDL3-static\n      PRIVATE glslang::glslang glslang::glslang-default-resource-limits spirv-cross-c)",
     "the GLES shader compiler does not link glslang and SPIRV-Cross")
if not re.search(r"if\(NOT ZH_RENDERER_GLES_ONLY\)\s*\n\s*add_library\(sdl3_shadercross", cmake):
    fail("sdl3_shadercross is not guarded from the GLES branch")

for needle in ["libGLESv3.so", "libEGL.so", "libvulkan.so", "libmain.so", "libgpuinfo.so",
               "SdlGpuFrame", "SdlPipelineCache", "SdlProgramCache", "SdlResourceMirror",
               "SDL_CreateGPUDevice", "vkCreateInstance", "SDL_ShaderCross_"]:
    need(elf_verify, needle, "the GLES ELF/APK verifier lost a check for " + needle)

for needle in ["ANDROID_RENDERER_BACKEND", "run_gles_suite.sh", "android-verify-gles-elf.sh"]:
    need(workflow, needle, "the unified workflow lost " + needle)
for needle in ["renderer-identity.txt", "packaged_sha256", "elf_build_id"]:
    need(packages, needle, "android-packages.sh lost " + needle)
for needle in ["com.ports.zerohourreforged", "NativeVulkanProbe"]:
    need(validator, needle, "the APK validator lost " + needle)
for needle in ["glslang-tools", "spirv-cross"]:
    need(prepare, needle, "the shared prepare action lost " + needle)
if "run_gles_suite.sh" not in workflow:
    fail("the unified workflow does not run the complete GLES suite")
if 'both) matrix=\'{"backend":["VULKAN","GLES"]}\'' not in workflow:
    fail("the unified workflow does not build both VULKAN and GLES by default")

print("OK GLES dependency graph, target selection, verifier and workflow separation")
PY

# The native dependency closure is read by the ELF verifier, not assumed.  Keep the two names the
# Android loader must provide, and keep the Vulkan loader out, in one place a host test can read.
grep -q 'for required in libGLESv3.so libEGL.so' "$ELF_VERIFY" \
        || fail "the ELF verifier does not require libGLESv3.so and libEGL.so"
grep -q "grep -qx 'libvulkan.so'" "$ELF_VERIFY" \
        || fail "the ELF verifier does not reject a libvulkan.so dependency"
echo "OK GLES integration contract"
