#!/usr/bin/env bash
# Negative and positive tests for Tools/validate-android-apk.sh.
#
# The host has no Android SDK or NDK, so a synthetic APK (Tests/android_apk_fixture.py) and stub
# aapt/readelf/nm tools provide controlled inputs.  The validator's argument handling, ZIP and
# manifest checks, identity checks and renderer-specific checks are the real code under test; the
# stubs only stand in for the platform tools that are not installable here.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
VALIDATOR="$ROOT/GeneralsMD/Code/Tools/validate-android-apk.sh"
FIXTURE="$HERE/android_apk_fixture.py"
COMMIT="0123456789abcdef0123456789abcdef01234567"

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
BIN="$TMP/bin"
mkdir -p "$BIN"

cat > "$BIN/readelf" <<'STUB'
#!/usr/bin/env bash
set -u
field() { grep -m1 "^$1=" "$2" 2>/dev/null | cut -d= -f2-; }
case "${1:-}" in
  -h)
    f=$2
    echo "Class: $(field CLASS "$f")"
    echo "Machine: $(field MACHINE "$f")"
    echo "Type: $(field TYPE "$f")"
    ;;
  -d)
    f=$2
    IFS=, read -ra deps <<< "$(field NEEDED "$f")"
    for dep in "${deps[@]:-}"; do
      [ -n "$dep" ] && echo " 0x0 (NEEDED) Shared library: [$dep]"
    done
    ;;
  -n) f=$2; echo "Build ID: $(field BUILDID "$f")" ;;
  -S) f=$2; grep -q '^SECTION=\.zh_build' "$f" && echo " .zh_build" ;;
  -p)
    f=$3
    if grep -q '^SECTION=\.zh_build' "$f"; then
      echo "String dump of section '.zh_build':"
      echo "  [ 0] zh-build-metadata"
      echo "  [ 1] zh-commit=$(field ZH_COMMIT "$f")"
      echo "  [ 2] zh-renderer=$(field ZH_RENDERER "$f")"
    fi
    ;;
esac
STUB

cat > "$BIN/nm" <<'STUB'
#!/usr/bin/env bash
set -u
field() { grep -m1 "^$1=" "$2" 2>/dev/null | cut -d= -f2-; }
file=""
for arg in "$@"; do
  case "$arg" in -*) ;; *) file=$arg ;; esac
done
IFS=, read -ra symbols <<< "$(field SYMBOLS "$file")"
for symbol in "${symbols[@]:-}"; do
  [ -n "$symbol" ] && echo "0000 T $symbol"
done
STUB

cat > "$BIN/strings" <<'STUB'
#!/usr/bin/env bash
set -u
field() { grep -m1 "^$1=" "$2" 2>/dev/null | cut -d= -f2-; }
echo "zh-commit=$(field ZH_COMMIT "$1")"
echo "zh-renderer=$(field ZH_RENDERER "$1")"
STUB

cat > "$BIN/aapt" <<'STUB'
#!/usr/bin/env bash
set -u
case "${2:-}" in
  badging) cat "$3.badging" ;;
  permissions) cat "$3.permissions" ;;
  xmltree) cat "$3.xmltree" ;;
  *) exit 1 ;;
esac
STUB

printf 'import sys\nsys.exit(0)\n' > "$TMP/themes-ok.py"
printf '#!/usr/bin/env bash\nexit 0\n' > "$TMP/libs-ok.sh"
printf '#!/usr/bin/env bash\nexit 0\n' > "$TMP/gles-ok.sh"
chmod +x "$BIN/readelf" "$BIN/nm" "$BIN/strings" "$BIN/aapt" "$TMP/libs-ok.sh" "$TMP/gles-ok.sh"

failures=0
fail() {
    echo "FAIL: $*" >&2
    failures=$((failures + 1))
}

make_fixture() {
    local dir=$1 backend=$2
    shift 2
    rm -rf "$dir"
    mkdir -p "$dir"
    env "$@" python3 "$FIXTURE" "$dir" "$backend" "$COMMIT"
}

run_validate() {
    local dir=$1 backend=$2
    "$VALIDATOR" \
        --apk "$dir/apk/ZeroHourReforged.apk" \
        --build-dir "$dir/build" \
        --backend "$backend" \
        --abi arm64-v8a \
        --android-api 34 \
        --build-tools-version 34.0.0 \
        --version-name 1.0 \
        --version-code 1 \
        --commit "$COMMIT" \
        --branch test \
        --repository test/repo \
        --aapt "$BIN/aapt" \
        --readelf "$BIN/readelf" \
        --nm "$BIN/nm" \
        --strings "$BIN/strings" \
        --themes-script "$TMP/themes-ok.py" \
        --libs-verifier "$TMP/libs-ok.sh" \
        --gles-verifier "$TMP/gles-ok.sh" \
        --report "$dir/report" > "$dir/validate.log" 2>&1
}

expect_result() {
    local name=$1 expected=$2 dir=$3 backend=$4 status=0
    run_validate "$dir" "$backend" || status=$?
    if [ "$status" -eq "$expected" ]; then
        echo "  ok   ${name} (status ${status})"
    else
        fail "${name}: expected status ${expected}, got ${status}"
        sed 's/^/       /' "$dir/validate.log" >&2 || true
    fi
}

expect_report_status() {
    local name=$1 report=$2 expected=$3
    if python3 - "$report" "$expected" <<'PY'
import json, sys
with open(sys.argv[1], encoding="utf-8") as handle:
    report = json.load(handle)
if report.get("status") != sys.argv[2]:
    raise SystemExit("status is %r" % report.get("status"))
if report.get("validation_scope", {}).get("physical_device_tested") is not False:
    raise SystemExit("physical_device_tested is not false")
PY
    then
        echo "  ok   ${name} report"
    else
        fail "${name} report has the wrong status or claims device testing"
    fi
}

echo "== Baseline fixtures"
make_fixture "$TMP/vk" VULKAN
expect_result "Vulkan baseline" 0 "$TMP/vk" VULKAN
expect_report_status "Vulkan baseline" "$TMP/vk/report.json" pass

make_fixture "$TMP/gles" GLES
expect_result "GLES baseline" 0 "$TMP/gles" GLES
expect_report_status "GLES baseline" "$TMP/gles/report.json" pass

# Incidental strings are not build identity: without the explicit .zh_build section the
# validator must reject the APK even when the right bytes appear somewhere in the file.
make_fixture "$TMP/no-section" VULKAN MUT_MISSING_SECTION=1
expect_result "incidental metadata strings are rejected" 1 "$TMP/no-section" VULKAN

echo "== Negative fixtures"
mkdir -p "$TMP/missing-apk/apk" "$TMP/missing-apk/build"
expect_result "missing APK" 1 "$TMP/missing-apk" VULKAN

mkdir -p "$TMP/invalid-apk/apk" "$TMP/invalid-apk/build"
printf 'not a zip\n' > "$TMP/invalid-apk/apk/ZeroHourReforged.apk"
expect_result "invalid APK" 1 "$TMP/invalid-apk" VULKAN

make_fixture "$TMP/corrupt" VULKAN
python3 - "$TMP/corrupt/apk/ZeroHourReforged.apk" <<'PY'
import sys
path = sys.argv[1]
data = open(path, "rb").read()
open(path, "wb").write(data[: len(data) // 2])
PY
expect_result "corrupted ZIP" 1 "$TMP/corrupt" VULKAN

make_fixture "$TMP/wrong-abi" VULKAN MUT_WRONG_ABI=1
expect_result "wrong ABI" 1 "$TMP/wrong-abi" VULKAN

make_fixture "$TMP/missing-main" VULKAN MUT_MISSING_MAIN=1
expect_result "missing libgenerals.so" 1 "$TMP/missing-main" VULKAN

make_fixture "$TMP/missing-probe" VULKAN MUT_MISSING_PROBE=1
expect_result "missing Vulkan probe" 1 "$TMP/missing-probe" VULKAN

make_fixture "$TMP/missing-jni" VULKAN MUT_MISSING_JNI=1
expect_result "missing JNI export" 1 "$TMP/missing-jni" VULKAN

make_fixture "$TMP/gles-vulkan" GLES MUT_GLES_VULKAN_DEP=1
expect_result "Vulkan dependency in GLES" 1 "$TMP/gles-vulkan" GLES

make_fixture "$TMP/gles-dxvk" GLES MUT_GLES_DXVK_DEP=1
expect_result "DXVK dependency in GLES" 1 "$TMP/gles-dxvk" GLES

make_fixture "$TMP/wrong-identity" VULKAN MUT_WRONG_IDENTITY_BACKEND=1
expect_result "wrong renderer identity" 1 "$TMP/wrong-identity" VULKAN

make_fixture "$TMP/wrong-commit" VULKAN MUT_WRONG_NATIVE_COMMIT=1
expect_result "wrong commit metadata" 1 "$TMP/wrong-commit" VULKAN

make_fixture "$TMP/no-launchable" VULKAN MUT_MISSING_LAUNCHABLE=1
expect_result "missing launchable activity" 1 "$TMP/no-launchable" VULKAN

make_fixture "$TMP/no-component" VULKAN MUT_MISSING_COMPONENT=1
expect_result "missing manifest component" 1 "$TMP/no-component" VULKAN

make_fixture "$TMP/no-identity" VULKAN MUT_MISSING_IDENTITY=1
expect_result "missing identity asset" 1 "$TMP/no-identity" VULKAN

make_fixture "$TMP/wrong-version" VULKAN MUT_WRONG_VERSION=1
expect_result "wrong version metadata" 1 "$TMP/wrong-version" VULKAN

# A failed validation must leave a machine-readable failure, not a fabricated pass.
expect_report_status "negative report" "$TMP/wrong-version/report.json" fail

echo "== CLI validation"
cli_status() {
    local status=0
    "$@" > "$TMP/cli.log" 2>&1 || status=$?
    printf '%s' "$status"
}
BASE_ARGS=(--apk "$TMP/vk/apk/ZeroHourReforged.apk" --build-dir "$TMP/vk/build"
    --backend VULKAN --version-name 1.0 --version-code 1 --commit "$COMMIT"
    --aapt "$BIN/aapt" --readelf "$BIN/readelf" --nm "$BIN/nm" --strings "$BIN/strings"
    --themes-script "$TMP/themes-ok.py" --libs-verifier "$TMP/libs-ok.sh"
    --gles-verifier "$TMP/gles-ok.sh" --report "$TMP/cli-report")

if [ "$(cli_status "$VALIDATOR" "${BASE_ARGS[@]}" --backend SIDEWAYS)" -ne 0 ]; then
    echo "  ok   invalid backend is rejected"
else
    fail "invalid backend was accepted"
fi
NO_APK=(--build-dir "$TMP/vk/build" --backend VULKAN --version-name 1.0 --version-code 1
    --commit "$COMMIT" --aapt "$BIN/aapt" --readelf "$BIN/readelf" --nm "$BIN/nm"
    --strings "$BIN/strings" --themes-script "$TMP/themes-ok.py"
    --libs-verifier "$TMP/libs-ok.sh" --gles-verifier "$TMP/gles-ok.sh" --report "$TMP/cli-report")
if [ "$(cli_status "$VALIDATOR" "${NO_APK[@]}")" -ne 0 ]; then
    echo "  ok   missing --apk is rejected"
else
    fail "a missing --apk was accepted"
fi
if [ "$(cli_status "$VALIDATOR" "${BASE_ARGS[@]}" --version-code 0)" -ne 0 ]; then
    echo "  ok   zero version code is rejected"
else
    fail "version code 0 was accepted"
fi
if [ "$(cli_status "$VALIDATOR" "${BASE_ARGS[@]}" --commit deadbeef)" -ne 0 ]; then
    echo "  ok   short commit is rejected"
else
    fail "a short commit was accepted"
fi

echo
if [ "$failures" -ne 0 ]; then
    echo "APK validator tests FAILED (${failures})" >&2
    exit 1
fi
echo "APK validator tests OK"
