#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
# Run every GLES host test.  This is the CI entry point: a new run_gles_*_test.sh is picked up
# without editing the workflow, and a missing shader tool is a failure rather than a skip.
set -uo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
LOG_DIR=${ZH_GLES_LOG_DIR:-}
[ -n "$LOG_DIR" ] && mkdir -p "$LOG_DIR"

fail()
{
        echo "FAIL $1" >&2
        exit 1
}

command -v glslangValidator >/dev/null 2>&1 \
        || fail "glslangValidator is not installed; shader language validation may not be skipped"
command -v spirv-cross >/dev/null 2>&1 \
        || fail "spirv-cross is not installed; GLSL ES translation validation may not be skipped"

mapfile -t tests < <(find "$HERE" -maxdepth 1 -type f -name 'run_gles_*_test.sh' -print | LC_ALL=C sort)
[ "${#tests[@]}" -ge 20 ] || fail "only ${#tests[@]} GLES test scripts found; expected the complete suite"

failures=0
for test_script in "${tests[@]}"; do
        name=$(basename "$test_script")
        echo "===== $name ====="
        if [ -n "$LOG_DIR" ]; then
                if ! bash "$test_script" 2>&1 | tee "$LOG_DIR/${name%.sh}.log"; then
                        echo "FAIL $name" >&2
                        failures=$((failures + 1))
                fi
        else
                if ! bash "$test_script"; then
                        echo "FAIL $name" >&2
                        failures=$((failures + 1))
                fi
        fi
done

if [ "$failures" -ne 0 ]; then
        echo "FAIL $failures of ${#tests[@]} GLES test scripts failed" >&2
        exit 1
fi
echo "OK all ${#tests[@]} GLES test scripts passed"
