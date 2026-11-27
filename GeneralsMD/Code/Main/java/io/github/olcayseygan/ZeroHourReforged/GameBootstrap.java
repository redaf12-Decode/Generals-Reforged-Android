/*
 * GameBootstrap for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
import android.os.Environment;
import android.util.Log;

import java.io.File;

/**
 * Everything that has to be true before the engine starts, in one place.
 *
 * <p>The order matters and is the point of this class: shared storage must be authorized, the
 * selected game folder must exist and be complete (the engine is rooted at it and reads it
 * directly), the application's own external directories must be creatable, and the user-data
 * directory under {@code /storage/emulated/0/zerohourReforged} must be writable (the engine writes
 * saves, replays, logs and its settings there).  Any of those failing is reported as the exact
 * path, so the launcher can show the player what to fix.
 *
 * <p>Nothing is copied: the game installation stays where the player installed it.  The APK's own
 * overlay is extracted by the native start-up into {@link #appStoragePath(Context)}, which is
 * application storage, not the installation.
 *
 * <p>The native start-up repeats the checks and is the authority; this is the last look the
 * application takes, with a message the player can read.
 */
public final class GameBootstrap {

    private static final String TAG = "GeneralsAndroid";

    private GameBootstrap() {
    }

    /** What was prepared, and what stopped it. */
    public static final class Result {
        public final boolean ok;
        /** The exact failing path and the reason, when {@code ok} is false. */
        public final String failure;
        /** The folder the engine is rooted at: the player's own installation. */
        public final File gameRoot;
        /** A separately chosen base game, or null when it is beside Zero Hour. */
        public final File generalsRoot;
        /** The application's own external files directory. */
        public final File appStorage;
        /** The engine's user-data directory ({@code .../zerohourreforged}). */
        public final File userData;
        /** The three independent validation states, when the folder was inspected. */
        public final GameFolderValidator.Report report;

        Result(boolean ok, String failure, File gameRoot, File generalsRoot, File appStorage, File userData,
               GameFolderValidator.Report report) {
            this.ok = ok;
            this.failure = failure;
            this.gameRoot = gameRoot;
            this.generalsRoot = generalsRoot;
            this.appStorage = appStorage;
            this.userData = userData;
            this.report = report;
        }
    }

    /**
     * Prepares the selected installation, the application directories and the user-data directory
     * for this launch.  Idempotent: on a later launch it creates nothing.
     */
    public static Result prepare(Context context) {
        File gameRoot = GameFolderStore.gamePath(context);
        File generalsRoot = GameFolderStore.generalsPath(context);

        if (!StorageAccess.hasAccess(context)) {
            String failure = context.getString(R.string.setup_bootstrap_no_storage_access);
            Log.e(TAG, "SELECTED_GAME_STORAGE: " + failure);
            return new Result(false, failure, gameRoot, generalsRoot, null, null, null);
        }

        File shared = Environment.getExternalStorageDirectory();
        if (shared == null) {
            String failure = context.getString(R.string.setup_bootstrap_no_shared_storage);
            Log.e(TAG, "USER_DATA_STORAGE: " + failure);
            return new Result(false, failure, gameRoot, generalsRoot, null, null, null);
        }
        File art = AppStorage.artDir(shared);
        // The launch path asks only whether the art is there: hashing it here read gigabytes
        // between the Play press and the first frame, and a damaged archive is not a launch failure.
        GameFolderValidator.Report report = GameFolderValidator.inspectForLaunch(gameRoot, generalsRoot, art);
        GameFolderValidator.Verdict verdict = report.verdict;
        if (!verdict.isOk()) {
            String failure = messageFor(context, verdict, gameRoot);
            Log.e(TAG, "SELECTED_GAME_STORAGE: " + failure);
            return new Result(false, failure, gameRoot, generalsRoot, null, null, report);
        }
        Log.i(TAG, "SELECTED_GAME_STORAGE: the engine reads " + gameRoot.getAbsolutePath()
                + (generalsRoot != null ? " with the base game at " + generalsRoot.getAbsolutePath() : ""));
        Log.i(TAG, "ZERO_HOUR_CORE: " + report.zeroHour.archive + " OK");
        if (report.generals != null && report.generals.ok()) {
            Log.i(TAG, "BASE_GAME: " + report.generals.archive + " present");
        } else {
            Log.w(TAG, "BASE_GAME: optional original Generals companions absent ("
                    + (report.generals != null ? report.generals.detail : "not inspected") + ")");
        }
        Log.i(TAG, "REFORGED_ART: " + report.art.state + " - " + report.art.detail);

        File appStorage = context.getExternalFilesDir(null);
        if (appStorage == null) {
            String failure = context.getString(R.string.setup_bootstrap_no_app_storage,
                    context.getPackageName());
            Log.e(TAG, "APPLICATION_STORAGE: " + failure);
            return new Result(false, failure, gameRoot, generalsRoot, null, null, report);
        }
        StoragePreflight.Result app = StoragePreflight.prepare(AppStorage.appDirectories(appStorage));
        if (!app.ok) {
            Log.e(TAG, "APPLICATION_STORAGE: " + app.failure);
            return new Result(false,
                    context.getString(R.string.setup_bootstrap_app_storage_failed, app.failure),
                    gameRoot, generalsRoot, appStorage, null, report);
        }
        Log.i(TAG, "APPLICATION_STORAGE: " + appStorage.getAbsolutePath()
                + " (created " + app.created.size() + " director" + (app.created.size() == 1 ? "y" : "ies") + ")");

        UserDataMigration.Result migration = UserDataMigration.migrate(shared);
        if (!migration.ok) {
            Log.e(TAG, "USER_DATA_MIGRATION: " + migration.failure);
            return new Result(false,
                    context.getString(R.string.setup_bootstrap_user_data_failed, migration.failure),
                    gameRoot, generalsRoot, appStorage, null, report);
        }
        if (migration.changed()) {
            Log.i(TAG, "USER_DATA_MIGRATION: " + (migration.moved ? "moved" : "merged")
                    + " the legacy zerohourReforged folder (" + migration.copied + " file(s) copied)");
        }

        File userData = AppStorage.userDataRoot(shared);
        StoragePreflight.Result user = StoragePreflight.prepare(AppStorage.userDataDirectories(shared));
        if (!user.ok) {
            Log.e(TAG, "USER_DATA_STORAGE: " + user.failure);
            return new Result(false,
                    context.getString(R.string.setup_bootstrap_user_data_failed, user.failure),
                    gameRoot, generalsRoot, appStorage, userData, report);
        }
        Log.i(TAG, "USER_DATA_STORAGE: 0/" + AppStorage.USER_DATA_DIR + " -> "
                + userData.getAbsolutePath() + " (created " + user.created.size() + ")");

        return new Result(true, null, gameRoot, generalsRoot, appStorage, userData, report);
    }

    /** The application's own external files directory, or null when Android does not provide one. */
    public static String appStoragePath(Context context) {
        File directory = context != null ? context.getExternalFilesDir(null) : null;
        return directory != null ? directory.getAbsolutePath() : null;
    }

    /** The engine's user-data directory, or null when shared storage is unavailable. */
    public static String userDataPath(Context context) {
        File shared = Environment.getExternalStorageDirectory();
        return shared != null ? AppStorage.userDataRoot(shared).getAbsolutePath() : null;
    }

    /** The words for a verdict, in the launcher's current language. */
    public static String messageFor(Context context, GameFolderValidator.Verdict verdict, File folder) {
        String path = folder != null ? folder.getAbsolutePath() : "";
        GameFolderValidator.Result result = verdict != null
                ? verdict.result : GameFolderValidator.Result.NOT_A_FOLDER;
        switch (result) {
            case NO_ZERO_HOUR:
                return context.getString(R.string.setup_error_no_zero_hour,
                        GameFolderValidator.ZERO_HOUR_ARCHIVE, path);
            case NO_BASE_GAME:
                return context.getString(R.string.setup_error_no_base_game,
                        GameFolderValidator.BASE_GAME_ARCHIVE,
                        GameDataRequirements.BASE_GAME_TERRAIN);
            case NOT_A_FOLDER:
                return context.getString(R.string.setup_error_not_folder, path);
            case OK:
            default:
                return "";
        }
    }

    /** The words for a verdict, for the launcher to show. */
    public static String messageFor(GameFolderValidator.Verdict verdict, File folder) {
        if (verdict != null && verdict.detail != null && !verdict.detail.isEmpty()) {
            return verdict.detail;
        }
        GameFolderValidator.Result result = verdict != null ? verdict.result : GameFolderValidator.Result.NOT_A_FOLDER;
        String path = folder != null ? folder.getAbsolutePath() : "the selected folder";
        switch (result) {
            case NOT_A_FOLDER:
                return path + " is not a readable folder. Pick the folder Command & Conquer "
                        + "Generals Zero Hour is installed in.";
            case NO_ZERO_HOUR:
                return "No " + GameFolderValidator.ZERO_HOUR_ARCHIVE + " was found in " + path
                        + ". Pick the folder Command & Conquer Generals Zero Hour is installed in - "
                        + "the one that holds INIZH.big.";
            case NO_BASE_GAME:
                return "Optional: the original Command & Conquer Generals' "
                        + GameFolderValidator.BASE_GAME_ARCHIVE + " and "
                        + GameDataRequirements.BASE_GAME_TERRAIN + " were not found beside Zero Hour.";
            default:
                return "";
        }
    }
}
