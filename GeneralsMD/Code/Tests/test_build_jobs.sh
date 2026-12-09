#!/usr/bin/env bash
# Host tests for the CI adaptive-parallelism calculation (Tools/build-jobs.sh).
#
# The arithmetic is pure, so these run anywhere a shell does: no compiler, no NDK and no device.
# The override path is exercised through zh_ci_build_jobs so its validation and cap are real.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
# shellcheck source=../Tools/build-jobs.sh
. "$ROOT/GeneralsMD/Code/Tools/build-jobs.sh"

failures=0
fail() {
    echo "FAIL: $*" >&2
    failures=$((failures + 1))
}

expect() {
    local expected=$1 actual=$2 label=$3
    if [ "$actual" = "$expected" ]; then
        echo "  ok   ${label}: ${actual}"
    else
        fail "${label}: expected '${expected}', got '${actual}'"
    fi
}

expect_override() {
    local override=$1 expected=$2 label=$3 actual status
    actual=$(ZH_BUILD_JOBS="$override" zh_ci_build_jobs 2>/dev/null)
    status=$?
    if [ "$status" -eq 0 ]; then
        expect "$expected" "$actual" "$label"
    else
        fail "${label}: expected success with '${expected}', got status ${status}"
    fi
}

expect_rejected() {
    local override=$1 label=$2 actual status
    actual=$(ZH_BUILD_JOBS="$override" zh_ci_build_jobs 2>/dev/null)
    status=$?
    if [ "$status" -eq 0 ]; then
        fail "${label}: expected rejection, got '${actual}'"
    else
        echo "  ok   ${label}: rejected (status ${status})"
    fi
}

echo "== Pure job-count calculation"
# One CPU, plenty of memory: the CPU count is the limit.
expect 1 "$(zh_compute_build_jobs 1 17179869184 16)" "one CPU"
# Several CPUs with 16 GiB: (16 - 2) / 2 = 7 workers, fewer than 8 CPUs.
expect 7 "$(zh_compute_build_jobs 8 16777216 16)" "multiple CPUs"
# Low memory (3 GiB) leaves one worker after the 2 GiB reserve.
expect 1 "$(zh_compute_build_jobs 8 3145728 16)" "low memory"
# High memory (64 GiB) would allow 31, but the cap wins.
expect 16 "$(zh_compute_build_jobs 32 67108864 16)" "high memory is capped"
# Missing memory information falls back to two workers, never more than the CPU count.
expect 2 "$(zh_compute_build_jobs 8 '' 16)" "missing memory"
expect 1 "$(zh_compute_build_jobs 1 '' 16)" "missing memory, one CPU"
# A zero/negative cap is invalid input; the calculation falls back to the documented default cap.
expect 7 "$(zh_compute_build_jobs 8 16777216 0)" "invalid cap falls back to the default"
# Garbage CPU count does not produce an empty result.
expect 2 "$(zh_compute_build_jobs '' 16777216 16)" "missing CPU count"

echo "== cgroup memory parsing"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
printf 'max\n' > "$TMP/v2-unlimited"
printf '9223372036854771712\n' > "$TMP/v1-unlimited"
printf '4294967296\n' > "$TMP/four-gib"
printf '0\n' > "$TMP/zero"
if zh_memory_file_kib "$TMP/v2-unlimited" >/dev/null 2>&1; then fail "cgroup v2 'max' was treated as a limit"; else echo "  ok   cgroup v2 'max' is not a limit"; fi
if zh_memory_file_kib "$TMP/v1-unlimited" >/dev/null 2>&1; then fail "cgroup v1 unlimited sentinel was treated as a limit"; else echo "  ok   cgroup v1 unlimited sentinel is not a limit"; fi
if zh_memory_file_kib "$TMP/zero" >/dev/null 2>&1; then fail "a zero cgroup limit was accepted"; else echo "  ok   a zero cgroup limit is rejected"; fi
if zh_memory_file_kib "$TMP/missing" >/dev/null 2>&1; then fail "a missing cgroup file was accepted"; else echo "  ok   a missing cgroup file is rejected"; fi
expect 4194304 "$(zh_memory_file_kib "$TMP/four-gib")" "4 GiB cgroup limit"

echo "== ZH_BUILD_JOBS override"
expect_override 3 3 "valid override"
expect_override 001 1 "leading zeroes are normalized"
expect_override 100 16 "excessive override is capped"
ZH_BUILD_JOBS_MAX=4 expect_override 10 4 "configurable maximum"
unset ZH_BUILD_JOBS_MAX
expect_rejected abc "malformed override"
expect_rejected 0 "zero override"
expect_rejected -2 "negative override"
expect_rejected '' "empty override"
expect_rejected '4 4' "override with a space"

echo "== Existing POSIX contract still resolves"
expect 4 "$(zh_resolve_build_jobs 4)" "explicit integer"
expect 2 "$(zh_resolve_build_jobs 2)" "explicit two"

echo "== Logging"
LOG=$(ZH_BUILD_JOBS=auto zh_ci_build_jobs 2>&1 >/dev/null)
for field in cpus memory_kib source max jobs; do
    if grep -q "${field}=" <<< "$LOG"; then echo "  ok   log names ${field}"; else fail "log does not name ${field}"; fi
done
if grep -q 'override=' <<< "$LOG"; then echo "  ok   log names override"; else fail "log does not name override"; fi

echo
if [ "$failures" -ne 0 ]; then
    echo "build-jobs tests FAILED (${failures})" >&2
    exit 1
fi
echo "build-jobs tests OK"
