/*
 * SetupActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Intent;
import android.os.Environment;
import android.os.Bundle;
import android.util.Log;

import androidx.activity.ComponentActivity;

import java.io.File;

import io.github.olcayseygan.ZeroHourReforged.ui.LauncherHost;
import io.github.olcayseygan.ZeroHourReforged.ui.screens.launcher.LauncherStatus;

/**
 * The launcher: authorize shared storage, choose the folder Zero Hour is installed in, start the
 * game.
 *
 * <p>This is the one screen outside the game, and it exists because the engine's file access is
 * POSIX: it {@code chdir}s into its install root and opens archives with {@code open}/{@code stat},
 * so it needs a real directory, not the {@code content://} URI a SAF picker returns.
 * {@link StorageAccess} holds the "All files access" grant; {@link GameFolderPickerActivity} is a
 * real-path browser; and the engine is rooted at the path the player chose.  The installation is
 * read where it is: nothing is copied into the app.
 *
 * <p>The order is deliberate: the authorization screen comes before the folder picker, and the
 * picker is only opened when the grant is held.  The chosen path is persisted
 * ({@link GameFolderStore}) and re-validated on every launch; a revoked grant sends the player
 * back through the authorization step.
 *
 * <p>The game is started when the selected folder contains Zero Hour's {@code INIZH.big}, and only
 * after {@link GameBootstrap} has prepared the application directories and the
 * {@code zerohourReforged} user-data directory.  Missing original Generals companions are shown as
 * an optional warning, not treated as a launch failure.  Every failure is shown here, in words,
 * with the path it concerns.
 */
public class SetupActivity extends ComponentActivity implements LauncherHost.Callbacks {

    private static final String TAG = "GeneralsAndroid";

    private static final int REQUEST_PICK_FOLDER = 0x5a01;
    private static final int REQUEST_PICK_GENERALS = 0x5a02;

    /** A storage failure the game activity found while preparing to start the engine. */
    public static final String EXTRA_STORAGE_FAILURE =
            "io.github.olcayseygan.ZeroHourReforged.storage_failure";

    private LauncherHost host;

    // The state the Compose screen renders. Written on the UI thread only.
    private LauncherStatus status = LauncherStatus.NO_FOLDER;
    private String headline = "";
    private String detail = "";
    private String folderName;
    private String enginePath;
    private boolean canLaunch;
    private boolean canClear;
    private boolean canPickGenerals;
    private String zeroHourLabel;
    private String zeroHourDetail = "";
    private boolean zeroHourOk;
    private String generalsLabel;
    private String generalsDetail = "";
    private boolean generalsOk;
    private String artLabel;
    private String artDetail = "";
    private boolean artOk;
    private boolean logsAvailable = true;

    /** A picker was requested; it opens when the authorization screen comes back granted. */
    private boolean pendingPick;
    private boolean pendingGenerals;

    /** A start is in flight: the launcher keeps showing the ready state until it comes back. */
    private boolean launchInFlight;

    private volatile boolean destroyed;

    // --- Lifecycle ------------------------------------------------------------------------

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i(TAG, "SetupActivity.onCreate: savedState=" + (savedInstanceState != null)
                + " commit=" + BuildConfig.SOURCE_COMMIT);
        host = new LauncherHost(this, this);
        host.install();
        refreshStatus();
        String failure = getIntent() != null
                ? getIntent().getStringExtra(EXTRA_STORAGE_FAILURE) : null;
        if (failure != null && !failure.isEmpty()) {
            showProblem(failure);
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        launchInFlight = false;
        GameLaunchGate.launcherResumed();
        if (pendingPick) {
            boolean generals = pendingGenerals;
            pendingPick = false;
            pendingGenerals = false;
            if (StorageAccess.hasAccess(this)) {
                Log.i(TAG, "SELECTED_GAME_STORAGE: access granted; opening the folder picker");
                openPicker(generals);
                return;
            }
            Log.w(TAG, "SELECTED_GAME_STORAGE: access still " + StorageAccess.describe(this));
            showProblem(getString(R.string.setup_detail_permission_required));
        }
        refreshStatus();
        Log.i(TAG, "SetupActivity.onResume");
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        super.onDestroy();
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

    // --- The folder picker ----------------------------------------------------------------

    /** Authorization first, picker second: the order the player needs it in. */
    private void requestFolder(boolean generals) {
        if (!StorageAccess.hasAccess(this)) {
            Log.i(TAG, "SELECTED_GAME_STORAGE: asking for access before the picker");
            host.showPermissionExplanation(getString(R.string.setup_permission_explanation), () -> {
                pendingPick = true;
                pendingGenerals = generals;
                StorageAccess.request(this);
            });
            return;
        }
        openPicker(generals);
    }

    private void openPicker(boolean generals) {
        startActivityForResult(new Intent(this, GameFolderPickerActivity.class),
                generals ? REQUEST_PICK_GENERALS : REQUEST_PICK_FOLDER);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_PICK_FOLDER && requestCode != REQUEST_PICK_GENERALS) {
            return;
        }
        if (resultCode != RESULT_OK || data == null) {
            refreshStatus();
            return;
        }
        String path = data.getStringExtra(GameFolderPickerActivity.EXTRA_SELECTED_PATH);
        if (path == null || path.isEmpty()) {
            refreshStatus();
            return;
        }
        File folder = new File(path);
        boolean generals = requestCode == REQUEST_PICK_GENERALS;
        if (generals) {
            if (!GameFolderValidator.isGeneralsFolder(folder)) {
                showProblem(getString(R.string.setup_generals_not_valid,
                        GameFolderValidator.BASE_GAME_ARCHIVE));
                refreshStatus();
                return;
            }
            GameFolderStore.rememberGenerals(this, folder);
            Log.i(TAG, "SELECTED_GAME_STORAGE: base game " + path);
        } else {
            GameFolderStore.remember(this, folder);
            Log.i(TAG, "SELECTED_GAME_STORAGE: Zero Hour " + path);
        }
        refreshStatus();
        GameFolderValidator.Verdict verdict = GameFolderStore.validation(this);
        if (!verdict.isLaunchable() && !generals) {
            showProblem(GameBootstrap.messageFor(verdict, folder));
        }
    }

    // --- The transition to the game -------------------------------------------------------

    private void launchGame() {
        if (launchInFlight) {
            Log.i(TAG, "a launch is already in flight: not starting the game again");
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
            launchInFlight = false;
            GameLaunchGate.cancelLaunch();
            Log.e(TAG, "could not start the game", e);
            showProblem("Could not start the game: " + e.getMessage());
            refreshStatus();
        }
    }

    /** Forgets the selected folder.  Nothing on disk is deleted: the player's installation is theirs. */
    private void clearFolder() {
        GameFolderStore.clear(this);
        refreshStatus();
    }

    // --- State ----------------------------------------------------------------------------

    /** Reads the stored folder and the grant, and publishes what they say. */
    private void refreshStatus() {
        if (launchInFlight) {
            return;
        }
        boolean access = StorageAccess.hasAccess(this);
        File game = GameFolderStore.gamePath(this);
        File generals = GameFolderStore.generalsPath(this);

        if (game == null) {
            folderName = null;
            enginePath = null;
            canLaunch = false;
            canClear = false;
            canPickGenerals = false;
            String pathProblem = GameFolderStore.gamePathProblem(this);
            if (pathProblem != null) {
                status = LauncherStatus.INVALID;
                headline = "The game folder cannot be accessed.";
                detail = pathProblem;
                canClear = true;
                Log.e(TAG, "SELECTED_GAME_STORAGE: " + pathProblem);
            } else if (!access) {
                status = LauncherStatus.PERMISSION_LOST;
                headline = getString(R.string.setup_status_permission_required);
                detail = getString(R.string.setup_detail_permission_required);
            } else {
                status = LauncherStatus.NO_FOLDER;
                headline = getString(R.string.setup_status_no_folder);
                detail = getString(R.string.setup_detail_no_folder);
            }
            publish();
            return;
        }

        folderName = game.getName();
        if (!access) {
            status = LauncherStatus.PERMISSION_LOST;
            enginePath = null;
            headline = getString(R.string.setup_status_permission_revoked);
            detail = getString(R.string.setup_detail_permission_revoked);
            canLaunch = false;
            canClear = true;
            canPickGenerals = false;
            publish();
            return;
        }

        File art = Environment.getExternalStorageDirectory() != null
                ? AppStorage.artDir(Environment.getExternalStorageDirectory()) : null;
        GameFolderValidator.Report report = GameFolderValidator.inspect(game, generals, art);
        applyReport(report);
        GameFolderValidator.Verdict verdict = report.verdict;
        Log.i(TAG, "GAME_FOLDER_VALIDATION: " + game.getAbsolutePath() + " -> " + verdict.result
                + " zeroHour=" + (report.zeroHour != null && report.zeroHour.ok())
                + " generals=" + (report.generals != null && report.generals.ok()));
        switch (verdict.result) {
            case OK:
                status = LauncherStatus.READY;
                enginePath = game.getAbsolutePath();
                headline = getString(R.string.setup_status_ready, folderName);
                detail = getString(R.string.setup_detail_staging, enginePath);
                canLaunch = true;
                canClear = true;
                canPickGenerals = false;
                break;
            case NO_BASE_GAME:
                // Original Generals companions are optional at this stage: Zero Hour can start,
                // with a visible warning and the separate Generals picker still offered.
                status = LauncherStatus.READY;
                enginePath = game.getAbsolutePath();
                headline = getString(R.string.setup_status_ready, folderName);
                detail = getString(R.string.setup_detail_staging, enginePath)
                        + "\n\n" + getString(R.string.setup_detail_no_base_game)
                        + separateGeneralsNote(generals);
                canLaunch = true;
                canClear = true;
                canPickGenerals = true;
                break;
            case NO_ZERO_HOUR:
            case NOT_A_FOLDER:
            default:
                status = LauncherStatus.INVALID;
                enginePath = null;
                headline = getString(R.string.setup_status_invalid, folderName);
                detail = GameBootstrap.messageFor(verdict, game);
                canLaunch = false;
                canClear = true;
                canPickGenerals = false;
                break;
        }
        publish();
    }

    /** Publishes the three independent states the launcher shows, from the validator's report. */
    private void applyReport(GameFolderValidator.Report report) {
        if (report == null) {
            zeroHourLabel = null;
            generalsLabel = null;
            artLabel = null;
            return;
        }
        zeroHourLabel = getString(R.string.setup_data_zero_hour);
        zeroHourOk = report.zeroHour != null && report.zeroHour.ok();
        zeroHourDetail = zeroHourOk
                ? GameDataRequirements.ZERO_HOUR_ARCHIVE + " is present."
                : (report.zeroHour != null ? report.zeroHour.detail : "Zero Hour was not inspected.");

        generalsLabel = getString(R.string.setup_data_base_game);
        generalsOk = report.generals != null && report.generals.ok();
        generalsDetail = generalsOk
                ? GameDataRequirements.BASE_GAME_ARCHIVE + " contains "
                        + GameDataRequirements.BASE_GAME_WATER + " and "
                        + GameDataRequirements.BASE_GAME_TERRAIN + " is present."
                : (report.generals != null ? report.generals.detail
                        : "The original Generals folder was not inspected.");

        artLabel = getString(R.string.setup_data_art);
        artOk = report.art != null && report.art.installed();
        artDetail = report.art != null ? report.art.detail : "Not inspected.";
        if (report.art != null && !report.art.missing.isEmpty()) {
            artDetail += " Missing: " + String.join(", ", report.art.missing);
        }
    }

    /** What to add when Zero Hour is there but the base game it needs is not. */
    private String separateGeneralsNote(File generals) {
        if (generals == null) {
            return "";
        }
        return "\n\n" + getString(R.string.setup_generals_copied_but_incomplete,
                generals.getName(), GameFolderValidator.BASE_GAME_ARCHIVE);
    }

    /** Publishes the current state to the Compose tree. */
    private void publish() {
        if (destroyed) {
            return;
        }
        host.render(status, headline, detail, folderName, enginePath,
                false, 0, 0, canLaunch, canClear, canPickGenerals,
                zeroHourLabel, zeroHourDetail, zeroHourOk,
                generalsLabel, generalsDetail, generalsOk,
                artLabel, artDetail, artOk, logsAvailable);
    }

    private void showProblem(String message) {
        host.showError(message);
    }

    // --- LauncherHost.Callbacks -----------------------------------------------------------

    @Override
    public void onSelectFolder() {
        requestFolder(false);
    }

    @Override
    public void onSelectGeneralsFolder() {
        requestFolder(true);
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

    @Override
    public void onShowLogs() {
        LogFiles.launcher(getExternalFilesDir(null), "LOGS: viewer requested from the launcher");
        startActivity(new Intent(this, LogViewerActivity.class));
    }
}
