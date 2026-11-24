/*
 * NativeActivity for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Intent;
import android.content.res.Configuration;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.util.Log;
import android.view.SurfaceHolder;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.Toast;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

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
 *   <li>the folder hand-off: the launcher passes the Zero Hour folder the engine is to be rooted at
 *       as {@code -root}, so the native start-up uses it as given instead of opening a picker;
 *   <li>the start-up gate: a game is started once per process, and an activity that was reached
 *       without a usable folder sends the player to {@link SetupActivity} before the native thread
 *       ever starts;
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
public class NativeActivity extends SDLActivity {

    private static final String TAG = "ZeroHourReforged";

    /**
     * The folder the engine is rooted at, handed over by {@link SetupActivity}. A separate extra
     * rather than {@code args} on purpose: a real path may contain spaces ("Command and Conquer
     * Generals Zero Hour"), and {@code args} is split on whitespace.
     */
    public static final String EXTRA_INSTALL_ROOT = "io.github.olcayseygan.ZeroHourReforged.install_root";

    private static final String KEY_INSTALL_ROOT = "install_root";

    private static final int REQUEST_PICK_FOLDER = 0x5a01;

    private volatile String installRoot;

    private AudioFocusController audioFocus;
    private SurfaceWatcher surfaceWatcher;

    private boolean resumed;
    private boolean hasWindowFocus;
    private boolean audioInterrupted;
    private boolean surfaceReady;
    private boolean destroyed;

    /** The picker's own state, per instance: a static one would outlive the activity that owns it. */
    private boolean pickingGenerals;
    private boolean pickerInFlight;

    private boolean claimedGameStart;

    /**
     * The audio focus listener, held here so the controller's weak reference has an owner. The
     * AudioManager holds the controller; the controller holds this weakly; this holds the activity.
     */
    private final AudioFocusController.Listener audioListener = new AudioListener();

    // --- Creation -------------------------------------------------------------------------

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (mBrokenLibraries) {
            // SDLActivity has already shown its own dialog and will not start the native thread.
            return;
        }

        // One engine per process: the engine keeps its state in globals and takes a process-wide
        // lock file. singleTop makes the system deliver a second start to onNewIntent, so this is
        // the last line of defence (a task restore, or a bug that starts the activity twice).
        if (!GameLaunchGate.claimGameStart()) {
            Log.w(TAG, "a game is already running: finishing this duplicate instance");
            finish();
            return;
        }
        claimedGameStart = true;

        installRoot = resolveInstallRoot(savedInstanceState);
        if (installRoot == null) {
            redirectToSetup("Zero Hour Reforged needs its game folder. Choose the folder Command & "
                    + "Conquer Generals Zero Hour is installed in.");
            return;
        }

        NativeBridge.setActivity(this);
        audioFocus = new AudioFocusController(this, audioListener);
        attachSurfaceWatcher();
        hideSystemUI();
        Log.i(TAG, "NativeActivity.onCreate, root=" + installRoot);
    }

    /**
     * The folder the engine is rooted at: what this instance already had, what the launcher passed,
     * a {@code -root} in a developer's {@code args}, or the folder the launcher remembered.
     */
    private String resolveInstallRoot(Bundle savedInstanceState) {
        if (savedInstanceState != null) {
            String saved = savedInstanceState.getString(KEY_INSTALL_ROOT);
            if (saved != null && !saved.isEmpty()) {
                return saved;
            }
        }
        Intent intent = getIntent();
        if (intent != null) {
            String extra = intent.getStringExtra(EXTRA_INSTALL_ROOT);
            if (extra != null && !extra.isEmpty()) {
                return extra;
            }
            String argument = rootFromArguments(intent.getStringExtra("args"));
            if (argument != null) {
                return argument;
            }
        }
        if (GameFolderStore.isReady(this)) {
            File root = GameFolderStore.engineRoot(this);
            if (root != null) {
                return root.getAbsolutePath();
            }
        }
        return null;
    }

    /** {@code -root <dir>} in a developer's {@code args} extra, or null. */
    private static String rootFromArguments(String raw) {
        if (raw == null || raw.trim().isEmpty()) {
            return null;
        }
        List<String> tokens = new ArrayList<>(Arrays.asList(raw.trim().split("\\s+")));
        for (int i = 0; i + 1 < tokens.size(); i++) {
            if ("-root".equals(tokens.get(i))) {
                String value = tokens.get(i + 1);
                if (value.length() >= 2 && value.startsWith("\"") && value.endsWith("\"")) {
                    value = value.substring(1, value.length() - 1);
                }
                return value.isEmpty() ? null : value;
            }
        }
        return null;
    }

    /**
     * Sends the player to the launcher and ends this activity before it resumes. SDLActivity starts
     * the native thread on the first resume, so finishing here means the engine never runs without
     * a folder; the launcher is cleared to the top of the task so one launcher exists at most.
     */
    private void redirectToSetup(String problem) {
        Log.w(TAG, "no usable game folder: returning to the launcher");
        Intent setup = new Intent(this, SetupActivity.class);
        setup.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        if (problem != null) {
            setup.putExtra(SetupActivity.EXTRA_PROBLEM, problem);
        }
        try {
            startActivity(setup);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not open the launcher", e);
        }
        finish();
    }

    // --- SDL entry point ------------------------------------------------------------------

    /** SDL3 is linked into the game's own library, so that is the only one to load. */
    @Override
    protected String[] getLibraries() {
        return new String[] { "generals" };
    }

    @Override
    protected String getMainSharedObject() {
        return getApplicationInfo().nativeLibraryDir + "/libgenerals.so";
    }

    @Override
    protected String getMainFunction() {
        return "SDL_main";
    }

    /**
     * Arguments come from the launch intent: the developer's {@code args} extra ({@code adb shell am
     * start ... --es args "-headless"}), plus the folder the engine is to be rooted at. The folder
     * is passed as two arguments rather than as part of {@code args}, so a path with spaces survives.
     */
    @Override
    protected String[] getArguments() {
        List<String> arguments = new ArrayList<>();
        Intent intent = getIntent();
        String raw = intent != null ? intent.getStringExtra("args") : null;
        if (raw != null && !raw.trim().isEmpty()) {
            arguments.addAll(Arrays.asList(raw.trim().split("\\s+")));
        }
        String root = installRoot;
        if (root != null && !root.isEmpty() && !arguments.contains("-root")) {
            arguments.add("-root");
            arguments.add(root);
        }
        return arguments.toArray(new String[0]);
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

    @Override
    protected void onResume() {
        super.onResume();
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
        // The game is no longer interactive: give the sound up. SDL pauses the native thread itself
        // (in onStop on multi-window Android, in onPause otherwise), so nothing else is done here.
        if (audioFocus != null) {
            audioFocus.abandon();
        }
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
        if (audioFocus != null) {
            audioFocus.release();
            audioFocus = null;
        }
        detachSurfaceWatcher();
        NativeBridge.clearActivity(this);
        // The engine's lifetime ends with this activity (SDLActivity.onDestroy sends the quit event
        // and joins its thread), so the next launch may initialize again - but only the instance
        // that claimed the engine releases it, never a duplicate that finished on its way in.
        if (claimedGameStart) {
            GameLaunchGate.releaseGameStart();
            claimedGameStart = false;
        }
        super.onDestroy();
        Log.i(TAG, "NativeActivity.onDestroy");
        if (isFinishing()) {
            // SDL allows one native run per process (SDLActivity's recreate guard calls
            // System.exit(0) on a second one), and the engine's own start-up keeps process-wide
            // state. This activity runs in its own process (":game"), so ending that process when
            // the game finishes guarantees the next launch starts clean - and keeps the launcher,
            // which runs in the application's process, alive. SDL's onDestroy above has already
            // sent the quit event and joined the native thread, so this is only the reclamation.
            Log.i(TAG, "game finished: ending the game process");
            android.os.Process.killProcess(android.os.Process.myPid());
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        // A process death while the game is in front: the recreated activity must come back with
        // the same folder rather than asking the launcher for it again.
        if (installRoot != null) {
            outState.putString(KEY_INSTALL_ROOT, installRoot);
        }
        // Audio focus is not saved: focus belongs to this process's session with the platform, and
        // a recreated activity has to ask for it again (onResume does).
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        // singleTop delivers a second launch here. The engine is already running in this process,
        // so the request is deliberately not acted on: re-reading the folder or restarting the
        // native thread would initialize the engine twice.
        Log.i(TAG, "NativeActivity.onNewIntent: duplicate launch ignored");
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        hasWindowFocus = hasFocus;
        if (hasFocus) {
            hideSystemUI();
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
     * The surface changed. SDL's callback (registered first) has just asked the native thread to
     * resume, which is right - a surface must be drawn into - unless an audio interruption is in
     * progress, in which case the pause is re-applied so a resize cannot restart the sound.
     */
    private void onSurfaceChanged() {
        surfaceReady = true;
        hideSystemUI();
        if (audioInterrupted) {
            pauseForInterruption();
        }
    }

    // --- The folder picker ----------------------------------------------------------------

    /**
     * Called from native code (through JNI) to ask for the game's folder, when the native start-up
     * ran without {@code -root} (a developer launch). The launcher normally answers this question
     * before the engine exists, so this is the fallback, not the main path.
     */
    public void requestFolderPick(final String title, final boolean generals) {
        runOnUiThread(() -> startFolderPicker(title, generals));
    }

    private void startFolderPicker(String title, boolean generals) {
        if (pickerInFlight) {
            Log.w(TAG, "a folder picker is already open");
            NativeBridge.nativeOnFolderError("A folder picker is already open.");
            return;
        }
        if (!Environment.isExternalStorageManager()) {
            requestAllFilesAccess();
            NativeBridge.nativeOnFolderError(
                    "Zero Hour Reforged needs \"All files access\" to read the game's data.\n\n"
                    + "Allow it in the settings screen that just opened, then choose the folder again.");
            return;
        }
        try {
            startActivityForResult(FolderPicker.createIntent(title), REQUEST_PICK_FOLDER);
            pickerInFlight = true;
            pickingGenerals = generals;
        } catch (RuntimeException e) {
            Log.e(TAG, "could not open the folder picker", e);
            NativeBridge.nativeOnFolderError("Could not open the folder picker: " + e.getMessage());
        }
    }

    private void requestAllFilesAccess() {
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + getPackageName())));
            Toast.makeText(this, "Allow \"All files access\" for Zero Hour Reforged",
                    Toast.LENGTH_LONG).show();
        } catch (RuntimeException e) {
            Log.e(TAG, "could not open the all-files settings", e);
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        boolean hasUri = data != null && data.getData() != null;
        SafPickerResult.Outcome outcome = SafPickerResult.classify(
                REQUEST_PICK_FOLDER, requestCode, resultCode, hasUri);
        if (outcome == SafPickerResult.Outcome.IGNORE) {
            return;
        }
        pickerInFlight = false;
        if (outcome == SafPickerResult.Outcome.CANCELLED) {
            NativeBridge.nativeOnFolderError("No folder was chosen.");
            return;
        }

        Uri treeUri = data.getData();
        String name;
        String path;
        try {
            name = FolderPicker.displayName(getContentResolver(), treeUri);
            path = FolderPicker.realPath(treeUri);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not read the picked folder", e);
            NativeBridge.nativeOnFolderError("The picked folder could not be read: " + e.getMessage());
            return;
        }
        if (path == null) {
            NativeBridge.nativeOnFolderError(
                    "That folder is not on shared storage, so the game cannot read it with file "
                    + "calls.\n\nMove the game to internal storage (for example "
                    + "/sdcard/Games/ZeroHour) and choose it again.");
            return;
        }

        // Remembered so the next start does not ask again: the launcher validates the same folder
        // before it hands it over, so a folder that does not validate here simply fails there with
        // the reason rather than being launched blind.
        if (!pickingGenerals) {
            GameFolderStore.remember(this, new File(path), name, treeUri);
            NativeBridge.nativeOnFolderChosen(path);
        } else {
            NativeBridge.nativeOnGeneralsFolderChosen(path);
        }
    }

}
