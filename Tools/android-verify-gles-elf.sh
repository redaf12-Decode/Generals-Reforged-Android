#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
# Verifies that a GLES-only package really is GLES-only:
#
#   - libgenerals.so is AArch64, asks the platform for GLESv3/EGL, and does not need libvulkan.so;
#   - the GLES backend archive contains GlesDevice9/GlesContext and no SDL_GPU renderer object;
#   - the separate shader compiler archive still has HLSL-to-SPIR-V and SPIR-V-to-GLSL-ES, but no
#     SDL_GPU shader-object path;
#   - the APK carries only the expected arm64-v8a libraries and every packaged ELF is AArch64;
#   - no packaged ELF, and no APK entry, is a Vulkan loader, DXVK, ANGLE or a stale launcher/engine
#     substitute (libgpuinfo, libmain, libdxvk_*, libGLESv3, libEGL, ...);
#   - the dynamic symbols of the packaged engine contain no Vulkan or SDL_GPU entry point.
#
#   Tools/android-verify-gles-elf.sh build-android-gles/libgenerals.so \
#       [build-android-gles/apk/ZeroHourReforged.apk] [build-android-gles/libgles_backend.a] \
#       [build-android-gles/libsdl3shadercompile.a]
#
# The Vulkan build is deliberately not checked here; it is the default and already covered by the
# existing workflow assertions.  A missing archive is not a failure: the ELF and APK checks still
# apply to the shared library.

set -euo pipefail

LIB="${1:-}"
APK="${2:-}"
ARCHIVE="${3:-${GLES_ARCHIVE:-}}"
SHADER_ARCHIVE="${4:-${SHADER_COMPILE_ARCHIVE:-}}"
[ -n "$LIB" ] || { echo "usage: $0 <libgenerals.so> [apk] [libgles_backend.a] [libsdl3shadercompile.a]" >&2; exit 2; }
[ -f "$LIB" ] || { echo "android-verify-gles-elf: no such library: $LIB" >&2; exit 2; }
if [ -z "$ARCHIVE" ]; then
  ARCHIVE=$(find "$(dirname "$LIB")" -maxdepth 3 -name 'libgles_backend.a' -print -quit 2>/dev/null || true)
fi
if [ -z "$SHADER_ARCHIVE" ]; then
  SHADER_ARCHIVE=$(find "$(dirname "$LIB")" -maxdepth 3 -name 'libsdl3shadercompile.a' -print -quit 2>/dev/null || true)
fi

# When the renderer is split out (ZH_RENDERER_SEPARATE_SO, the Android default), the GLES NEEDED
# entries and the renderer's own symbols live in libzh_gles.so, not in libgenerals.so.  Point the
# renderer checks at whichever object actually carries them.
RENDERER_SO=$(find "$(dirname "$LIB")" -maxdepth 3 -name 'libzh_gles.so' -print -quit 2>/dev/null || true)
RENDERER_ELF="${RENDERER_SO:-$LIB}"

fail=0
ok() { echo "GLES-ELF OK: $1"; }
bad() { echo "GLES-ELF FAIL: $1" >&2; fail=1; }

READELF=readelf
NM=nm
AR=ar
if [ -n "${ANDROID_NDK_HOME:-}" ]; then
  BIN="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin"
  [ -x "$BIN/llvm-readelf" ] && READELF="$BIN/llvm-readelf"
  [ -x "$BIN/llvm-nm" ] && NM="$BIN/llvm-nm"
  [ -x "$BIN/llvm-ar" ] && AR="$BIN/llvm-ar"
fi

needed_of() {
  "$READELF" -d "$1" 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort -u
}
undef_of() {
  "$NM" -D --undefined-only "$1" 2>/dev/null | awk 'NF { print $NF }' | sort -u
}
defined_of() {
  "$NM" -D --defined-only "$1" 2>/dev/null | awk 'NF { print $NF }' | sort -u
}
forbidden_name() {
  case "$1" in
    libvulkan.so|libvulkan_*.so|libdxvk_*.so|libd3d8.so|libd3d9.so|libd3d10.so|libd3d11.so|\
    libadrenotools.so|libGLESv1_CM.so|libGLESv2.so|libGLESv3.so|libEGL.so|libmain.so|\
    libgpuinfo.so|*angle*.so|*ANGLE*.so)
      return 0 ;;
  esac
  return 1
}

machine=$("$READELF" -h "$LIB" | sed -n 's/^[[:space:]]*Machine:[[:space:]]*//p' | head -1)
case "$machine" in
  *AArch64*) ok "AArch64 ELF ($machine)" ;;
  *) bad "libgenerals.so is not AArch64: ${machine:-unknown}" ;;
esac

game_needed=$(needed_of "$LIB")
renderer_needed=$(needed_of "$RENDERER_ELF")
echo "GLES-ELF NEEDED (renderer $RENDERER_ELF):"; printf '  %s\n' $renderer_needed
for required in libGLESv3.so libEGL.so; do
  if grep -qx "$required" <<< "$renderer_needed"; then ok "NEEDED $required"; else bad "NEEDED $required missing"; fi
done
if grep -qx 'libvulkan.so' <<< "$renderer_needed"; then
  bad "NEEDED libvulkan.so in a GLES-only library"
else
  ok "the GLES renderer has no libvulkan.so dependency"
fi
if grep -Eq 'libdxvk|libd3d[0-9]|angle|adrenotools' <<< "$renderer_needed"; then
  bad "the GLES renderer needs a DXVK/ANGLE/adrenotools library"
else
  ok "the GLES renderer has no DXVK/ANGLE/adrenotools dependency"
fi

renderer_undef=$(undef_of "$RENDERER_ELF")
renderer_defined=$(defined_of "$RENDERER_ELF")
game_undef=$renderer_undef
game_defined=$renderer_defined
for forbidden in vkCreateInstance vkCreateDevice vkEnumeratePhysicalDevices vkGetInstanceProcAddr \
                 SDL_CreateGPUDevice SDL_CreateGPUShader SDL_CreateGPUGraphicsPipeline \
                 SDL_AcquireGPUCommandBuffer SDL_SubmitGPUCommandBuffer SDL_GetGPUShaderFormats \
                 SDL_ShaderCross_Init SDL_ShaderCross_CompileGraphicsShaderFromSPIRV \
                 SDL_ShaderCross_TranspileMSLFromSPIRV; do
  if grep -qx "$forbidden" <<< "$game_undef" \
      || grep -qx "$forbidden" <<< "$game_defined"; then
    bad "Vulkan/SDL_GPU symbol in libgenerals.so: $forbidden"
  fi
done
# SDL_Renderer's SDL_CreateGPURenderer/SDL_CreateGPURenderState are not SDL_GPU device API;
# SDL3 keeps those public entry points even when SDL_GPU is off.  Restrict the check to the
# device, shader and command-buffer API that only the SDL_GPU renderer uses.
if grep -qE '^(SDL_(CreateGPUDevice|CreateGPUShader|CreateGPUGraphicsPipeline|CreateGPUComputePipeline|CreateGPUTexture|CreateGPUBuffer|CreateGPUSampler|CreateGPUTransferBuffer|AcquireGPUCommandBuffer|SubmitGPUCommandBuffer|GetGPUShaderFormats|GetGPUDeviceDriver|GetGPUDriver|GetGPUDeviceProperties|GetNumGPUDrivers|GPUSupportsShaderFormats|GPUSupportsProperties)|SDL_ShaderCross_)' <<< "$game_defined"; then
  bad "libgenerals.so defines an SDL_GPU device/shader entry point"
else
  ok "libgenerals.so defines no SDL_GPU device/shader entry point"
fi
# Release libgenerals.so is stripped and hides C++ symbols, so the static archive is the place
# where the renderer's own definitions and the shader compiler's guards can be read.  A missing
# archive is not a failure: the NEEDED and undefined-symbol checks above still apply to the shared
# library.
if [ -n "$ARCHIVE" ] && [ -f "$ARCHIVE" ]; then
  echo "GLES-ELF archive: $ARCHIVE"
  members=$("$AR" t "$ARCHIVE" 2>/dev/null || true)
  if grep -qE 'SdlGpuFrame|SdlProgramCache|SdlPipelineCache|SdlResourceMirrors' <<< "$members"; then
    bad "SDL_GPU renderer object linked into gles_backend"
  else
    ok "no SdlGpuFrame/SdlProgramCache/SdlPipelineCache/SdlResourceMirrors in gles_backend"
  fi
  grep -q 'GlesDevice9' <<< "$members" && ok "GlesDevice9 is in gles_backend" || bad "GlesDevice9 is absent from gles_backend"
  grep -q 'GlesContext' <<< "$members" && ok "GlesContext is in gles_backend" || bad "GlesContext is absent from gles_backend"
  if "$NM" -A "$ARCHIVE" 2>/dev/null | grep -Eq 'SDL3_Create_Shader|SDL3_Translate_SPIRV_To_MSL|SDL3_Shader_Slots|SDL_ShaderCross_'; then
    bad "the SDL_GPU shader-object path was compiled into gles_backend"
  else
    ok "gles_backend contains no SDL_GPU shader-object path"
  fi
  if "$NM" -A "$ARCHIVE" 2>/dev/null | grep -Eq 'vk(Create|Destroy|Enumerate|Get)[A-Za-z]+|SDL_CreateGPU(Device|Shader|GraphicsPipeline)'; then
    bad "a Vulkan/SDL_GPU entry point was compiled into gles_backend"
  else
    ok "gles_backend contains no Vulkan/SDL_GPU entry point"
  fi
else
  echo "GLES-ELF SKIP no libgles_backend.a beside $LIB; renderer archive checks skipped"
fi

# The shader compiler is a separate static library; keeping it out of libgles_backend is the
# separation this check exists to prove.  Both translation directions are required by GlesShaders,
# while the SDL_GPU shader-object functions must be absent from this archive.
if [ -n "$SHADER_ARCHIVE" ] && [ -f "$SHADER_ARCHIVE" ]; then
  echo "GLES-ELF shader compiler archive: $SHADER_ARCHIVE"
  if "$NM" -A "$SHADER_ARCHIVE" 2>/dev/null | grep 'SDL3_Translate_SPIRV_To_GLSL_ES' >/dev/null; then
    ok "shader compiler keeps SPIR-V-to-GLSL-ES"
  else
    bad "shader compiler is missing SDL3_Translate_SPIRV_To_GLSL_ES"
  fi
  if "$NM" -A "$SHADER_ARCHIVE" 2>/dev/null | grep 'SDL3_Compile_HLSL_To_SPIRV' >/dev/null; then
    ok "shader compiler keeps HLSL-to-SPIR-V"
  else
    bad "shader compiler is missing SDL3_Compile_HLSL_To_SPIRV"
  fi
  if "$NM" -A "$SHADER_ARCHIVE" 2>/dev/null | grep -Eq 'SDL3_Create_Shader|SDL3_Translate_SPIRV_To_MSL|SDL3_Shader_Slots|SDL_CreateGPUShader|SDL_ShaderCross_'; then
    bad "the SDL_GPU shader-object path was compiled into the GLES shader compiler"
  else
    ok "the GLES shader compiler has no SDL_GPU shader-object path"
  fi
else
  echo "GLES-ELF SKIP no libsdl3shadercompile.a beside $LIB; shader archive checks skipped"
fi

if [ -n "$APK" ]; then
  [ -f "$APK" ] || { echo "android-verify-gles-elf: no such APK: $APK" >&2; exit 2; }
  entries=$(unzip -Z1 "$APK" | grep '^lib/.*\.so$' || true)
  entries_arm=$(printf '%s\n' "$entries" | grep '^lib/arm64-v8a/' || true)
  foreign=$(grep -v '^lib/arm64-v8a/' <<< "$entries" || true)
  echo "GLES-ELF APK libraries:"; printf '  %s\n' $entries_arm
  [ -z "$foreign" ] && ok "APK carries only lib/arm64-v8a native libraries" || bad "APK carries a foreign ABI: $foreign"
  [ -n "$entries_arm" ] && ok "APK carries arm64-v8a native libraries" || bad "APK has no arm64-v8a native libraries"

  for entry in $entries; do
    base=${entry##*/}
    if forbidden_name "$base"; then
      bad "APK bundles forbidden/stale library: $entry"
    fi
  done
  if grep -q '/libmain.so$' <<< "$entries_arm"; then
    bad "APK bundles libmain.so (a stale launcher replacement, not the engine)"
  fi
  if grep -q '/libgpuinfo.so$' <<< "$entries_arm"; then
    bad "GLES APK bundles libgpuinfo.so (a Vulkan launcher probe)"
  fi

  tmpdir=$(mktemp -d)
  trap 'rm -rf "$tmpdir"' EXIT
  unzip -q "$APK" 'lib/arm64-v8a/*.so' -d "$tmpdir"
  mapfile -t apk_libs < <(find "$tmpdir/lib/arm64-v8a" -maxdepth 1 -type f -name '*.so' 2>/dev/null | sort)
  for lib in "${apk_libs[@]}"; do
    base=${lib##*/}
    machine=$("$READELF" -h "$lib" 2>/dev/null | sed -n 's/^[[:space:]]*Machine:[[:space:]]*//p' | head -1)
    case "$machine" in *AArch64*) ;; *) bad "non-AArch64 APK library: $base (${machine:-unreadable})"; continue ;; esac
    needed=$(needed_of "$lib")
    for dep in $needed; do
      if grep -Eq 'libvulkan|libdxvk|libd3d[0-9]|angle|adrenotools' <<< "$dep"; then
        bad "$base needs forbidden library $dep"
      fi
    done
    undef=$(undef_of "$lib")
    for forbidden in vkCreateInstance vkCreateDevice vkEnumeratePhysicalDevices vkGetInstanceProcAddr \
                     SDL_CreateGPUDevice SDL_CreateGPUShader SDL_CreateGPUGraphicsPipeline \
                     SDL_AcquireGPUCommandBuffer SDL_SubmitGPUCommandBuffer SDL_GetGPUShaderFormats \
                     SDL_ShaderCross_Init SDL_ShaderCross_CompileGraphicsShaderFromSPIRV \
                     SDL_ShaderCross_TranspileMSLFromSPIRV; do
      if grep -qx "$forbidden" <<< "$undef"; then
        bad "$base has an undefined Vulkan/SDL_GPU symbol: $forbidden"
      fi
    done
  done

  for required in libgenerals.so libc++_shared.so; do
    grep -q "/$required\$" <<< "$entries_arm" && ok "APK carries $required" || bad "APK is missing $required"
  done
  if grep -q '/libzh_gles.so$' <<< "$entries_arm"; then
    ok "APK carries the split GLES renderer libzh_gles.so"
  fi
  for entry in $entries_arm; do
    base=${entry##*/}
    case "$base" in
      libgenerals.so|libc++_shared.so|libzh_gles.so|libzh_vulkan.so) ;;
      *) bad "unexpected APK native library: $entry" ;;
    esac
  done

  # Every non-platform DT_NEEDED entry of the packaged engine must itself be in the APK.  The
  # packaging script stages that closure; this catches a library that was linked but not copied.
  for dep in $game_needed; do
    case "$dep" in
      libc.so|libm.so|libdl.so|liblog.so|libandroid.so|libEGL.so|libGLESv1_CM.so|libGLESv2.so|\
      libGLESv3.so|libOpenSLES.so|libaaudio.so|libnativewindow.so|libmediandk.so|libjnigraphics.so|\
      libz.so|libcamera2ndk.so|libsync.so|libhardware.so|libstdc++.so)
        continue ;;
    esac
    grep -q "/$dep\$" <<< "$entries_arm" || bad "APK is missing runtime dependency $dep required by libgenerals.so"
  done
fi

exit "$fail"
