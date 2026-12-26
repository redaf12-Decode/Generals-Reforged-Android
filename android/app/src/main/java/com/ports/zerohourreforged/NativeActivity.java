/*
 * NativeActivity for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.drawable.ColorDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;
import android.view.Display;
import android.view.KeyEvent;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.WindowInsetsController;


import java.io.File;
import java.lang.ref.WeakReference;

/**
 * The game's activity: SDL3's SDLActivity, which loads the game's own shared library and calls its
 * SDL_main on a thread of its own, plus the application lifecycle the launcher hands it.
 *
 * <p>SDL3 no longer supports android.app.NativeActivity: SDLActivity is the Java half of SDL on
 * Android (audio devices, input, HID and the surface all come through it). Subclassing it, as SDL's
 * own README-android.md says, keeps all of that. What this class adds is deliberately small and
 * sits <em>around</em> SDL rather than in it:
 *
 * <ul>
 *   <li>the folder hand-off: the engine is rooted at the player's own installation
 *       ({@link GameFolderStore#gamePath}), a real path handed to SDL's native entry point as
 *       {@code -root}, with a separately chosen base game as {@code -generals}; the native start-up
 *       checks that it is the game and stops with the reason if it is not, instead of opening a
 *       picker of its own;
 *   <li>the start-up gate: a game is started once per process, and an activity that was reached
 *       without a validated folder sends the player to {@link SetupActivity} before the native
 *       thread ever starts;
 *   <li>audio focus: the game asks for it when it is in front, gives it back when it is not, and
 *       pauses the native thread when another app takes the sound away (a call, the headphones
 *       being unplugged), resuming it when focus comes back;
 *   <li>the window and surface lifecycle: immersive mode on focus, and a surface watcher that keeps
 *       an audio interruption paused across a surface change;
 *   <li>state restoration: the folder survives process death, and a duplicate launch delivered to
 *       an already running instance is ignored rather than initialized twice.
 * </ul>
 *
 * <p>Every SDL callback is still reached: each override calls {@code super} first (or last, where
 * SDL must see the old state), and SDL keeps ownership of the surface, input dispatch and the
 * native shutdown in {@code SDLActivity.onDestroy}.
 */
public class NativeActivity extends GeneralsSdlActivity {

    private static final String TAG = "GeneralsAndroid";

    private AudioFocusController audioFocus;
    private SurfaceWatcher surfaceWatcher;

    /**
     * The touchscreen's shortcut buttons, and the floating toolbox above them when the launcher has
     * that on for this game. Both are Android views over SDL's surface, built after super.onCreate
     * has put that surface in place. A layer the player has switched off is attached but GONE: a
     * GONE view takes no touches, and attaching it unconditionally is what lets the launcher's
     * switch turn it on later without restarting the match.
     */
    private HotkeyOverlayView hotkeyOverlay;
    private ToolboxOverlayView toolboxOverlay;

    private boolean resumed;
    private boolean hasWindowFocus;
    private boolean audioInterrupted;
    private boolean surfaceReady;
    private boolean destroyed;

    /** Set while the synthetic Escape for a system Back is down, so its up always follows. */
    private boolean escapeKeyDown;

    private boolean claimedGameStart;

    /**
     * Set when this attempt has already failed.  The activity then finishes normally instead of
     * killing its process: a process killed from {@code onDestroy} while its launch transaction is
     * still in flight is exactly what makes Android start the game activity again (the
     * {@code :game} restart loop).  The launcher owns process reclamation for a new attempt.
     */
    private volatile boolean startupFailed;

    /**
     * The launcher's identifier for this launch attempt, from the Intent.  Every record this
     * process writes carries it, so the launcher can tell this session's records from an older
     * one's and can never read a stale RUNNING as the result of the launch it just made.
     */
    private String runId = "";


    /** The previous timing mark, for each stage's own duration. */
    private long lastMarkNanos;

    /**
     * Set only by the native engine, through {@link #reportRunStage}, once a frame has reached the
     * display.  Java's {@code onResume} and SDL's arguments are not evidence of it.
     */
    private volatile boolean engineRunning;

    /**
     * The skeleton over SDL's surface while the engine initialises, and the handler that takes it
     * down: immediately when the load bar is on the display, or after a grace if the engine iterates
     * without one ({@link StartupHandoff}).  The view is touched on the main thread only; the native
     * thread signals through the handler and the volatile flag.
     */
    private StartupSkeletonView startupSkeleton;
    /** Set once the hand-off has happened, so a late attach cannot put the skeleton back up. */
    private volatile boolean startupHandoffDone;
    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private final Runnable skeletonFallback = this::removeSkeletonNow;

    /**
     * The up half of the Escape that onBackPressed injects. It is posted, not called inline, so
     * the engine's keyboard poll sees the down and the up in different frames, exactly as an
     * on-screen tap's TAP_HOLD_MS hold does. A Back pressed again while the key is still down is
     * ignored instead of queueing a duplicate down behind a held key; the first Back has already
     * acted, and the next press after the up goes through.
     */
    private final Runnable escapeKeyUp = new Runnable() {
        @Override
        public void run() {
            escapeKeyDown = false;
            if (!destroyed && !isFinishing()) {
                SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_ESCAPE);
            }
        }
    };

    /**
     * The audio focus listener, held here so the controller's weak reference has an owner. The
     * AudioManager holds the controller; the controller holds this weakly; this holds the activity.
     */
    private final AudioFocusController.Listener audioListener = new AudioListener();

    // --- Creation -------------------------------------------------------------------------

    @Override
    protected void attachBaseContext(Context newBase) {
        super.attachBaseContext(AppLanguage.wrap(newBase));
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        final int pid = android.os.Process.myPid();
        Intent intent = getIntent();
        if (intent != null) {
            String requested = intent.getStringExtra(GameRunJournal.EXTRA_RUN_ID);
            if (requested != null && !requested.isEmpty()) {
                runId = requested;
            }
            launchNanos = intent.getLongExtra(GameRunJournal.EXTRA_LAUNCH_NANOS, 0L);
        }
        if (runId.isEmpty()) {
            // Started outside the launcher (adb, a stale shortcut): the attempt still needs an
            // identifier of its own, so its records are not read as an older launch's.
            runId = GameRunJournal.newRunId();
        }
        startupMark(GameRunJournal.ACTIVITY_CREATE, "activity=" + getClass().getName());
        journal(GameRunJournal.ACTIVITY_CREATE, "activity=" + getClass().getName());
        try {
            createActivity(savedInstanceState, pid);
        } catch (RuntimeException | Error failure) {
            startupFailed = true;
            journal(GameRunJournal.FAILED, "java=" + failure.getClass().getName()
                    + " message=" + failure.getMessage());
            Log.e(TAG, "NativeActivity.onCreate failed", failure);
            // The default uncaught-exception handler writes the full stack.  Rethrow rather than
            // hiding the failure or claiming the game started.
            throw failure;
        }
    }

    private void createActivity(Bundle savedInstanceState, int pid) {
        // The native library's static constructors run inside super.onCreate, and the engine's
        // pre-main memory/debug initialisation asks for its user-data directory there.  Put the
        // two writable roots in the process environment before any of that can decide they are
        // unavailable.  /proc/self/exe and HOME are not useful on Android; these paths come from
        // the application's own context, not from a guess.
        applyNativeStorageEnvironment();
        // The theme's window is black.  Paint it the skeleton's graphite before SDL's surface exists,
        // so the frames between Activity creation and the skeleton attaching are not a black flash.
        getWindow().setBackgroundDrawable(new ColorDrawable(StartupSkeletonView.BACKGROUND));
        // The Vulkan path builds its swapchain at the window's pixel size (2640x1200 here) while
        // the GLES path renders into the EGL surface, which Android had inset to 2390x1077 for
        // the system bars and cutout.  Turning decor fitting off before SDL creates its surface
        // makes that surface the full display, so both backends present the same picture.
        applyFullScreenSurface();
        final String backendDiagnostic = GraphicsSettings.backendDiagnostic(this);
        journal(GameRunJournal.GRAPHICS_BACKEND, backendDiagnostic);
        startupMark(GameRunJournal.GRAPHICS_BACKEND, backendDiagnostic);

        super.onCreate(savedInstanceState);
        hideSystemUI();
        if (mBrokenLibraries) {
            // SDLActivity has already shown its own dialog and will not start the native thread.
            startupFailed = true;
            Log.e(TAG, "NATIVE_LOAD: SDLActivity reported a broken native library");
            journal(GameRunJournal.FAILED, "native library failed to load (SDLActivity.mBrokenLibraries)");
            LogFiles.javaCrash(getFilesDir(), "native library failed to load (SDLActivity.mBrokenLibraries)",
                    null, BuildConfig.SOURCE_COMMIT);
            return;
        }
        journal(GameRunJournal.ACTIVITY_CREATE, "native_library_dir="
                + getApplicationInfo().nativeLibraryDir);
        logOrientation("create");

        // One engine per process: the engine keeps its state in globals and takes a process-wide
        // lock file. singleTop makes the system deliver a second start to onNewIntent, so this is
        // the last line of defence (a task restore, or a bug that starts the activity twice).
        if (!GameLaunchGate.claimGameStart()) {
            Log.w(TAG, "a game is already running: finishing this duplicate instance");
            journal(GameRunJournal.DUPLICATE, "a game is already running in this process");
            finish();
            return;
        }
        claimedGameStart = true;

        // Reached from the launcher only when the selected folder validated, but a stale shortcut
        // or a relaunch after the folder moved can reach this activity directly. SDLActivity starts
        // the native thread on the first resume, so finishing here - before onResume - means the
        // engine never runs on a folder that does not validate.
        if (!GameFolderStore.isReady(this)) {
            redirectToSetup(getString(R.string.native_missing_game_folder));
            return;
        }

        // The engine's storage, one last time, in the process that is about to run it: the selected
        // folder, the application's own external directories, and the user data directory with its
        // four subdirectories. The launcher already did this (GameBootstrap); repeating it here
        // covers a start that bypassed the launcher and makes the engine's start-up the second
        // opinion rather than the first. Nothing is copied.
        GameBootstrap.Result prepared = GameBootstrap.prepare(this);
        if (!prepared.ok) {
            Log.e(TAG, "not starting the engine: " + prepared.failure);
            redirectToSetup(prepared.failure);
            return;
        }

        audioFocus = new AudioFocusController(this, audioListener);
        attachSurfaceWatcher();
        hideSystemUI();
        final String root = prepared.gameRoot.getAbsolutePath();
        Log.i(TAG, "NativeActivity.onCreate, root=" + root);
        journal(GameRunJournal.ACTIVITY_READY, "root=" + root
                + " pid=" + pid + " native_library_dir=" + getApplicationInfo().nativeLibraryDir);
        LogFiles.launcher(getExternalFilesDir(null), "GAME_START: root=" + root);

        attachTouchOverlays();
        attachStartupSkeleton();
    }

    // --- The start-up skeleton ------------------------------------------------------------

    /**
     * Covers SDL's black surface until the engine paints its load bar.  SDL has added that surface
     * as the content view by now, so the skeleton goes on top of it and above the shortcut buttons;
     * it is the last thing added, which is what makes it cover everything.
     */
    private void attachStartupSkeleton() {
        if (startupHandoffDone) {
            return;
        }
        try {
            startupSkeleton = StartupSkeletonView.attach(this);
        } catch (RuntimeException e) {
            // A decorative view must never keep the game from starting.
            Log.e(TAG, "could not attach the start-up skeleton", e);
            startupSkeleton = null;
        }
    }

    /** Ends the skeleton now, if it is still up; safe from the native thread and called twice. */
    private void dismissStartupSkeleton() {
        uiHandler.removeCallbacks(skeletonFallback);
        if (Looper.myLooper() == Looper.getMainLooper()) {
            removeSkeletonNow();
        } else {
            uiHandler.post(this::removeSkeletonNow);
        }
    }

    /**
     * The grace after which a skeleton with no load screen to hand off to is taken down anyway, so
     * a session that never shows one is never left covered.  Cancelled by {@link #dismissStartupSkeleton}.
     */
    private void scheduleSkeletonFallback() {
        uiHandler.removeCallbacks(skeletonFallback);
        if (startupHandoffDone) {
            return;
        }
        uiHandler.postDelayed(skeletonFallback, StartupHandoff.RUNNING_GRACE_MS);
    }

    private void removeSkeletonNow() {
        uiHandler.removeCallbacks(skeletonFallback);
        startupHandoffDone = true;
        StartupSkeletonView skeleton = startupSkeleton;
        if (skeleton == null) {
            return;
        }
        startupSkeleton = null;
        skeleton.dismiss();
    }

    /**
     * Builds the shortcut-button layer over SDL's surface. SDL has added that surface as the
     * activity's content view by now, so addContentView puts the layer on top of it. The layer
     * only consumes the touches that start on one of its buttons; every other touch is left to
     * SDL, which is what keeps camera drags and battlefield taps working.
     */
    private void attachTouchOverlays() {
        try {
            hotkeyOverlay = HotkeyOverlayView.attach(this);
            attachToolboxIfEnabled();
        } catch (RuntimeException e) {
            // A broken shortcut layout must never keep the game from starting.
            Log.e(TAG, "could not attach the touch overlay", e);
            hotkeyOverlay = null;
            toolboxOverlay = null;
        }
    }

    /**
     * Builds the floating toolbox when the launcher has it on for this game. It is a separate step
     * from the button layer so the launcher's switch can turn it on while a match is running: the
     * flag is re-read when the game regains focus. An off toolbox is not a hidden view -- nothing
     * is attached while it is off.
     */
    private void attachToolboxIfEnabled() {
        if (toolboxOverlay != null || hotkeyOverlay == null) {
            return;
        }
        toolboxOverlay = ToolboxOverlayView.attach(this, hotkeyOverlay);
    }

    /** Re-reads the toolbox flag; a switch flipped in the launcher is honoured on the next focus. */
    private void refreshToolbox() {
        if (toolboxOverlay == null) {
            attachToolboxIfEnabled();
        } else {
            toolboxOverlay.syncIconVisibility();
        }
    }

    /**
     * Releases every key the touch layer holds. A pause, a focus loss or the activity being torn
     * down can all interrupt a Hold or a Toggle mid-press; without this the key would stay down
     * for the rest of the process, and the engine would keep reading it as held.
     */
    private void releaseTouchKeys() {
        if (hotkeyOverlay != null) {
            hotkeyOverlay.releaseAllKeys();
        }
    }

    /** One stage for the launcher's view; diagnostics must never take the activity down. */
    private void journal(String state, String detail) {
        try {
            GameRunJournal.record(getExternalFilesDir(null), state,
                    android.os.Process.myPid(), runId, detail);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not record " + state, e);
        }
    }

    /**
     * One timed stage on the monotonic clock: the absolute time since boot, the time since the
     * player pressed Play, and the time since the previous stage.  Java's half of the start-up
     * timing; the native half logs the same shape under {@code STARTUP stage=}.
     */
    private void startupMark(String stage, String detail) {
        long now = SystemClock.elapsedRealtimeNanos();
        long sincePlay = launchNanos > 0 ? (now - launchNanos) / 1000000L : -1;
        long sincePrevious = lastMarkNanos > 0 ? (now - lastMarkNanos) / 1000000L : -1;
        lastMarkNanos = now;
        Log.i(TAG, "STARTUP_JAVA stage=" + stage + " t_ns=" + now + " since_play_ms=" + sincePlay
                + " since_prev_ms=" + sincePrevious + (detail == null || detail.isEmpty()
                        ? "" : " " + detail));
    }

    /**
     * Gives the native start-up the same writable roots Java just prepared.  This must run before
     * {@code super.onCreate}: SDLActivity loads libgenerals.so there, and the engine's static
     * initialisation can ask for the user-data directory before SDL_main runs.  A failure is
     * logged rather than hidden; the launcher will still show the storage preflight's exact path
     * if the directory cannot be created.
     */
    private void applyNativeStorageEnvironment() {
        String appStorage = GameBootstrap.appStoragePath(this);
        String userData = GameBootstrap.userDataPath(this);
        try {
            if (userData != null && !userData.isEmpty()) {
                Os.setenv("ZH_USER_DATA_DIR", userData, true);
                Log.i(TAG, "NATIVE_ENV: ZH_USER_DATA_DIR=" + userData);
            } else {
                Log.e(TAG, "NATIVE_ENV: no user-data directory; the engine cannot write crash reports or settings");
            }
            // Which device the engine makes.  Read natively in Direct3DCreate9 and in the window
            // path before SDL_CreateWindow; the game never re-reads it, so a session cannot change
            // its backend.  The probe variable is cleared here: this activity runs the game, never
            // a test, even if the process was last used for one.
            // The saved choice starts when this APK carries that renderer; GraphicsSettings.backend
            // falls back to the build's default otherwise (a single-renderer APK, or an old value).
            final String requestedBackend = GraphicsSettings.requestedBackend(this);
            final String graphicsBackend = GraphicsSettings.backend(this);
            Os.setenv("ZH_GRAPHICS_BACKEND", graphicsBackend, true);
            Os.setenv("ZH_GRAPHICS_BACKEND_REQUESTED", requestedBackend, true);
            Os.unsetenv("ZH_GRAPHICS_PROBE");
            Log.i(TAG, "NATIVE_ENV: ZH_GRAPHICS_BACKEND=" + graphicsBackend
                    + " requested=" + requestedBackend
                    + " compiled=" + GraphicsSettings.compiledBackend());
            // Opt-in GLES diagnostic record for a device capture:
            //   adb shell am start -n com.ports.zerohourreforged/.NativeActivity
            //       --ez gles_diagnostics true --ei gles_diagnostics_frames 30
            // Native code never enables it by itself; a normal play session is unaffected.
            Intent launch = getIntent();
            if (launch != null && launch.getBooleanExtra("gles_diagnostics", false)) {
                final int frames = launch.getIntExtra("gles_diagnostics_frames", 60);
                Os.setenv("ZH_GLES_DIAGNOSTICS", "1", true);
                Os.setenv("ZH_GLES_DIAGNOSTICS_FRAMES", Integer.toString(frames > 0 ? frames : 60), true);
                Log.i(TAG, "NATIVE_ENV: ZH_GLES_DIAGNOSTICS=1 frames=" + (frames > 0 ? frames : 60));
            } else {
                Os.unsetenv("ZH_GLES_DIAGNOSTICS");
                Os.unsetenv("ZH_GLES_DIAGNOSTICS_FRAMES");
            }
            // Opt-in GLES profiler for the same kind of capture:
            //   adb shell am start -n com.ports.zerohourreforged/.NativeActivity --ez gles_profile true
            // The record above prints the state of one frame; this one prints where each window's
            // time went, every two seconds, and needs no second run to be read against it.  Android
            // has no environment for a player to set, so without this extra the profiler could only
            // ever run on a desktop - which is why a device capture could not answer "is the loop
            // slow, or was that the map load".
            if (launch != null && launch.getBooleanExtra("gles_profile", false)) {
                Os.setenv("ZH_GLES_PROFILE", "1", true);
                Log.i(TAG, "NATIVE_ENV: ZH_GLES_PROFILE=1");
            } else {
                Os.unsetenv("ZH_GLES_PROFILE");
            }
            // The engine's Generals Online client reads ZHR_ONLINE_API and ZHR_ONLINE_LOGIN, and it
            // is a Windows-only build: it is not compiled into this APK, so there is no service
            // here for it to read.  The launcher's Online page reads zerohour.gg itself instead
            // (com.ports.zerohourreforged.online.OnlineService).
            Os.unsetenv("ZHR_ONLINE_API");
            Os.unsetenv("ZHR_ONLINE_LOGIN");
            if (appStorage != null && !appStorage.isEmpty()) {
                Os.setenv("ZH_APP_STORAGE", appStorage, true);
                Os.setenv("HOME", appStorage, true);
                Log.i(TAG, "NATIVE_ENV: ZH_APP_STORAGE=" + appStorage);
            } else {
                Log.e(TAG, "NATIVE_ENV: no application storage; the engine cannot write its runtime files");
            }
        } catch (ErrnoException e) {
            Log.e(TAG, "NATIVE_ENV: could not set the native storage environment", e);
        } catch (RuntimeException e) {
            Log.e(TAG, "NATIVE_ENV: storage environment setup failed", e);
        }
    }

    /**
     * Sends the player to the launcher and ends this activity before it resumes. SDLActivity starts
     * the native thread on the first resume, so finishing here means the engine never runs without
     * a folder; the launcher is cleared to the top of the task so one launcher exists at most.
     */
    private void redirectToSetup(String problem) {
        startupFailed = true;
        Log.w(TAG, "no usable game folder: returning to the launcher");
        journal(GameRunJournal.FAILED, problem == null ? "no usable game folder" : problem);
        LogFiles.launcher(getExternalFilesDir(null), "GAME_START_REFUSED: " + problem);
        Intent setup = new Intent(this, SetupActivity.class);
        setup.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        if (problem != null) {
            setup.putExtra(SetupActivity.EXTRA_STORAGE_FAILURE, problem);
        }
        try {
            startActivity(setup);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not open the launcher", e);
        }
        finish();
    }

    // --- SDL entry point ------------------------------------------------------------------

    /**
     * SDL loads the engine here, at the point SDLActivity already turns a link failure into a
     * dialog.  A build without the engine - the lightweight test APK - therefore fails with the
     * reason in that dialog instead of the linker's message, and never reaches SDL_main.
     */
    @Override
    public void loadLibraries() {
        // The backend's own library, not "some engine": a unified APK carries two, and the one
        // this launch does not load must not satisfy the guard for the one it does.
        if (!EngineLibraries.available(this, GraphicsSettings.backend(this))) {
            throw new UnsatisfiedLinkError(getString(BuildConfig.TEST_BUILD
                    ? R.string.test_build_engine_missing
                    : R.string.setup_error_engine_missing));
        }
        super.loadLibraries();
    }

    /**
     * The one engine library this launch loads: the unified APK carries one per renderer, and only
     * the chosen backend's is loaded, so the two never share a process.  SDL3 is linked into it.
     */
    @Override
    protected String[] getLibraries() {
        final String backend = GraphicsSettings.backend(this);
        return new String[] { EngineLibraries.engineLibraryBaseName(backend) };
    }

    @Override
    protected String getMainSharedObject() {
        final String backend = GraphicsSettings.backend(this);
        return getApplicationInfo().nativeLibraryDir + "/"
                + EngineLibraries.engineLibraryFileName(backend);
    }

    @Override
    protected String getMainFunction() {
        return "SDL_main";
    }

    /**
     * The engine's install root: {@code -root <folder>}, the folder the player picked - a real
     * filesystem path, because the engine's file access is POSIX and cannot open the
     * {@code content://} URI a SAF picker returns.  A separately chosen base game follows as
     * {@code -generals <folder>}.
     *
     * <p>This override is the Java end of SDL3's argument hand-off, so nothing here may be a guess:
     * {@code SDLActivity.main()} calls this method on its own thread, hands the returned array to
     * {@code nativeRunMain()} (JNI), and that copies each string into a separate {@code argv} entry -
     * no splitting on whitespace - before {@code SDL_RunApp} calls the game's {@code SDL_main}. The
     * folder therefore stays one argument and reaches {@code AndroidMain.cpp} as {@code argv} immediately
     * after {@code -root}. {@link LaunchArguments} builds exactly that array and is tested on the host.
     */
    @Override
    protected String[] getArguments() {
        Intent intent = getIntent();
        String extra = intent != null ? intent.getStringExtra(LaunchArguments.EXTRA_ARGS) : null;
        File root = GameFolderStore.gamePath(this);
        File generals = GameFolderStore.generalsPath(this);
        String rootPath = root != null ? root.getAbsolutePath() : null;
        String generalsPath = generals != null ? generals.getAbsolutePath() : null;
        // The render size travels as the engine's own -xres/-yres.  Read here, before SDL_main
        // creates the window and the device, so the session cannot change size while it runs.
        String resolution = GraphicsSettings.resolution(this);
        // The camera's reach, on the same footing: read here, before the view exists, and passed as the
        // engine's -cameraZoomOut/-cameraZoomIn only when the player moved a row off the game's own 100%.
        int cameraZoomOut = GraphicsSettings.cameraZoomOut(this);
        int cameraZoomIn = GraphicsSettings.cameraZoomIn(this);
        // The Home page's checkboxes, read here for the same reason: the engine reads both switches
        // while it parses its command line, long before it has a view a running session could change.
        boolean quickStart = LaunchOptions.quickStart(this);
        boolean skipIntro = LaunchOptions.skipIntro(this);
        String[] arguments = LaunchArguments.forEngine(extra, rootPath, generalsPath, resolution,
                cameraZoomOut, cameraZoomIn, quickStart, skipIntro);
        Log.i(TAG, "getArguments: " + arguments.length + " argument(s) for SDL, -root="
                + LaunchArguments.hasRootOption(arguments) + ", folder=" + rootPath
                + ", -generals=" + LaunchArguments.hasGeneralsOption(arguments)
                + ", -online=" + LaunchArguments.hasOnlineOption(arguments)
                + ", resolution=" + resolution
                + ", camera=" + cameraZoomOut + "%/" + cameraZoomIn + "%"
                + ", quickstart=" + quickStart + ", nologo=" + skipIntro);
        // Building SDL's arguments proves only that Java is handing strings over.  It is recorded as
        // its own stage, never as RUNNING: the engine has not been entered yet.
        startupMark(GameRunJournal.SDL_ARGUMENTS_READY, "-root=" + rootPath);
        journal(GameRunJournal.SDL_ARGUMENTS_READY, "SDL arguments built: -root="
                + (rootPath == null ? "(missing)" : rootPath)
                + " -generals=" + (generalsPath == null ? "(none)" : generalsPath)
                + " online=" + LaunchArguments.hasOnlineOption(arguments)
                + " resolution=" + resolution
                + " camera=" + cameraZoomOut + "%/" + cameraZoomIn + "%");
        return arguments;
    }

    /**
     * The launch attempt this process is running, for the native start-up's own log lines.
     * Empty when the activity was not started by the launcher.
     */
    public String getRunId() {
        return runId;
    }

    // --- Lifecycle ------------------------------------------------------------------------

    @Override
    protected void onStart() {
        super.onStart();
        Log.i(TAG, "NativeActivity.onStart");
    }

    @Override
    protected void onRestart() {
        super.onRestart();
        // The activity is coming back from the stopped state; onStart and onResume follow. Nothing
        // is rebuilt: the surface, the native thread and the folder are all still SDL's.
        Log.i(TAG, "NativeActivity.onRestart");
    }

    /**
     * The phone's Back is the game's Escape: it opens or closes the pause/quit menu, and the
     * menu's Exit leaves the game.  SDL's TRAP_BACK_BUTTON would otherwise swallow the key before
     * the engine sees it, and the stock activity would finish the game instead.  Inject the same
     * ESC the on-screen ESC button sends, so the engine runs its normal "cancel, then toggle the
     * quit menu" path on every screen. The manifest turns off the OnBackInvokedCallback API, so
     * this override is the one the platform calls; with the new API left on, a callback would
     * have to be registered instead and this method would be bypassed.
     */
    @Override
    public void onBackPressed() {
        sendEscapeToGame();
    }

    private void sendEscapeToGame() {
        // Before the engine is running there is no keyboard poll to receive the event; after it
        // has been destroyed or the activity is finishing there is nothing to send it to.
        if (mBrokenLibraries || destroyed || isFinishing() || !resumed || !engineRunning) {
            return;
        }
        if (escapeKeyDown) {
            // A second Back inside the tap's hold would be a duplicate down behind the first,
            // which the engine may read as a repeat instead of a new press.  The first Back has
            // already acted; wait for its up and let the next press through.
            return;
        }
        uiHandler.removeCallbacks(escapeKeyUp);
        SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_ESCAPE);
        escapeKeyDown = true;
        uiHandler.postDelayed(escapeKeyUp, TouchKeyPresser.TAP_HOLD_MS);
    }

    /** Pauses and teardown must not leave a synthetic key held: the engine would read it as stuck. */
    private void releaseEscapeKey() {
        uiHandler.removeCallbacks(escapeKeyUp);
        if (escapeKeyDown && !destroyed && !isFinishing()) {
            SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_ESCAPE);
        }
        escapeKeyDown = false;
    }

    @Override
    protected void onResume() {
        // RESUME says the activity is coming to the front; super.onResume is what starts SDL's
        // native thread.  Neither proves the engine is running, so neither writes RUNNING - only
        // the engine itself does that, through reportRunStage.
        startupMark(GameRunJournal.RESUME, "native thread requested");
        journal(GameRunJournal.RESUME, "native thread requested");
        try {
            super.onResume();
        } catch (RuntimeException e) {
            startupFailed = true;
            journal(GameRunJournal.FAILED, "super.onResume: " + e.getClass().getName()
                    + ": " + e.getMessage());
            throw e;
        }
        resumed = true;
        hideSystemUI();
        // Ask for the sound back. A permanent loss in the background makes this a fresh request; a
        // transient loss keeps the request alive, so the game stays paused until the interruption
        // ends. A refusal on a fresh request is not an interruption: the game still starts, without
        // the platform's promise that it may keep the sound.
        if (audioFocus != null) {
            audioFocus.request();
            audioInterrupted = audioFocus.isInterrupted();
        }
        if (audioInterrupted) {
            pauseForInterruption();
        }
        Log.i(TAG, "NativeActivity.onResume (audioInterrupted=" + audioInterrupted + ")");
    }

    @Override
    protected void onPause() {
        resumed = false;
        // A Back pressed a moment ago must not still be down when the game stops: the engine
        // would keep reading it as held and pause or open the wrong screen on resume.
        releaseEscapeKey();
        // PAUSED is a statement about a session that was running.  Before the engine reports it,
        // a pause is just a stage of the start-up and must not be recorded as if it had run.
        if (engineRunning && !startupFailed && !isFinishing()) {
            journal(GameRunJournal.PAUSED, "onPause; the engine had been running");
        }
        // The game is no longer interactive: give the sound up. SDL pauses the native thread itself
        // (in onStop on multi-window Android, in onPause otherwise), so nothing else is done here.
        if (audioFocus != null) {
            audioFocus.abandon();
        }
        releaseTouchKeys();
        super.onPause();
        Log.i(TAG, "NativeActivity.onPause");
    }

    @Override
    protected void onStop() {
        super.onStop();
        Log.i(TAG, "NativeActivity.onStop");
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        // DESTROYED is always the last record of the activity, whatever happened before it.  It
        // never replaces a failure: the FAILED record stays in the journal and the launcher reads
        // the attempt's records, not just its last line.  The detail says whether the engine had
        // really been running, which is what tells a finished session from a start that never got
        // going when a later record is missing entirely (a killed process writes nothing here).
        startupMark(GameRunJournal.DESTROYED, "finishing=" + isFinishing());
        journal(GameRunJournal.DESTROYED, "onDestroy finishing=" + isFinishing()
                + " engineRunning=" + engineRunning + " startupFailed=" + startupFailed
                + " pid=" + android.os.Process.myPid());
        releaseEscapeKey();
        releaseTouchKeys();
        dismissStartupSkeleton();
        if (audioFocus != null) {
            audioFocus.release();
            audioFocus = null;
        }
        detachSurfaceWatcher();
        // The engine's lifetime ends with this activity (SDLActivity.onDestroy sends the quit event
        // and joins its thread), so the next launch may initialize again - but only the instance
        // that claimed the engine releases it, never a duplicate that finished on its way in.
        if (claimedGameStart) {
            GameLaunchGate.releaseGameStart();
            claimedGameStart = false;
        }
        super.onDestroy();
        Log.i(TAG, "NativeActivity.onDestroy");
        // Deliberately no Process.killProcess here.  A process killed from onDestroy while its
        // launch/finish transaction is still in flight is restarted by Android, producing the
        // :game loop.  The launcher records the game PID and reclaims a stale :game process before
        // the next deliberate start (SetupActivity.reclaimStaleGameProcess).
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        // singleTop delivers a second launch here. The engine is already running in this process,
        // so the request is deliberately not acted on: re-reading the folder or restarting the
        // native thread would initialize the engine twice.
        journal(GameRunJournal.DUPLICATE, "onNewIntent ignored; engine already owns this process");
        Log.i(TAG, "NativeActivity.onNewIntent: duplicate launch ignored");
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        hasWindowFocus = hasFocus;
        if (!hasFocus) {
            // A notification shade or a system dialog took the window: the finger on a Hold button
            // will never send its ACTION_UP here, so release it now.
            releaseTouchKeys();
        }
        if (hasFocus) {
            hideSystemUI();
            // The launcher may have flipped the toolbox switch while this match was in the
            // background; re-read it now that we are back on screen.
            refreshToolbox();
            // SDL asks the native thread to resume when the window gains focus; that must not undo
            // an audio interruption. Focus is also the recovery point for a permanent loss (another
            // app took the sound for good): the request is made again, and the game resumes only if
            // the platform grants it.
            if (audioInterrupted) {
                if (audioFocus != null && audioFocus.request()) {
                    audioInterrupted = false;
                    resumeFromInterruption();
                } else {
                    pauseForInterruption();
                }
            }
        }
        Log.i(TAG, "NativeActivity.onWindowFocusChanged(" + hasFocus + "), surface ready="
                + surfaceReady);
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        // The manifest declares the changes this activity handles, so this is a resize/rotation
        // rather than a recreation: the surface SDL draws into is kept, and only the window's
        // immersive mode has to be re-applied.
        hideSystemUI();
        logOrientation("configuration_changed");
    }

    /**
     * Logs the orientation contract at the Android end, naming the API behind every value so the
     * line can be read next to the native {@code GlesDevice9: surface ...} line: what the activity
     * asked for, what configuration Android actually gave it, the display's rotation, and the
     * panel's natural size.  This decides nothing - it is the evidence the GLES rotation audit
     * needs to tell an Android-side turn from a renderer-side one.
     */
    private void logOrientation(String when) {
        try {
            final Display display = getDisplay();
            final Configuration configuration = getResources().getConfiguration();
            final int rotation = display != null ? display.getRotation() : -1;
            final Display.Mode mode = display != null ? display.getMode() : null;
            final String natural = mode != null
                    ? mode.getPhysicalWidth() + "x" + mode.getPhysicalHeight() : "?";
            Log.i(TAG, "orientation@" + when
                    + " requested=" + getRequestedOrientation() + "(getRequestedOrientation)"
                    + " configured=" + configuration.orientation + "(Configuration.orientation)"
                    + " display_rotation=" + rotation + "(Display.getRotation)"
                    + " natural=" + natural + "(Display.Mode physical)");
        } catch (RuntimeException failure) {
            // Evidence, not a dependency: a device that cannot answer must not stop the game.
            Log.w(TAG, "orientation@" + when + " unavailable: " + failure);
        }
    }

    // --- Audio focus ----------------------------------------------------------------------

    /**
     * The audio focus listener, held by the controller (which the activity owns and releases in
     * {@code onDestroy}). It is a separate object so the AudioManager never holds the activity.
     */
    private final class AudioListener implements AudioFocusController.Listener {
        @Override
        public void onAudioInterrupted(boolean permanentLoss) {
            runOnUiThread(() -> {
                if (destroyed) {
                    return;
                }
                audioInterrupted = true;
                Log.i(TAG, "audio focus lost (permanent=" + permanentLoss + "): pausing");
                if (permanentLoss && audioFocus != null) {
                    // A transient loss is given back by the platform; a permanent one is not, so the
                    // dead request is dropped and made again on the next resume.
                    audioFocus.abandon();
                }
                pauseForInterruption();
            });
        }

        @Override
        public void onAudioResumed() {
            runOnUiThread(() -> {
                if (destroyed) {
                    return;
                }
                audioInterrupted = false;
                Log.i(TAG, "audio focus gained: resuming");
                if (resumed) {
                    resumeFromInterruption();
                }
            });
        }
    }

    /** Pauses the native thread for an interruption, once, and only while the game is in front. */
    private void pauseForInterruption() {
        if (mBrokenLibraries || !resumed) {
            return;
        }
        pauseNativeThread();
    }

    /**
     * Resumes the native thread after an interruption. The surface must still be there: SDL gates
     * the resume on it too, and resuming into a destroyed surface would ask the engine to draw into
     * nothing.
     */
    private void resumeFromInterruption() {
        if (mBrokenLibraries || !surfaceReady) {
            Log.i(TAG, "not resuming yet: surface ready=" + surfaceReady);
            return;
        }
        resumeNativeThread();
    }

    // --- Window and surface ---------------------------------------------------------------

    /**
     * Lets the window lay out into the whole display: below API 30 with the layout flags, from
     * API 30 with {@code setDecorFitsSystemWindows(false)}, and the cutout on the short edges.
     * Called before {@code super.onCreate} so SDL's surface is created at the full size; the
     * launcher applies the same flags to its own windows.
     */
    private void applyFullScreenSurface() {
        Window window = getWindow();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(false);
        } else {
            window.getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
        WindowManager.LayoutParams attributes = window.getAttributes();
        attributes.layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        window.setAttributes(attributes);
    }

    /** Immersive mode: the game owns the whole screen, and a swipe brings the bars back briefly. */
    private void hideSystemUI() {
        WindowInsetsController controller = getWindow().getInsetsController();
        if (controller == null) {
            return;
        }
        controller.hide(WindowInsets.Type.systemBars());
        controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    /**
     * Watches the SDL surface's lifecycle. SDL's own {@code SDLSurface} is the holder's first
     * callback and owns the native surface calls; this one only observes, so it cannot create,
     * resize or destroy the surface SDL renders into.
     */
    private static final class SurfaceWatcher implements SurfaceHolder.Callback {
        private final WeakReference<NativeActivity> owner;

        SurfaceWatcher(NativeActivity owner) {
            this.owner = new WeakReference<>(owner);
        }

        @Override
        public void surfaceCreated(SurfaceHolder holder) {
            NativeActivity activity = owner.get();
            if (activity != null) {
                activity.surfaceReady = true;
            }
        }

        @Override
        public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
            NativeActivity activity = owner.get();
            if (activity != null) {
                activity.onSurfaceChanged();
            }
        }

        @Override
        public void surfaceDestroyed(SurfaceHolder holder) {
            NativeActivity activity = owner.get();
            if (activity != null) {
                activity.surfaceReady = false;
            }
        }
    }

    private void attachSurfaceWatcher() {
        if (mSurface == null) {
            Log.w(TAG, "no SDL surface to watch");
            return;
        }
        surfaceWatcher = new SurfaceWatcher(this);
        try {
            surfaceReady = mSurface.getHolder().getSurface() != null
                    && mSurface.getHolder().getSurface().isValid();
            mSurface.getHolder().addCallback(surfaceWatcher);
        } catch (RuntimeException e) {
            Log.w(TAG, "could not watch the SDL surface", e);
            surfaceWatcher = null;
        }
    }

    private void detachSurfaceWatcher() {
        if (surfaceWatcher == null) {
            return;
        }
        if (mSurface != null) {
            try {
                mSurface.getHolder().removeCallback(surfaceWatcher);
            } catch (RuntimeException e) {
                Log.w(TAG, "could not stop watching the SDL surface", e);
            }
        }
        surfaceWatcher = null;
    }

    /**
     * Called from native code (SdlGameEngine.cpp) when a network match enters or leaves the
     * background. A foreground service in this process keeps the match answering its peers while
     * another app is in front; see {@link MatchKeepAliveService}.
     */
    public void setMatchKeepAlive(boolean on) {
        Intent service = new Intent(this, MatchKeepAliveService.class);
        try {
            if (on) {
                startForegroundService(service);
            } else {
                startService(service.setAction(MatchKeepAliveService.ACTION_STOP));
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "match keep-alive " + (on ? "on" : "off") + " refused", e);
        }
    }

    /**
     * The surface changed. SDL's callback (registered first) has just asked the native thread to
     * resume, which is right - a surface must be drawn into - unless an audio interruption is in
     * progress, in which case the pause is re-applied so a resize cannot restart the sound.  A
     * surface that comes back after the interruption ended still has to resume the thread: SDL's
     * own resume is gated on the pause having been lifted, and the pause was an audio one.
     */
    private void onSurfaceChanged() {
        surfaceReady = true;
        hideSystemUI();
        if (audioInterrupted) {
            pauseForInterruption();
        } else if (resumed) {
            resumeFromInterruption();
        }
    }

    // --- The native start-up's progress ----------------------------------------------------

    /**
     * Called from native code (through JNI) as the engine reaches each lifecycle stage:
     * {@code NATIVE_MAIN_ENTERED}, {@code ENGINE_INIT}, {@code ENGINE_READY},
     * {@code FIRST_FRAME_PRESENTED}, {@code RUNNING} and {@code EXITED}.
     *
     * <p>This is the only writer of the states that prove the engine is running.  It runs on SDL's
     * own thread, which is the thread the engine runs on, so a record here is what actually
     * happened rather than what Java hopes happened.  It must never throw into native code.
     */
    public void reportRunStage(final String state, final String detail) {
        try {
            if (state == null || state.isEmpty()) {
                return;
            }
            if (GameRunJournal.RUNNING.equals(state)
                    || GameRunJournal.FIRST_FRAME_PRESENTED.equals(state)
                    || GameRunJournal.ENGINE_READY.equals(state)) {
                engineRunning = true;
            }
            if (GameRunJournal.FAILED.equals(state)) {
                startupFailed = true;
            }
            startupMark(state, detail);
            journal(state, detail);
            if (StartupHandoff.endsNow(state)) {
                dismissStartupSkeleton();
            } else if (StartupHandoff.schedulesFallback(state)) {
                scheduleSkeletonFallback();
            }
        } catch (RuntimeException e) {
            Log.e(TAG, "could not record the native stage " + state, e);
        }
    }

    // --- The native start-up's failure ----------------------------------------------------

    /**
     * Called from native code (through JNI) when the engine cannot use its install root, before the
     * engine is initialized: {@code AndroidMain.cpp} resolved {@code -root <folder>} from the arguments
     * this activity handed SDL and the folder was missing, unreadable or not a game.
     *
     * <p>There is no second picker to open here - the launcher is the one place a folder is chosen -
     * so the player is sent back to it with the reason, which is the same screen and the same
     * mechanism a start without a folder uses ({@code EXTRA_STORAGE_FAILURE}). The native thread is not
     * kept waiting on anything: it returns, and the engine never initializes on a folder it could not
     * resolve.
     */
    public void reportStartupFailure(final String problem) {
        startupFailed = true;
        Log.e(TAG, "the engine is not starting: " + problem);
        journal(GameRunJournal.FAILED, "native: " + (problem == null ? "no reason given" : problem));
        dismissStartupSkeleton();
        runOnUiThread(() -> redirectToSetup(problem));
    }
}
