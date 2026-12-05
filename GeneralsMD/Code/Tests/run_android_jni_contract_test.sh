#!/usr/bin/env bash
# Host checks for the Android JNI start-up contract.
#
# The graphics probe is an SDLActivity in its own :probe process.  AndroidMain.cpp resolves the
# writable roots and the Play timestamp by method name, so both activities must answer the same
# contract.  These checks fail on the source tree before an Android build can turn a missing method
# into a SIGSEGV in androidSetupJni().
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
JAVA="$ROOT/android/app/src/main/java/com/ports/zerohourreforged"
NATIVE="$ROOT/GeneralsMD/Code/Main/AndroidMain.cpp"
CMAKE="$ROOT/GeneralsMD/Code/CMakeLists.txt"
PACKAGES="$ROOT/GeneralsMD/Code/Tools/android-packages.sh"
MANIFEST="$ROOT/android/app/src/main/AndroidManifest.xml"
GLES_WORKFLOW="$ROOT/.github/workflows/build-android-gles.yml"
VULKAN_WORKFLOW="$ROOT/.github/workflows/build-android.yml"

python3 - "$JAVA" "$NATIVE" "$CMAKE" "$PACKAGES" "$MANIFEST" "$GLES_WORKFLOW" "$VULKAN_WORKFLOW" <<'PY'
import os
import re
import sys

java, native, cmake, packages, manifest, gles_workflow, vulkan_workflow = sys.argv[1:]

def read(path):
    with open(path, encoding="utf-8") as handle:
        return handle.read()

def need(text, needle, what):
    if needle not in text:
        raise SystemExit("FAIL " + what)

def need_order(text, needles, what):
    at = -1
    for needle in needles:
        found = text.find(needle, at + 1)
        if found < 0:
            raise SystemExit("FAIL %s: missing or out of order: %s" % (what, needle))
        at = found

base = read(os.path.join(java, "GeneralsSdlActivity.java"))
game = read(os.path.join(java, "NativeActivity.java"))
probe = read(os.path.join(java, "GraphicsProbeActivity.java"))

need(base, "public abstract class GeneralsSdlActivity extends SDLActivity",
     "the shared contract does not extend SDLActivity")
need(game, "public class NativeActivity extends GeneralsSdlActivity",
     "NativeActivity does not use the shared contract")
need(probe, "public class GraphicsProbeActivity extends GeneralsSdlActivity",
     "GraphicsProbeActivity does not use the shared contract")
if "public class GraphicsProbeActivity extends SDLActivity" in probe:
    raise SystemExit("FAIL GraphicsProbeActivity still extends SDLActivity directly")

for method, signature in (
        ("getAppStoragePath", "public String getAppStoragePath()"),
        ("getUserDataPath", "public String getUserDataPath()"),
        ("getLaunchElapsedNanos", "public long getLaunchElapsedNanos()"),
        ("reportRunStage", "public void reportRunStage(String state, String detail)"),
        ("reportStartupFailure", "public void reportStartupFailure(String problem)")):
    need(base, signature, "the shared contract has no " + method)

need(base, "GameBootstrap.appStoragePath(this)", "app storage does not use GameBootstrap")
need(base, "GameBootstrap.userDataPath(this)", "user data does not use GameBootstrap")
need(base, 'path != null ? path : ""', "a missing path is not returned as an empty String")
need(base, "return launchNanos;", "the Play timestamp is not returned")
need(game, "launchNanos = intent.getLongExtra(GameRunJournal.EXTRA_LAUNCH_NANOS, 0L);",
     "NativeActivity does not read the launcher Play timestamp")
if "launchNanos =" in probe:
    raise SystemExit("FAIL GraphicsProbeActivity invents a launcher Play timestamp")
if "GameBootstrap.prepare(" in probe:
    raise SystemExit("FAIL GraphicsProbeActivity duplicates GameBootstrap.prepare rules")

body = read(native)
need(body, "static bool androidSetupJni(std::string &failure)",
     "androidSetupJni does not return a failure")
need(body, "SDL_GetAndroidJNIEnv()", "androidSetupJni does not ask SDL for the JNI env")
need(body, "env->GetJavaVM(&g_vm)", "androidSetupJni does not resolve the JavaVM")
need(body, "SDL_GetAndroidActivity()", "androidSetupJni does not resolve the activity")
need(body, "env->NewGlobalRef(activity)", "androidSetupJni does not make a global activity ref")
need(body, "env->GetObjectClass(g_activity)", "androidSetupJni does not resolve the activity class")
need(body, "GetStringUTFChars", "callActivityString does not use GetStringUTFChars")
need(body, "ReleaseStringUTFChars", "callActivityString does not release the UTF chars")
need(body, "ExceptionCheck()", "JNI exceptions are not checked")
need(body, "AAssetManager_fromJava", "androidSetupJni does not acquire the AssetManager")
need(body, "g_assetManager == NULL", "the AssetManager is not validated")
need(body, "if (!androidSetupJni(jniFailure))", "main does not stop when JNI setup fails")
need(body, 'startupStage("STORAGE", "failed", "%s", jniFailure.c_str());',
     "a JNI failure is not recorded as a failed STORAGE stage")

milestones = [
    "JNI_BEGIN", "JNI_ENV_READY", "JAVA_VM_READY", "ACTIVITY_READY",
    "ACTIVITY_CLASS_READY", "APP_STORAGE_METHOD_READY", "APP_STORAGE_RESOLVED",
    "USER_DATA_METHOD_READY", "USER_DATA_RESOLVED", "ASSET_MANAGER_READY",
    "JNI_SETUP_COMPLETE",
]
need_order(body, milestones, "JNI start-up milestones")
for milestone in milestones:
    if 'startupStage("%s"' % milestone not in body:
        raise SystemExit("FAIL no startup stage named " + milestone)

# The probe test must run only after the shared JNI/storage hand-off has completed.
need_order(body, ["JNI_SETUP_COMPLETE", "GRAPHICS_PROBE"], "probe ordering")
if body.index("androidSetupJni(jniFailure)") > body.index('startupStage("GRAPHICS_PROBE"'):
    raise SystemExit("FAIL GRAPHICS_PROBE starts before JNI setup")

manifest_text = read(manifest)
need(manifest_text, 'android:process=":game"', "the game process suffix changed")
need(manifest_text, 'android:process=":probe"', "the probe process suffix changed")
need(manifest_text, "com.ports.zerohourreforged.NativeActivity", "NativeActivity is not declared")
need(manifest_text, "com.ports.zerohourreforged.GraphicsProbeActivity", "GraphicsProbeActivity is not declared")

cmake_text = read(cmake)
need(cmake_text, "ZH_BUILD_COMMIT", "CMake does not embed the source commit")
need(cmake_text, "LINKER:--build-id=sha1", "CMake does not request an ELF build ID")
need(cmake_text, "git -C ${CMAKE_CURRENT_SOURCE_DIR} rev-parse HEAD",
     "CMake does not fall back to the checkout commit")

packages_text = read(packages)
for needle in ("SOURCE_COMMIT", "elf_build_id=", "build_sha256=", "packaged_sha256=",
               "grep -aq \"$SOURCE_COMMIT\" \"$GAME_LIB\"",
               "PACKAGED_BUILD_ID", "hash_file \"$VERIFY_TMP/libgenerals.so\""):
    need(packages_text, needle, "android-packages.sh does not verify " + needle)

for workflow, name in ((gles_workflow, "GLES"), (vulkan_workflow, "Vulkan")):
    text = read(workflow)
    top = text.split("jobs:", 1)[0]
    need(top, "ZH_SOURCE_COMMIT: ${{ github.sha }}",
         name + " does not set ZH_SOURCE_COMMIT before CMake configure")
    need(text, "libgenerals-unstripped.so", name + " does not preserve the unstripped library")
    need(text, "commit=${GITHUB_SHA}", name + " does not verify the packaged commit")
    need(text, "elf_build_id=", name + " does not verify the packaged ELF build ID")

print("OK both SDL activities share the JNI contract and the probe reaches GRAPHICS_PROBE safely")
print("OK the native build commit, ELF build ID and packaged library are independently verified")
PY
