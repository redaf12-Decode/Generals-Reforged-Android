/*
 * SetupActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import androidx.activity.ComponentActivity;

import java.io.File;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;

import io.github.olcayseygan.ZeroHourReforged.ui.LauncherHost;
import io.github.olcayseygan.ZeroHourReforged.ui.screens.launcher.LauncherStatus;

/**
 * The launcher: choose the folder Zero Hour is installed in, stage it into a real path, start the
 * game.
 *
 * <p>This is the one screen outside the game, and it exists because the engine's file access is
 * POSIX: it {@code chdir}s into its install root and opens archives with {@code open}/{@code stat},
 * so it needs a real directory, not the {@code content://} URI a folder picker returns.
 * {@link SafTreeStager} copies the picked tree into the app's own internal storage
 * ({@code getFilesDir()/gamedata}, see {@link InternalStorageLayout}) and the engine is rooted
 * there; {@link GameDataStaging} makes the copy incremental, so only the first run copies anything.
 *
 * <p>The game is started only when the staged copy validates ({@link GameFolderValidator}: Zero
 * Hour's {@code INIZH.big} and the base game's {@code Textures.big} where the engine looks), and
 * only after {@link GameBootstrap} has put the packaged defaults in it and proved the user data
 * directories writable. Every failure is shown here, in words, with the path it concerns.
 *
 * <p>The screen is Compose ({@code LauncherScreen}, Material 3), reached through
 * {@link LauncherHost}: the host owns the composable tree, this class owns every decision - the
 * picker, the staging thread, the validation, the launch - and publishes its state to it. The
 * screen derives nothing, so it cannot draw a folder as ready that this class did not validate.
 */
public class SetupActivity extends ComponentActivity implements LauncherHost.Callbacks {

    private static final String TAG = "ZeroHourReforged";

    private static final int REQUEST_PICK_FOLDER = 0x5a01;
    private static final int REQUEST_PICK_GENERALS = 0x5a02;

    /**
     * A storage failure the game activity found while preparing to start the engine, passed back
     * here so the player sees the exact path instead of the game closing without a word.
     */
    public static final String EXTRA_STORAGE_FAILURE =
            "io.github.olcayseygan.ZeroHourReforged.storage_failure";

    /**
     * One staging run at a time in this process. The copy is a background thread that outlives a
     * destroyed Activity, so the guard is static: a second launcher must not start a second copy
     * over the same files.
     */
    private static final AtomicBoolean STAGING = new AtomicBoolean(false);

    private LauncherHost host;

    // The state the Compose screen renders. Written on the UI thread only.
    private LauncherStatus status = LauncherStatus.NO_FOLDER;
    private String headline = "";
    private String detail = "";
    private String folderName;
    private String enginePath;
    private long progressCopied;
    private long progressTotal;
    private boolean canLaunch;
    private boolean canClear;
    private boolean canPickGenerals;

    private final Handler handler = new Handler(Looper.getMainLooper());

    private volatile boolean staging;
    private volatile boolean destroyed;

    /** A start is in flight: the launcher keeps showing the ready state until it comes back. */
    private boolean launchInFlight;

    // --- Lifecycle ------------------------------------------------------------------------

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // A non-null bundle means the system killed the process and recreated the screen; the state
        // itself is re-read from disk below, so this is recorded rather than restored.
        Log.i(TAG, "SetupActivity.onCreate: savedState=" + (savedInstanceState != null)
                + " commit=" + BuildConfig.SOURCE_COMMIT);
        host = new LauncherHost(this, this);
        Log.i(TAG, "SetupActivity.onCreate: installing the Compose tree");
        host.install();
        Log.i(TAG, "SetupActivity.onCreate: Compose tree installed");
        refreshStatus();
        String failure = getIntent() != null
                ? getIntent().getStringExtra(EXTRA_STORAGE_FAILURE) : null;
        if (failure != null && !failure.isEmpty()) {
            showProblem(failure);
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        Log.i(TAG, "SetupActivity.onStart");
    }

    @Override
    protected void onRestart() {
        super.onRestart();
        Log.i(TAG, "SetupActivity.onRestart");
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        // Recorded because a launcher that draws but never gains focus looks like a frozen screen.
        Log.i(TAG, "SetupActivity.onWindowFocusChanged: hasFocus=" + hasFocus);
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        Log.i(TAG, "SetupActivity.onSaveInstanceState");
    }

    @Override
    protected void onResume() {
        super.onResume();
        // The launcher is in front again: whatever start was in flight is over, and the source
        // folder's grant may have changed while the picker or the settings screen was open.
        launchInFlight = false;
        GameLaunchGate.launcherResumed();
        refreshStatus();
        Log.i(TAG, "SetupActivity.onResume");
    }

    @Override
    protected void onPause() {
        super.onPause();
        Log.i(TAG, "SetupActivity.onPause");
    }

    @Override
    protected void onStop() {
        super.onStop();
        // Nothing is torn down: the copy runs on its own thread and the folder is on disk.
        Log.i(TAG, "SetupActivity.onStop");
    }

    @Override
    protected void onDestroy() {
        // The staging thread runs for minutes on a first copy; its completion callback must not
        // touch this Activity's state after the system has destroyed it.
        destroyed = true;
        handler.removeCallbacksAndMessages(null);
        super.onDestroy();
        Log.i(TAG, "SetupActivity.onDestroy");
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        String failure = intent != null ? intent.getStringExtra(EXTRA_STORAGE_FAILURE) : null;
        refreshStatus();
        if (failure != null && !failure.isEmpty()) {
            showProblem(failure);
        }
    }

    // --- The folder pickers ---------------------------------------------------------------

    private void pickFolder(int request) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        // The system picker grants read access to the whole tree; the permission is taken as
        // persistable in GameFolderStore.remember, so it survives a restart. No storage permission
        // is declared, and the player's folder is only ever read.
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION
                | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
        try {
            startActivityForResult(intent, request);
        } catch (ActivityNotFoundException e) {
            Log.e(TAG, "no folder picker on this device", e);
            showProblem(getString(R.string.setup_no_picker));
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_PICK_FOLDER && requestCode != REQUEST_PICK_GENERALS) {
            return;
        }
        boolean hasUri = data != null && data.getData() != null;
        SafPickerResult.Outcome outcome = SafPickerResult.classify(
                requestCode, requestCode, resultCode, hasUri);
        Log.i(TAG, "picker returned: request=" + requestCode + " resultCode=" + resultCode
                + " outcome=" + outcome);
        if (outcome == SafPickerResult.Outcome.IGNORE) {
            return;
        }
        if (outcome == SafPickerResult.Outcome.CANCELLED) {
            // Cancelled or a malformed result: keep whatever was already there.
            refreshStatus();
            return;
        }

        boolean generals = requestCode == REQUEST_PICK_GENERALS;
        Uri tree = data.getData();
        try {
            // The picked URI is a tree, not a document. Everything that touches the provider must
            // cope with it being refused (a revoked grant, an exotic provider); nothing here may
            // throw out of the callback, or the app dies on the UI thread.
            String name = SafTreeStager.displayName(getContentResolver(), tree);
            if (generals) {
                GameFolderStore.rememberGenerals(this, tree, name);
            } else {
                GameFolderStore.remember(this, tree, name);
            }
            Log.i(TAG, "remembered the picked tree and its grant (generals=" + generals + ")");
        } catch (RuntimeException e) {
            Log.e(TAG, "could not record the picked tree", e);
            showProblem(getString(R.string.setup_folder_unreadable));
            refreshStatus();
            return;
        }
        stage(tree, generals);
    }

    // --- Staging --------------------------------------------------------------------------

    /**
     * Copies the picked tree into the real-path staging directory off the UI thread, then reports.
     * The first copy is gigabytes, so it runs on a background thread with a progress bar; a later
     * one copies only what changed.
     */
    private void stage(Uri tree, boolean generals) {
        if (!STAGING.compareAndSet(false, true)) {
            // A copy started by an earlier instance of this screen is still running: follow it
            // instead of starting a second one over the same files.
            Log.i(TAG, "a copy is already running: following it");
            refreshStatus();
            return;
        }
        staging = true;
        status = LauncherStatus.STAGING;
        // The folder being copied, so the installation card names it while the copy runs rather
        // than staying on whatever the previous refresh left there.
        folderName = generals ? GameFolderStore.generalsName(this) : displayNameOf(tree);
        enginePath = null;
        headline = getString(R.string.setup_status_staging);
        detail = "";
        progressCopied = 0;
        progressTotal = 0;
        canLaunch = false;
        canClear = false;
        canPickGenerals = false;
        publish();

        final File stagingRoot = generals
                ? GameFolderStore.generalsStagingRoot(this)
                : GameFolderStore.stagingRoot(this);
        Log.i(TAG, "staging started into " + stagingRoot.getAbsolutePath());
        new Thread(() -> {
            String failure = null;
            String rejected = null;
            try {
                // What the tree holds is read first, so a folder that is not a game installation is
                // refused before gigabytes are copied into the app's storage.
                SafTreeStager.Scan scan = SafTreeStager.scan(getContentResolver(), tree);
                List<String> paths = SafTreeStager.relativePaths(scan);
                if (generals) {
                    if (!GameFolderValidator.isGeneralsFolder(paths)) {
                        rejected = getString(R.string.setup_generals_folder_incomplete,
                                GameFolderValidator.BASE_GAME_ARCHIVE);
                    }
                } else if (GameFolderValidator.validate(paths).result
                        == GameFolderValidator.Result.NO_ZERO_HOUR) {
                    rejected = getString(R.string.setup_detail_no_zero_hour)
                            + "\n\n" + getString(R.string.setup_nothing_copied);
                }
                if (rejected == null) {
                    SafTreeStager.stage(getContentResolver(), scan, stagingRoot,
                            (copied, total) -> runOnUiThread(() -> onProgress(copied, total)));
                    Log.i(TAG, "staging finished");
                }
            } catch (Throwable t) {
                // A staging failure is reported to the player, never swallowed and never fatal.
                Log.e(TAG, "staging failed", t);
                failure = t.getMessage() != null ? t.getMessage() : t.toString();
            }
            STAGING.set(false);
            final String message = failure;
            final String rejection = rejected;
            runOnUiThread(() -> {
                if (rejection != null) {
                    onFolderRejected(rejection);
                } else {
                    onStagingFinished(message);
                }
            });
        }, "game-data-staging").start();
    }

    /**
     * The picked tree is not what it was picked for (no {@code INIZH.big}, or no {@code
     * Textures.big}): nothing was copied, the previous state is unchanged, and the reason is shown.
     */
    private void onFolderRejected(String message) {
        if (destroyed) {
            return;
        }
        staging = false;
        progressCopied = 0;
        progressTotal = 0;
        refreshStatus();
        showProblem(message);
    }

    private void onProgress(long copied, long total) {
        if (destroyed) {
            return;
        }
        progressCopied = copied;
        progressTotal = total;
        publish();
    }

    /** The staging thread's completion, on the UI thread: report the result or the failure. */
    private void onStagingFinished(String failure) {
        staging = false;
        progressCopied = 0;
        progressTotal = 0;
        if (destroyed) {
            // The Activity is gone; the staged files and the stored tree are still valid, so the
            // next launch re-reads them. There is no tree to update.
            return;
        }
        if (failure != null) {
            // The copy stopped, so the folder's own validity is not what to report: the staged copy
            // is partial and the reason is the failure. The staged files are kept, so choosing the
            // same folder again resumes incrementally instead of copying everything again.
            publishStagingFailed(failure);
            showProblem(failure);
            return;
        }
        refreshStatus();
        if (status == LauncherStatus.INVALID || status == LauncherStatus.INCOMPLETE) {
            showProblem(detail);
        }
    }

    /** Follows a copy that a destroyed instance started, until it ends. */
    private void followStaging() {
        if (destroyed) {
            return;
        }
        if (STAGING.get()) {
            handler.postDelayed(this::refreshStatus, 500);
        }
    }

    // --- The transition to the game -------------------------------------------------------

    private void launchGame() {
        if (launchInFlight) {
            Log.i(TAG, "a launch is already in flight: not starting the game again");
            return;
        }
        if (STAGING.get()) {
            // The screen disables the button while a copy runs; this is the last line of defence.
            Log.i(TAG, "the game data is still being copied: not starting the game");
            return;
        }
        if (!GameFolderStore.isReady(this)) {
            refreshStatus();
            return;
        }
        if (!GameLaunchGate.beginLaunch()) {
            Log.i(TAG, "a game launch is already in flight: ignoring the second tap");
            return;
        }
        launchInFlight = true;
        // Before the engine: the staged folder must still be complete, the packaged defaults must
        // be in it, and the user data directories must hold a file. A failure is a message with the
        // exact path, not a game that starts and cannot save.
        GameBootstrap.Result prepared = GameBootstrap.prepare(this);
        if (!prepared.ok) {
            launchInFlight = false;
            GameLaunchGate.cancelLaunch();
            Log.e(TAG, "storage is not ready to launch: " + prepared.failure);
            showProblem(prepared.failure);
            refreshStatus();
            return;
        }

        try {
            startActivity(new Intent(this, NativeActivity.class));
            Log.i(TAG, "started the game at " + prepared.gameRoot.getAbsolutePath());
        } catch (RuntimeException e) {
            // The game could not be started (a broken manifest, a missing activity): say so and let
            // the player try again rather than leaving the launcher stuck.
            launchInFlight = false;
            GameLaunchGate.cancelLaunch();
            Log.e(TAG, "could not start the game", e);
            showProblem("Could not start the game: " + e.getMessage());
            refreshStatus();
        }
    }

    /**
     * Forgets the folder and its grant, and removes the staged copy so the space comes back.
     *
     * <p>The copy is gigabytes, so it is deleted on a background thread; until it is gone the
     * launcher reports that it is clearing, and the game cannot start (there is no folder).
     */
    private void clearFolder() {
        if (STAGING.get()) {
            Log.i(TAG, "the copy is still running: not clearing");
            return;
        }
        GameFolderStore.clear(this);
        final File stagingRoot = SafTreeStager.stagingRoot(this);
        if (!STAGING.compareAndSet(false, true)) {
            return;
        }
        staging = true;
        status = LauncherStatus.STAGING;
        folderName = null;
        enginePath = null;
        headline = getString(R.string.setup_status_removing);
        detail = "";
        progressCopied = 0;
        progressTotal = 0;
        canLaunch = false;
        canClear = false;
        canPickGenerals = false;
        publish();
        new Thread(() -> {
            boolean removed = SafTreeStager.deleteStaged(stagingRoot);
            STAGING.set(false);
            runOnUiThread(() -> {
                if (destroyed) {
                    return;
                }
                staging = false;
                if (!removed) {
                    showProblem("Some of the staged copy in " + stagingRoot.getAbsolutePath()
                            + " could not be removed. Choose the folder again to replace it.");
                }
                refreshStatus();
            });
        }, "game-data-clear").start();
    }

    // --- State ----------------------------------------------------------------------------

    /** Reads the stored folder and the staged copy and publishes what they say. */
    private void refreshStatus() {
        if (launchInFlight) {
            // The game is starting: its folder is the one already checked, and re-rendering would
            // put the "Start game" button back under the player's finger.
            return;
        }
        if (STAGING.get()) {
            staging = true;
            followStaging();
            return;
        }
        staging = false;
        canPickGenerals = false;

        Uri tree = GameFolderStore.treeUri(this);
        if (tree == null) {
            status = LauncherStatus.NO_FOLDER;
            folderName = null;
            enginePath = null;
            headline = getString(R.string.setup_status_none);
            detail = getString(R.string.setup_detail_none);
            canLaunch = false;
            canClear = false;
            publish();
            return;
        }
        String name = displayNameOf(tree);
        folderName = name;
        if (!GameFolderStore.hasPersistedRead(this)) {
            status = LauncherStatus.PERMISSION_LOST;
            enginePath = null;
            headline = getString(R.string.setup_status_permission_lost, name);
            detail = getString(R.string.setup_detail_permission_lost);
            canLaunch = false;
            canClear = true;
            publish();
            return;
        }
        GameFolderValidator.Verdict verdict = GameFolderStore.stagedValidation(this);
        if (!verdict.isOk()) {
            // A wrong folder and an incomplete one are different problems with different fixes, so
            // they are reported as different states rather than as one "not valid".
            boolean wrongFolder = verdict.result == GameFolderValidator.Result.NO_ZERO_HOUR;
            status = wrongFolder ? LauncherStatus.INVALID : LauncherStatus.INCOMPLETE;
            enginePath = null;
            headline = getString(wrongFolder
                    ? R.string.setup_status_invalid : R.string.setup_status_incomplete, name);
            detail = messageFor(verdict.result);
            if (!wrongFolder) {
                detail += separateGeneralsNote();
                // Zero Hour is staged but the base game is not: staging a separate Generals folder
                // is the one action that can still fix it without choosing the Zero Hour folder
                // again, so the screen offers it exactly here.
                canPickGenerals = true;
            }
            canLaunch = false;
            canClear = true;
            publish();
            return;
        }
        status = LauncherStatus.READY;
        enginePath = GameFolderStore.engineRoot(this).getAbsolutePath();
        headline = getString(R.string.setup_status_ready, name);
        detail = getString(R.string.setup_detail_staging, enginePath);
        canLaunch = true;
        canClear = true;
        publish();
    }

    /**
     * Publishes an interrupted copy as its own state.
     *
     * <p>Separate from {@link #refreshStatus()} on purpose: that method reports what the staged copy
     * validates to, which after a failure is "incomplete" - a verdict that blames the player's
     * folder for a copy that simply did not finish. The staged copy is kept, so choosing the same
     * folder again resumes incrementally.
     */
    private void publishStagingFailed(String failure) {
        status = LauncherStatus.STAGING_FAILED;
        enginePath = null;
        headline = getString(R.string.setup_staging_failed);
        detail = failure;
        canLaunch = false;
        canClear = GameFolderStore.treeUri(this) != null;
        canPickGenerals = false;
        publish();
    }

    /** What to add when Zero Hour is staged but the base game it needs is not. */
    private String separateGeneralsNote() {
        StringBuilder note = new StringBuilder();
        String generals = GameFolderStore.generalsName(this);
        if (generals != null) {
            note.append("\n\n").append(getString(R.string.setup_generals_copied_but_incomplete,
                    generals, GameFolderValidator.BASE_GAME_ARCHIVE));
        }
        if (GameFolderStore.generalsTreeUri(this) != null
                && !GameFolderStore.hasPersistedGeneralsRead(this)) {
            note.append("\n\n").append(getString(R.string.setup_generals_permission_lost));
        }
        return note.toString();
    }

    private String messageFor(GameFolderValidator.Result result) {
        switch (result) {
            case NO_ZERO_HOUR:
                return getString(R.string.setup_detail_no_zero_hour);
            case NO_BASE_GAME:
                return getString(R.string.setup_detail_no_base_game);
            default:
                return "";
        }
    }

    /**
     * The remembered name of the picked folder, never null.
     *
     * <p>{@link GameFolderStore#sourceName} is null if the name was never stored, which a stale
     * preference can produce. The screen treats a null name as "no folder chosen", so a remembered
     * folder must still have a name: the tree's last path segment is the same fallback
     * {@link GameFolderStore#remember} already applies, so both agree.
     */
    private String displayNameOf(Uri tree) {
        String stored = GameFolderStore.sourceName(this);
        if (stored != null && !stored.isEmpty()) {
            return stored;
        }
        String segment = tree.getLastPathSegment();
        return segment != null ? segment : "";
    }

    /** Publishes the current state to the Compose tree. */
    private void publish() {
        if (destroyed) {
            return;
        }
        host.render(status, headline, detail, folderName, enginePath,
                staging, progressCopied, progressTotal, canLaunch, canClear, canPickGenerals);
    }

    /**
     * Reports a failure the player has to acknowledge.
     *
     * <p>Drawn by the design system's own dialog through the host, so it matches the screen behind
     * it and is owned by the Compose tree. Every caller is already on the UI thread - the picker
     * result and the staging thread's completion both arrive there - which is where Compose state
     * may be written.
     */
    private void showProblem(String message) {
        host.showError(message);
    }

    // --- LauncherHost.Callbacks -----------------------------------------------------------

    @Override
    public void onSelectFolder() {
        pickFolder(REQUEST_PICK_FOLDER);
    }

    @Override
    public void onSelectGeneralsFolder() {
        pickFolder(REQUEST_PICK_GENERALS);
    }

    @Override
    public void onLaunchGame() {
        launchGame();
    }

    @Override
    public void onClearFolder() {
        clearFolder();
    }

    @Override
    public void onShowRequirements() {
        startActivity(new Intent(this, CompatibilityActivity.class));
    }
}
