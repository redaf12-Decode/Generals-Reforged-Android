/*
 * SetupActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.util.TypedValue;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;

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
 * <p>The screen is plain views, built in code: the APK has no UI toolkit dependency, and this
 * screen must not pull one in. All decisions - the picker, the staging thread, the validation, the
 * launch - are made here, on the UI thread except for the copy itself.
 */
public class SetupActivity extends Activity {

    private static final String TAG = "ZeroHourReforged";

    private static final int REQUEST_PICK_FOLDER = 0x5a01;
    private static final int REQUEST_PICK_GENERALS = 0x5a02;

    /**
     * A storage failure the game activity found while preparing to start the engine, passed back
     * here so the player sees the exact path instead of the game closing without a word.
     */
    public static final String EXTRA_STORAGE_FAILURE =
            "io.github.olcayseygan.ZeroHourReforged.storage_failure";

    private static final String KEY_STATUS = "status";
    private static final String KEY_STATUS_TEXT = "status_text";
    private static final String KEY_DETAIL_TEXT = "detail_text";
    private static final String KEY_ENGINE_PATH = "engine_path";

    /**
     * One staging run at a time in this process. The copy is a background thread that outlives a
     * destroyed Activity, so the guard is static: a second launcher must not start a second copy
     * over the same files.
     */
    private static final AtomicBoolean STAGING = new AtomicBoolean(false);

    /** The launcher's situations. Each one has its own message and its own set of buttons. */
    private enum Status {
        /** No folder has been chosen yet. */
        NO_FOLDER,
        /** A folder was chosen, but its persisted read grant is gone (revoked, or the source gone). */
        PERMISSION_LOST,
        /** The staged copy has no Zero Hour folder in it: the wrong folder was picked. */
        INVALID,
        /** Zero Hour is there but the base game's archives are not where the engine looks. */
        INCOMPLETE,
        /** The staged copy validates: the game can start. */
        READY,
        /** The copy is running. */
        STAGING,
        /** The copy stopped with an error; the staged copy is partial. */
        STAGING_FAILED
    }

    private Status status = Status.NO_FOLDER;
    private String statusText = "";
    private String detailText = "";
    private String enginePath;

    private long progressCopied;
    private long progressTotal;

    private TextView statusView;
    private TextView detailView;
    private TextView pathView;
    private ProgressBar progress;
    private Button chooseButton;
    private Button generalsButton;
    private Button launchButton;
    private Button clearButton;

    private AlertDialog problemDialog;

    private final Handler handler = new Handler(Looper.getMainLooper());

    private boolean resumed;
    private boolean destroyed;

    /** A start is in flight: the launcher shows "starting" until it comes back to the front. */
    private boolean launchInFlight;

    // --- Lifecycle ------------------------------------------------------------------------

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i(TAG, "SetupActivity.onCreate");
        buildUi();
        if (savedInstanceState != null) {
            restore(savedInstanceState);
        }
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
        // Nothing to rebuild: onStart and onResume follow, and onResume re-reads the folder.
        Log.i(TAG, "SetupActivity.onRestart");
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        // The launcher is in front again: whatever start was in flight is over, and the source
        // folder's grant may have changed while the picker or the settings screen was open.
        launchInFlight = false;
        GameLaunchGate.launcherResumed();
        refreshStatus();
        Log.i(TAG, "SetupActivity.onResume");
    }

    @Override
    protected void onPause() {
        resumed = false;
        super.onPause();
        Log.i(TAG, "SetupActivity.onPause");
    }

    @Override
    protected void onStop() {
        super.onStop();
        // The launcher is no longer visible: the game is on top, or the player went elsewhere.
        // Nothing is torn down - the copy runs on its own thread and the folder is on disk.
        Log.i(TAG, "SetupActivity.onStop");
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        handler.removeCallbacksAndMessages(null);
        dismissProblem();
        super.onDestroy();
        Log.i(TAG, "SetupActivity.onDestroy");
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        outState.putString(KEY_STATUS, status.name());
        outState.putString(KEY_STATUS_TEXT, statusText);
        outState.putString(KEY_DETAIL_TEXT, detailText);
        if (enginePath != null) {
            outState.putString(KEY_ENGINE_PATH, enginePath);
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        // The game sent the player back with a reason, or the task was restored on this activity.
        String failure = intent != null ? intent.getStringExtra(EXTRA_STORAGE_FAILURE) : null;
        refreshStatus();
        if (failure != null && !failure.isEmpty()) {
            showProblem(failure);
        }
    }

    /** Puts the screen back the way it was before a process death, then re-reads the folder. */
    private void restore(Bundle saved) {
        String name = saved.getString(KEY_STATUS);
        if (name != null) {
            try {
                status = Status.valueOf(name);
            } catch (IllegalArgumentException ignored) {
                // an unknown value from an older build: refreshStatus() recomputes it
            }
        }
        String text = saved.getString(KEY_STATUS_TEXT);
        String detail = saved.getString(KEY_DETAIL_TEXT);
        statusText = text != null ? text : "";
        detailText = detail != null ? detail : "";
        enginePath = saved.getString(KEY_ENGINE_PATH);
    }

    // --- The folder picker ----------------------------------------------------------------

    private void pickFolder() {
        pickFolder(REQUEST_PICK_FOLDER);
    }

    private void pickGeneralsFolder() {
        pickFolder(REQUEST_PICK_GENERALS);
    }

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
            showProblem("This device has no folder picker, so the game folder cannot be chosen.");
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
            showProblem("That folder could not be opened. Pick it again, or pick another one.");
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
        progressCopied = 0;
        progressTotal = 0;
        setStatus(Status.STAGING, generals
                ? "Copying the original Generals data into the app's storage. It goes into "
                        + GameFolderStore.SEPARATE_GENERALS_DIR + " beside the Zero Hour copy, "
                        + "which is where the engine looks for it."
                : "Copying the game data into the app's storage. The first copy reads the whole "
                        + "installation; later starts copy only what changed.");

        final File stagingRoot = generals
                ? GameFolderStore.generalsStagingRoot(this)
                : GameFolderStore.stagingRoot(this);
        final Uri treeUri = tree;
        Log.i(TAG, "staging started into " + stagingRoot.getAbsolutePath());
        new Thread(() -> {
            String failure = null;
            String rejected = null;
            try {
                // What the tree holds is read first, so a folder that is not a game installation is
                // refused before gigabytes are copied into the app's storage.
                SafTreeStager.Scan scan = SafTreeStager.scan(getContentResolver(), treeUri);
                List<String> paths = SafTreeStager.relativePaths(scan);
                if (generals) {
                    if (!GameFolderValidator.isGeneralsFolder(paths)) {
                        rejected = "The folder you chose has no " + GameFolderValidator.BASE_GAME_ARCHIVE
                                + " in it, so it is not the original Command & Conquer Generals "
                                + "installation. Nothing was copied.";
                    }
                } else if (GameFolderValidator.validate(paths).result
                        == GameFolderValidator.Result.NO_ZERO_HOUR) {
                    rejected = GameBootstrap.messageFor(GameFolderValidator.Result.NO_ZERO_HOUR)
                            + "\n\nNothing was copied.";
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
        render();
    }

    /** The staging thread's completion, on the UI thread: report the result or the failure. */
    private void onStagingFinished(String failure) {
        if (destroyed) {
            // The Activity is gone; the staged files and the stored tree are still valid, so the
            // next launch re-reads them. There is no view to update.
            return;
        }
        progressCopied = 0;
        progressTotal = 0;
        if (failure != null) {
            // The copy stopped, so the folder's own validity is not what to report: the staged copy
            // is partial and the reason is the failure. The staged files are kept, so choosing the
            // same folder again resumes incrementally instead of copying everything again.
            setStatus(Status.STAGING_FAILED, failure);
            showProblem(failure);
            return;
        }
        refreshStatus();
        if (status == Status.INVALID || status == Status.INCOMPLETE) {
            showProblem(detailText);
        } else if (status == Status.READY) {
            Toast.makeText(this, "Game data is ready", Toast.LENGTH_SHORT).show();
        }
    }

    /** Follows a copy that a destroyed instance started, until it ends. */
    private void followStaging() {
        if (!resumed || destroyed) {
            return;
        }
        if (STAGING.get()) {
            handler.postDelayed(this::refreshStatus, 500);
        }
    }

    // --- The transition to the game -------------------------------------------------------

    private void launchGame() {
        if (!resumed || launchInFlight) {
            Log.i(TAG, "the launcher is not in front, or already starting: not starting the game");
            return;
        }
        if (STAGING.get()) {
            Toast.makeText(this, "The game data is still being copied", Toast.LENGTH_SHORT).show();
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
            render();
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
            Toast.makeText(this, "Wait for the copy to finish first", Toast.LENGTH_SHORT).show();
            return;
        }
        GameFolderStore.clear(this);
        final File stagingRoot = SafTreeStager.stagingRoot(this);
        if (!STAGING.compareAndSet(false, true)) {
            return;
        }
        setStatus(Status.STAGING, "Removing the staged copy of the game data.");
        new Thread(() -> {
            boolean removed = SafTreeStager.deleteStaged(stagingRoot);
            STAGING.set(false);
            runOnUiThread(() -> {
                if (destroyed) {
                    return;
                }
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
            // put the "Launch game" button back under the player's finger.
            return;
        }
        if (STAGING.get()) {
            setStatus(Status.STAGING, status == Status.STAGING && !detailText.isEmpty()
                    ? detailText
                    : "Copying the game data into the app's storage.");
            followStaging();
            return;
        }
        Uri tree = GameFolderStore.treeUri(this);
        if (tree == null) {
            enginePath = null;
            setStatus(Status.NO_FOLDER, "Choose the folder Command & Conquer Generals Zero Hour is "
                    + "installed in. Steam installs it beside the original Generals, and either "
                    + "folder can be picked.");
            return;
        }
        String name = displayNameOf(tree);
        if (!GameFolderStore.hasPersistedRead(this)) {
            enginePath = null;
            setStatus(Status.PERMISSION_LOST, "Access to \"" + name + "\" is no longer granted, so "
                    + "its data cannot be read. Choose the folder again.");
            return;
        }
        GameFolderValidator.Verdict verdict = GameFolderStore.stagedValidation(this);
        if (!verdict.isOk()) {
            enginePath = null;
            boolean wrongFolder = verdict.result == GameFolderValidator.Result.NO_ZERO_HOUR;
            String detail = "Chosen: " + name + "\n\n" + GameBootstrap.messageFor(verdict.result);
            if (!wrongFolder) {
                String generals = GameFolderStore.generalsName(this);
                if (generals != null) {
                    detail += "\n\nThe original Generals folder you chose (" + generals + ") was "
                            + "copied, but its " + GameFolderValidator.BASE_GAME_ARCHIVE + " was not "
                            + "found in it. Choose the folder that holds Textures.big.";
                }
                if (GameFolderStore.generalsTreeUri(this) != null
                        && !GameFolderStore.hasPersistedGeneralsRead(this)) {
                    detail += "\n\nAccess to the Generals folder you chose is no longer granted: "
                            + "choose it again.";
                }
            }
            setStatus(wrongFolder ? Status.INVALID : Status.INCOMPLETE, detail);
            return;
        }
        File root = GameFolderStore.engineRoot(this);
        enginePath = root != null ? root.getAbsolutePath() : null;
        setStatus(Status.READY, "The game will run from:\n" + (enginePath != null ? enginePath : ""));
    }

    /** The remembered name of the picked folder, never null. */
    private String displayNameOf(Uri tree) {
        String stored = GameFolderStore.sourceName(this);
        if (stored != null && !stored.isEmpty()) {
            return stored;
        }
        String segment = tree.getLastPathSegment();
        return segment != null ? segment : "the chosen folder";
    }

    private void setStatus(Status next, String detail) {
        status = next;
        detailText = detail != null ? detail : "";
        render();
    }

    // --- The screen -----------------------------------------------------------------------

    private void buildUi() {
        int pad = dp(24);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(pad, pad, pad, pad);
        root.setBackgroundColor(Color.rgb(16, 18, 22));

        TextView title = new TextView(this);
        title.setText("Zero Hour Reforged");
        title.setTextColor(Color.WHITE);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 28);
        root.addView(title);

        TextView subtitle = new TextView(this);
        subtitle.setText("Android setup");
        subtitle.setTextColor(Color.rgb(160, 168, 180));
        subtitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        subtitle.setPadding(0, dp(4), 0, dp(20));
        root.addView(subtitle);

        statusView = new TextView(this);
        statusView.setTextColor(Color.WHITE);
        statusView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20);
        root.addView(statusView);

        detailView = new TextView(this);
        detailView.setTextColor(Color.rgb(196, 202, 212));
        detailView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        detailView.setPadding(0, dp(10), 0, dp(10));
        root.addView(detailView);

        pathView = new TextView(this);
        pathView.setTextColor(Color.rgb(140, 200, 255));
        pathView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        pathView.setTextIsSelectable(true);
        pathView.setPadding(0, 0, 0, dp(12));
        root.addView(pathView);

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(1000);
        progress.setVisibility(View.GONE);
        LinearLayout.LayoutParams progressParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(8));
        progressParams.bottomMargin = dp(12);
        root.addView(progress, progressParams);

        chooseButton = addButton(root, "Choose game folder", this::pickFolder);
        generalsButton = addButton(root, "Choose the original Generals folder",
                this::pickGeneralsFolder);
        launchButton = addButton(root, "Launch game", this::launchGame);
        clearButton = addButton(root, "Forget folder and remove its copy", this::clearFolder);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(root);
        setContentView(scroll);
    }

    private Button addButton(LinearLayout parent, String text, Runnable action) {
        Button button = new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setTextColor(Color.WHITE);
        GradientDrawable background = new GradientDrawable();
        background.setColor(Color.rgb(38, 43, 52));
        background.setCornerRadius(dp(10));
        button.setBackground(background);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(8);
        button.setOnClickListener(view -> action.run());
        parent.addView(button, params);
        return button;
    }

    /** Publishes the current state to the views. Safe to call after the Activity is gone. */
    private void render() {
        if (destroyed || statusView == null) {
            return;
        }
        boolean staging = status == Status.STAGING;
        boolean hasFolder = GameFolderStore.treeUri(this) != null;
        boolean canLaunch = status == Status.READY && !staging && !launchInFlight;

        switch (status) {
            case NO_FOLDER:
                statusText = "No game folder chosen";
                break;
            case PERMISSION_LOST:
                statusText = "Access to the folder was lost";
                break;
            case INVALID:
                statusText = "That folder does not hold Zero Hour";
                break;
            case INCOMPLETE:
                statusText = "The game folder is incomplete";
                break;
            case READY:
                statusText = "Ready to play";
                break;
            case STAGING:
                statusText = "Working on the game data";
                break;
            case STAGING_FAILED:
            default:
                statusText = "The game data could not be copied";
                break;
        }
        statusView.setText(statusText);
        pathView.setText(enginePath != null ? enginePath : "");
        pathView.setVisibility(enginePath != null ? View.VISIBLE : View.GONE);

        if (staging) {
            progress.setVisibility(View.VISIBLE);
            if (progressTotal > 0) {
                progress.setIndeterminate(false);
                int permille = (int) Math.min(1000, progressCopied * 1000 / progressTotal);
                progress.setProgress(permille);
                detailView.setText(detailText + "\n\n" + megabytes(progressCopied) + " MB of "
                        + megabytes(progressTotal) + " MB copied");
            } else {
                progress.setIndeterminate(true);
                detailView.setText(detailText);
            }
        } else {
            progress.setVisibility(View.GONE);
            progress.setIndeterminate(true);
            detailView.setText(detailText);
        }

        chooseButton.setEnabled(!staging);
        chooseButton.setText(hasFolder ? "Change game folder" : "Choose game folder");
        // Only when the staged copy holds Zero Hour but not the base game: that is the one
        // situation a second folder solves, and the engine looks for it in ZH_Generals.
        boolean needsGenerals = status == Status.INCOMPLETE && !staging;
        generalsButton.setVisibility(needsGenerals ? View.VISIBLE : View.GONE);
        generalsButton.setEnabled(needsGenerals);
        launchButton.setVisibility(canLaunch ? View.VISIBLE : View.GONE);
        launchButton.setEnabled(canLaunch);
        clearButton.setVisibility(hasFolder && !staging ? View.VISIBLE : View.GONE);
    }

    private static String megabytes(long bytes) {
        return Long.toString(Math.max(0, bytes) / (1024 * 1024));
    }

    private int dp(int value) {
        return Math.round(TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_DIP, value, getResources().getDisplayMetrics()));
    }

    /** Reports a failure the player has to acknowledge. */
    private void showProblem(String message) {
        if (destroyed || message == null || message.isEmpty()) {
            return;
        }
        dismissProblem();
        problemDialog = new AlertDialog.Builder(this)
                .setTitle("Zero Hour Reforged")
                .setMessage(message)
                .setPositiveButton("OK", null)
                .create();
        problemDialog.show();
    }

    private void dismissProblem() {
        if (problemDialog != null) {
            problemDialog.dismiss();
            problemDialog = null;
        }
    }
}
