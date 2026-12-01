#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
# Verifies that a GLES-only APK really is GLES-only: libgenerals.so is AArch64, asks the platform
# for GLES/EGL, does not need libvulkan.so, and contains no SDL_GPU/Vulkan renderer symbols.  The
# APK is also checked for bundled Vulkan/GLES loaders (a system library must never be packaged).
#
#   Tools/android-verify-gles-elf.sh build-android-gles/libgenerals.so [build-android-gles/apk/ZeroHourReforged.apk]
#
# The Vulkan build is deliberately not checked here; it is the default and already covered by the
# existing workflow assertions.

set -euo pipefail

LIB="${1:-}"
APK="${2:-}"
ARCHIVE="${3:-${GLES_ARCHIVE:-}}"
[ -n "$LIB" ] || { echo "usage: $0 <libgenerals.so> [apk] [libgles_backend.a]" >&2; exit 2; }
[ -f "$LIB" ] || { echo "android-verify-gles-elf: no such library: $LIB" >&2; exit 2; }
if [ -z "$ARCHIVE" ]; then
  ARCHIVE=$(find "$(dirname "$LIB")" -maxdepth 3 -name 'libgles_backend.a' -print -quit 2>/dev/null || true)
fi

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

machine=$("$READELF" -h "$LIB" | sed -n 's/^[[:space:]]*Machine:[[:space:]]*//p' | head -1)
case "$machine" in
  *AArch64*) ok "AArch64 ELF ($machine)" ;;
  *) bad "libgenerals.so is not AArch64: ${machine:-unknown}" ;;
esac

needed=$("$READELF" -d "$LIB" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p')
echo "GLES-ELF NEEDED:"; printf '  %s\n' $needed
for required in libGLESv3.so libEGL.so; do
  if printf '%s\n' "$needed" | grep -qx "$required"; then ok "NEEDED $required"; else bad "NEEDED $required missing"; fi
done
if printf '%s\n' "$needed" | grep -qx 'libvulkan.so'; then
  bad "NEEDED libvulkan.so in a GLES-only library"
else
  ok "no libvulkan.so dependency"
fi

undef=$("$NM" -D --undefined-only "$LIB" 2>/dev/null | awk '{print $NF}' | sort -u)
for forbidden in vkCreateInstance vkCreateDevice vkEnumeratePhysicalDevices vkGetInstanceProcAddr \
                 SDL_CreateGPUDevice SDL_CreateGPUShader SDL_CreateGPUGraphicsPipeline \
                 SDL_AcquireGPUCommandBuffer SDL_SubmitGPUCommandBuffer; do
  if printf '%s\n' "$undef" | grep -qx "$forbidden"; then
    bad "undefined Vulkan/SDL_GPU symbol: $forbidden"
  fi
done

# Release libgenerals.so is stripped and hides C++ symbols, so the static archive is the place
# where the renderer's own definitions can be read.  A missing archive is not a failure: the
# NEEDED and undefined-symbol checks above still apply to the shared library.
if [ -n "$ARCHIVE" ] && [ -f "$ARCHIVE" ]; then
  echo "GLES-ELF archive: $ARCHIVE"
  # Archive members are the stable evidence: llvm-nm's --defined-only output differs between NDK
  # releases, and an nm that fails would make both the SDL_GPU and the GLES checks silently pass.
  members=$("$AR" t "$ARCHIVE" 2>/dev/null || true)
  if printf '%s\n' "$members" | grep -qE 'SdlGpuFrame|SdlProgramCache|SdlPipelineCache|SdlResourceMirrors'; then
    bad "SDL_GPU renderer object linked into gles_backend"
  else
    ok "no SdlGpuFrame/SdlProgramCache/SdlPipelineCache/SdlResourceMirrors in gles_backend"
  fi
  printf '%s\n' "$members" | grep -q 'GlesDevice9' && ok "GlesDevice9 is in gles_backend" || bad "GlesDevice9 is absent from gles_backend"
  printf '%s\n' "$members" | grep -q 'GlesContext' && ok "GlesContext is in gles_backend" || bad "GlesContext is absent from gles_backend"
else
  echo "GLES-ELF SKIP no libgles_backend.a beside $LIB; defined-symbol checks skipped"
fi

if [ -n "$APK" ]; then
  [ -f "$APK" ] || { echo "android-verify-gles-elf: no such APK: $APK" >&2; exit 2; }
  entries=$(unzip -Z1 "$APK" | grep '^lib/arm64-v8a/.*\.so$' || true)
  echo "GLES-ELF APK libraries:"; printf '  %s\n' $entries
  for forbidden in libvulkan.so libGLESv3.so libEGL.so libdxvk_d3d8.so libdxvk_d3d9.so libadrenotools.so; do
    if printf '%s\n' "$entries" | grep -q "/$forbidden\$"; then
      bad "APK bundles $forbidden (system/forbidden library)"
    fi
  done
  # This app's launcher is NativeActivity, not SDLActivity's default libmain: the engine's
  # SDL_main lives in libgenerals.so (EngineLibraries.presentIn).
  printf '%s\n' "$entries" | grep -q '/libgenerals.so$' && ok "APK carries libgenerals.so" || bad "APK has no libgenerals.so"
fi

exit "$fail"
