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
#
# Host tests for the launcher's Vulkan probe: the report parser that decides "no Vulkan" from
# "could not verify", and the contract between that parser and the native library that answers it.
#
# Two halves, because a probe can fail on either side of the JNI boundary:
#
#   1. The Java half is exercised for real - the classes under test are pure Java with no Android
#      types - so "a refused instance is not an absent GPU" is asserted, not assumed.
#   2. The native half is checked as a contract: the exported JNI symbol matches the Java
#      declaration, every status the parser understands is one the C writes, and the extension and
#      feature names the C queries are the ones AndroidRequirements requires.  A rename on either
#      side is a build that reports nothing, which no compiler sees across JNI.
#
# The APK side - that libgpuinfo.so is packaged, is AArch64, exports that symbol and links
# libvulkan.so - is asserted on the packaged APK by build-android.yml, because only the APK knows
# what a player installs.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
SRC="$ROOT/android/app/src/main/java/com/ports/zerohourreforged"
CPP="$ROOT/android/app/src/main/cpp/gpu_info_jni.c"
TEST="$HERE/android-vulkan/VulkanProbeTests.java"
PACKAGES="$ROOT/GeneralsMD/Code/Tools/android-packages.sh"
WORKFLOW="$ROOT/.github/workflows/build-android.yml"
VALIDATOR="$ROOT/GeneralsMD/Code/Tools/validate-android-apk.sh"
TEST_WORKFLOW="$ROOT/.github/workflows/android-test-build.yml"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

failures=0
fail() {
    echo "FAIL: $*" >&2
    failures=$((failures + 1))
}

SOURCES=(
    "$SRC/AndroidRequirements.java"
    "$SRC/GraphicsBackendValue.java"
    "$SRC/GlesRenderer.java"
    "$SRC/VulkanProbeOutcome.java"
    "$SRC/VulkanProbeReport.java"
    "$SRC/VulkanDeviceInfo.java"
    "$SRC/GpuInfo.java"
    "$TEST"
)

for source in "${SOURCES[@]}" "$CPP" "$PACKAGES" "$WORKFLOW" "$VALIDATOR"; do
    if [[ ! -f "$source" ]]; then
        echo "missing source: $source" >&2
        exit 2
    fi
done

echo "== The report parser"
javac -Xlint:all -d "$OUT" "${SOURCES[@]}" || exit 2
java -cp "$OUT" com.ports.zerohourreforged.VulkanProbeTests || failures=$((failures + 1))

echo
echo "== The JNI contract between the parser and libgpuinfo.so"

PACKAGE=$(sed -n 's/^package \([A-Za-z0-9_.]*\);/\1/p' "$SRC/NativeVulkanProbe.java")
CLASS=NativeVulkanProbe
METHOD=$(sed -n 's/.*native String\[\] \([A-Za-z0-9_]*\)();.*/\1/p' "$SRC/NativeVulkanProbe.java")
if [[ -z "$PACKAGE" || -z "$METHOD" ]]; then
    fail "could not read the native declaration from NativeVulkanProbe.java"
else
    SYMBOL="Java_$(printf '%s' "$PACKAGE.$CLASS" | tr '.' '_')_$METHOD"
    if grep -Fq "$SYMBOL" "$CPP"; then
        echo "  ok   the library exports $SYMBOL"
    else
        fail "gpu_info_jni.c does not export $SYMBOL; System.loadLibrary would succeed and the call would fail"
    fi
fi

# Every status the parser understands must be one the library can write, or a real failure would
# arrive as an unreadable answer.
if grep -Fq 'status=%s' "$CPP"; then
    echo "  ok   the header carries a status line"
else
    fail "gpu_info_jni.c does not write a status= line into the probe header"
fi
for status in devices no-device create-instance-failed enumerate-failed out-of-memory; do
    if grep -Fq "\"$status\"" "$CPP"; then
        echo "  ok   the library reports status=$status"
    else
        fail "gpu_info_jni.c never reports status=$status, which VulkanProbeOutcome reads"
    fi
done

# VK_INCOMPLETE is the answer a device list gives when it changed under the query; without a retry
# a perfectly good device is reported as a failed enumeration.
if grep -Fq "VK_INCOMPLETE" "$CPP"; then
    echo "  ok   the library retries an enumeration that returned VK_INCOMPLETE"
else
    fail "gpu_info_jni.c does not handle VK_INCOMPLETE"
fi

# The extension and feature names the library queries are the requirements themselves, read from
# AndroidRequirements, so the two lists cannot drift apart.
for required_block in REQUIRED_EXTENSIONS REQUIRED_FEATURES; do
    while IFS= read -r name; do
        [[ -n "$name" ]] || continue
        if grep -Fq "\"$name\"" "$CPP"; then
            echo "  ok   $required_block: $name is queried by the library"
        else
            fail "gpu_info_jni.c does not query $name, which AndroidRequirements.$required_block requires"
        fi
    done < <(sed -n "/$required_block = {/,/};/p" "$SRC/AndroidRequirements.java" \
        | sed -n 's/.*"\([^"]*\)".*/\1/p')
done

echo
echo "== The packaging and CI contract"

if grep -Fq -- "-lvulkan" "$PACKAGES"; then
    echo "  ok   android-packages.sh links the probe against libvulkan.so"
else
    fail "android-packages.sh does not link libgpuinfo.so against libvulkan.so"
fi
if grep -Fq 'libgpuinfo.so' "$PACKAGES"; then
    echo "  ok   android-packages.sh builds libgpuinfo.so"
else
    fail "android-packages.sh does not build libgpuinfo.so"
fi

# The APK is the only place that knows whether the library a player installs can answer.  The
# assertions moved from the workflow into the standalone validator, so both are checked: the
# workflow must call it, and the validator must still verify every probe property.
if grep -Fq 'validate-android-apk.sh' "$WORKFLOW"; then
    echo "  ok   build-android.yml calls validate-android-apk.sh"
else
    fail "build-android.yml does not call validate-android-apk.sh"
fi
for needle in 'libgpuinfo.so' 'Java_com_ports_zerohourreforged_NativeVulkanProbe_nativeEnumerate' \
              'libvulkan.so' 'AArch64'; do
    if grep -Fq "$needle" "$VALIDATOR" || grep -Fq "$needle" "$WORKFLOW"; then
        echo "  ok   the APK validator verifies $needle in the packaged APK"
    else
        fail "neither the APK validator nor build-android.yml verifies $needle in the packaged APK"
    fi
done

# The lightweight test APK must stay without native code: the launcher has to handle a build that
# carries no probe, and adding the engine's libraries to it would hide that case instead of showing
# it.  (The workflow asserts this on the APK it builds; this is the guard on the guard.)
if [[ -f "$TEST_WORKFLOW" ]] && grep -Fq '^lib/.*\.so$' "$TEST_WORKFLOW"; then
    echo "  ok   android-test-build.yml still refuses an APK with native libraries"
else
    fail "android-test-build.yml no longer refuses a test APK that carries .so files"
fi

echo
if (( failures != 0 )); then
    echo "Vulkan probe checks FAILED ($failures)" >&2
    exit 1
fi
echo "Vulkan probe checks OK: the parser, the JNI contract and the packaging are consistent"
