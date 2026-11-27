/*
 * SetupActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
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

    /** The journal record already shown, so returning to the launcher does not repeat the dialog. */
    private long shownJournalTimestamp;

    private volatile boolean destroyed;

    // --- Lifecycle ------------------------------------------------------------------------

    @Override
    protected void attachBaseContext(Context newBase) {
        super.attachBaseContext(AppLanguage.wrap(newBase));
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i(TAG, "SetupActivity.onCreate: savedState=" + (savedInstanceState != null)
                + " commit=" + BuildConfig.SOURCE_COMMIT);
        host = new LauncherHost(this, this);
        host.install();
        refreshStatus();
        refreshTouchControls();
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
        refreshTouchControls();
        GameLaunchGate.launcherResumed();
        reportUnfinishedStart();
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
            showProblem(localizedVerdict(verdict, folder));
        }
    }

    // --- The transition to the game -------------------------------------------------------

    /**
     * Turns a journal record left by the :game process into a launcher error.
     *
     * <p>The game and the launcher are different processes, so a crash in the game cannot throw
     * into this Activity.  The journal is the only reliable evidence for a process that was killed
     * before it could write a crash report.  A record that stopped before RUNNING, or a FAILED
     * record, is reported once; it is never treated as a running game.
     */
    private void reportUnfinishedStart() {
        File external = getExternalFilesDir(null);
        GameRunJournal.Run run = GameRunJournal.last(external);
        if (run == null || run.timestamp == shownJournalTimestamp
                || run.pid == android.os.Process.myPid()
                || run.ageMillis() > 10 * 60 * 1000L) {
            return;
        }
        boolean alive = isGameProcessAlive(run.pid);
        if (run.isStartupFailure()) {
            shownJournalTimestamp = run.timestamp;
            Log.e(TAG, "GAME_START_FAILED: " + run.state + " " + run.detail);
            showProblem(getString(R.string.setup_error_game_start_failed, explainRun(run)));
        } else if (run.isIncompleteStartup() && !alive) {
            shownJournalTimestamp = run.timestamp;
            Log.e(TAG, "GAME_START_INCOMPLETE: " + run.state + " " + run.detail);
            showProblem(getString(R.string.setup_error_game_process_ended, explainRun(run)));
        } else if (run.isRunning() && !alive) {
            shownJournalTimestamp = run.timestamp;
            Log.e(TAG, "GAME_PROCESS_ENDED: " + run.detail);
            showProblem(getString(R.string.setup_error_game_main_loop_ended, explainRun(run)));
        }
    }

    private String explainRun(GameRunJournal.Run run) {
        String stage = run.state;
        String detail = run.detail == null ? "" : run.detail.trim();
        if (detail.length() > 600) {
            detail = detail.substring(0, 600) + "...";
        }
        return getString(R.string.setup_error_last_stage, stage)
                + (detail.isEmpty() ? "" : "\n" + detail)
                + "\n\n" + getString(R.string.setup_error_launcher_log);
    }

    /**
     * Whether {@code pid} still belongs to this app.  PIDs are reused, so checking the package
     * name in /proc is the guard against killing an unrelated process.
     */
    private boolean isGameProcessAlive(int pid) {
        if (pid <= 0) {
            return false;
        }
        try {
            File cmdline = new File("/proc/" + pid + "/cmdline");
            if (!cmdline.isFile()) {
                return false;
            }
            StringBuilder text = new StringBuilder();
            try (java.io.BufferedReader reader = new java.io.BufferedReader(
                    new java.io.FileReader(cmdline))) {
                int c;
                while ((c = reader.read()) >= 0) {
                    text.append(c == 0 ? ' ' : (char) c);
                }
            }
            String command = text.toString().trim();
            // Only the game process is reclaimable.  The launcher itself has the bare package
            // name; killing that would close the UI.
            return command.equals(getPackageName() + ":game")
                    || command.startsWith(getPackageName() + ":game");
        } catch (RuntimeException | java.io.IOException e) {
            return false;
        }
    }

    /**
     * Reclaims the old :game process before a new deliberate launch.  A failed start leaves the
     * process alive so Android does not consider its Activity launch incomplete and restart it;
     * the next explicit launch is the safe place to end that process.  A process that is still
     * running the game is never killed.
     */
    private boolean reclaimStaleGameProcess() {
        GameRunJournal.Run run = GameRunJournal.last(getExternalFilesDir(null));
        if (run == null || !isGameProcessAlive(run.pid)) {
            return true;
        }
        if (run.isRunning() || run.isIncompleteStartup()) {
            Log.i(TAG, "a game process is still alive at stage " + run.state
                    + "; refusing to start another");
            showProblem(getString(R.string.setup_error_game_running));
            return false;
        }
        Log.i(TAG, "reclaiming stale :game process pid=" + run.pid + " stage=" + run.state);
        try {
            android.os.Process.killProcess(run.pid);
            return true;
        } catch (RuntimeException e) {
            Log.w(TAG, "could not reclaim pid=" + run.pid, e);
            showProblem(getString(R.string.setup_error_reclaim_failed));
            return false;
        }
    }

    private void journal(String state, String detail) {
        try {
            GameRunJournal.record(getExternalFilesDir(null), state,
                    android.os.Process.myPid(), detail);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not record " + state, e);
        }
    }

    private void launchGame() {
        if (launchInFlight) {
            Log.i(TAG, "a launch is already in flight: not starting the game again");
            return;
        }
        if (!GameFolderStore.isReady(this)) {
            refreshStatus();
            return;
        }
        if (!reclaimStaleGameProcess()) {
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
            journal(GameRunJournal.FAILED, "launcher prepare: " + prepared.failure);
            Log.e(TAG, "storage is not ready to launch: " + prepared.failure);
            showProblem(prepared.failure);
            refreshStatus();
            return;
        }
        try {
            journal(GameRunJournal.LAUNCH_REQUESTED, "root=" + prepared.gameRoot.getAbsolutePath());
            startActivity(new Intent(this, NativeActivity.class));
            Log.i(TAG, "started the game at " + prepared.gameRoot.getAbsolutePath());
        } catch (RuntimeException e) {
            launchInFlight = false;
            GameLaunchGate.cancelLaunch();
            journal(GameRunJournal.FAILED, "launcher startActivity: " + e.getClass().getName()
                    + ": " + e.getMessage());
            Log.e(TAG, "could not start the game", e);
            showProblem(getString(R.string.setup_error_start_game, e.getMessage()));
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
            int pathProblemResource = GameFolderStore.gamePathProblemResource(this);
            if (pathProblemResource != 0) {
                File resolved = GameFolderStore.gamePath(this);
                String pathProblem = getString(pathProblemResource,
                        resolved != null ? resolved.getAbsolutePath() : "");
                status = LauncherStatus.INVALID;
                headline = getString(R.string.setup_error_folder_inaccessible);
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
                detail = localizedVerdict(verdict, game);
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
        zeroHourDetail = localizedCheck(report.zeroHour, true);

        generalsLabel = getString(R.string.setup_data_base_game);
        generalsOk = report.generals != null && report.generals.ok();
        generalsDetail = generalsOk
                ? getString(R.string.setup_data_contains,
                        GameDataRequirements.BASE_GAME_ARCHIVE,
                        GameDataRequirements.BASE_GAME_WATER,
                        GameDataRequirements.BASE_GAME_TERRAIN)
                : localizedCheck(report.generals, false);

        artLabel = getString(R.string.setup_data_art);
        artOk = report.art != null && report.art.installed();
        artDetail = localizedArt(report.art);
    }

    /** The localized result of one data check, including the folder it inspected. */
    private String localizedCheck(GameDataRequirements.Check check, boolean zeroHour) {
        if (check == null) {
            return getString(zeroHour ? R.string.setup_error_zero_hour_not_inspected
                    : R.string.setup_error_generals_not_inspected);
        }
        switch (check.state) {
            case OK:
                return getString(R.string.setup_data_present, check.archive);
            case MISSING:
                return check.folderPath != null
                        ? getString(R.string.setup_data_missing_from, check.archive, check.folderPath)
                        : getString(R.string.setup_data_missing_generic, check.archive);
            case UNREADABLE:
                return check.folderPath != null
                        ? getString(R.string.setup_data_cannot_enumerate, check.folderPath)
                        : getString(R.string.setup_data_not_readable);
            case INVALID:
            default:
                return check.folderPath != null
                        ? getString(R.string.setup_data_invalid_file, check.archive, check.folderPath)
                        : getString(R.string.setup_data_invalid_generic, check.archive);
        }
    }

    /** The localized Reforged art state, with the manifest names that are missing or damaged. */
    private String localizedArt(ReforgedArt.Report art) {
        if (art == null) {
            return getString(R.string.setup_data_not_inspected);
        }
        String detail;
        switch (art.state) {
            case VERIFIED:
                detail = getString(R.string.setup_data_art_verified, art.expected);
                break;
            case PARTIAL:
                detail = getString(R.string.setup_data_art_partial, art.missing.size(), art.expected);
                break;
            case INSTALLED:
                detail = getString(R.string.setup_data_art_installed, art.archives);
                break;
            case NOT_INSTALLED:
            default:
                detail = getString(R.string.setup_data_art_not_installed);
                break;
        }
        if (!art.missing.isEmpty()) {
            detail += "\n" + getString(R.string.setup_data_art_missing,
                    String.join(", ", art.missing));
        }
        return detail;
    }

    /** The words for a folder verdict, in the launcher's current language. */
    private String localizedVerdict(GameFolderValidator.Verdict verdict, File folder) {
        String path = folder != null ? folder.getAbsolutePath() : "";
        GameFolderValidator.Result result = verdict != null
                ? verdict.result : GameFolderValidator.Result.NOT_A_FOLDER;
        switch (result) {
            case NO_ZERO_HOUR:
                return getString(R.string.setup_error_no_zero_hour,
                        GameFolderValidator.ZERO_HOUR_ARCHIVE, path);
            case NO_BASE_GAME:
                return getString(R.string.setup_error_no_base_game,
                        GameFolderValidator.BASE_GAME_ARCHIVE,
                        GameDataRequirements.BASE_GAME_TERRAIN);
            case NOT_A_FOLDER:
                return getString(R.string.setup_error_not_folder, path);
            case OK:
            default:
                return "";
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

    // --- Touch controls -------------------------------------------------------------------

    /**
     * The game the touch preferences belong to. This launcher starts Zero Hour; the separately
     * chosen base game is data that Zero Hour reads, not a second game with a layout of its own.
     * The key is still passed around, because the toolbox stores its settings per game and a
     * second game, if one is ever added here, must not inherit this one's placement.
     */
    static String getSelectedGame(Context context) {
        return "zh";
    }

    /**
     * Reads both touch switches from the stores the game itself reads, and shows them.
     *
     * <p>Read rather than remembered: the in-game toolbox can change them while a match runs, and
     * the launcher is the second opinion on what they are. A store that cannot be read leaves the
     * switches as they were - the launcher must still open.
     */
    private void refreshTouchControls() {
        if (destroyed || host == null) {
            return;
        }
        try {
            TouchControlConfig config = TouchControlConfig.load(this);
            ToolboxConfig toolbox = ToolboxConfig.load(this, getSelectedGame(this));
            boolean debugAvailable = GameFolderStore.gamePath(this) != null;
            host.renderTouchControls(config.enabled, toolbox.enabled,
                    debugAvailable && TouchDebugMarker.isEnabled(this), debugAvailable);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not read the touch preferences", e);
        }
    }

    @Override
    public void onTouchButtonsChange(boolean enabled) {
        try {
            TouchControlConfig config = TouchControlConfig.load(this);
            config.enabled = enabled;
            config.save(this);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not save the shortcut-button switch", e);
        }
        refreshTouchControls();
    }

    @Override
    public void onToolboxChange(boolean enabled) {
        String game = getSelectedGame(this);
        try {
            ToolboxConfig.migrate(this, game);
            ToolboxConfig config = ToolboxConfig.load(this, game);
            config.enabled = enabled;
            config.save(this, game);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not save the toolbox switch", e);
        }
        refreshTouchControls();
    }

    @Override
    public void onOpenTouchEditor() {
        startActivity(new Intent(this, TouchControlsActivity.class));
    }

    /**
     * Writes or removes the marker file the native gesture layer reads for its diagnostics. The
     * switch is re-read afterwards, so a folder that could not be written leaves it showing what
     * the engine will really see.
     */
    @Override
    public void onTouchDebugChange(boolean enabled) {
        if (!TouchDebugMarker.setEnabled(this, enabled)) {
            Log.w(TAG, "could not " + (enabled ? "create " : "delete ") + TouchDebugMarker.FILE_NAME);
        }
        refreshTouchControls();
    }

    /**
     * Throws the touch layout away and puts the default one back. The toolbox settings go with it:
     * its default-layout snapshot would otherwise restore the very layout the player just cleared.
     * Both stores are then re-read, so the switches show what the game will actually do.
     */
    @Override
    public void onResetTouchLayout() {
        try {
            TouchControlConfig.reset(this);
            ToolboxConfig.reset(this, getSelectedGame(this));
        } catch (RuntimeException e) {
            Log.e(TAG, "could not reset the touch layout", e);
        }
        refreshTouchControls();
    }
}
