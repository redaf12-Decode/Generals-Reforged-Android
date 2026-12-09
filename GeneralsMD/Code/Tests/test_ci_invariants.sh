#!/usr/bin/env bash
# Static audit of the Android CI invariants that the task must not regress.
#
# This is not a substitute for a real build: it proves that the workflow still separates the
# renderers, compiles rather than restoring a binary, verifies the source commit, gates the
# release on validation and keeps the mandatory host checks.  It runs in the host-tests job so a
# later YAML edit cannot silently drop one of them.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
WORKFLOW="$ROOT/.github/workflows/build-android.yml"
ACTION="$ROOT/.github/actions/prepare-android-build/action.yml"
PACKAGES="$ROOT/GeneralsMD/Code/Tools/android-packages.sh"
VALIDATOR="$ROOT/GeneralsMD/Code/Tools/validate-android-apk.sh"
RELEASE_VERIFIER="$ROOT/GeneralsMD/Code/Tools/verify-release-artifacts.py"
CMAKE="$ROOT/GeneralsMD/Code/CMakeLists.txt"
MAIN="$ROOT/GeneralsMD/Code/Main/AndroidMain.cpp"

failures=0
fail() {
    echo "FAIL: $*" >&2
    failures=$((failures + 1))
}
need() {
    local file=$1 needle=$2 label=$3
    if grep -Fq -- "$needle" "$file"; then
        echo "  ok   ${label}"
    else
        fail "${label}"
    fi
}
forbid() {
    local file=$1 needle=$2 label=$3
    if grep -Fq -- "$needle" "$file"; then
        fail "${label}"
    else
        echo "  ok   ${label}"
    fi
}

for file in "$WORKFLOW" "$ACTION" "$PACKAGES" "$VALIDATOR" "$RELEASE_VERIFIER" "$CMAKE" "$MAIN"; do
    [ -f "$file" ] || { echo "missing source: $file" >&2; exit 2; }
done

echo "== Workflow structure"
python3 - "$WORKFLOW" <<'PY'
import sys
import yaml

with open(sys.argv[1], encoding="utf-8") as handle:
    workflow = yaml.safe_load(handle)

problems = []

def check(condition, message):
    if not condition:
        problems.append(message)

# PyYAML resolves the YAML 1.1 boolean `on` to True, so the key is True, not "on".
triggers = workflow.get("on")
if triggers is None:
    triggers = workflow.get(True) or {}

def builds_every_branch(value):
    if not isinstance(value, dict):
        return True
    branches = value.get("branches")
    if branches is None:
        return True
    if isinstance(branches, str):
        branches = [branches]
    return "**" in branches

check(builds_every_branch(triggers.get("push")), "push is limited to a fixed branch list")
check(builds_every_branch(triggers.get("pull_request")),
      "pull_request is limited to a fixed branch list")

check(workflow.get("concurrency", {}).get("group") == "${{ github.workflow }}-${{ github.ref }}",
      "concurrency group is not workflow + ref")
check(workflow.get("permissions", {}).get("contents") == "read",
      "top-level permissions are not least-privilege contents: read")

jobs = workflow.get("jobs", {})
build = jobs.get("build", {})
release = jobs.get("release", {})
setup = jobs.get("setup", {})
summary = jobs.get("summary", {})

check("setup" in build.get("needs", []), "build does not depend on setup")
check("setup" in release.get("needs", []) and "build" in release.get("needs", []),
      "release does not depend on setup and build")
check("publish_release == 'true'" in str(release.get("if", "")),
      "release is not gated on an explicit publish_release input")
check(release.get("permissions", {}).get("contents") == "write",
      "release does not request contents: write")
check("write" not in str(build.get("permissions", {})), "build job has write permissions")

build_env = build.get("env", {})
check("build-android-gles" in str(build_env.get("BUILD_DIR", "")), "GLES build directory is not separate")
check("build-android" in str(build_env.get("BUILD_DIR", "")), "Vulkan build directory is not named")
check("needs.setup.outputs.source_commit" in str(build_env.get("ZH_SOURCE_COMMIT", "")),
      "build does not take the source commit from setup")

# An input interpolated into a shell script is an injection vector; inputs must arrive through env.
for job_name, job in jobs.items():
    for step in job.get("steps", []):
        run = step.get("run", "")
        if isinstance(run, str) and "${{ github.event.inputs" in run:
            problems.append(f"{job_name}: a run block interpolates github.event.inputs directly")

release_run = " ".join(step.get("run", "") for step in release.get("steps", []) if isinstance(step.get("run", ""), str))
check("verify-release-artifacts.py" in release_run, "release does not verify the validation report")
check("--target \"${SOURCE_COMMIT}\"" in release_run, "release does not target the validated commit")

step_names = [step.get("name", "") for step in build.get("steps", [])]
for required in ("Validate ${{ matrix.backend }} APK", "Verify offline dependency resolution and Kotlin compilation"):
    check(any(required in name for name in step_names), f"build job is missing the step: {required}")

retention = {}
for step in build.get("steps", []):
    with_block = step.get("with", {}) or {}
    name = with_block.get("name", "")
    if name:
        retention[name] = with_block.get("retention-days")
for name, days in retention.items():
    if "-arm64-v8a" in name or "validation-report" in name or "unstripped" in name:
        check(days == 7, f"{name} retention is {days}, expected 7")
    elif "logs" in name:
        check(days == 5, f"{name} retention is {days}, expected 5")

host_steps = [step.get("name", "") for step in jobs.get("host-tests", {}).get("steps", [])]
for required in ("GLES host suite", "Android storage", "Vulkan probe", "adaptive parallelism tests",
                 "APK validator tests", "CI invariants"):
    check(any(required in name for name in host_steps), f"host-tests is missing: {required}")

check("always()" in str(summary.get("if", "")), "summary is not an always() job")

if problems:
    for problem in problems:
        print("FAIL:", problem, file=sys.stderr)
    raise SystemExit(1)
print("  ok   workflow structure, permissions, release gate and host checks")
PY
if [ "$?" -ne 0 ]; then
    failures=$((failures + 1))
fi

echo "== Workflow security"
python3 - "$ROOT/.github/workflows" <<'PY'
import glob
import os
import sys

import yaml

problems = []
for name in ("build-android.yml", "warm-build-cache.yml", "android-test-build.yml", "android-ci.yml"):
    path = os.path.join(sys.argv[1], name)
    with open(path, encoding="utf-8") as handle:
        workflow = yaml.safe_load(handle)
    name = os.path.basename(path)
    triggers = workflow.get("on")
    if triggers is None:
        triggers = workflow.get(True) or {}
    if "pull_request_target" in triggers:
        problems.append(f"{name}: uses pull_request_target")
    for job_name, job in (workflow.get("jobs") or {}).items():
        for step in job.get("steps") or []:
            if str(step.get("uses", "")).startswith("actions/checkout@"):
                with_block = step.get("with") or {}
                if with_block.get("persist-credentials") is not False:
                    problems.append(f"{name}:{job_name}: checkout persists credentials")
                # A pinned ref would build a branch other than the one that triggered the run.
                if with_block.get("ref"):
                    problems.append(f"{name}:{job_name}: checkout pins a ref")
            run = step.get("run", "")
            if not isinstance(run, str):
                continue
            for marker in ("${{ github.event.inputs", "${{ github.head_ref", "${{ github.event.pull_request"):
                if marker in run:
                    problems.append(f"{name}:{job_name}: run block interpolates {marker}")
if problems:
    for problem in problems:
        print("FAIL:", problem, file=sys.stderr)
    raise SystemExit(1)
print("  ok   no input interpolation, no pull_request_target, no pinned checkout ref, credentials not persisted")
PY
if [ "$?" -ne 0 ]; then
    failures=$((failures + 1))
fi

echo "== Cache correctness"
# The vendor cache is keyed on the download inputs, not the commit, so a hit can restore tracked
# engine sources from an older commit.  Every tracked file under the tree must go back to the
# commit being built; restoring only WWVegas leaves the other tracked directories stale.
need "$ACTION" 'git checkout -- GeneralsMD/Code/Libraries/Source' "the vendor cache restores every tracked engine source"
forbid "$ACTION" 'git checkout -- GeneralsMD/Code/Libraries/Source/WWVegas' "the vendor cache no longer restores only WWVegas"

echo "== Native build identity and renderer isolation"
need "$PACKAGES" 'verify_native_identity' "packaging verifies the native identity section"
need "$PACKAGES" '.zh_build' "packaging reads the .zh_build section"
forbid "$PACKAGES" 'grep -aq "$SOURCE_COMMIT"' "packaging no longer greps for the bare commit"
need "$CMAKE" 'ZH_BUILD_RENDERER=' "CMake embeds the renderer in the native build"
need "$CMAKE" 'ZH_BUILD_COMMIT=' "CMake embeds the source commit in the native build"
need "$MAIN" 'section(".zh_build")' "the native metadata lives in an explicit section"
need "$VALIDATOR" 'verify_native_metadata' "the APK validator verifies the metadata section"
need "$VALIDATOR" 'ELF Build ID' "the validator records ELF Build IDs"
need "$VALIDATOR" 'SHA-256' "the validator records SHA-256 hashes"

echo "== Build commands"
need "$WORKFLOW" 'ZH_BUILD_JOBS' "the native build uses the adaptive job count"
forbid "$WORKFLOW" '--parallel 4' "the fixed --parallel 4 is gone"
need "$WORKFLOW" 'ZH_BUILD_VERBOSE' "verbose diagnostics are configurable"
need "$WORKFLOW" '--offline' "offline dependency validation remains"
need "$WORKFLOW" 'compileReleaseKotlin' "Kotlin compilation validation remains"
need "$PACKAGES" 'testReleaseUnitTest' "Gradle unit tests remain"
need "$VALIDATOR" 'verify-android-themes.py' "theme validation remains"
need "$VALIDATOR" 'verify-android-libs.sh' "native-library validation remains"
need "$WORKFLOW" 'android-verify-gles-elf.sh' "GLES ELF isolation remains"
need "$VALIDATOR" 'NativeVulkanProbe' "Vulkan probe validation remains"
need "$WORKFLOW" 'validate-android-apk.sh' "the workflow calls the extracted APK validator"
need "$RELEASE_VERIFIER" 'physical_device_tested' "the release gate refuses a device-testing claim"

echo
if [ "$failures" -ne 0 ]; then
    echo "CI invariant audit FAILED (${failures})" >&2
    exit 1
fi
echo "CI invariant audit OK"
