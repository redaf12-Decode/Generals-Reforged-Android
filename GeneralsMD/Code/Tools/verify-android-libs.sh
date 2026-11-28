#!/usr/bin/env bash
#       Copyright 2026 İlyas Akın
#       Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#       This program is free software: you can redistribute it and/or modify
#       it under the terms of the GNU General Public License as published by
#       the Free Software Foundation, either version 3 of the License, or
#       (at your option) any later version.
#
#       This program is distributed in the hope that it will be useful,
#       but WITHOUT ANY WARRANTY; without even the implied warranty of
#       MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#       GNU General Public License for more details.
#
#       You should have received a copy of the GNU General Public License
#       along with this program.  If not, see <http://www.gnu.org/licenses/>.

# Gate for the native libraries that go into the APK.
#
# It exists because -Wl,--no-undefined is not enough on Android: the NDK's libz.so is a
# link-time stub, and its symbol table contains zlib 1.1.4's private tables (_dist_code,
# _length_code) and helpers (_tr_*).  A link that misses trees.o therefore still succeeds,
# leaving a dynamic reference the platform libz does not guarantee; the app then fails at
# start-up with `dlopen failed: cannot locate symbol "_dist_code"`.  This checks the shipped
# objects instead of trusting the link.
#
# usage: verify-android-libs.sh <lib-dir>
#   ANDROID_NDK_HOME names the NDK whose llvm-nm/llvm-readelf to use.

set -euo pipefail

say()  { echo "[verify-libs] $1"; }
fail() { echo "[verify-libs] ERROR: $1" >&2; exit 1; }

LIBS_DIR=${1:-}
[[ -n "$LIBS_DIR" && -d "$LIBS_DIR" ]] || fail "usage: $0 <lib-dir>"
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to the NDK the build used}"

TOOL_BIN=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" -maxdepth 2 -type d -name bin 2>/dev/null | head -1)
[[ -n "$TOOL_BIN" ]] || fail "no LLVM toolchain under $ANDROID_NDK_HOME"
NM="$TOOL_BIN/llvm-nm"
READELF="$TOOL_BIN/llvm-readelf"
[[ -x "$NM" && -x "$READELF" ]] || fail "llvm-nm/llvm-readelf not found in $TOOL_BIN"

# zlib 1.1.4's internals.  Z_PREFIX renames the public API but not these.
ZLIB_INTERNAL='^_dist_code$|^_length_code$|^_tr_(init|stored_block|flush_block|align|tally)$'

# The NDK's stable ABI.  Anything else a library needs must be packaged beside it.
PLATFORM_LIBS=' liblog.so libandroid.so libaaudio.so libOpenSLES.so libmediandk.so
 libnativewindow.so libjnigraphics.so libEGL.so libGLESv1_CM.so libGLESv2.so libGLESv3.so
 libvulkan.so
 libz.so libm.so libdl.so libc.so libstdc++.so libc++_shared.so '
PLATFORM_LIBS=" $(echo "$PLATFORM_LIBS" | tr '\n' ' ') "

status=0
shopt -s nullglob
libs=("$LIBS_DIR"/*.so)
shopt -u nullglob
(( ${#libs[@]} > 0 )) || fail "no .so files in $LIBS_DIR"
[[ -f "$LIBS_DIR/libgenerals.so" ]] || { say "ERROR: libgenerals.so missing from $LIBS_DIR"; status=1; }

for so in "${libs[@]}"; do
  name=$(basename "$so")

  # 1. AArch64 only: an x86 or ARM32 object in an arm64-v8a APK is a build-tree mistake.
  hdr=$("$READELF" -h "$so")
  grep -q 'Class:[[:space:]]*ELF64' <<<"$hdr" || { say "ERROR: $name is not ELF64"; status=1; }
  grep -q 'Machine:[[:space:]]*AArch64' <<<"$hdr" || { say "ERROR: $name is not AArch64"; status=1; }
  grep -q 'Type:[[:space:]]*DYN' <<<"$hdr" || { say "ERROR: $name is not a shared object"; status=1; }

  # 2. The NDK's stub (or a stale shared zlib) must never ship: zlib is inside libgenerals.so.
  case "$name" in
    libz.so|liblzhl.so)
      say "ERROR: $name is packaged; zlib and LZH-Light are compiled into libgenerals.so"
      status=1 ;;
  esac

  undef=$("$NM" -D --undefined-only "$so" | awk 'NF{print $NF}' | sed 's/@.*//' | sort -u)
  def=$("$NM" -D --defined-only "$so" | awk 'NF{print $NF}' | sed 's/@.*//' | sort -u)

  # 3. No zlib internal may be left to the platform.
  bad=$(grep -E "$ZLIB_INTERNAL" <<<"$undef" || true)
  if [[ -n "$bad" ]]; then
    say "ERROR: $name leaves zlib internals undefined: $(echo $bad)"
    status=1
  fi

  # 4. No vendored (Z_PREFIX) symbol may be undefined either.
  bad=$(grep -E '^z_' <<<"$undef" || true)
  if [[ -n "$bad" ]]; then
    say "ERROR: $name leaves vendored zlib symbols undefined: $(echo $bad)"
    status=1
  fi

  # 5. And they must not be exported: that would interpose on the platform's own zlib.
  bad=$(grep -E "$ZLIB_INTERNAL" <<<"$def" || true)
  if [[ -n "$bad" ]]; then
    say "ERROR: $name exports zlib internals: $(echo $bad)"
    status=1
  fi

  # 6. Every DT_NEEDED must be packaged or part of the platform ABI.
  needed=$("$READELF" -d "$so" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p')
  for dep in $needed; do
    [[ -e "$LIBS_DIR/$dep" ]] && continue
    [[ "$PLATFORM_LIBS" == *" $dep "* ]] && continue
    say "ERROR: $name needs $dep, which is neither packaged nor a platform library"
    status=1
  done

  undef_count=$(grep -c . <<<"$undef" || true)
  needed_count=$(grep -c . <<<"$needed" || true)
  say "ok: $name ($needed_count dependencies, $undef_count undefined symbols)"
done

(( status == 0 )) || fail "native library verification failed"
say "all native libraries verified"
