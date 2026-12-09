#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
# Validate the APK that will actually ship.  This is the single authority the workflow calls; the
# checks used to live inline in .github/workflows/build-android.yml, where they could drift from
# the packaging script and could not be tested.
#
# Usage:
#   validate-android-apk.sh \
#     --apk artifacts/ZeroHourReforged.apk \
#     --build-dir build-android \
#     --backend VULKAN \
#     --abi arm64-v8a \
#     --android-api 34 \
#     --build-tools-version 34.0.0 \
#     --ndk-home "$ANDROID_NDK_HOME" \
#     --version-name 1.0 --version-code 1 \
#     --commit "$GITHUB_SHA" \
#     --report artifacts/validation_report-vulkan
#
# --report is a base path: the script writes <base>.json and <base>.txt.  If it ends in .json or
# .txt, that suffix is replaced for the other file.
#
# Optional (defaults discovered from the project/NDK):
#   --aapt PATH              aapt from the selected build-tools
#   --readelf PATH           llvm-readelf (default: NDK toolchain)
#   --nm PATH                llvm-nm (default: NDK toolchain)
#   --strings PATH           llvm-strings (default: NDK toolchain, else strings)
#   --themes-script PATH     default: GeneralsMD/Code/Tools/verify-android-themes.py
#   --libs-verifier PATH     default: GeneralsMD/Code/Tools/verify-android-libs.sh
#   --gles-verifier PATH     default: Tools/android-verify-gles-elf.sh
#   --gles-archive PATH      default: found in --build-dir
#   --shader-archive PATH    default: found in --build-dir
#   --branch NAME            default: GITHUB_REF_NAME or git
#   --repository NAME        default: GITHUB_REPOSITORY or git remote
#   --expected-package ID    default: com.ports.zerohourreforged
#
# Exit status: 0 when every mandatory check passes, 1 when any check fails, 2 on invalid usage.
# The report distinguishes build validation, static APK validation and physical-device testing; CI
# never claims the last one.

set -euo pipefail

TOOLS_DIR=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$TOOLS_DIR/../../.." && pwd)

APK=""
BUILD_DIR=""
BACKEND=""
ABI="arm64-v8a"
ANDROID_API="34"
BUILD_TOOLS_VERSION="34.0.0"
NDK_HOME="${ANDROID_NDK_HOME:-}"
VERSION_NAME=""
VERSION_CODE=""
COMMIT=""
REPORT=""
BRANCH="${GITHUB_REF_NAME:-}"
REPOSITORY="${GITHUB_REPOSITORY:-}"
EXPECTED_PACKAGE="com.ports.zerohourreforged"
AAPT=""
READELF=""
NM=""
STRINGS=""
OBJCOPY=""
THEMES_SCRIPT="$TOOLS_DIR/verify-android-themes.py"
LIBS_VERIFIER="$TOOLS_DIR/verify-android-libs.sh"
GLES_VERIFIER="$ROOT/Tools/android-verify-gles-elf.sh"
GLES_ARCHIVE=""
SHADER_ARCHIVE=""

FAILURES=()
WARNINGS=()
PASSED=()
STATUS=0

usage() {
    sed -n '2,45p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
}

die() {
    echo "::error::$*" >&2
    FAILURES+=("$*")
    # A fatal setup error after the report paths exist still leaves a machine-readable failure.
    if [ -n "${TMP:-}" ] && declare -F write_report >/dev/null 2>&1 && [ -n "${REPORT_JSON:-}" ]; then
        STATUS=1
        APK_SHA256="${APK_SHA256:-unknown}"
        write_report || true
    fi
    exit 1
}

need_arg() {
    [ "$#" -ge 2 ] && [ -n "$2" ] || die "$1 requires a value"
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --apk) need_arg "$@"; APK=$2; shift 2 ;;
        --build-dir) need_arg "$@"; BUILD_DIR=$2; shift 2 ;;
        --backend) need_arg "$@"; BACKEND=$2; shift 2 ;;
        --abi) need_arg "$@"; ABI=$2; shift 2 ;;
        --android-api) need_arg "$@"; ANDROID_API=$2; shift 2 ;;
        --build-tools-version) need_arg "$@"; BUILD_TOOLS_VERSION=$2; shift 2 ;;
        --ndk-home) need_arg "$@"; NDK_HOME=$2; shift 2 ;;
        --version-name) need_arg "$@"; VERSION_NAME=$2; shift 2 ;;
        --version-code) need_arg "$@"; VERSION_CODE=$2; shift 2 ;;
        --commit) need_arg "$@"; COMMIT=$2; shift 2 ;;
        --report) need_arg "$@"; REPORT=$2; shift 2 ;;
        --branch) need_arg "$@"; BRANCH=$2; shift 2 ;;
        --repository) need_arg "$@"; REPOSITORY=$2; shift 2 ;;
        --expected-package) need_arg "$@"; EXPECTED_PACKAGE=$2; shift 2 ;;
        --aapt) need_arg "$@"; AAPT=$2; shift 2 ;;
        --readelf) need_arg "$@"; READELF=$2; shift 2 ;;
        --nm) need_arg "$@"; NM=$2; shift 2 ;;
        --strings) need_arg "$@"; STRINGS=$2; shift 2 ;;
        --themes-script) need_arg "$@"; THEMES_SCRIPT=$2; shift 2 ;;
        --libs-verifier) need_arg "$@"; LIBS_VERIFIER=$2; shift 2 ;;
        --gles-verifier) need_arg "$@"; GLES_VERIFIER=$2; shift 2 ;;
        --gles-archive) need_arg "$@"; GLES_ARCHIVE=$2; shift 2 ;;
        --shader-archive) need_arg "$@"; SHADER_ARCHIVE=$2; shift 2 ;;
        -h|--help) usage ;;
        *) die "unknown argument: $1" ;;
    esac
done

fail_check() {
    echo "::error::$*" >&2
    FAILURES+=("$*")
    STATUS=1
}

pass_check() {
    echo "  ok   $*"
    PASSED+=("$*")
}

warn_check() {
    echo "  warn $*" >&2
    WARNINGS+=("$*")
}

# --- Argument validation --------------------------------------------------------------------
[ -n "$APK" ] || die "--apk is required"
[ -n "$BUILD_DIR" ] || die "--build-dir is required"
[ -n "$BACKEND" ] || die "--backend is required"
[ -n "$VERSION_NAME" ] || die "--version-name is required"
[ -n "$VERSION_CODE" ] || die "--version-code is required"
[ -n "$COMMIT" ] || die "--commit is required"
[ -n "$REPORT" ] || die "--report is required"

case "$BACKEND" in
    VULKAN|GLES) ;;
    *) die "--backend must be VULKAN or GLES, got '$BACKEND'" ;;
esac
BACKEND_LOWER=$(printf '%s' "$BACKEND" | tr '[:upper:]' '[:lower:]')

case "$ABI" in
    arm64-v8a) ;;
    *) die "--abi must be arm64-v8a, got '$ABI'" ;;
esac
case "$ANDROID_API" in
    ''|*[!0-9]*|0) die "--android-api must be a positive integer, got '$ANDROID_API'" ;;
esac
[[ "$VERSION_CODE" =~ ^[1-9][0-9]*$ ]] \
    || die "--version-code must be a positive integer, got '$VERSION_CODE'"
[[ "$VERSION_NAME" =~ ^[0-9A-Za-z][0-9A-Za-z._+-]*$ ]] \
    || die "--version-name contains characters that are not valid in a version/tag, got '$VERSION_NAME'"
[[ "$COMMIT" =~ ^[0-9a-f]{40}$ ]] \
    || die "--commit must be a full 40-character lowercase Git SHA, got '$COMMIT'"

[ -f "$APK" ] || die "no APK at $APK"
[ -s "$APK" ] || die "the APK at $APK is empty"
[ -d "$BUILD_DIR" ] || die "no build directory at $BUILD_DIR"

# Report base path: <base>.json and <base>.txt.
case "$REPORT" in
    *.json) REPORT_BASE=${REPORT%.json} ;;
    *.txt) REPORT_BASE=${REPORT%.txt} ;;
    *) REPORT_BASE=$REPORT ;;
esac
REPORT_JSON="${REPORT_BASE}.json"
REPORT_TXT="${REPORT_BASE}.txt"
REPORT_DIR=$(dirname "$REPORT_JSON")
mkdir -p "$REPORT_DIR" 2>/dev/null || die "cannot create the report directory $REPORT_DIR"
[ -w "$REPORT_DIR" ] || die "the report directory $REPORT_DIR is not writable"
[ ! -d "$REPORT_JSON" ] || die "the report path $REPORT_JSON is a directory"

if [ -z "$REPOSITORY" ]; then
    REPOSITORY=$(git -C "$ROOT" config --get remote.origin.url 2>/dev/null || true)
fi
if [ -z "$BRANCH" ]; then
    BRANCH=$(git -C "$ROOT" rev-parse --abbrev-ref HEAD 2>/dev/null || true)
fi
# A remote URL can carry credentials; the report is uploaded as an artifact, so strip them.
REPOSITORY=$(printf '%s' "$REPOSITORY" | sed -E 's#(https?://)[^@/]+@#\1#')

# --- Tool discovery -------------------------------------------------------------------------
if [ -z "$AAPT" ]; then
    if [ -n "${ANDROID_HOME:-}" ]; then
        AAPT="${ANDROID_HOME}/build-tools/${BUILD_TOOLS_VERSION}/aapt"
    fi
fi
[ -n "$AAPT" ] && [ -x "$AAPT" ] || die "aapt not found; pass --aapt or set ANDROID_HOME with build-tools ${BUILD_TOOLS_VERSION}"

if [ -z "$READELF" ] || [ -z "$NM" ]; then
    TOOL_BIN=""
    if [ -n "$NDK_HOME" ] && [ -d "$NDK_HOME" ]; then
        TOOL_BIN=$(find "$NDK_HOME/toolchains/llvm/prebuilt" -maxdepth 2 -type d -name bin 2>/dev/null | head -1 || true)
    fi
    [ -z "$READELF" ] && READELF="${TOOL_BIN:+$TOOL_BIN/llvm-readelf}"
    [ -z "$NM" ] && NM="${TOOL_BIN:+$TOOL_BIN/llvm-nm}"
    [ -z "$STRINGS" ] && STRINGS="${TOOL_BIN:+$TOOL_BIN/llvm-strings}"
    if [ -z "$OBJCOPY" ] && [ -n "$READELF" ]; then
        candidate="${READELF%/*}/llvm-objcopy"
        [ -x "$candidate" ] && OBJCOPY="$candidate"
    fi
fi
[ -n "$READELF" ] && [ -x "$READELF" ] || die "llvm-readelf not found; pass --readelf or --ndk-home"
[ -n "$NM" ] && [ -x "$NM" ] || die "llvm-nm not found; pass --nm or --ndk-home"
if [ -z "$STRINGS" ] || [ ! -x "$STRINGS" ]; then
    STRINGS=$(command -v strings || true)
fi
[ -x "$THEMES_SCRIPT" ] || [ -f "$THEMES_SCRIPT" ] || die "theme verifier not found at $THEMES_SCRIPT"
[ -f "$LIBS_VERIFIER" ] || die "native-library verifier not found at $LIBS_VERIFIER"
[ -f "$GLES_VERIFIER" ] || die "GLES ELF verifier not found at $GLES_VERIFIER"

TMP=$(mktemp -d)
cleanup() {
    local status=$?
    rm -rf "$TMP"
    exit "$status"
}
trap cleanup EXIT

# --- Report writer --------------------------------------------------------------------------
LIB_NAMES=()
LIB_SHAS=()
LIB_ARCHS=()
LIB_BUILD_IDS=()
LIB_NEEDED=()

write_report() {
    local status=pass
    APK_SHA256="${APK_SHA256:-unknown}"
    [ "$STATUS" -eq 0 ] || status=fail
    {
        printf 'S\tstatus\t%s\n' "$status"
        printf 'S\trepository\t%s\n' "${REPOSITORY:-unknown}"
        printf 'S\tbranch\t%s\n' "${BRANCH:-unknown}"
        printf 'S\tcommit\t%s\n' "$COMMIT"
        printf 'S\tbackend\t%s\n' "$BACKEND"
        printf 'S\tabi\t%s\n' "$ABI"
        printf 'S\tandroid_api\t%s\n' "$ANDROID_API"
        printf 'S\tndk_version\t%s\n' "$(basename "${NDK_HOME:-unknown}")"
        printf 'S\tbuild_tools_version\t%s\n' "$BUILD_TOOLS_VERSION"
        printf 'S\tpackage\t%s\n' "$EXPECTED_PACKAGE"
        printf 'S\tversion_name\t%s\n' "$VERSION_NAME"
        printf 'S\tversion_code\t%s\n' "$VERSION_CODE"
        printf 'S\tapk\t%s\n' "$APK"
        printf 'S\tapk_sha256\t%s\n' "$APK_SHA256"
        printf 'S\ttimestamp\t%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
        printf 'S\tbuild_validation\t%s\n' "$([ -n "${BUILD_LIB:-}" ] && echo pass || echo not-run)"
        printf 'S\tstatic_apk_validation\t%s\n' "$([ "$STATUS" -eq 0 ] && echo pass || echo fail)"
        printf 'S\tphysical_device_tested\tfalse\n'
        local i
        for i in "${!LIB_NAMES[@]}"; do
            printf 'L\t%s\t%s\t%s\t%s\t%s\n' \
                "${LIB_NAMES[$i]}" "${LIB_SHAS[$i]}" "${LIB_ARCHS[$i]}" \
                "${LIB_BUILD_IDS[$i]}" "${LIB_NEEDED[$i]}"
        done
        local item
        for item in "${PASSED[@]}"; do printf 'P\t%s\n' "$item"; done
        for item in "${FAILURES[@]}"; do printf 'F\t%s\n' "$item"; done
        for item in "${WARNINGS[@]}"; do printf 'W\t%s\n' "$item"; done
    } > "$TMP/report.tsv"

    python3 - "$TMP/report.tsv" "$REPORT_JSON" <<'PY'
import json, sys

scalars, libraries, passed, failed, warnings = {}, [], [], [], []
with open(sys.argv[1], encoding="utf-8") as handle:
    for line in handle:
        line = line.rstrip("\n")
        if not line:
            continue
        kind, *rest = line.split("\t")
        if kind == "S":
            scalars[rest[0]] = rest[1]
        elif kind == "L":
            name, sha, arch, build_id, needed = rest
            libraries.append({
                "name": name,
                "sha256": sha,
                "architecture": arch,
                "elf_build_id": build_id,
                "needed": [item for item in needed.split(";") if item],
            })
        elif kind == "P":
            passed.append(rest[0])
        elif kind == "F":
            failed.append(rest[0])
        elif kind == "W":
            warnings.append(rest[0])

report = dict(scalars)
report["native_libraries"] = libraries
report["checks"] = {"passed": passed, "failed": failed, "warnings": warnings}
report["validation_scope"] = {
    "build_validation": scalars.get("build_validation") == "pass",
    "static_apk_validation": scalars.get("static_apk_validation") == "pass",
    "physical_device_tested": False,
    "note": "Static APK validation does not prove the game runs on a physical device.",
}
with open(sys.argv[2], "w", encoding="utf-8") as handle:
    json.dump(report, handle, indent=2, sort_keys=True)
    handle.write("\n")
PY

    {
        echo "Zero Hour Reforged Android APK validation (${BACKEND})"
        echo "======================================================"
        echo "Repository: ${REPOSITORY:-unknown}"
        echo "Branch: ${BRANCH:-unknown}"
        echo "Commit: ${COMMIT}"
        echo "Backend: ${BACKEND}"
        echo "ABI: ${ABI}"
        echo "Android API: ${ANDROID_API}"
        echo "NDK: ${NDK_HOME:-unknown}"
        echo "Build Tools: ${BUILD_TOOLS_VERSION}"
        echo "Package: ${EXPECTED_PACKAGE}"
        echo "Version name: ${VERSION_NAME}"
        echo "Version code: ${VERSION_CODE}"
        echo "APK SHA-256: ${APK_SHA256}"
        echo
        echo "Native libraries:"
        local i
        for i in "${!LIB_NAMES[@]}"; do
            echo "  ${LIB_NAMES[$i]}: sha256=${LIB_SHAS[$i]} arch=${LIB_ARCHS[$i]} build_id=${LIB_BUILD_IDS[$i]}"
            echo "    needed: ${LIB_NEEDED[$i]}"
        done
        echo
        echo "Passed checks (${#PASSED[@]}):"
        local item
        for item in "${PASSED[@]}"; do echo "  - ${item}"; done
        echo "Warnings (${#WARNINGS[@]}):"
        for item in "${WARNINGS[@]}"; do echo "  - ${item}"; done
        echo "Failed checks (${#FAILURES[@]}):"
        for item in "${FAILURES[@]}"; do echo "  - ${item}"; done
        echo
        echo "Validation scope:"
        echo "  - Build validation: ${BUILD_LIB:+performed}"
        echo "  - Static APK validation: $([ "$STATUS" -eq 0 ] && echo pass || echo fail)"
        echo "  - Physical-device runtime testing: NOT PERFORMED"
        echo
        echo "Status: $([ "$STATUS" -eq 0 ] && echo PASS || echo FAIL)"
    } > "$REPORT_TXT"
}

# From here on, a failure is collected and reported; write_report runs on exit through die/end.
APK_SHA256=$(sha256sum "$APK" | awk '{print $1}')

# --- 1. APK ZIP integrity and structure -----------------------------------------------------
if unzip -tq "$APK" >/dev/null 2>&1; then
    pass_check "APK ZIP integrity"
else
    die "APK ZIP integrity failed; the file is not a readable archive"
fi

entries=$(unzip -Z1 "$APK")
for required in AndroidManifest.xml classes.dex "lib/${ABI}/libgenerals.so" \
                "lib/${ABI}/libc++_shared.so" assets/renderer-identity.txt; do
    if grep -Fxq "$required" <<< "$entries"; then
        pass_check "APK carries ${required}"
    else
        fail_check "the APK is missing ${required}"
    fi
done

# Only the target ABI may be packaged.  Checked by directory, not by a library name.
mapfile -t abi_dirs < <(printf '%s\n' "$entries" | sed -n 's|^lib/\([^/]*\)/.*|\1|p' | sort -u)
for abi_dir in "${abi_dirs[@]}"; do
    if [ "$abi_dir" = "$ABI" ]; then
        pass_check "APK carries lib/${abi_dir}"
    else
        fail_check "the APK packages a foreign ABI: lib/${abi_dir}"
    fi
done

# --- 2. Manifest, package identity and permissions ------------------------------------------
if ! BADGING=$("$AAPT" dump badging "$APK" 2>&1); then
    die "aapt dump badging failed"
fi
printf '%s\n' "$BADGING" | grep -Fq "package: name='${EXPECTED_PACKAGE}'" \
    && pass_check "package identity ${EXPECTED_PACKAGE}" \
    || fail_check "the APK package is not ${EXPECTED_PACKAGE}"
printf '%s\n' "$BADGING" | grep -Fq "launchable-activity: name='${EXPECTED_PACKAGE}.SetupActivity'" \
    && pass_check "launcher activity SetupActivity" \
    || fail_check "the APK has no launchable SetupActivity"
printf '%s\n' "$BADGING" | grep -Fq "sdkVersion:'${ANDROID_API}'" \
    && pass_check "minSdk ${ANDROID_API}" \
    || fail_check "minSdk is not ${ANDROID_API}"
printf '%s\n' "$BADGING" | grep -Fq "targetSdkVersion:'${ANDROID_API}'" \
    && pass_check "targetSdk ${ANDROID_API}" \
    || fail_check "targetSdk is not ${ANDROID_API}"
printf '%s\n' "$BADGING" | grep -Fq "versionCode='${VERSION_CODE}' versionName='${VERSION_NAME}'" \
    && pass_check "version ${VERSION_NAME} (${VERSION_CODE})" \
    || fail_check "version metadata is not versionCode='${VERSION_CODE}' versionName='${VERSION_NAME}'"
if [ "$BACKEND" = "VULKAN" ]; then
    printf '%s\n' "$BADGING" | grep -Fq "android.hardware.vulkan.version" \
        && pass_check "Vulkan feature is declared" \
        || fail_check "the Vulkan APK does not declare android.hardware.vulkan.version"
fi

if ! XMLTREE=$("$AAPT" dump xmltree "$APK" AndroidManifest.xml 2>&1); then
    die "aapt dump xmltree failed"
fi
for component in SetupActivity NativeActivity CompatibilityActivity; do
    printf '%s\n' "$XMLTREE" | grep -Fq "$component" \
        && pass_check "manifest declares ${component}" \
        || fail_check "the manifest does not declare ${component}"
done
printf '%s\n' "$XMLTREE" | grep -Fq '":game"' \
    && pass_check "manifest declares the :game process" \
    || fail_check "the manifest does not declare the :game process"

if ! PERMISSIONS=$("$AAPT" dump permissions "$APK" 2>&1); then
    die "aapt dump permissions failed"
fi
printf '%s\n' "$PERMISSIONS" | grep -q "MANAGE_EXTERNAL_STORAGE" \
    && pass_check "MANAGE_EXTERNAL_STORAGE is declared" \
    || fail_check "the APK does not declare MANAGE_EXTERNAL_STORAGE"
if printf '%s\n' "$PERMISSIONS" | grep -qE "READ_EXTERNAL_STORAGE|WRITE_EXTERNAL_STORAGE"; then
    fail_check "the APK declares a legacy storage permission; minSdk ${ANDROID_API} needs only MANAGE_EXTERNAL_STORAGE"
else
    pass_check "no legacy storage permission is declared"
fi

# --- 3. Theme and resource contract ---------------------------------------------------------
if python3 "$THEMES_SCRIPT" --apk "$APK" --aapt "$AAPT" > "$TMP/themes.log" 2>&1; then
    pass_check "theme and manifest resource contract"
else
    cat "$TMP/themes.log" >&2 || true
    fail_check "the theme and manifest resource contract failed"
fi

# --- 4. Native libraries --------------------------------------------------------------------
mkdir -p "$TMP/lib"
if ! unzip -q "$APK" "lib/${ABI}/*.so" -d "$TMP" 2>/dev/null; then
    die "the APK has no lib/${ABI}/*.so to validate"
fi
mapfile -t APK_LIBS < <(find "$TMP/lib/${ABI}" -maxdepth 1 -type f -name '*.so' -print | sort)
[ "${#APK_LIBS[@]}" -gt 0 ] || die "no native libraries were extracted from the APK"

MAIN_LIB="$TMP/lib/${ABI}/libgenerals.so"
CXX_LIB="$TMP/lib/${ABI}/libc++_shared.so"
GPU_LIB="$TMP/lib/${ABI}/libgpuinfo.so"

declare -A NEEDED_BY=()
declare -A NEEDED_ANY=()
for lib in "${APK_LIBS[@]}"; do
    base=$(basename "$lib")
    header=$("$READELF" -h "$lib" 2>/dev/null || true)
    arch=$(sed -n 's/^[[:space:]]*Machine:[[:space:]]*//p' <<< "$header" | head -1)
    if grep -q 'Class:[[:space:]]*ELF64' <<< "$header" \
        && grep -q 'Machine:[[:space:]]*AArch64' <<< "$header" \
        && grep -q 'Type:[[:space:]]*DYN' <<< "$header"; then
        pass_check "${base} is an AArch64 ELF shared object"
    else
        fail_check "${base} is not an AArch64 ELF shared object (${arch:-unreadable})"
    fi
    needed=$("$READELF" -d "$lib" 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort -u)
    needed_join=$(printf '%s' "$needed" | tr '\n' ';' | sed 's/;$//')
    build_id=$("$READELF" -n "$lib" 2>/dev/null | sed -n 's/.*Build ID: //p' | head -1)
    LIB_NAMES+=("$base")
    LIB_SHAS+=("$(sha256sum "$lib" | awk '{print $1}')")
    LIB_ARCHS+=("${arch:-unknown}")
    LIB_BUILD_IDS+=("${build_id:-none}")
    LIB_NEEDED+=("$needed_join")
    NEEDED_BY["$base"]=$needed
    while IFS= read -r dep; do
        [ -n "$dep" ] && NEEDED_ANY["$dep"]=1
    done <<< "$needed"
done

ALLOWED_LIBS=" libgenerals.so libc++_shared.so libandroidx.graphics.path.so libgpuinfo.so "
for lib in "${APK_LIBS[@]}"; do
    base=$(basename "$lib")
    if [[ "$ALLOWED_LIBS" == *" ${base} "* ]] || [ -n "${NEEDED_ANY[$base]:-}" ]; then
        pass_check "packaged native library ${base} is expected"
    else
        fail_check "unexpected native library in the APK: ${base}"
    fi
done

if [ -f "$MAIN_LIB" ]; then
    pass_check "libgenerals.so is packaged"
else
    fail_check "libgenerals.so is missing from the APK"
fi
if [ -f "$CXX_LIB" ]; then
    pass_check "libc++_shared.so is packaged"
else
    fail_check "libc++_shared.so is missing from the APK"
fi

# Every non-platform dependency of the packaged engine must itself be packaged.
PLATFORM_LIBS=" libc.so libm.so libdl.so liblog.so libandroid.so libEGL.so libGLESv1_CM.so libGLESv2.so libGLESv3.so libvulkan.so libOpenSLES.so libaaudio.so libnativewindow.so libmediandk.so libjnigraphics.so libz.so libcamera2ndk.so libsync.so libhardware.so libstdc++.so "
if [ -f "$MAIN_LIB" ]; then
    while IFS= read -r dep; do
        [ -n "$dep" ] || continue
        [[ "$PLATFORM_LIBS" == *" ${dep} "* ]] && continue
        if [ -f "$TMP/lib/${ABI}/${dep}" ]; then
            pass_check "runtime dependency ${dep} is packaged"
        else
            fail_check "the APK is missing runtime dependency '${dep}' required by libgenerals.so"
        fi
    done < <("$READELF" -d "$MAIN_LIB" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p')
fi

# The zlib-symbol and DT_NEEDED gate, run on the packaged bytes.
if ANDROID_NDK_HOME="${NDK_HOME:-}" bash "$LIBS_VERIFIER" "$TMP/lib/${ABI}" > "$TMP/libs.log" 2>&1; then
    pass_check "verify-android-libs.sh (zlib internals, ABI, dependencies)"
else
    cat "$TMP/libs.log" >&2 || true
    fail_check "verify-android-libs.sh failed on the packaged libraries"
fi

# --- 5. Build identity: commit, renderer, ELF Build ID, SHA-256 -----------------------------
# The native identity is an explicit .zh_build section (or the exact zh-commit=/zh-renderer=
# strings if a toolchain stripped the section), never an incidental occurrence of the SHA.
verify_native_metadata() {
    local lib=$1 commit_line="" renderer_line="" section_dump
    if [ -n "$OBJCOPY" ]; then
        section_dump=$(mktemp)
        if "$OBJCOPY" --dump-section .zh_build="$section_dump" "$lib" >/dev/null 2>&1; then
            commit_line=$(tr '\0' '\n' < "$section_dump" | grep -m1 '^zh-commit=' || true)
            renderer_line=$(tr '\0' '\n' < "$section_dump" | grep -m1 '^zh-renderer=' || true)
        fi
        rm -f "$section_dump"
    fi
    if [ -z "$commit_line" ]; then
        commit_line=$("$READELF" -p .zh_build "$lib" 2>/dev/null | sed -n 's/.*\(zh-commit=[^.]*\).*/\1/p' | head -1)
        renderer_line=$("$READELF" -p .zh_build "$lib" 2>/dev/null | sed -n 's/.*\(zh-renderer=[^.]*\).*/\1/p' | head -1)
    fi
    [ "${commit_line#zh-commit=}" = "$COMMIT" ] || [ "${commit_line#zh-commit=}" = "${COMMIT,,}" ] \
        && pass_check "$(basename "$lib") carries explicit zh-commit metadata" \
        || fail_check "$(basename "$lib") does not carry zh-commit=${COMMIT} (found '${commit_line:-none}')"
    [ "${renderer_line#zh-renderer=}" = "$BACKEND" ] || [ "${renderer_line#zh-renderer=}" = "${BACKEND,,}" ] \
        && pass_check "$(basename "$lib") carries explicit zh-renderer=${BACKEND} metadata" \
        || fail_check "$(basename "$lib") does not carry zh-renderer=${BACKEND} (found '${renderer_line:-none}')"
}

IDENTITY_FILE="$TMP/identity.txt"
if unzip -p "$APK" assets/renderer-identity.txt > "$IDENTITY_FILE" 2>/dev/null; then
    pass_check "renderer identity asset is present"
else
    fail_check "the APK has no assets/renderer-identity.txt"
    : > "$IDENTITY_FILE"
fi

identity_value() {
    sed -n "s/^$1=//p" "$IDENTITY_FILE" | head -1
}

[ "$(identity_value backend)" = "$BACKEND_LOWER" ] \
    && pass_check "identity names backend ${BACKEND_LOWER}" \
    || fail_check "identity names backend '$(identity_value backend)', not ${BACKEND_LOWER}"
[ "$(identity_value commit)" = "$COMMIT" ] \
    && pass_check "identity names source commit ${COMMIT}" \
    || fail_check "identity names commit '$(identity_value commit)', not ${COMMIT}"

BUILD_LIB=$(find "$BUILD_DIR" -type f -name 'libgenerals.so' -not -path '*/_deps/*' -print -quit 2>/dev/null || true)
if [ -n "$BUILD_LIB" ] && [ -s "$BUILD_LIB" ]; then
    BUILD_SHA=$(sha256sum "$BUILD_LIB" | awk '{print $1}')
    BUILD_ID=$("$READELF" -n "$BUILD_LIB" 2>/dev/null | sed -n 's/.*Build ID: //p' | head -1)
    [ "$(identity_value build_sha256)" = "$BUILD_SHA" ] \
        && pass_check "build_sha256 matches the built libgenerals.so" \
        || fail_check "identity build_sha256 does not match ${BUILD_LIB}"
    [ -n "$BUILD_ID" ] && pass_check "built libgenerals.so has an ELF Build ID (${BUILD_ID})" \
        || fail_check "built libgenerals.so has no ELF Build ID"
    [ "$(identity_value elf_build_id)" = "$BUILD_ID" ] \
        && pass_check "identity elf_build_id matches the built library" \
        || fail_check "identity elf_build_id does not match the built library"
    verify_native_metadata "$BUILD_LIB" || true
else
    fail_check "no libgenerals.so in ${BUILD_DIR}; the packaged library cannot be tied to this build"
fi

if [ -f "$MAIN_LIB" ]; then
    PACKAGED_SHA=$(sha256sum "$MAIN_LIB" | awk '{print $1}')
    PACKAGED_ID=$("$READELF" -n "$MAIN_LIB" 2>/dev/null | sed -n 's/.*Build ID: //p' | head -1)
    [ "$(identity_value packaged_sha256)" = "$PACKAGED_SHA" ] \
        && pass_check "packaged_sha256 matches the packaged libgenerals.so" \
        || fail_check "identity packaged_sha256 does not match the packaged libgenerals.so"
    [ "$(identity_value elf_build_id)" = "$PACKAGED_ID" ] \
        && pass_check "packaged ELF Build ID matches the identity asset (${PACKAGED_ID})" \
        || fail_check "packaged ELF Build ID does not match the identity asset"
    if [ -n "${BUILD_ID:-}" ]; then
        [ "$PACKAGED_ID" = "$BUILD_ID" ] \
            && pass_check "packaged ELF Build ID matches the built library" \
            || fail_check "packaged ELF Build ID does not match the built library"
    fi
    verify_native_metadata "$MAIN_LIB" || true
fi

# --- 6. Backend-specific checks -------------------------------------------------------------
if [ "$BACKEND" = "VULKAN" ]; then
    if [ -f "$GPU_LIB" ] && [ -s "$GPU_LIB" ]; then
        pass_check "Vulkan APK carries libgpuinfo.so"
    else
        fail_check "the Vulkan APK does not carry lib/${ABI}/libgpuinfo.so"
    fi
    if [ -f "$GPU_LIB" ]; then
        GPU_HEADER=$("$READELF" -h "$GPU_LIB" 2>/dev/null || true)
        grep -q 'Machine:.*AArch64' <<< "$GPU_HEADER" \
            && pass_check "libgpuinfo.so is AArch64" \
            || fail_check "libgpuinfo.so is not an AArch64 ELF"
        GPU_SYMBOLS=$("$NM" -D --defined-only "$GPU_LIB" 2>/dev/null | awk 'NF { print $NF }' || true)
        grep -qx 'Java_com_ports_zerohourreforged_NativeVulkanProbe_nativeEnumerate' <<< "$GPU_SYMBOLS" \
            && pass_check "libgpuinfo.so exports NativeVulkanProbe.nativeEnumerate" \
            || fail_check "libgpuinfo.so does not export NativeVulkanProbe.nativeEnumerate"
        GPU_DYNAMIC=$("$READELF" -d "$GPU_LIB" 2>/dev/null || true)
        grep -q 'Shared library: \[libvulkan.so\]' <<< "$GPU_DYNAMIC" \
            && pass_check "libgpuinfo.so links libvulkan.so" \
            || fail_check "libgpuinfo.so is not linked against libvulkan.so"
        if grep -q 'Shared library: \[libgenerals.so\]' <<< "$GPU_DYNAMIC"; then
            fail_check "libgpuinfo.so depends on libgenerals.so; the probe must stay independent"
        else
            pass_check "libgpuinfo.so does not depend on libgenerals.so"
        fi
    fi
else
    if [ -e "$GPU_LIB" ]; then
        fail_check "the GLES APK carries libgpuinfo.so; a GLES package must not depend on libvulkan.so"
    else
        pass_check "the GLES APK does not carry libgpuinfo.so"
    fi

    # Reject a Vulkan/DXVK/ANGLE dependency in every packaged library.
    for lib in "${APK_LIBS[@]}"; do
        base=$(basename "$lib")
        while IFS= read -r dep; do
            [ -n "$dep" ] || continue
            if [[ "$dep" =~ libvulkan|libdxvk|libd3d[0-9]|angle|adrenotools ]]; then
                fail_check "${base} needs a Vulkan/DXVK/ANGLE library: ${dep}"
            fi
        done <<< "${NEEDED_BY[$base]:-}"
    done

    [ -n "$GLES_ARCHIVE" ] || GLES_ARCHIVE=$(find "$BUILD_DIR" -type f -name 'libgles_backend.a' -print -quit 2>/dev/null || true)
    [ -n "$SHADER_ARCHIVE" ] || SHADER_ARCHIVE=$(find "$BUILD_DIR" -type f -name 'libsdl3shadercompile.a' -print -quit 2>/dev/null || true)
    if [ -n "$BUILD_LIB" ] && [ -f "$BUILD_LIB" ]; then
        if ANDROID_NDK_HOME="${NDK_HOME:-}" bash "$GLES_VERIFIER" "$BUILD_LIB" "$APK" "$GLES_ARCHIVE" "$SHADER_ARCHIVE" \
            > "$TMP/gles.log" 2>&1; then
            pass_check "android-verify-gles-elf.sh (build output and packaged APK)"
        else
            cat "$TMP/gles.log" >&2 || true
            fail_check "android-verify-gles-elf.sh failed"
        fi
    else
        fail_check "the GLES build output is missing, so renderer isolation cannot be verified"
    fi
fi

# --- 7. Report ------------------------------------------------------------------------------
write_report
cat "$REPORT_TXT"
echo "JSON report: ${REPORT_JSON}"

if [ "$STATUS" -ne 0 ]; then
    echo "::error::APK validation failed (${#FAILURES[@]} check(s))" >&2
    exit 1
fi
echo "APK validation passed (${#PASSED[@]} checks)"
