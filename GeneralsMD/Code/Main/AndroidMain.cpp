/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Modified 2026 by İlyas Akın for the Android port: based on PosixMain.cpp, copyright 2026 İlyas Akın; see NOTICE.md and the git history.

// FILE: AndroidMain.cpp ////////////////////////////////////////////////////////////////////////////
// Desc:   The game's entry point on Android (C2): NativeActivity android_main with lifecycle handling.
///////////////////////////////////////////////////////////////////////////////////////////////////

/* One main for Android, using SDL3's NativeActivity support.
 * It follows PosixMain.cpp step for step, adapting for Android's lifecycle:
 *
 *  - No main(): entry is android_main(struct android_app* app) provided by SDL3.
 *  - Lifecycle: onStart/onResume -> run game; onPause -> pause audio, save state; onStop -> shutdown.
 *  - Window: SDL3 creates ANativeWindow; we use SDL_GPU with Vulkan.
 *  - Input: Touch -> mouse emulation; Gamepad via SDL_GAMEPAD; Virtual keyboard via SDL_TEXTINPUT.
 *  - Storage: Internal storage (/data/data/.../files) for writes; SAF for Zero Hour folder picking.
 *  - No fork/exec: single process, state saved/restored across lifecycle.
 *
 * The install root is the internal storage files directory. "-root" is not used; instead the
 * first launch uses SDL's folder dialog (SAF) to pick the Zero Hour folder, persisted via
 * Registry.ini in internal storage. The fork's overlay is packaged in the APK assets.
 */

#include <SDL3/SDL_main.h>        // Provides android_main() and SDL_Android_Init()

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
#include "Common/WindowMode.h"
#include "SdlDevice/Common/SdlGameEngine.h"
#include "BuildVersion.h"
#include "GeneratedVersion.h"

#include <android/native_activity.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <vector>
#include <mutex>
#include <atomic>
#include <thread>

#include "posixpath.h"
#include "Common/RegistryFile.h"
#include "PosixDevice/Common/PosixInstallRoot.h"

#define LOG_TAG "ZeroHourReforged"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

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

// Android-specific globals
static struct android_app *g_androidApp = NULL;
static AAssetManager *g_assetManager = NULL;
static std::string g_internalDataPath;
static std::string g_zeroHourRootPath;
static std::mutex g_lifecycleMutex;
static std::condition_variable g_lifecycleCV;
static bool g_resumeRequested = false;
static bool g_pauseRequested = false;
static bool g_destroyRequested = false;
static bool g_gameRunning = false;
static std::thread *g_gameThread = nullptr;
static std::atomic<bool> g_gameThreadShouldExit{false};

// WinMain's GENERALS_GUID, the name of a lock file in internal storage.
#define GENERALS_GUID "685EAFF2-3216-4265-B047-251C5F4B82F3"

/// Android lifecycle state
enum AndroidLifecycleState {
    STATE_UNINITIALIZED,
    STATE_INITIALIZED,
    STATE_RUNNING,
    STATE_PAUSED,
    STATE_STOPPED
};
static AndroidLifecycleState g_lifecycleState = STATE_UNINITIALIZED;

/// Forward declarations
static void android_handle_cmd(struct android_app *app, int32_t cmd);
static int32_t android_handle_input(struct android_app *app, AInputEvent *event);
static bool chooseInstallRootAndroid(std::string &outRoot, std::string &outGeneralsRoot);
static bool chooseOverlaysAndroid(std::vector<std::string> &overlays);
static Bool takeOneCopyLockAndroid(void);
static void gameThreadMain(int argc, char *argv[]);
static void pauseGame(void);
static void resumeGame(void);
static void shutdownGame(void);

// SdlGameEngine lifecycle callback (defined in SdlGameEngine.cpp)
#if defined(ZH_PLATFORM_ANDROID)
extern void SdlGameEngine_handleAndroidLifecycleEvent(int event);
extern void SdlGameEngine_pauseAudioVideo(void);
extern void SdlGameEngine_resumeAudioVideo(void);
extern void SdlGameEngine_shutdownAudioVideo(void);
#endif

// android_main =======================================================================
/** Android entry point via SDL3's NativeActivity glue.
 *  SDL3 provides android_main() which calls SDL_Android_Init() and then our callback.
 *  We override SDL's default by defining SDL_MAIN_HANDLED and providing our own.
 */
extern "C" void android_main(struct android_app *app)
{
    g_androidApp = app;
    g_assetManager = app->activity->assetManager;
    g_internalDataPath = app->activity->internalDataPath;

    LOGI("android_main: internalDataPath=%s", g_internalDataPath.c_str());

    // Set up command and input handlers
    app->onAppCmd = android_handle_cmd;
    app->onInputEvent = android_handle_input;

    // Initialize SDL (this also initializes the NativeActivity glue)
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_HAPTIC | SDL_INIT_SENSOR)) {
        LOGE("SDL_Init failed: %s", SDL_GetError());
        return;
    }

    // Set app metadata for desktop integration
    SDL_SetAppMetadata("Zero Hour Reforged", VERSION_STRING, "io.github.olcayseygan.ZeroHourReforged");

    // The locale category the game may set (port rule; C2): dates in replay/save lists
    setlocale(LC_TIME, "");

    // Wait for the first onResume (window created) before starting the game
    std::unique_lock<std::mutex> lock(g_lifecycleMutex);
    while (g_lifecycleState != STATE_RUNNING && !g_destroyRequested) {
        g_lifecycleCV.wait(lock);
    }

    if (g_destroyRequested) {
        SDL_Quit();
        return;
    }

    // Start the game thread (joinable, not detached)
    g_gameThreadShouldExit = false;
    g_gameThread = new std::thread(gameThreadMain, 0, nullptr);

    // Main loop: process Android events
    int events;
    struct android_poll_source *source;
    while (!g_destroyRequested) {
        // Wait for events with timeout to allow periodic checks
        int timeout = g_gameRunning ? 16 : -1; // ~60fps when running, block when paused
        if (ALooper_pollAll(timeout, NULL, &events, (void**)&source) >= 0) {
            if (source) {
                source->process(app, source);
            }
        }

        // Check for lifecycle requests
        if (g_pauseRequested) {
            pauseGame();
            g_pauseRequested = false;
        }
        if (g_resumeRequested) {
            resumeGame();
            g_resumeRequested = false;
        }
        if (g_destroyRequested) {
            shutdownGame();
            break;
        }
    }

    // Signal game thread to exit and wait for it
    g_gameThreadShouldExit = true;
    if (g_gameThread) {
        g_gameThread->join();
        delete g_gameThread;
        g_gameThread = nullptr;
    }

    SDL_Quit();
    LOGI("android_main: exited cleanly");
}

// Android Command Handler ============================================================
static void android_handle_cmd(struct android_app *app, int32_t cmd)
{
    LOGI("android_handle_cmd: cmd=%d", cmd);

    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            // Window is being created, ready to draw
            LOGI("APP_CMD_INIT_WINDOW: window=%p", app->window);
            {
                std::lock_guard<std::mutex> lock(g_lifecycleMutex);
                if (g_lifecycleState == STATE_UNINITIALIZED) {
                    g_lifecycleState = STATE_INITIALIZED;
                }
            }
            g_lifecycleCV.notify_all();
            break;

        case APP_CMD_TERM_WINDOW:
            // Window is being destroyed
            LOGI("APP_CMD_TERM_WINDOW");
            {
                std::lock_guard<std::mutex> lock(g_lifecycleMutex);
                g_destroyRequested = true;
            }
            g_lifecycleCV.notify_all();
            break;

        case APP_CMD_START:
            LOGI("APP_CMD_START");
            break;

        case APP_CMD_RESUME:
            LOGI("APP_CMD_RESUME");
            {
                std::lock_guard<std::mutex> lock(g_lifecycleMutex);
                if (g_lifecycleState == STATE_INITIALIZED || g_lifecycleState == STATE_PAUSED) {
                    g_lifecycleState = STATE_RUNNING;
                    g_resumeRequested = true;
                }
            }
            g_lifecycleCV.notify_all();
            break;

        case APP_CMD_PAUSE:
            LOGI("APP_CMD_PAUSE");
            {
                std::lock_guard<std::mutex> lock(g_lifecycleMutex);
                if (g_lifecycleState == STATE_RUNNING) {
                    g_lifecycleState = STATE_PAUSED;
                    g_pauseRequested = true;
                }
            }
            g_lifecycleCV.notify_all();
            break;

        case APP_CMD_STOP:
            LOGI("APP_CMD_STOP");
            {
                std::lock_guard<std::mutex> lock(g_lifecycleMutex);
                g_lifecycleState = STATE_STOPPED;
            }
            break;

        case APP_CMD_DESTROY:
            LOGI("APP_CMD_DESTROY");
            {
                std::lock_guard<std::mutex> lock(g_lifecycleMutex);
                g_destroyRequested = true;
            }
            g_lifecycleCV.notify_all();
            break;

        case APP_CMD_SAVE_STATE:
            // Save persistent state (game will handle its own saves)
            LOGI("APP_CMD_SAVE_STATE");
            break;

        case APP_CMD_LOW_MEMORY:
            LOGW("APP_CMD_LOW_MEMORY");
            break;

        case APP_CMD_CONFIG_CHANGED:
            LOGI("APP_CMD_CONFIG_CHANGED (rotation/resize)");
            // SDL handles window resize; game will recreate swapchain
            break;

        case APP_CMD_WINDOW_RESIZED:
            LOGI("APP_CMD_WINDOW_RESIZED");
            break;

        case APP_CMD_WINDOW_REDRAW_NEEDED:
            // Redraw needed (not used with SDL_GPU)
            break;

        case APP_CMD_GAINED_FOCUS:
            LOGI("APP_CMD_GAINED_FOCUS");
            break;

        case APP_CMD_LOST_FOCUS:
            LOGI("APP_CMD_LOST_FOCUS");
            break;

        default:
            LOGI("Unhandled cmd: %d", cmd);
            break;
    }
}

// Android Input Handler ==============================================================
static int32_t android_handle_input(struct android_app *app, AInputEvent *event)
{
    int32_t type = AInputEvent_getType(event);
    int32_t source = AInputEvent_getSource(event);

    // Let SDL handle input events (touch, gamepad, keyboard)
    // SDL_Android_OnInputEvent returns 1 if handled
    if (SDL_Android_OnInputEvent(event)) {
        return 1;
    }

    // Fallback: handle touch as mouse if SDL doesn't
    if (type == AINPUT_EVENT_TYPE_MOTION) {
        int32_t action = AMotionEvent_getAction(event);
        int32_t actionMasked = action & AMOTION_EVENT_ACTION_MASK;
        size_t pointerCount = AMotionEvent_getPointerCount(event);

        // Single touch -> mouse left button
        if (pointerCount == 1) {
            float x = AMotionEvent_getX(event, 0);
            float y = AMotionEvent_getY(event, 0);

            // SDL will synthesize mouse events from touch if SDL_HINT_MOUSE_TOUCH_EVENTS=1
            // We set this in SdlGameEngine initialization
        }
    }

    return 0; // Not handled
}

// Game Thread ========================================================================
static void gameThreadMain(int argc, char *argv[])
{
    LOGI("gameThreadMain: starting");

    try {
        // Initialize critical sections
        TheUnicodeStringCriticalSection = &critSec2;
        TheDmaCriticalSection = &critSec3;
        TheMemoryPoolCriticalSection = &critSec4;
        TheDebugLogCriticalSection = &critSec5;

        // Choose overlays (APK assets + user art)
        std::vector<std::string> overlays;
        if (!chooseOverlaysAndroid(overlays)) {
            LOGE("chooseOverlaysAndroid failed");
            return;
        }

        // Choose install root (SAF picker on first run)
        std::string root, generalsRoot;
        if (!chooseInstallRootAndroid(root, generalsRoot)) {
            LOGE("chooseInstallRootAndroid failed");
            return;
        }
        g_zeroHourRootPath = root;

        // Change to root directory (read-only)
        if (chdir(root.c_str()) != 0) {
            LOGE("chdir failed: %s", strerror(errno));
            return;
        }

        // Set up POSIX path overlays
        PosixPath_Set_Overlays(overlays);
        for (size_t i = 0; i < overlays.size(); ++i) {
            LOGI("overlay %zu: %s", i, overlays[i].c_str());
        }

        // Roots are read-only (P1 step 2)
        PosixPath_Set_Root_Read_Only(TRUE);

        // Window mode from Options.ini (handled by EarlyOptions)
        const int savedMode = getEarlyOptionInt("WindowMode", WINDOW_MODE_FULLSCREEN, 0, WINDOW_MODE_COUNT - 1);
        s_windowRequest.borderless = (savedMode == WINDOW_MODE_BORDERLESS);
        s_windowRequest.windowed = (savedMode != WINDOW_MODE_FULLSCREEN);
        // On Android, we always run "borderless fullscreen" (no window decorations)
        s_windowRequest.windowed = TRUE;
        s_windowRequest.borderless = TRUE;
        s_windowRequest.headless = FALSE;
        s_windowRequest.hidden = FALSE;
        s_windowRequest.offscreen = FALSE;

        // Start logging
        DEBUG_INIT(DEBUG_FLAGS_DEFAULT);
        DEBUG_ASSERTCRASH(GameSpeed_readsBeforeMain() == 0,
            ("%d reads of the game speed before main: a dynamic initialiser caches it", GameSpeed_readsBeforeMain()));
        initMemoryManager();

        // Version info
        TheVersion = NEW Version;
        TheVersion->setVersion(VERSION_MAJOR, VERSION_MINOR, VERSION_BUILDNUM, VERSION_LOCALBUILDNUM,
            AsciiString(VERSION_BUILDUSER), AsciiString(VERSION_BUILDLOC),
            AsciiString(__TIME__), AsciiString(__DATE__));

        // One-copy lock
        if (!takeOneCopyLockAndroid()) {
            DEBUG_LOG(("Generals is already running...Bail!\n"));
            delete TheVersion;
            TheVersion = NULL;
            shutdownMemoryManager();
            DEBUG_SHUTDOWN();
            return;
        }
        DEBUG_LOG(("Create GeneralsMutex okay.\n"));
        DEBUG_LOG(("CRC message is %d\n", GameMessage::MSG_LOGIC_CRC));

        // Install crash handlers (C5)
        installCrashHandlers();

        g_gameRunning = true;

        // Run the game main loop
        GameMain(0, nullptr);

        g_gameRunning = false;

        // Cleanup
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
        RELEASE_CRASH((e.mFailureMessage ? e.mFailureMessage : "Uncaught INI exception in main"));
    } catch (ErrorCode ec) {
        char why[64];
        snprintf(why, sizeof(why), "Uncaught ErrorCode 0x%08x in main", (UnsignedInt)ec);
        RELEASE_CRASH((why));
    } catch (...) {
        RELEASE_CRASH(("Uncaught exception in main"));
    }

    TheUnicodeStringCriticalSection = NULL;
    TheDmaCriticalSection = NULL;
    TheMemoryPoolCriticalSection = NULL;
    TheDebugLogCriticalSection = NULL;

    LOGI("gameThreadMain: exited");
}

// Lifecycle Helpers ==================================================================
static void pauseGame(void)
{
    LOGI("pauseGame: pausing audio, saving state");
    
    // Pause audio and video via SdlGameEngine
#if defined(ZH_PLATFORM_ANDROID)
    SdlGameEngine_pauseAudioVideo();
    SdlGameEngine_handleAndroidLifecycleEvent(APP_CMD_PAUSE);
#endif
    
    // Also pause miniaudio if available
    // TheAudio->loseFocus() is called by SdlGameEngine_handleAndroidLifecycleEvent
    
    // Save game state if in a match (handled by game logic)
    // SDL will handle GPU resource preservation
}

static void resumeGame(void)
{
    LOGI("resumeGame: resuming audio, restoring state");
    
    // Resume audio and video via SdlGameEngine
#if defined(ZH_PLATFORM_ANDROID)
    SdlGameEngine_handleAndroidLifecycleEvent(APP_CMD_RESUME);
    SdlGameEngine_resumeAudioVideo();
#endif
    
    // TheAudio->regainFocus() is called by SdlGameEngine_handleAndroidLifecycleEvent
    // SDL will recreate swapchain if needed
}

static void shutdownGame(void)
{
    LOGI("shutdownGame: full shutdown");
    g_destroyRequested = true;
    g_gameThreadShouldExit = true;
    
    // Shutdown audio and video via SdlGameEngine
#if defined(ZH_PLATFORM_ANDROID)
    SdlGameEngine_shutdownAudioVideo();
    SdlGameEngine_handleAndroidLifecycleEvent(APP_CMD_TERM_WINDOW);
#endif
    
    // Post quit message to game engine if it's running
    if (g_gameRunning && TheMessageStream) {
        TheMessageStream->appendMessage(GameMessage::MSG_META_DEMO_INSTANT_QUIT);
    }
    // Game thread will exit via GameMain returning
}

// Install Root & Overlays ============================================================
static bool chooseInstallRootAndroid(std::string &outRoot, std::string &outGeneralsRoot)
{
    // On Android, the "install root" is the Zero Hour folder chosen via SAF.
    // We store the choice in Registry.ini in internal storage.
    // The fork's overlay is in APK assets.

    PosixInstallRequest request;
    request.executableDirectory = g_internalDataPath;
    request.insideAppBundle = true; // APK is a package
    request.home = g_internalDataPath;

    // Forbidden: internal data path itself (we don't write there)
    request.forbidden.push_back(g_internalDataPath);

    // Overlays are handled separately
    std::vector<std::string> overlays;
    chooseOverlaysAndroid(overlays);
    request.forbidden.insert(request.forbidden.end(), overlays.begin(), overlays.end());

    // Registry.ini in internal storage
    char buffer[4096];
    findRegistryFile(buffer, sizeof(buffer));
    request.registryFile = buffer;

    // Chooser: SDL folder dialog (SAF on Android)
    request.chooser = chooseFolderWithSdl;
    std::string dialogFailure;
    request.chooserContext = &dialogFailure;

    // Unattended: never on Android (user must pick folder)
    request.chooser = chooseFolderWithSdl;

    PosixInstallChoice choice;
    if (!PosixChooseInstallRoot(request, choice)) {
        std::string problem = dialogFailure.empty() ? choice.problem
            : dialogFailure + "\n\nPlease select your Zero Hour folder.";
        LOGE("Install root selection failed: %s", problem.c_str());
        // Show error via SDL message box
        activateThisApp();
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Zero Hour Reforged", problem.c_str(), NULL);
        return FALSE;
    }

    // Persist choice
    if (choice.writeInstallPath && !writeRegistryFile(registryFileKey("", AsciiString::TheEmptyString,
            AsciiString("InstallPath")), AsciiString(choice.root.c_str()))) {
        LOGW("Could not remember install path in Registry.ini");
    }
    if (choice.writeGeneralsInstallPath && !writeRegistryFile(registryFileKey("Generals\\", AsciiString::TheEmptyString,
            AsciiString("InstallPath")), AsciiString(choice.generals.c_str()))) {
        LOGW("Could not remember Generals install path in Registry.ini");
    }

    outRoot = choice.root;
    outGeneralsRoot = choice.generals;
    return TRUE;
}

static bool chooseOverlaysAndroid(std::vector<std::string> &overlays)
{
    // 1. APK assets overlay (packaged fork data)
    //    Extracted to internal storage on first run
    std::string apkOverlay = g_internalDataPath + "/overlay";
    struct stat st;
    if (stat(apkOverlay.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        // Extract from assets
        if (!extractApkAssetsOverlay(apkOverlay)) {
            LOGE("Failed to extract APK assets overlay");
            return FALSE;
        }
    }
    overlays.push_back(apkOverlay);

    // 2. User art overlay (ReforgedArt in internal storage)
    std::string userArt = g_internalDataPath + "/ReforgedArt";
    if (stat(userArt.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
        overlays.push_back(userArt);
    }

    return TRUE;
}

static bool extractApkAssetsOverlay(const std::string &destDir)
{
    LOGI("Extracting APK assets overlay to %s", destDir.c_str());

    // Create destination directory
    mkdir(destDir.c_str(), 0755);

    // List assets in "overlay/" directory
    AAssetDir *assetDir = AAssetManager_openDir(g_assetManager, "overlay");
    if (!assetDir) {
        LOGW("No overlay/ directory in APK assets");
        return true; // Not an error, just no overlay
    }

    const char *filename;
    while ((filename = AAssetDir_getNextFileName(assetDir)) != NULL) {
        std::string assetPath = "overlay/" + std::string(filename);
        std::string destPath = destDir + "/" + filename;

        AAsset *asset = AAssetManager_open(g_assetManager, assetPath.c_str(), AASSET_MODE_BUFFER);
        if (!asset) {
            LOGW("Failed to open asset: %s", assetPath.c_str());
            continue;
        }

        off_t assetLen = AAsset_getLength(asset);
        const void *assetBuf = AAsset_getBuffer(asset);

        FILE *fp = fopen(destPath.c_str(), "wb");
        if (fp) {
            fwrite(assetBuf, 1, assetLen, fp);
            fclose(fp);
        } else {
            LOGE("Failed to write %s", destPath.c_str());
        }

        AAsset_close(asset);
    }

    AAssetDir_close(assetDir);
    LOGI("APK assets overlay extracted");
    return true;
}

// One-Copy Lock ======================================================================
static Bool takeOneCopyLockAndroid(void)
{
    std::string lockPath = g_internalDataPath + "/Generals-" GENERALS_GUID ".lock";
    int fd = open(lockPath.c_str(), O_CREAT | O_RDWR, 0644);
    if (fd < 0) {
        LOGW("Could not create lock file: %s", strerror(errno));
        return TRUE; // Don't block on lock failure
    }

    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        bool heldElsewhere = (errno == EWOULDBLOCK || errno == EAGAIN);
        close(fd);
        if (heldElsewhere) {
            LOGE("Another instance is running");
            // Show message box
            activateThisApp();
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Zero Hour Reforged",
                "Another instance of the game is already running.", NULL);
            return FALSE;
        }
        return TRUE;
    }

    // Keep fd open for process lifetime (leaked on exit, OK)
    return TRUE;
}

// App Activation (for message boxes) =================================================
#if defined(__APPLE__)
// Not used on Android
static void activateThisApp() {}
#else
static void activateThisApp() {
    // On Android, SDL_ShowSimpleMessageBox handles bringing to front
}
#endif

// JNI Helpers (for future use: vibration, intent launching, etc.) ====================
extern "C" {

JNIEXPORT void JNICALL
Java_io_github_olcayseygan_ZeroHourReforged_NativeBridge_nativeVibrate(JNIEnv *env, jclass clazz, jlong durationMs)
{
    if (SDL_HapticQuery(SDL_HAPTIC_VIBRATION)) {
        SDL_Haptic *haptic = SDL_HapticOpen(0);
        if (haptic) {
            SDL_HapticRumbleInit(haptic);
            SDL_HapticRumblePlay(haptic, 0.5f, (Uint32)durationMs);
            SDL_HapticClose(haptic);
        }
    }
}

JNIEXPORT void JNICALL
Java_io_github_olcayseygan_ZeroHourReforged_NativeBridge_nativeOpenURL(JNIEnv *env, jclass clazz, jstring url)
{
    const char *urlStr = env->GetStringUTFChars(url, NULL);
    // Launch browser intent via Java
    // Implementation would call back to Java side
    env->ReleaseStringUTFChars(url, urlStr);
}

} // extern "C"

// CreateGameEngine ===================================================================
GameEngine *CreateGameEngine(void)
{
    return NEW SdlGameEngine(s_windowRequest);
}