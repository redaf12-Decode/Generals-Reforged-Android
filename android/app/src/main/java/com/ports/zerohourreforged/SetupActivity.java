/*
 * SetupActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.Bundle;
import android.os.SystemClock;
import android.util.Log;
import android.widget.Toast;

import androidx.activity.ComponentActivity;
import androidx.core.content.FileProvider;

import java.io.File;
import java.io.IOException;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;

import com.ports.zerohourreforged.ui.LauncherHost;
import com.ports.zerohourreforged.ui.screens.launcher.LauncherStatus;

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
    private static final int REQUEST_GRAPHICS_PROBE = 0x5a03;

    /** A storage failure the game activity found while preparing to start the engine. */
    public static final String EXTRA_STORAGE_FAILURE =
            "com.ports.zerohourreforged.storage_failure";

    private LauncherHost host;

    /** The backend whose probe is running, so its report is filed under the right name. */
    private String probeBackend = GraphicsBackendValue.VULKAN;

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

    /**
     * The journal attempt already reported, so returning to the launcher does not repeat the
     * dialog.  Only an outcome that was actually reported is remembered: a start that is still in
     * progress has to be judged again when the launcher comes back.
     */
    private String shownJournalKey = "";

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
        host.refreshGraphics();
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
        if (requestCode == REQUEST_GRAPHICS_PROBE) {
            finishGraphicsProbe();
            return;
        }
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
     * Turns the journal of the last launch attempt into a launcher error, or into nothing.
     *
     * <p>The game and the launcher are different processes, so a crash in the game cannot throw
     * into this Activity.  The journal is the only reliable evidence for a process that was killed
     * before it could write a crash report.
     *
     * <p>Only the attempt the launcher actually started is judged ({@link GameRunJournal#session}),
     * and a start-up failure is reported only when the evidence says the engine never got going.
     * A session that reached {@code ENGINE_READY} or presented a frame is a game that ran: its
     * missing final record (a force-stop, a killed process) is reported as unknown, never as a
     * failed start.
     */
    private void reportUnfinishedStart() {
        File external = getExternalFilesDir(null);
        GameRunJournal.Session session = GameRunJournal.session(external);
        if (session == null || session.last == null) {
            return;
        }
        // A start the launcher itself could not make (validation, startActivity) is already on
        // screen: its records are this process's, not a game process's.
        if (session.gamePid == android.os.Process.myPid()) {
            return;
        }
        String key = session.key();
        if (key.equals(shownJournalKey) || session.last.ageMillis() > 10 * 60 * 1000L) {
            return;
        }
        boolean alive = isGameProcessAlive(session.gamePid);
        GameRunJournal.Outcome outcome = session.outcome(alive);
        switch (outcome) {
            case FAILED: {
                GameRunJournal.Run failure = session.failure != null ? session.failure : session.last;
                shownJournalKey = key;
                Log.e(TAG, "GAME_START_FAILED: " + failure.state + " " + failure.detail);
                showProblem(getString(R.string.setup_error_game_start_failed, explainRun(failure)));
                break;
            }
            case ENDED_BEFORE_ENGINE:
                shownJournalKey = key;
                Log.e(TAG, "GAME_START_INCOMPLETE: " + session.last.state + " " + session.last.detail);
                showProblem(getString(R.string.setup_error_game_process_ended, explainRun(session.last)));
                break;
            case ENDED_BEFORE_LOOP:
                shownJournalKey = key;
                Log.e(TAG, "GAME_START_INCOMPLETE: " + session.last.state + " " + session.last.detail);
                showProblem(getString(R.string.setup_error_game_main_loop_ended, explainRun(session.last)));
                break;
            case UNKNOWN:
                // The engine ran and the process is gone with no final record: a force-stop, a
                // kill, process death.  Not a failed start, so no dialog; the reason is in the log.
                shownJournalKey = key;
                Log.w(TAG, "GAME_PROCESS_ENDED_UNKNOWN: the engine had run; last="
                        + session.last.state + " " + session.last.detail);
                break;
            case SUCCEEDED:
                shownJournalKey = key;
                Log.i(TAG, "GAME_SESSION_ENDED: " + session.last.state + " " + session.last.detail);
                break;
            case RUNNING:
            case STILL_STARTING:
            case NOTHING:
            default:
                // Still starting or still playing.  Not remembered: the next resume must judge it
                // again, once there is something new to judge.
                Log.i(TAG, "GAME_SESSION_ACTIVE: " + session.last.state + " " + session.last.detail);
                break;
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
     * running the game, or still starting it, is never killed.
     */
    private boolean reclaimStaleGameProcess() {
        GameRunJournal.Session session = GameRunJournal.session(getExternalFilesDir(null));
        int pid = session != null ? session.gamePid : 0;
        if (pid <= 0 || pid == android.os.Process.myPid() || !isGameProcessAlive(pid)) {
            return true;
        }
        GameRunJournal.Outcome outcome = session.outcome(true);
        if (outcome == GameRunJournal.Outcome.RUNNING
                || outcome == GameRunJournal.Outcome.STILL_STARTING) {
            Log.i(TAG, "a game process is still alive at stage "
                    + (session.last != null ? session.last.state : "unknown")
                    + "; refusing to start another");
            showProblem(getString(R.string.setup_error_game_running));
            return false;
        }
        Log.i(TAG, "reclaiming stale :game process pid=" + pid + " outcome=" + outcome);
        try {
            android.os.Process.killProcess(pid);
            return true;
        } catch (RuntimeException e) {
            Log.w(TAG, "could not reclaim pid=" + pid, e);
            showProblem(getString(R.string.setup_error_reclaim_failed));
            return false;
        }
    }

    private void journal(String state, String detail) {
        journal("", state, detail);
    }

    private void journal(String runId, String state, String detail) {
        try {
            GameRunJournal.record(getExternalFilesDir(null), state,
                    android.os.Process.myPid(), runId, detail);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not record " + state, e);
        }
    }

    private void launchGame() {
        if (launchInFlight) {
            Log.i(TAG, "a launch is already in flight: not starting the game again");
            return;
        }
        if (!EngineLibraries.available(this)) {
            // A lightweight test build, or an installation whose engine library is gone: there is
            // no native code to start, so say why here rather than let the game process die.
            Log.e(TAG, "ENGINE_LIBRARY: " + EngineLibraries.ENGINE_LIBRARY + " is not in this APK; "
                    + "not starting the game");
            journal(GameRunJournal.FAILED, "engine library absent from the APK");
            showProblem(getString(BuildConfig.TEST_BUILD
                    ? R.string.test_build_engine_missing
                    : R.string.setup_error_engine_missing));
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
            // The run id ties every record the game process writes to this press of Play, and the
            // monotonic launch time lets the game report each stage as a duration since it.  Both
            // are recorded here first, so the journal names the attempt even if the activity never
            // starts.
            final String runId = GameRunJournal.newRunId();
            final long launchNanos = SystemClock.elapsedRealtimeNanos();
            journal(runId, GameRunJournal.LAUNCH_REQUESTED,
                    "root=" + prepared.gameRoot.getAbsolutePath() + " launch_ns=" + launchNanos);
            Intent intent = new Intent(this, NativeActivity.class);
            intent.putExtra(GameRunJournal.EXTRA_RUN_ID, runId);
            intent.putExtra(GameRunJournal.EXTRA_LAUNCH_NANOS, launchNanos);
            startActivity(intent);
            Log.i(TAG, "started the game at " + prepared.gameRoot.getAbsolutePath() + " run=" + runId);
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
        // Verifying the art reads every archive, so the answer is cached in the app's own storage
        // and only recomputed when a file's size or modification time changes.  This runs on the UI
        // thread: without the cache, a refresh with the fork's art installed froze the launcher.
        File appStorage = getExternalFilesDir(null);
        File artCache = appStorage != null ? AppStorage.artVerifyCache(appStorage) : null;
        GameFolderValidator.Report report = GameFolderValidator.inspect(game, generals, art, artCache);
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
                detail = getString(R.string.setup_detail_source, enginePath);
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
                detail = getString(R.string.setup_detail_source, enginePath)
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
        return "\n\n" + getString(R.string.setup_generals_folder_missing_archive,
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
                artLabel, artDetail, artOk, logsAvailable, isTestBuildWithoutEngine());
    }

    private void showProblem(String message) {
        host.showError(message);
    }

    /**
     * A test build whose APK has no engine library: the launcher is fully usable, the game is not.
     *
     * <p>Both halves are required. {@link BuildConfig#TEST_BUILD} alone would also be true of a test
     * build that did get the libraries, and a missing library alone can be a damaged installation -
     * which deserves the reinstall message, not "this is a test build".
     */
    private boolean isTestBuildWithoutEngine() {
        return BuildConfig.TEST_BUILD && !EngineLibraries.available(this);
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

    /**
     * The backend changed.  The store is already written by the host; a running game keeps the
     * device it made, so the change is for the next launch and the section says so.
     */
    @Override
    public void onGraphicsBackendChange(String backend) {
        Log.i(TAG, "GRAPHICS: backend saved as " + backend + " for the next launch");
    }

    /**
     * Runs one backend's real test in its own SDLActivity and returns.  A separate activity rather
     * than a native call here: the probe needs SDL's surface and SDL_main's thread, which only an
     * SDLActivity has, and it must run without a validated game folder.
     */
    @Override
    public void onTestGraphics(String backend) {
        probeBackend = GraphicsBackendValue.normalise(backend);
        final String compiled = GraphicsSettings.compiledBackend();
        if (!GraphicsBackendValue.supports(compiled, probeBackend)) {
            // Reject before starting an SDLActivity: a Vulkan APK cannot host a GLES probe, and a
            // GLES APK cannot host a Vulkan one.  The report says which capability is missing.
            Log.w(TAG, "GRAPHICS: " + probeBackend + " is not in this APK; compiled=" + compiled);
            host.finishGraphicsTest(probeBackend,
                    GraphicsBackendValue.unsupportedReport(compiled, probeBackend));
            return;
        }
        if (!EngineLibraries.available(this)) {
            // The probe is SDL_main inside libgenerals.so, so it needs the same library the game
            // does; a test build has neither.
            Log.i(TAG, "GRAPHICS: no engine library in this APK; not running the "
                    + probeBackend + " test");
            host.finishGraphicsTest(probeBackend,
                    "SKIPPED\nbackend: " + probeBackend
                            + "\nreason: this build has no game engine libraries");
            return;
        }
        Log.i(TAG, "GRAPHICS: testing " + probeBackend);
        try {
            Intent intent = new Intent(this, GraphicsProbeActivity.class);
            intent.putExtra(GraphicsProbeActivity.EXTRA_BACKEND, probeBackend);
            startActivityForResult(intent, REQUEST_GRAPHICS_PROBE);
        } catch (RuntimeException e) {
            Log.e(TAG, "GRAPHICS: could not start the " + probeBackend + " test", e);
            host.finishGraphicsTest(probeBackend,
                    "FAIL\nbackend: " + probeBackend + "\nstage: launch\nerror: "
                            + e.getClass().getSimpleName() + ": " + e.getMessage());
        }
    }

    /** Reads the report the probe wrote and shows it; a missing report is a failure, not a pass. */
    private void finishGraphicsProbe() {
        String report = "";
        String appStorage = GameBootstrap.appStoragePath(this);
        if (appStorage != null && !appStorage.isEmpty()) {
            java.io.File file = new java.io.File(new java.io.File(appStorage, AppStorage.CONFIG_DIR),
                    "graphics-probe-" + probeBackend + ".txt");
            try {
                byte[] bytes = java.nio.file.Files.readAllBytes(file.toPath());
                report = new String(bytes, java.nio.charset.StandardCharsets.UTF_8);
            } catch (java.io.IOException e) {
                Log.w(TAG, "GRAPHICS: no report at " + file, e);
            }
        }
        if (report.isEmpty()) {
            report = "FAIL\nbackend: " + probeBackend
                    + "\nstage: report\nerror: the test wrote no report (it may have crashed or timed out)";
        }
        Log.i(TAG, "GRAPHICS: " + probeBackend + " test finished: "
                + report.substring(0, Math.min(24, report.length())));
        host.finishGraphicsTest(probeBackend, report);
    }

    @Override
    public void onShowRequirements() {
        startActivity(new Intent(this, CompatibilityActivity.class));
    }

    @Override
    public void onShareDiagnostics() {
        LogFiles.launcher(getExternalFilesDir(null), "LOGS: diagnostics export requested");
        final File zip = new File(getCacheDir(), "generals-diagnostics.zip");
        new Thread(() -> {
            String failure = null;
            Uri shared = null;
            try {
                List<LogFiles.Source> sources =
                        LogFiles.sources(getFilesDir(), getExternalFilesDir(null));
                LogFiles.zipAll(zip, sources, "diagnostics.txt", diagnosticsReport(sources));
                shared = FileProvider.getUriForFile(this,
                        getPackageName() + ".fileprovider", zip);
            } catch (IOException | IllegalArgumentException e) {
                Log.e(TAG, "LOGS: diagnostics export failed", e);
                failure = getString(R.string.logs_zip_failed, String.valueOf(e.getMessage()));
            }
            final String error = failure;
            final Uri uri = shared;
            runOnUiThread(() -> {
                if (uri == null) {
                    host.showError(error != null ? error
                            : getString(R.string.logs_zip_failed, "unknown error"));
                    return;
                }
                Intent send = new Intent(Intent.ACTION_SEND);
                send.setType("application/zip");
                send.putExtra(Intent.EXTRA_STREAM, uri);
                send.setClipData(ClipData.newRawUri("generals-diagnostics.zip", uri));
                send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                startActivity(Intent.createChooser(send, getString(R.string.logs_share_chooser)));
            });
        }, "diagnostics-export").start();
    }

    @Override
    public void onClearDiagnostics() {
        LogFiles.clear(getFilesDir(), getExternalFilesDir(null));
        LogFiles.launcher(getExternalFilesDir(null), "LOGS: cleared by the player");
        Toast.makeText(this, R.string.logs_cleared, Toast.LENGTH_SHORT).show();
    }

    /**
     * The technical summary that travels inside the ZIP.  It is written to the archive, not shown
     * on a screen: a normal player never needs the build commit or the ABI, and a support report
     * needs all of it next to the logs.
     */
    private String diagnosticsReport(List<LogFiles.Source> sources) {
        String abi = Build.SUPPORTED_ABIS.length > 0 ? Build.SUPPORTED_ABIS[0] : "unknown";
        StringBuilder text = new StringBuilder();
        text.append("Zero Hour Reforged diagnostics\n");
        text.append("==============================\n");
        text.append("generated_at=")
                .append(new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ssZ", Locale.US).format(new Date()))
                .append('\n');
        text.append("app=").append(getString(R.string.app_name)).append('\n');
        text.append("version_name=").append(BuildConfig.VERSION_NAME).append('\n');
        text.append("version_code=").append(BuildConfig.VERSION_CODE).append('\n');
        text.append("build_commit=").append(BuildConfig.SOURCE_COMMIT).append('\n');
        text.append("android_release=").append(Build.VERSION.RELEASE).append('\n');
        text.append("android_sdk=").append(Build.VERSION.SDK_INT).append('\n');
        text.append("device=").append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append('\n');
        text.append("abi=").append(abi).append('\n');
        text.append("renderer_compiled=").append(GraphicsSettings.compiledBackend()).append('\n');
        text.append("renderer_selected=").append(GraphicsSettings.backend(this)).append('\n');
        text.append("renderer_resolution=").append(GraphicsSettings.resolution(this)).append('\n');
        text.append('\n');
        text.append("log_files:\n");
        for (LogFiles.Source source : sources) {
            text.append("- ").append(source.fileName).append(": ")
                    .append(source.exists() ? source.size() + " bytes" : "missing")
                    .append('\n');
        }
        return text.toString();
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
