/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2025 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Modified 2026 by İlyas Akın for the Android port: based on PosixMain.cpp, copyright 2026 İlyas Akın; see NOTICE.md and the git history.

// FILE: AndroidMain.cpp ////////////////////////////////////////////////////////////////////////////
// Desc:   The game's entry point on Android (C2): SDL3's SDL_main, run on SDLActivity's thread.
///////////////////////////////////////////////////////////////////////////////////////////////////

/* One main for Android.  It follows PosixMain.cpp step for step; what differs is where the pieces
 * come from:
 *
 *  - Entry: SDL3 does not provide android_main any more.  SDLActivity (org.libsdl.app) loads the
 *    game's shared library and calls its SDL_main on a thread of its own, so this is an ordinary
 *    main() that SDL_main.h renames.  The activity itself lives in Main/java/ and is packaged by
 *    Tools/android-packages.sh.
 *  - Window and input: SDL3's, as on the desktop.  Android is always borderless fullscreen, and
 *    touch becomes the mouse through SDL_HINT_MOUSE_TOUCH_EVENTS.
 *  - Lifecycle: SDL turns Android's onPause/onResume into SDL_EVENT_WILL_ENTER_BACKGROUND and
 *    SDL_EVENT_DID_ENTER_FOREGROUND, which SdlGameEngine handles in its event pump.  There is no
 *    separate game thread: SDLActivity already gives us one, and the engine's own loop runs on it.
 *  - Storage: writes go to the app's internal files directory.  The game's own data stays where the
 *    player keeps it: the launcher's Storage Access Framework picker finds it, validates it and stages
 *    it into internal storage, and hands the staged copy's path over as "-root <folder>" among SDL's
 *    arguments (NativeActivity.getArguments -> SDLActivity.main -> nativeRunMain -> SDL_RunApp -> this
 *    SDL_main).  PosixInstallRoot takes that path as the install root; Android opens no second picker.
 *  - Overlays: the fork's own data is packaged in the APK under assets/Assets, listed by
 *    assets/overlay-manifest.txt, and extracted to internal storage once.  The fonts it carries are
 *    registered with GlyphRasteriserClass, which is what replaces fontconfig on Android.
 */

#include <SDL3/SDL_main.h>        // on Android this renames main() to SDL_main, what SDLActivity calls
#include <SDL3/SDL.h>

#include "PreRTS.h"

#include "Lib/BaseType.h"
#include "Platform/RenderTypes.h"
#include "Common/CrashHandler.h"
#include "Common/CriticalSection.h"
#include "Common/Debug.h"
#include "Common/EarlyCommandLine.h"
#include "Common/EarlyOptions.h"
#include "Common/Errors.h"
#include "Common/ExecutableDirectory.h"
#include "Common/GameEngine.h"
#include "Common/GameMemory.h"
#include "Common/INIException.h"
#include "Common/MessageStream.h"
#include "Common/version.h"
#include "sha256.h"
#include "Common/WindowMode.h"
#include "SdlDevice/Common/SdlGameEngine.h"
#include "GraphicsProbe.h"
#include "BuildVersion.h"
#include "GeneratedVersion.h"

#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <jni.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <map>
#include <string>
#include <vector>

#include "posixpath.h"
#include "Common/RegistryFile.h"
#include "PosixDevice/Common/PosixInstallRoot.h"
#include "glyphrasteriser.h"
#include "AndroidOverlayManifest.h"

#define LOG_TAG "GeneralsAndroid"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

// Build identity, in a dedicated allocated section rather than as incidental bytes in .rodata.
// CI reads it with `llvm-readelf -p .zh_build` and compares the exact commit and renderer lines.
// `retain` is what keeps the section through the linker's --gc-sections pass: `used` alone only
// stops the compiler from dropping the variable.
#ifndef ZH_BUILD_COMMIT
#define ZH_BUILD_COMMIT "unknown"
#endif
#ifndef ZH_BUILD_RENDERER
#define ZH_BUILD_RENDERER "unknown"
#endif
extern "C" {
__attribute__((used, retain, section(".zh_build")))
const char ZH_BuildMetadata[] =
    "zh-build-metadata\n"
    "zh-commit=" ZH_BUILD_COMMIT "\n"
    "zh-renderer=" ZH_BUILD_RENDERER "\n";
}

/** Appends a line to the app-private crash.log, which the launcher can show without adb. */
extern "C" void AndroidCrashLogLine(const char *text);

/** The process's monotonic clock in nanoseconds: what every start-up duration is measured with. */
static long long monotonicNanos(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (long long)now.tv_sec * 1000000000LL + (long long)now.tv_nsec;
}

/** Milliseconds from {@code then} to {@code now}, or -1 when {@code then} is unknown. */
static long long millisSince(long long now, long long then)
{
    return then > 0 && now >= then ? (now - then) / 1000000LL : -1;
}

static long long s_startupFirstNs = 0;   // the first stage of this process
static long long s_startupPrevNs = 0;    // the previous stage, for each stage's own duration
static long long s_launchNs = 0;         // the Play press, from Java (elapsedRealtimeNanos)
static bool s_failureReported = false;   // a start-up failure already has its reason in the journal
static bool s_engineReady = false;       // GameEngine::init returned: the engine is initialised

/** The process name Android started, including its :game or :probe suffix. */
static const char *processName()
{
    static char name[128] = "unknown";
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        const int fd = open("/proc/self/cmdline", O_RDONLY);
        if (fd >= 0) {
            char buffer[127];
            const ssize_t got = read(fd, buffer, sizeof(buffer) - 1);
            close(fd);
            if (got > 0) {
                buffer[got] = 0;
                const size_t length = strlen(buffer);
                if (length > 0 && length < sizeof(name)) {
                    memcpy(name, buffer, length);
                    name[length] = 0;
                }
            }
        }
    }
    return name;
}

/** One line per startup stage, with the result, the process and thread that reached it, and both the
 *  time since the process started and the time since the previous stage.  A launcher report that
 *  stops at a stage names the step that did not return, even when the process is killed before a
 *  message box can be shown; the durations say which step was the slow one. */
static void startupStage(const char *stage, const char *result, const char *format, ...)
{
    char detail[768];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(detail, sizeof(detail), format, arguments);
    va_end(arguments);

    const long long now = monotonicNanos();
    if (s_startupFirstNs == 0)
        s_startupFirstNs = now;
    const long long sinceStart = millisSince(now, s_startupFirstNs);
    const long long sincePrevious = s_startupPrevNs > 0 ? millisSince(now, s_startupPrevNs) : 0;
    s_startupPrevNs = now;
    const long long sincePlay = millisSince(now, s_launchNs);

    const int pid = (int)getpid();
    const long tid = (long)syscall(SYS_gettid);
    const long wall = (long)time(NULL);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
            "STARTUP stage=%s result=%s process=%s pid=%d tid=%ld time=%ld since_start_ms=%lld since_prev_ms=%lld since_play_ms=%lld %s",
            stage, result, processName(), pid, tid, wall, sinceStart, sincePrevious, sincePlay, detail);

    char line[1536];
    snprintf(line, sizeof(line),
            "STARTUP stage=%s result=%s process=%s pid=%d tid=%ld time=%ld since_start_ms=%lld since_prev_ms=%lld since_play_ms=%lld %s\n",
            stage, result, processName(), pid, tid, wall, sinceStart, sincePrevious, sincePlay, detail);
    AndroidCrashLogLine(line);
}

/** {@link #startupStage} for the engine's own files (SdlGameEngine, GameEngine, the renderer). */
extern "C" void AndroidStartupStage(const char *stage, const char *result, const char *detail)
{
    startupStage(stage != NULL ? stage : "UNKNOWN", result != NULL ? result : "ok", "%s",
            detail != NULL ? detail : "");
}

// GLOBALS ////////////////////////////////////////////////////////////////////
const Char *g_strFile = "data\\Generals.str";
const Char *g_csfFile = "data\\%s\\Generals.csf";
static char s_noAppPrefix[] = "";
char *gAppPrefix = s_noAppPrefix;

RenderWindow ApplicationHWnd = NULL;
Bool ApplicationIsBorderless = FALSE;

static CriticalSection critSec2, critSec3, critSec4, critSec5;

// WinMain's pre-parse: how the window starts, settled before the engine exists.
static SdlGameEngine::WindowRequest s_windowRequest = { FALSE, FALSE, FALSE, FALSE, FALSE };

// Android-specific globals.  g_assetManager and g_internalDataPath are read by SdlInput.cpp and
// PosixInstallRoot.cpp; keep their names and types.
static JavaVM *g_vm = NULL;
static jobject g_activity = NULL;               // a global reference to SDLActivity
static jobject g_assets = NULL;                 // a global reference to its AssetManager
AAssetManager *g_assetManager = NULL;
std::string g_internalDataPath;
static std::string g_userDataPath;
static std::string g_zeroHourRootPath;

// WinMain's GENERALS_GUID, the name of a lock file in internal storage.
#define GENERALS_GUID "685EAFF2-3216-4265-B047-251C5F4B82F3"

static bool chooseInstallRootAndroid(int argc, char *argv[], std::string &outRoot, std::string &outGeneralsRoot);
static bool chooseOverlaysAndroid(std::vector<std::string> &overlays);
static Bool takeOneCopyLockAndroid(void);
static void releaseOneCopyLockAndroid(void);

// JNI and storage =====================================================================
/** A description of the pending JNI exception, after clearing it.  The caller has decided the
 *  exception is fatal; clearing is how the class and message can be read without leaving JNI in an
 *  undefined state.  Returns an empty string when there was no exception. */
static std::string jniExceptionSummary(JNIEnv *env, const char *operation)
{
    if (env == NULL || !env->ExceptionCheck())
        return std::string();
    jthrowable exception = env->ExceptionOccurred();
    env->ExceptionClear();
    std::string summary = "JNI exception";
    if (exception != NULL) {
        jclass throwableClass = env->GetObjectClass(exception);
        if (throwableClass != NULL) {
            jmethodID toString = env->GetMethodID(throwableClass, "toString", "()Ljava/lang/String;");
            if (toString != NULL) {
                jstring text = (jstring)env->CallObjectMethod(exception, toString);
                if (text != NULL) {
                    const char *chars = env->GetStringUTFChars(text, NULL);
                    if (chars != NULL) {
                        summary = chars;
                        env->ReleaseStringUTFChars(text, chars);
                    }
                    env->DeleteLocalRef(text);
                }
            }
            env->DeleteLocalRef(throwableClass);
        }
        env->DeleteLocalRef(exception);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        summary += " (exception description also failed)";
    }
    char buffer[768];
    snprintf(buffer, sizeof(buffer), "%s: %s", operation, summary.c_str());
    return std::string(buffer);
}

/** True when no JNI exception is pending; otherwise fills error and clears the exception. */
static bool jniCheck(JNIEnv *env, const char *operation, std::string &error)
{
    if (env == NULL) {
        error = std::string(operation) + ": JNIEnv is NULL";
        return false;
    }
    if (!env->ExceptionCheck())
        return true;
    error = jniExceptionSummary(env, operation);
    return false;
}

/** A String-returning, no-argument method of the activity.  A missing method, a null result, a
 *  failed GetStringUTFChars or a pending exception is a failure: storage is never treated as
 *  initialized when the Java side did not answer. */
static bool callActivityString(JNIEnv *env, jobject activity, jmethodID method, const char *name,
        const char *stage, std::string &out, std::string &error)
{
    out.clear();
    jstring value = (jstring)env->CallObjectMethod(activity, method);
    if (!jniCheck(env, name, error)) {
        startupStage(stage, "failed", "%s", error.c_str());
        return false;
    }
    if (value == NULL) {
        error = std::string("Activity.") + name + "() returned null";
        startupStage(stage, "failed", "%s", error.c_str());
        return false;
    }
    const char *chars = env->GetStringUTFChars(value, NULL);
    if (!jniCheck(env, "GetStringUTFChars", error)) {
        env->DeleteLocalRef(value);
        startupStage(stage, "failed", "%s", error.c_str());
        return false;
    }
    if (chars == NULL) {
        env->DeleteLocalRef(value);
        error = std::string("Activity.") + name + "() returned a string JNI could not read";
        startupStage(stage, "failed", "%s", error.c_str());
        return false;
    }
    out.assign(chars);
    env->ReleaseStringUTFChars(value, chars);
    env->DeleteLocalRef(value);
    return true;
}

/** A long-returning, no-argument method of the activity.  Missing methods and pending exceptions
 *  are failures, not a silent zero. */
static bool callActivityLong(JNIEnv *env, jobject activity, jmethodID method, const char *name,
        const char *stage, long long &out, std::string &error)
{
    out = 0;
    const jlong value = env->CallLongMethod(activity, method);
    if (!jniCheck(env, name, error)) {
        startupStage(stage, "failed", "%s", error.c_str());
        return false;
    }
    out = (long long)value;
    return true;
}

/** The activity, its asset manager, the application's external files directory and the user-data
 *  directory, from the Java side.  SDLActivity has already loaded this library and called us on its
 *  own thread, so all of them are available here.
 *
 *  The paths are not guessed: GameBootstrap (android/app/src/main/java) computes them with
 *  Android's own APIs - Context.getExternalFilesDir(null), and
 *  Environment.getExternalStorageDirectory() plus AppStorage.USER_DATA_DIR
 *  (Documents/Generals/Reforged) - and the two sides agree by construction.  There is deliberately
 *  no fallback to the old internal /data/user/0 directory: if the application's external directory
 *  is unavailable the game must stop with a message, not quietly write where the player cannot
 *  reach.
 *
 *  Every JNI handle is checked before use.  A missing method is a failed start-up, not an empty
 *  path that later becomes a successful storage stage; the caller returns non-zero before any
 *  renderer or engine work starts. */
static bool androidSetupJni(std::string &failure)
{
    failure.clear();
    startupStage("JNI_BEGIN", "begin", "calling SDL_GetAndroidJNIEnv");
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (env == NULL) {
        failure = "SDL_GetAndroidJNIEnv returned NULL";
        startupStage("JNI_ENV_READY", "failed", "%s", failure.c_str());
        return false;
    }
    startupStage("JNI_ENV_READY", "ok", "env=%p", (void *)env);

    jclass activityClass = NULL;
    auto fail = [&](const char *stage, const std::string &reason) {
        failure = reason.empty() ? std::string("JNI setup failed") : reason;
        startupStage(stage, "failed", "%s", failure.c_str());
        if (activityClass != NULL) {
            env->DeleteLocalRef(activityClass);
            activityClass = NULL;
        }
        if (g_assets != NULL) {
            env->DeleteGlobalRef(g_assets);
            g_assets = NULL;
            g_assetManager = NULL;
        }
        if (g_activity != NULL) {
            env->DeleteGlobalRef(g_activity);
            g_activity = NULL;
        }
        return false;
    };

    jint vmResult = env->GetJavaVM(&g_vm);
    if (!jniCheck(env, "GetJavaVM", failure))
        return fail("JAVA_VM_READY", failure);
    if (vmResult != JNI_OK || g_vm == NULL) {
        failure = "GetJavaVM did not return a usable JavaVM";
        return fail("JAVA_VM_READY", failure);
    }
    startupStage("JAVA_VM_READY", "ok", "vm=%p", (void *)g_vm);

    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (activity == NULL) {
        failure = "SDL_GetAndroidActivity returned NULL";
        return fail("ACTIVITY_READY", failure);
    }
    g_activity = env->NewGlobalRef(activity);
    env->DeleteLocalRef(activity);
    if (!jniCheck(env, "NewGlobalRef(activity)", failure))
        return fail("ACTIVITY_READY", failure);
    if (g_activity == NULL) {
        failure = "NewGlobalRef(activity) returned NULL";
        return fail("ACTIVITY_READY", failure);
    }
    startupStage("ACTIVITY_READY", "ok", "activity=%p", (void *)g_activity);

    activityClass = env->GetObjectClass(g_activity);
    if (!jniCheck(env, "GetObjectClass(activity)", failure))
        return fail("ACTIVITY_CLASS_READY", failure);
    if (activityClass == NULL) {
        failure = "GetObjectClass(activity) returned NULL";
        return fail("ACTIVITY_CLASS_READY", failure);
    }
    startupStage("ACTIVITY_CLASS_READY", "ok", "class=%p", (void *)activityClass);

    jmethodID appStorageMethod = env->GetMethodID(activityClass, "getAppStoragePath",
            "()Ljava/lang/String;");
    if (!jniCheck(env, "GetMethodID(getAppStoragePath)", failure)) {
        return fail("APP_STORAGE_METHOD_READY", failure);
    }
    if (appStorageMethod == NULL) {
        failure = "Activity.getAppStoragePath() is missing; the activity is not a GeneralsSdlActivity";
        return fail("APP_STORAGE_METHOD_READY", failure);
    }
    startupStage("APP_STORAGE_METHOD_READY", "ok", "method=getAppStoragePath");
    std::string appStorage;
    if (!callActivityString(env, g_activity, appStorageMethod, "getAppStoragePath",
            "APP_STORAGE_RESOLVED", appStorage, failure)) {
        return fail("APP_STORAGE_RESOLVED", failure);
    }
    if (appStorage.empty()) {
        failure = "Activity.getAppStoragePath() returned an empty path";
        return fail("APP_STORAGE_RESOLVED", failure);
    }
    g_internalDataPath = appStorage;
    startupStage("APP_STORAGE_RESOLVED", "ok", "%s", g_internalDataPath.c_str());

    jmethodID userDataMethod = env->GetMethodID(activityClass, "getUserDataPath",
            "()Ljava/lang/String;");
    if (!jniCheck(env, "GetMethodID(getUserDataPath)", failure))
        return fail("USER_DATA_METHOD_READY", failure);
    if (userDataMethod == NULL) {
        failure = "Activity.getUserDataPath() is missing; the activity is not a GeneralsSdlActivity";
        return fail("USER_DATA_METHOD_READY", failure);
    }
    startupStage("USER_DATA_METHOD_READY", "ok", "method=getUserDataPath");
    std::string userData;
    if (!callActivityString(env, g_activity, userDataMethod, "getUserDataPath",
            "USER_DATA_RESOLVED", userData, failure)) {
        return fail("USER_DATA_RESOLVED", failure);
    }
    if (userData.empty()) {
        failure = "Activity.getUserDataPath() returned an empty path";
        return fail("USER_DATA_RESOLVED", failure);
    }
    g_userDataPath = userData;
    startupStage("USER_DATA_RESOLVED", "ok", "%s", g_userDataPath.c_str());

    // The Play press, on the clock the activity uses (elapsedRealtimeNanos is CLOCK_BOOTTIME, which
    // differs from CLOCK_MONOTONIC only by time spent suspended).  Every stage below reports its
    // distance from it, which is the number the player waits.  The probe has no Play press and
    // correctly answers 0.
    jmethodID launchMethod = env->GetMethodID(activityClass, "getLaunchElapsedNanos", "()J");
    if (!jniCheck(env, "GetMethodID(getLaunchElapsedNanos)", failure))
        return fail("JNI_SETUP_COMPLETE", failure);
    if (launchMethod == NULL) {
        failure = "Activity.getLaunchElapsedNanos() is missing; the activity is not a GeneralsSdlActivity";
        return fail("JNI_SETUP_COMPLETE", failure);
    }
    if (!callActivityLong(env, g_activity, launchMethod, "getLaunchElapsedNanos",
            "JNI_SETUP_COMPLETE", s_launchNs, failure)) {
        return fail("JNI_SETUP_COMPLETE", failure);
    }

    // Android has no HOME: bionic carries none, and an app's uid has no passwd entry, so
    // findHomeDirectory (EarlyOptions.h) answers nothing and findUserDataDirectory - which every
    // write the engine makes goes through: Options.ini, Registry.ini, saves, replays, the crash
    // report, the one-copy lock - answers nothing either.  ZH_USER_DATA_DIR is the engine's own
    // override and names the directory itself; it is set to exactly the path the launcher made
    // (AppStorage.userDataRoot), so the engine reads and writes the files that belong to the
    // player instead of an empty private directory.  HOME is pointed at application storage for
    // anything that reads it directly.  findUserDataDirectory decides once per process, so this
    // must happen before the engine's first write - and it does: androidSetupJni runs before any
    // engine initialisation.
    if (setenv("ZH_USER_DATA_DIR", g_userDataPath.c_str(), 1) != 0)
        LOGW("could not set ZH_USER_DATA_DIR to %s", g_userDataPath.c_str());
    else
        LOGI("USER_DATA_STORAGE: 0/Documents/Generals/Reforged -> %s", g_userDataPath.c_str());
    if (setenv("HOME", g_internalDataPath.c_str(), 1) != 0)
        LOGW("could not set HOME to %s", g_internalDataPath.c_str());
    // SDL opens the controller database relative to the process's working directory.  The working
    // directory is the player's installation, which must not be written to, so the packaged
    // database in the app overlay is named directly.
    const std::string controllerDb = g_internalDataPath + "/Assets/gamecontrollerdb.txt";
    SDL_SetHint(SDL_HINT_GAMECONTROLLERCONFIG_FILE, controllerDb.c_str());

    jmethodID getAssets = env->GetMethodID(activityClass, "getAssets",
            "()Landroid/content/res/AssetManager;");
    if (!jniCheck(env, "GetMethodID(getAssets)", failure))
        return fail("ASSET_MANAGER_READY", failure);
    if (getAssets == NULL) {
        failure = "Activity.getAssets() is missing";
        return fail("ASSET_MANAGER_READY", failure);
    }
    jobject assets = env->CallObjectMethod(g_activity, getAssets);
    if (!jniCheck(env, "CallObjectMethod(getAssets)", failure)) {
        return fail("ASSET_MANAGER_READY", failure);
    }
    if (assets == NULL) {
        failure = "Activity.getAssets() returned null";
        return fail("ASSET_MANAGER_READY", failure);
    }
    g_assets = env->NewGlobalRef(assets);
    env->DeleteLocalRef(assets);
    if (!jniCheck(env, "NewGlobalRef(assets)", failure))
        return fail("ASSET_MANAGER_READY", failure);
    if (g_assets == NULL) {
        failure = "NewGlobalRef(assets) returned NULL";
        return fail("ASSET_MANAGER_READY", failure);
    }
    g_assetManager = AAssetManager_fromJava(env, g_assets);
    if (g_assetManager == NULL) {
        failure = "AAssetManager_fromJava returned NULL";
        return fail("ASSET_MANAGER_READY", failure);
    }
    startupStage("ASSET_MANAGER_READY", "ok", "assets=%p", (void *)g_assetManager);

    env->DeleteLocalRef(activityClass);
    activityClass = NULL;
    startupStage("JNI_SETUP_COMPLETE", "ok", "application=%s user_data=%s launch_known=%d",
            g_internalDataPath.c_str(), g_userDataPath.c_str(), s_launchNs > 0 ? 1 : 0);
    return true;
}

/** Reports a lifecycle stage to the activity, which records it in the run journal the launcher
 *  reads.  This is how the engine's own thread says what it reached; nothing in Java may claim it.
 *  Safe to call before the activity is known: it then does nothing.  A missing method or a JNI
 *  exception is logged and cleared here because the caller cannot recover from either; it must
 *  not leave a pending exception behind for the next JNI call. */
extern "C" void AndroidRunStage(const char *state, const char *detail)
{
    if (state == NULL || state[0] == '\0')
        return;
    if (strcmp(state, "ENGINE_READY") == 0 || strcmp(state, "FIRST_FRAME_PRESENTED") == 0
            || strcmp(state, "RUNNING") == 0)
        s_engineReady = true;
    if (g_activity == NULL)
        return;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (env == NULL) {
        LOGE("AndroidRunStage(%s): SDL_GetAndroidJNIEnv returned NULL", state);
        return;
    }

    std::string error;
    jclass activityClass = env->GetObjectClass(g_activity);
    if (!jniCheck(env, "GetObjectClass(reportRunStage)", error)) {
        LOGE("AndroidRunStage(%s): %s", state, error.c_str());
        return;
    }
    if (activityClass == NULL) {
        LOGE("AndroidRunStage(%s): GetObjectClass returned NULL", state);
        return;
    }
    jmethodID report = env->GetMethodID(activityClass, "reportRunStage",
            "(Ljava/lang/String;Ljava/lang/String;)V");
    if (!jniCheck(env, "GetMethodID(reportRunStage)", error)) {
        LOGE("AndroidRunStage(%s): %s", state, error.c_str());
        env->DeleteLocalRef(activityClass);
        return;
    }
    if (report == NULL) {
        LOGE("AndroidRunStage(%s): reportRunStage is missing", state);
        env->DeleteLocalRef(activityClass);
        return;
    }

    jstring jstate = env->NewStringUTF(state);
    jstring jdetail = env->NewStringUTF(detail != NULL ? detail : "");
    if (jniCheck(env, "NewStringUTF(reportRunStage)", error)) {
        if (jstate != NULL && jdetail != NULL) {
            env->CallVoidMethod(g_activity, report, jstate, jdetail);
            if (!jniCheck(env, "CallVoidMethod(reportRunStage)", error))
                LOGE("AndroidRunStage(%s): %s", state, error.c_str());
        } else {
            LOGE("AndroidRunStage(%s): NewStringUTF returned NULL", state);
        }
    } else {
        LOGE("AndroidRunStage(%s): %s", state, error.c_str());
    }
    if (jstate != NULL)
        env->DeleteLocalRef(jstate);
    if (jdetail != NULL)
        env->DeleteLocalRef(jdetail);
    env->DeleteLocalRef(activityClass);
}

/** Tells the activity why the engine is not starting, so the launcher can show the player.  TRUE when
 *  the activity took the message; FALSE when there is no activity (the caller then shows SDL's own box,
 *  which is the only report left).  Called on SDL's thread; the Java side moves it to the UI thread. */
static bool reportStartupFailure(const std::string &problem)
{
    s_failureReported = true;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (env == NULL || g_activity == NULL)
        return false;

    std::string error;
    jclass activityClass = env->GetObjectClass(g_activity);
    if (!jniCheck(env, "GetObjectClass(reportStartupFailure)", error)) {
        LOGE("reportStartupFailure: %s", error.c_str());
        return false;
    }
    if (activityClass == NULL)
        return false;

    bool reported = false;
    jmethodID report = env->GetMethodID(activityClass, "reportStartupFailure", "(Ljava/lang/String;)V");
    if (!jniCheck(env, "GetMethodID(reportStartupFailure)", error)) {
        LOGE("reportStartupFailure: %s", error.c_str());
    } else if (report == NULL) {
        LOGE("reportStartupFailure: reportStartupFailure is missing");
    } else {
        jstring message = env->NewStringUTF(problem.c_str());
        if (!jniCheck(env, "NewStringUTF(reportStartupFailure)", error)) {
            LOGE("reportStartupFailure: %s", error.c_str());
        } else if (message == NULL) {
            LOGE("reportStartupFailure: NewStringUTF returned NULL");
        } else {
            env->CallVoidMethod(g_activity, report, message);
            if (jniCheck(env, "CallVoidMethod(reportStartupFailure)", error)) {
                reported = true;
            } else {
                LOGE("reportStartupFailure: %s", error.c_str());
            }
            env->DeleteLocalRef(message);
        }
    }
    env->DeleteLocalRef(activityClass);
    return reported;
}

/** SdlGameEngine's startup-failure hook (SdlGameEngine.h): a required SDL step (video, the gamepad
 *  subsystem, the window) failed before the engine existed.  SDL's own message box needs the video
 *  that may be exactly what failed, so the launcher is the report. */
void AndroidReportStartupFailure(const char *problem)
{
    reportStartupFailure(problem != NULL && problem[0] != '\0'
            ? problem : "The game could not start: SDL could not initialise.");
}

static bool makeDirectories(const std::string &path)
{
    std::string partial;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            if (!partial.empty() && partial != "/")
                mkdir(partial.c_str(), 0755);
        }
        if (i < path.size())
            partial += path[i];
    }
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

/** Copies one APK asset to destPath, making the directories above it.  FALSE when the asset is
 *  missing, cannot be read or written, or its length is known and the copy does not match it; a
 *  partial file is removed, so nothing downstream reads half an asset. */
static bool copyAssetToFile(const std::string &assetPath, const std::string &destPath)
{
    AAsset *asset = AAssetManager_open(g_assetManager, assetPath.c_str(), AASSET_MODE_STREAMING);
    if (asset == NULL) {
        LOGE("asset %s is missing from the APK", assetPath.c_str());
        return false;
    }
    const long long expected = (long long)AAsset_getLength(asset);

    const std::string directory = destPath.substr(0, destPath.find_last_of('/'));
    if (!directory.empty() && !makeDirectories(directory)) {
        LOGE("cannot make the folder for %s", destPath.c_str());
        AAsset_close(asset);
        return false;
    }

    FILE *out = fopen(destPath.c_str(), "wb");
    if (out == NULL) {
        LOGE("cannot write %s: %s", destPath.c_str(), strerror(errno));
        AAsset_close(asset);
        return false;
    }

    char buffer[64 * 1024];
    int read;
    long long written = 0;
    bool ok = true;
    while ((read = AAsset_read(asset, buffer, sizeof(buffer))) > 0) {
        if (fwrite(buffer, 1, (size_t)read, out) != (size_t)read) {
            ok = false;
            break;
        }
        written += read;
    }
    if (read < 0)
        ok = false;
    if (fclose(out) != 0)
        ok = false;
    AAsset_close(asset);
    if (ok && expected >= 0 && written != expected) {
        LOGE("%s: wrote %lld of %lld bytes", destPath.c_str(), written, expected);
        ok = false;
    }
    if (!ok) {
        unlink(destPath.c_str());
        return false;
    }
    return true;
}

/** An asset's text, for the overlay manifest; FALSE when the APK does not carry it. */
static bool readAssetText(const std::string &assetPath, std::string &text)
{
    AAsset *asset = AAssetManager_open(g_assetManager, assetPath.c_str(), AASSET_MODE_STREAMING);
    if (asset == NULL)
        return false;
    char buffer[8192];
    int read;
    while ((read = AAsset_read(asset, buffer, sizeof(buffer))) > 0)
        text.append(buffer, (size_t)read);
    const bool ok = read >= 0;
    AAsset_close(asset);
    return ok;
}

/** The SHA-256 of a file, as 64 lower-case hex digits. */
static bool sha256OfFile(const std::string &path, std::string &hex)
{
    FILE *fp = fopen(path.c_str(), "rb");
    if (fp == NULL)
        return false;
    Sha256 hash;
    unsigned char buffer[65536];
    size_t read;
    while ((read = fread(buffer, 1, sizeof(buffer), fp)) > 0)
        hash.Update(buffer, read);
    const bool ok = ferror(fp) == 0;
    fclose(fp);
    if (!ok)
        return false;
    unsigned char digest[32];
    hash.Final(digest);
    char text[65];
    Sha256::Hex(digest, text);
    hex.assign(text);
    return true;
}

/** Every manifest entry is present, a regular file, the recorded size and, when the manifest has
 *  one, the recorded SHA-256.  The first failure is named.
 *
 *  A file whose size and modification time still match the stamp written when its hash was last
 *  checked is not hashed again: nothing has written it since, and a damaged or partial copy is a
 *  different size or a newer time.  {@code known} holds the stamps the marker recorded;
 *  {@code current} is filled with a stamp for every file this run verified, so the marker can be
 *  rewritten for the next launch.  {@code hashed} and {@code hashedBytes} say how much was actually
 *  read, which is what the OVERLAY_VERIFY stage reports. */
static bool verifyExtractedOverlay(const AndroidOverlay::Manifest &manifest, const std::string &destDir,
        std::string &failure, const std::map<std::string, AndroidOverlay::Stamp> &known,
        std::vector<AndroidOverlay::Stamp> &current, size_t &hashed, unsigned long long &hashedBytes)
{
    for (size_t i = 0; i < manifest.Entries.size(); ++i) {
        const AndroidOverlay::Entry &entry = manifest.Entries[i];
        if (!AndroidOverlay::VerifySize(destDir, entry, failure))
            return false;
        if (!entry.HasHash)
            continue;
        std::map<std::string, AndroidOverlay::Stamp>::const_iterator stamp = known.find(entry.Path);
        if (stamp != known.end() && AndroidOverlay::StampCurrent(stamp->second, destDir, entry)) {
            current.push_back(stamp->second);
            continue;
        }
        std::string actual;
        if (!sha256OfFile(destDir + "/" + entry.Path, actual)) {
            failure = destDir + "/" + entry.Path + ": could not read for SHA-256";
            return false;
        }
        if (actual != entry.Sha256) {
            failure = destDir + "/" + entry.Path + ": SHA-256 mismatch (expected "
                    + entry.Sha256 + ", found " + actual + ")";
            return false;
        }
        AndroidOverlay::Stamp fresh;
        if (AndroidOverlay::MakeStamp(destDir, entry, actual, fresh))
            current.push_back(fresh);
        ++hashed;
        hashedBytes += entry.Size;
    }
    return true;
}

/** Removes an app-owned directory tree; never called with a path outside the APK overlay's own
 *  extraction directory. */
static bool removeTree(const std::string &path)
{
    struct stat info;
    if (lstat(path.c_str(), &info) != 0)
        return errno == ENOENT;
    if (!S_ISDIR(info.st_mode))
        return unlink(path.c_str()) == 0;
    DIR *dir = opendir(path.c_str());
    if (dir == NULL)
        return false;
    bool ok = true;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        const std::string child = path + "/" + entry->d_name;
        struct stat childInfo;
        if (lstat(child.c_str(), &childInfo) != 0)
            continue;
        if (S_ISDIR(childInfo.st_mode)) {
            if (!removeTree(child))
                ok = false;
        } else if (unlink(child.c_str()) != 0) {
            ok = false;
        }
    }
    closedir(dir);
    if (rmdir(path.c_str()) != 0)
        ok = false;
    return ok;
}

/** assets/Assets -> <internal>/Assets.  The file list is written by Tools/android-packages.sh
 *  because AAssetManager cannot enumerate subdirectories; the top-level fallback keeps a hand-made
 *  APK working when the manifest is missing.
 *
 *  Every entry must extract: the marker is written only after the whole manifest has been copied
 *  and each file's length checked, so a partial extraction is never recorded as complete and the
 *  next launch retries it.  The marker carries the manifest's version, so a new APK's overlay
 *  replaces an old one instead of trusting a stale marker. */
static bool extractApkAssetsOverlay(const std::string &destDir)
{
    const std::string stamp = destDir + "/.extracted";
    const std::string lockPath = destDir + ".extract.lock";
    const int lock = open(lockPath.c_str(), O_CREAT | O_RDWR, 0644);
    if (lock < 0) {
        LOGE("OVERLAY: cannot open extraction lock %s: %s", lockPath.c_str(), strerror(errno));
        return false;
    }
    if (flock(lock, LOCK_EX) != 0) {
        LOGE("OVERLAY: cannot lock %s: %s", lockPath.c_str(), strerror(errno));
        close(lock);
        return false;
    }

    std::string list;
    const bool haveManifest = readAssetText("overlay-manifest.txt", list);
    const AndroidOverlay::Manifest manifest = AndroidOverlay::Parse(list);
    const std::string version = haveManifest ? manifest.Version : std::string();

    const auto releaseLock = [&](bool result) {
        flock(lock, LOCK_UN);
        close(lock);
        return result;
    };

    if (haveManifest && AndroidOverlay::MarkerMatches(AndroidOverlay::ReadMarker(stamp), version)) {
        // The marker is current.  Verifying it used to hash every file on every launch, and the
        // overlay carries the fork's own art archives, so that read gigabytes before the engine
        // started.  Now only files whose size or modification time changed since the marker wrote
        // its stamp are hashed; everything else is proven by the stat alone.
        std::map<std::string, AndroidOverlay::Stamp> known;
        const std::vector<AndroidOverlay::Stamp> recorded =
                AndroidOverlay::ParseStamps(AndroidOverlay::ReadMarker(stamp));
        for (size_t i = 0; i < recorded.size(); ++i)
            known[recorded[i].Path] = recorded[i];

        std::string failure;
        std::vector<AndroidOverlay::Stamp> current;
        size_t hashed = 0;
        unsigned long long hashedBytes = 0;
        const long long verifyStart = monotonicNanos();
        if (verifyExtractedOverlay(manifest, destDir, failure, known, current, hashed, hashedBytes)) {
            startupStage("OVERLAY_VERIFY", "ok", "version=%s files=%zu hashed=%zu bytes=%llu stamps=%zu",
                    version.c_str(), manifest.Entries.size(), hashed, hashedBytes, recorded.size());
            if (hashed > 0 || current.size() != recorded.size()) {
                // Nothing about the files changed, so this writes only when a stamp was missing or
                // a file was re-hashed: the next launch has a complete set to trust.
                if (!AndroidOverlay::WriteTextAtomic(stamp,
                        AndroidOverlay::MarkerTextWithStamps(version, current)))
                    LOGE("OVERLAY: verified, but could not refresh the marker's stamps");
            }
            LOGI("OVERLAY: current %s verified (%zu file(s), %zu hashed in %lld ms); not extracting again",
                    version.c_str(), manifest.Entries.size(), hashed,
                    millisSince(monotonicNanos(), verifyStart));
            return releaseLock(true);
        }
        LOGE("OVERLAY: marker %s is current but the files do not verify: %s; re-extracting",
                version.c_str(), failure.c_str());
        // A stale or damaged extraction must not be trusted.  Replacing the whole app-owned folder
        // also drops files an older manifest named, which the engine would otherwise still mount.
    }

    LOGI("OVERLAY: extracting the APK overlay to %s (version %s)", destDir.c_str(),
            version.empty() ? "none" : version.c_str());
    if (!makeDirectories(destDir)) {
        LOGE("OVERLAY: cannot make the overlay folder %s", destDir.c_str());
        return releaseLock(false);
    }
    // The old marker must not outlive a re-extraction that fails: the next launch has to retry.
    unlink(stamp.c_str());
    if (haveManifest && !removeTree(destDir)) {
        LOGE("OVERLAY: could not clear the old extraction at %s", destDir.c_str());
        return releaseLock(false);
    }
    if (!makeDirectories(destDir)) {
        LOGE("OVERLAY: cannot recreate the overlay folder %s", destDir.c_str());
        return releaseLock(false);
    }

    size_t extracted = 0;
    unsigned long long extractedBytes = 0;
    std::vector<AndroidOverlay::Stamp> stamps;
    if (haveManifest) {
        for (size_t i = 0; i < manifest.Entries.size(); ++i) {
            const AndroidOverlay::Entry &entry = manifest.Entries[i];
            const std::string &relative = entry.Path;
            if (!AndroidOverlay::SafeRelative(relative)) {
                LOGE("OVERLAY: manifest entry %s is not a safe relative path", relative.c_str());
                return releaseLock(false);
            }
            if (!copyAssetToFile("Assets/" + relative, destDir + "/" + relative)) {
                LOGE("OVERLAY: could not extract overlay asset %s", relative.c_str());
                return releaseLock(false);
            }
            ++extracted;
            if (entry.HasSize)
                extractedBytes += entry.Size;
        }
        std::string failure;
        const std::map<std::string, AndroidOverlay::Stamp> known;
        size_t hashed = 0;
        unsigned long long hashedBytes = 0;
        if (!verifyExtractedOverlay(manifest, destDir, failure, known, stamps, hashed, hashedBytes)) {
            LOGE("OVERLAY: extraction did not verify: %s", failure.c_str());
            unlink(stamp.c_str());
            return releaseLock(false);
        }
    } else {
        AAssetDir *dir = AAssetManager_openDir(g_assetManager, "Assets");
        if (dir == NULL) {
            LOGE("OVERLAY: no Assets/ in the APK assets and no overlay-manifest.txt");
            return releaseLock(false);
        }
        const char *name;
        while ((name = AAssetDir_getNextFileName(dir)) != NULL) {
            if (!AndroidOverlay::SafeRelative(name))
                continue;
            if (!copyAssetToFile(std::string("Assets/") + name, destDir + "/" + name)) {
                LOGE("OVERLAY: could not extract overlay asset %s", name);
                AAssetDir_close(dir);
                return releaseLock(false);
            }
            ++extracted;
        }
        AAssetDir_close(dir);
    }

    // No manifest means no version to trust: the marker records "none", and the next launch
    // extracts again rather than assuming an unlisted APK's assets are unchanged.
    const std::string marker = version.empty() ? std::string("none") : version;
    const std::string markerText = version.empty()
            ? AndroidOverlay::MarkerText(marker)
            : AndroidOverlay::MarkerTextWithStamps(marker, stamps);
    if (!AndroidOverlay::WriteTextAtomic(stamp, markerText)) {
        LOGE("OVERLAY: extracted %zu file(s) but could not write the completion marker", extracted);
        return releaseLock(false);
    }
    LOGI("OVERLAY: extracted %zu file(s), %llu bytes, version %s, verified", extracted,
            extractedBytes, marker.c_str());
    startupStage("OVERLAY_EXTRACT", "ok", "files=%zu bytes=%llu version=%s",
            extracted, extractedBytes, marker.c_str());
    return releaseLock(true);
}

/** The fonts the APK carries are the only ones Android gives us.  GlyphRasteriserClass looks at
 *  registered files first, by family name, so this is what its substitution table would be. */
static void registerBundledFonts(const std::string &fontDirectory)
{
    DIR *dir = opendir(fontDirectory.c_str());
    if (dir == NULL) {
        LOGW("no bundled fonts at %s", fontDirectory.c_str());
        return;
    }
    int registered = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        const std::string name = entry->d_name;
        if (name.size() < 5)
            continue;
        std::string lower = name;
        for (size_t i = 0; i < lower.size(); ++i)
            lower[i] = (char)tolower((unsigned char)lower[i]);
        if (lower.compare(lower.size() - 4, 4, ".ttf") != 0 && lower.compare(lower.size() - 4, 4, ".otf") != 0)
            continue;
        const std::string path = fontDirectory + "/" + name;
        if (GlyphRasteriserClass::Register_Font_File(path.c_str()))
            ++registered;
        else
            LOGW("could not register font %s", path.c_str());
    }
    closedir(dir);
    LOGI("registered %d bundled fonts from %s", registered, fontDirectory.c_str());
}

/* Nothing in this repository ships a font, and a build with no font registered draws no text at
 * all: the .wnd files ask for Arial, Courier New and Arial Unicode MS, none of which Android has
 * under those names.  So take the device's own: Roboto is AOSP's sans face and is present on every
 * Android, DroidSansFallback/Noto CJK cover the languages whose builds ship them, and
 * GlyphRasteriserClass' Android fallback sends any face it cannot match to the first regular file
 * registered here.  Bundled fonts are registered first, so they still win when an APK carries them. */
static void registerSystemFonts(void)
{
    static const char *const candidates[] = {
        "/system/fonts/Roboto-Regular.ttf",
        "/system/fonts/Roboto-Bold.ttf",
        "/system/fonts/RobotoCondensed-Regular.ttf",
        "/system/fonts/RobotoCondensed-Bold.ttf",
        "/system/fonts/NotoSerif-Regular.ttf",
        "/system/fonts/DroidSansFallback.ttf",
        "/system/fonts/NotoSansCJK-Regular.ttc",
        "/system/fonts/NotoSansSymbols-Regular.ttf",
    };
    int registered = 0;
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        if (access(candidates[i], R_OK) != 0)
            continue;
        if (GlyphRasteriserClass::Register_Font_File(candidates[i]))
            ++registered;
    }
    if (registered == 0)
        LOGE("no system font could be registered: the UI will draw no text");
    else
        LOGI("registered %d system fonts", registered);
}

/** The engine's stderr, in the app's own external files directory, not the game installation and
 *  not the overlay.  The previous session is rotated first; line buffering keeps the last lines a
 *  failed start wrote visible even if the process is killed. */
static void redirectEngineStderrAndroid(void)
{
    if (g_internalDataPath.empty()) {
        LOGE("ENGINE_LOG: no application storage; stderr stays on logcat only");
        return;
    }
    const std::string logs = g_internalDataPath + "/logs";
    if (!makeDirectories(logs)) {
        LOGE("ENGINE_LOG: cannot make %s", logs.c_str());
        return;
    }
    const std::string logPath = logs + "/generals-stderr.log";
    const std::string prevPath = logs + "/generals-stderr-prev.log";
    rename(logPath.c_str(), prevPath.c_str());
    if (freopen(logPath.c_str(), "w", stderr) == NULL) {
        LOGE("ENGINE_LOG: cannot open %s: %s", logPath.c_str(), strerror(errno));
        return;
    }
    setvbuf(stderr, NULL, _IOLBF, 0);
    LOGI("ENGINE_LOG: %s (previous: %s)", logPath.c_str(), prevPath.c_str());
    fprintf(stderr, "=== Zero Hour Reforged engine log ===\n");
    fprintf(stderr, "build=%s\n", ZH_BUILD_COMMIT);
    fflush(stderr);
}

/** The engine's canonical user-data directory, logged and then used for the Options.ini seed. */
static void logUserDataResolverAndroid(void)
{
    char resolved[4096];
    if (findUserDataDirectory(resolved, sizeof(resolved))) {
        LOGI("USER_DATA_RESOLVER: findUserDataDirectory -> %s", resolved);
        if (!g_userDataPath.empty()) {
            // The resolver appends the engine's trailing separator; compare without it.
            std::string normalized = resolved;
            while (!normalized.empty() && (normalized[normalized.size() - 1] == '/'
                    || normalized[normalized.size() - 1] == '\\'))
                normalized.erase(normalized.size() - 1);
            if (normalized != g_userDataPath)
                LOGW("USER_DATA_RESOLVER: %s does not match the launcher's %s",
                        normalized.c_str(), g_userDataPath.c_str());
        }
    } else {
        LOGE("USER_DATA_RESOLVER: findUserDataDirectory failed");
    }
    char registry[4096];
    if (findRegistryFile(registry, sizeof(registry)))
        LOGI("REGISTRY_FILE: %s", registry);
    else
        LOGE("REGISTRY_FILE: findRegistryFile failed");
}

/** Copies DefaultOptions.ini from the APK overlay once, atomically, and never over an existing
 *  player file.  A missing template is not fatal: the engine has built-in defaults. */
static void seedUserOptionsAndroid(void)
{
    if (g_userDataPath.empty())
        return;
    if (!makeDirectories(g_userDataPath)) {
        LOGE("OPTIONS: cannot make user-data directory %s", g_userDataPath.c_str());
        return;
    }
    const std::string options = g_userDataPath + "/Options.ini";
    if (access(options.c_str(), F_OK) == 0) {
        LOGI("OPTIONS: existing %s preserved", options.c_str());
        return;
    }
    const std::string defaults = g_internalDataPath + "/Assets/DefaultOptions.ini";
    if (access(defaults.c_str(), R_OK) != 0) {
        LOGW("OPTIONS: no %s to seed from; the engine will use its built-in defaults", defaults.c_str());
        return;
    }
    const std::string temporary = options + ".tmp";
    int in = open(defaults.c_str(), O_RDONLY);
    if (in < 0) {
        LOGE("OPTIONS: cannot open %s: %s", defaults.c_str(), strerror(errno));
        return;
    }
    int out = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) {
        LOGE("OPTIONS: cannot create %s: %s", temporary.c_str(), strerror(errno));
        close(in);
        return;
    }
    bool ok = true;
    char buffer[8192];
    ssize_t read;
    while ((read = ::read(in, buffer, sizeof(buffer))) > 0) {
        ssize_t written = 0;
        while (written < read) {
            const ssize_t n = ::write(out, buffer + written, (size_t)(read - written));
            if (n <= 0) { ok = false; break; }
            written += n;
        }
        if (!ok) break;
    }
    if (read < 0) ok = false;
    if (ok && fsync(out) != 0) ok = false;
    close(out);
    close(in);
    if (!ok || rename(temporary.c_str(), options.c_str()) != 0) {
        unlink(temporary.c_str());
        LOGE("OPTIONS: could not seed %s: %s", options.c_str(), strerror(errno));
        return;
    }
    LOGI("OPTIONS: seeded %s from %s", options.c_str(), defaults.c_str());
}

// main ================================================================================
int main(int argc, char *argv[])
{
    GameSpeed_markMainStarted();
    startupStage("NATIVE_MAIN", "begin", "SDL_main entered, argc=%d", argc);
    AndroidRunStage("NATIVE_MAIN_ENTERED", "SDL_main entered");

    // java.* put the writable roots in the environment before SDLActivity loaded this library;
    // androidSetupJni is the native half of the same hand-off, and also fills the paths this
    // process logs.  The engine's signal handler is installed after it so its crash report has
    // the user-data path, not an empty one and not the player's read-only installation.  A JNI
    // failure is terminal: storage is not "ok" just because the call returned.
    std::string jniFailure;
    if (!androidSetupJni(jniFailure)) {
        startupStage("STORAGE", "failed", "%s", jniFailure.c_str());
        installCrashHandlers();
        reportStartupFailure("The Android start-up interface is unavailable: " + jniFailure);
        return 1;
    }
    startupStage("STORAGE", "ok", "application=%s user_data=%s launch_known=%d",
            g_internalDataPath.empty() ? "(missing)" : g_internalDataPath.c_str(),
            g_userDataPath.empty() ? "(missing)" : g_userDataPath.c_str(),
            s_launchNs > 0 ? 1 : 0);
    installCrashHandlers();
    startupStage("CRASH_HANDLER", "ok", "installed, report=%s",
            g_userDataPath.empty() ? "(no writable user data)" : (g_userDataPath + "/ReleaseCrashInfo.txt").c_str());

    if (g_userDataPath.empty() || !makeDirectories(g_userDataPath)) {
        const std::string problem = "The game's writable user-data directory is unavailable: "
                + (g_userDataPath.empty() ? std::string("the activity returned no path") : g_userDataPath);
        startupStage("STORAGE", "failed", "%s", problem.c_str());
        reportStartupFailure(problem);
        return 1;
    }

    // A graphics test, not a game.  The launcher starts this process with ZH_GRAPHICS_PROBE set to
    // the backend to test; the probe runs that backend's real device on SDL's own surface, draws a
    // frame, presents it, writes its report beside the launcher's configuration, and returns.  The
    // engine never starts, and the saved backend is not consulted: a test must not switch the game.
    if (const char *probe = getenv("ZH_GRAPHICS_PROBE")) {
        startupStage("GRAPHICS_PROBE", "begin", "backend=%s", probe);
        const std::string report = Graphics_Probe_Run(probe);
        const std::string path = Graphics_Probe_Path(g_internalDataPath, probe);
        if (!path.empty()) {
            makeDirectories(g_internalDataPath + "/config");
            // Written beside the report and renamed into place: the launcher polls for the file and
            // must never read a half-written one.
            const std::string temp = path + ".tmp";
            FILE *file = fopen(temp.c_str(), "wb");
            if (file != NULL) {
                fwrite(report.data(), 1, report.size(), file);
                fclose(file);
                if (rename(temp.c_str(), path.c_str()) != 0) {
                    remove(temp.c_str());
                    LOGW("GRAPHICS_PROBE: could not move %s into place", path.c_str());
                }
            } else {
                LOGW("GRAPHICS_PROBE: could not write %s", path.c_str());
            }
        }
        startupStage("GRAPHICS_PROBE", report.compare(0, 4, "PASS") == 0 ? "ok" : "failed", "%s",
                report.c_str());
        fprintf(stderr, "GRAPHICS_PROBE\n%s\n", report.c_str());
        return 0;
    }

    // The one locale category the game may set (C2): dates in replay and save lists.
    setlocale(LC_TIME, "");

    SDL_SetAppMetadata("Zero Hour Reforged", VERSION_STRING, "com.ports.zerohourreforged");

    redirectEngineStderrAndroid();
    logUserDataResolverAndroid();

    // SdlGameEngine reports a failed SDL start through this; the launcher is the only UI that can
    // show it when SDL's video did not come up.
    TheAndroidStartupFailureHook = AndroidReportStartupFailure;

    // What SDL3 delivered to this entry point: SDLActivity.getArguments() returns the launcher's
    // "-root <staged folder>", nativeRunMain() copies each Java string into argv[1..] whole (no splitting on
    // spaces) with "app_process" as argv[0], and SDL_RunApp calls this SDL_main with exactly that argc/argv.
    // The count is what the hand-off is checked by; the folder itself is logged by PosixInstallRoot.
    LOGI("SDL3 delivered %d launch argument(s) to SDL_main", argc - 1);
    LOGI("native main: startup begins");

    try {
        TheUnicodeStringCriticalSection = &critSec2;
        TheDmaCriticalSection = &critSec3;
        TheMemoryPoolCriticalSection = &critSec4;
        TheDebugLogCriticalSection = &critSec5;

        startupStage("OVERLAY", "begin", "extracting or verifying the APK overlay");
        std::vector<std::string> overlays;
        if (!chooseOverlaysAndroid(overlays)) {
            const std::string problem = "The game's APK overlay could not be extracted or verified. "
                    "crash.log names the asset that failed.";
            startupStage("OVERLAY", "failed", "%s", problem.c_str());
            reportStartupFailure(problem);
            return 1;
        }
        startupStage("OVERLAY", "ok", "%zu overlay(s)", overlays.size());
        seedUserOptionsAndroid();

        startupStage("INSTALL_ROOT", "begin", "resolving -root");
        std::string root, generalsRoot;
        if (!chooseInstallRootAndroid(argc, argv, root, generalsRoot)) {
            startupStage("INSTALL_ROOT", "failed", "no usable install root");
            return 1;
        }
        startupStage("INSTALL_ROOT", "ok", "%s", root.c_str());
        g_zeroHourRootPath = root;
        LOGI("native game root: %s", root.c_str());
        if (!generalsRoot.empty())
            LOGI("native base game root: %s", generalsRoot.c_str());

        if (chdir(root.c_str()) != 0) {
            char problem[512];
            snprintf(problem, sizeof(problem), "The game folder cannot be opened: %s (%s).",
                    root.c_str(), strerror(errno));
            LOGE("cannot use '%s' as the install root: %s", root.c_str(), strerror(errno));
            startupStage("INSTALL_ROOT", "failed", "chdir %s: %s", root.c_str(), strerror(errno));
            reportStartupFailure(problem);
            return 1;
        }
        startupStage("INSTALL_ROOT", "ok", "working directory %s", root.c_str());

        PosixPath_Set_Overlays(overlays);
        for (size_t i = 0; i < overlays.size(); ++i)
            LOGI("overlay %zu: %s", i, overlays[i].c_str());

        // The install is the player's own folder: never written to (P1 step 2).  The runtime's
        // writable files go through the user-data directory, which is absolute and unaffected.
        PosixPath_Set_Root_Read_Only(TRUE);
        startupStage("READ_ONLY_ROOT", "ok", "enabled for %s", root.c_str());

        // Android is always borderless fullscreen; there is no window to dress.
        s_windowRequest.windowed = TRUE;
        s_windowRequest.borderless = TRUE;
        s_windowRequest.headless = FALSE;
        s_windowRequest.hidden = FALSE;
        s_windowRequest.offscreen = FALSE;

        DEBUG_INIT(DEBUG_FLAGS_DEFAULT);
        DEBUG_ASSERTCRASH(GameSpeed_readsBeforeMain() == 0,
            ("%d reads of the game speed before main: a dynamic initialiser caches it", GameSpeed_readsBeforeMain()));
        initMemoryManager();

        TheVersion = NEW Version;
        TheVersion->setVersion(VERSION_MAJOR, VERSION_MINOR, VERSION_BUILDNUM, VERSION_LOCALBUILDNUM,
            AsciiString(VERSION_BUILDUSER), AsciiString(VERSION_BUILDLOC),
            AsciiString(__TIME__), AsciiString(__DATE__));

        if (!takeOneCopyLockAndroid()) {
            DEBUG_LOG(("Generals is already running...Bail!\n"));
            startupStage("ONE_COPY_LOCK", "failed", "another instance owns the lock");
            reportStartupFailure("Another instance of Zero Hour Reforged is already running.");
            delete TheVersion;
            TheVersion = NULL;
            shutdownMemoryManager();
            DEBUG_SHUTDOWN();
            return 1;
        }
        DEBUG_LOG(("Create GeneralsMutex okay.\n"));
        DEBUG_LOG(("CRC message is %d\n", GameMessage::MSG_LOGIC_CRC));

        startupStage("GAMEMAIN", "begin", "engine initialization");
        GameMain(argc, argv);
        startupStage("GAMEMAIN", "ok", "the engine returned");
        // The engine's own thread says how the session ended.  A start that failed already has its
        // FAILED record with the reason; it is never overwritten by a neutral "it returned".
        if (s_engineReady) {
            AndroidRunStage("EXITED", "the engine returned; the player ended the session");
        } else if (!s_failureReported) {
            AndroidRunStage("EXITED", "the native entry point returned before the engine was ready");
        }
        releaseOneCopyLockAndroid();
        SdlGameEngine_releaseWindow();

        delete TheVersion;
        TheVersion = NULL;

#ifdef MEMORYPOOL_DEBUG
        TheMemoryPoolFactory->debugMemoryReport(REPORT_POOLINFO | REPORT_POOL_OVERFLOW | REPORT_SIMPLE_LEAKS, 0, 0);
#endif
#if defined(_DEBUG) || defined(_INTERNAL)
        TheMemoryPoolFactory->memoryPoolUsageReport("AAAMemStats");
#endif

        shutdownMemoryManager();
        DEBUG_SHUTDOWN();
    } catch (const INIException &e) {
        const std::string why = e.mFailureMessage ? e.mFailureMessage : "Uncaught INI exception in main";
        startupStage("FATAL", "failed", "INI exception: %s", why.c_str());
#if defined(ZH_PLATFORM_ANDROID)
        releaseOneCopyLockAndroid();
        reportStartupFailure(why);
        return 1;
#else
        RELEASE_CRASH((why.c_str()));
#endif
    } catch (ErrorCode ec) {
        char why[64];
        snprintf(why, sizeof(why), "Uncaught ErrorCode 0x%08x in main", (UnsignedInt)ec);
        startupStage("FATAL", "failed", "%s", why);
#if defined(ZH_PLATFORM_ANDROID)
        releaseOneCopyLockAndroid();
        reportStartupFailure(why);
        return 1;
#else
        RELEASE_CRASH((why));
#endif
    } catch (...) {
        startupStage("FATAL", "failed", "Uncaught exception in main");
#if defined(ZH_PLATFORM_ANDROID)
        releaseOneCopyLockAndroid();
        reportStartupFailure("The engine stopped with an uncaught error; see crash.log for the stack.");
        return 1;
#else
        RELEASE_CRASH(("Uncaught exception in main"));
#endif
    }

    TheUnicodeStringCriticalSection = NULL;
    TheDmaCriticalSection = NULL;
    TheMemoryPoolCriticalSection = NULL;
    TheDebugLogCriticalSection = NULL;

    startupStage("NATIVE_EXIT", "ok", "SDL_main returning");
    return 0;
}

// Install Root & Overlays ============================================================
static bool chooseInstallRootAndroid(int argc, char *argv[], std::string &outRoot, std::string &outGeneralsRoot)
{
    // The folder comes from the launcher, and only from the launcher: it picked the player's Zero Hour
    // folder, validated it, and passes its real path as "-root <folder>" (and a separately chosen base
    // game as "-generals <folder>") through SDL's arguments.  There is no known place to guess and no
    // picker to open here - PosixChooseInstallRoot's Android branch answers from those arguments or not
    // at all.
    PosixInstallRequest request;
    request.executableDirectory = g_internalDataPath;
    request.insideAppBundle = true;
    request.home = g_internalDataPath;

    if (!g_internalDataPath.empty())
        request.forbidden.push_back(g_internalDataPath);

    std::vector<std::string> overlays;
    chooseOverlaysAndroid(overlays);
    request.forbidden.insert(request.forbidden.end(), overlays.begin(), overlays.end());

    char registry[4096];
    request.registryFile = findRegistryFile(registry, sizeof(registry)) ? registry : "";
    // The selected folder is the install: it must contain the base game, not lean on a desktop path.
    request.validateAgainstRegistry = false;

    // The arguments SDL delivered, in their order, one string each: "-root" and the selected folder stay
    // two arguments, and a folder with spaces in its name stays one.  This is the whole of the hand-off on
    // the native side; nothing is re-derived from a preference or a default.
    request.arguments = PosixInstallArguments(argc, argv);
    // What the launcher selected was validated before the engine started, so an explicit -root here has
    // to be that install: a folder that merely exists is not enough to start the engine on.
    request.validateArgumentRoot = true;

    // The launcher owns the picker; the desktop chooser is not used on Android.
    request.chooser = NULL;
    request.chooserContext = NULL;

    LOGI("install root: %zu argument(s) from SDL", request.arguments.size());

    PosixInstallChoice choice;
    if (!PosixChooseInstallRoot(request, choice)) {
        const std::string problem = choice.problem.empty()
            ? "The game needs the folder Command & Conquer Generals Zero Hour is installed in."
            : choice.problem;
        LOGE("install root selection failed: %s", problem.c_str());
        // The launcher is where the folder is chosen and where a failure can be acted on, so it shows the
        // reason; SDL's box is only for the case where the activity cannot take the message at all.
        if (!reportStartupFailure(problem))
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Zero Hour Reforged", problem.c_str(), NULL);
        return false;
    }
    LOGI("install root resolved: %s", choice.root.c_str());

    if (choice.writeInstallPath && !writeRegistryFile(registryFileKey("", AsciiString::TheEmptyString,
            AsciiString("InstallPath")), AsciiString(choice.root.c_str()))) {
        LOGW("could not remember the install path in Registry.ini");
    }
    if (choice.writeGeneralsInstallPath && !writeRegistryFile(registryFileKey("Generals\\", AsciiString::TheEmptyString,
            AsciiString("InstallPath")), AsciiString(choice.generals.c_str()))) {
        LOGW("could not remember the Generals install path in Registry.ini");
    }

    outRoot = choice.root;
    outGeneralsRoot = choice.generals;
    return true;
}

/** The extraction used to land in <internal>/overlay.  Moving it keeps the 186 MB copy, and the
 *  completion marker inside it travels along, so the new name is trusted at once instead of
 *  extracting everything again.  Anything that fails here costs one extraction, never the data. */
static void adoptPreviousExtractionName(const std::string &destDir, const std::string &previous)
{
    struct stat st;
    if (stat((destDir + "/.extracted").c_str(), &st) == 0)
        return;   // a real extraction already sits at the new name
    if (stat(previous.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
        return;
    // The launcher's storage preflight makes the application's folders before the game starts, so
    // the new name usually exists as an empty placeholder.  Only an empty one can give way.
    if (rmdir(destDir.c_str()) != 0 && stat(destDir.c_str(), &st) == 0) {
        LOGW("OVERLAY: %s is in the way of the earlier extraction; extracting again", destDir.c_str());
        return;
    }
    if (rename(previous.c_str(), destDir.c_str()) == 0) {
        LOGI("OVERLAY: moved the earlier extraction %s to %s", previous.c_str(), destDir.c_str());
    } else {
        LOGW("OVERLAY: cannot move %s to %s: %s; extracting again instead", previous.c_str(),
                destDir.c_str(), strerror(errno));
    }
}

static bool chooseOverlaysAndroid(std::vector<std::string> &overlays)
{
    if (g_internalDataPath.empty()) {
        LOGE("no internal storage path: cannot place the overlay");
        return false;
    }

    const std::string apkOverlay = g_internalDataPath + "/Assets";
    adoptPreviousExtractionName(apkOverlay, g_internalDataPath + "/overlay");
    // The extractor itself decides whether the staged copy is current; a failure here means the
    // APK's own data is incomplete, and the game must not start on a partial overlay.
    if (!extractApkAssetsOverlay(apkOverlay)) {
        LOGE("failed to extract the APK overlay");
        return false;
    }
    overlays.push_back(apkOverlay);

    registerBundledFonts(apkOverlay + "/fonts");
    registerSystemFonts();

    // The player's own art lives in USER_DATA_STORAGE/ReforgedArt, never in application storage
    // and never in the packaged overlay.  It is a separate, later overlay so it wins over the APK's
    // own art; an empty folder is harmless.
    const std::string userArt = g_userDataPath.empty() ? std::string() : g_userDataPath + "/ReforgedArt";
    struct stat st;
    if (!userArt.empty() && stat(userArt.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
        overlays.push_back(userArt);
        LOGI("REFORGED_ART: user overlay %s", userArt.c_str());
    } else {
        LOGI("REFORGED_ART: no user overlay at %s; original textures will be used",
                userArt.empty() ? "(no user-data directory)" : userArt.c_str());
    }

    return true;
}

// One-Copy Lock ======================================================================
static int s_oneCopyLockFd = -1;

static Bool takeOneCopyLockAndroid(void)
{
    const std::string lockPath = g_internalDataPath + "/Generals-" GENERALS_GUID ".lock";
    const int fd = open(lockPath.c_str(), O_CREAT | O_RDWR, 0644);
    if (fd < 0) {
        LOGW("could not create the lock file: %s", strerror(errno));
        return TRUE;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        const bool heldElsewhere = (errno == EWOULDBLOCK || errno == EAGAIN);
        close(fd);
        if (heldElsewhere) {
            LOGE("another instance is running");
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Zero Hour Reforged",
                "Another instance of the game is already running.", NULL);
            return FALSE;
        }
        return TRUE;
    }
    s_oneCopyLockFd = fd;   // held until this engine run ends; see releaseOneCopyLockAndroid
    return TRUE;
}

static void releaseOneCopyLockAndroid(void)
{
    if (s_oneCopyLockFd >= 0) {
        close(s_oneCopyLockFd);
        s_oneCopyLockFd = -1;
    }
}

// CreateGameEngine ===================================================================
GameEngine *CreateGameEngine(void)
{
    return NEW SdlGameEngine(s_windowRequest);
}
