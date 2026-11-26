/*
 * GameFolderStore for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
import android.os.Environment;
import android.util.Log;

import java.io.File;

/**
 * Remembers the folder the player picked and whether it is still usable, so the picker runs once.
 *
 * <p>What is persisted is the folder's real path, not a SAF tree URI: the engine's file access is
 * POSIX ({@code chdir}, {@code fopen}, {@code stat}, {@code opendir}), so the folder must remain a
 * real directory the app can reach with the "All files access" grant ({@link StorageAccess}).  The
 * installation itself is never copied; the engine is rooted at the path stored here.
 *
 * <p>{@link #isReady} is the start-up check: the grant is still held and the Zero Hour core is
 * present.  Missing original Generals companions are warnings, not start-up failures.  A revoked
 * grant or a deleted or moved game folder still makes it false, and the launcher asks again.
 */
public final class GameFolderStore {

    private static final String TAG = "GeneralsAndroid";
    private static final String PREFERENCES = "game_folder";
    private static final String KEY_GAME_PATH = "game_path";
    private static final String KEY_GAME_NAME = "game_name";
    private static final String KEY_GENERALS_PATH = "generals_path";
    private static final String KEY_GENERALS_NAME = "generals_name";
    /** The old SAF-based selection; readable only so it can be reported, never used as a path. */
    private static final String KEY_LEGACY_TREE_URI = "tree_uri";
    private static final String KEY_LEGACY_GENERALS_TREE_URI = "generals_tree_uri";

    private GameFolderStore() {
    }

    private static android.content.SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }

    /** Records a freshly picked Zero Hour folder.  The path is all that is needed; there is no grant to take. */
    public static void remember(Context context, File folder) {
        if (folder == null) {
            return;
        }
        // commit(), not apply(): NativeActivity runs in the :game process and reads this before the
        // native thread starts, so the value has to be on disk before startActivity returns.
        File selected = selectedPath(folder);
        if (selected == null) {
            Log.e(TAG, "SELECTED_GAME_STORAGE: refusing a non-filesystem game folder " + folder);
            return;
        }
        if (!preferences(context).edit()
                .putString(KEY_GAME_PATH, selected.getAbsolutePath())
                .putString(KEY_GAME_NAME, selected.getName())
                .commit()) {
            Log.e(TAG, "SELECTED_GAME_STORAGE: could not persist " + selected.getAbsolutePath());
        }
        Log.i(TAG, "SELECTED_GAME_STORAGE: remembered " + selected.getAbsolutePath());
    }

    /** Records a separately picked original Generals folder. */
    public static void rememberGenerals(Context context, File folder) {
        if (folder == null) {
            return;
        }
        File selected = selectedPath(folder);
        if (selected == null) {
            Log.e(TAG, "SELECTED_GAME_STORAGE: refusing a non-filesystem Generals folder " + folder);
            return;
        }
        if (!preferences(context).edit()
                .putString(KEY_GENERALS_PATH, selected.getAbsolutePath())
                .putString(KEY_GENERALS_NAME, selected.getName())
                .commit()) {
            Log.e(TAG, "SELECTED_GAME_STORAGE: could not persist the base game at " + selected.getAbsolutePath());
        }
        Log.i(TAG, "SELECTED_GAME_STORAGE: remembered the base game at " + selected.getAbsolutePath());
    }

    /** The picked Zero Hour folder, or null when none has been chosen. */
    public static File gamePath(Context context) {
        return GameFolderPath.resolve(storedGamePath(context), Environment.getExternalStorageDirectory());
    }

    /** Why the stored game selection is unusable, or null when a real folder is available. */
    public static String gamePathProblem(Context context) {
        String value = storedGamePath(context);
        if (value == null || value.trim().isEmpty()) {
            String legacy = preferences(context).getString(KEY_LEGACY_TREE_URI, null);
            if (legacy != null && !legacy.trim().isEmpty()) {
                return "The saved game folder is an old SAF content:// selection. The engine "
                        + "needs a real folder; choose it again with the folder picker.";
            }
            return null;
        }
        if (GameFolderPath.isSafUri(value)) {
            return "The saved game folder is a SAF content:// URI, which the engine cannot open as a "
                    + "filesystem path. Choose the real game folder again.";
        }
        File folder = gamePath(context);
        if (folder == null || !folder.isDirectory()) {
            return "The saved game folder " + (folder != null ? folder.getAbsolutePath() : value)
                    + " cannot be accessed. Check that it still exists and is readable.";
        }
        return null;
    }

    /** The localized reason for {@link #gamePathProblem(Context)}, or 0 when there is no problem. */
    public static int gamePathProblemResource(Context context) {
        String value = storedGamePath(context);
        if (value == null || value.trim().isEmpty()) {
            String legacy = preferences(context).getString(KEY_LEGACY_TREE_URI, null);
            return legacy != null && !legacy.trim().isEmpty()
                    ? R.string.setup_error_saved_folder_legacy_saf : 0;
        }
        if (GameFolderPath.isSafUri(value)) {
            return R.string.setup_error_saved_folder_saf;
        }
        File folder = gamePath(context);
        return folder == null || !folder.isDirectory()
                ? R.string.setup_error_saved_folder_unreadable : 0;
    }

    private static String storedGamePath(Context context) {
        return preferences(context).getString(KEY_GAME_PATH, null);
    }

    /** The picked folder's display name, for the setup screen. */
    public static String sourceName(Context context) {
        return preferences(context).getString(KEY_GAME_NAME, null);
    }

    /** The separately chosen original Generals folder, or null when the base game is beside Zero Hour. */
    public static File generalsPath(Context context) {
        return GameFolderPath.resolve(preferences(context).getString(KEY_GENERALS_PATH, null),
                Environment.getExternalStorageDirectory());
    }

    /** The separate Generals folder's display name, for the setup screen. */
    public static String generalsName(Context context) {
        return preferences(context).getString(KEY_GENERALS_NAME, null);
    }

    /** The validation of the stored installation, with the separately chosen base game when one is stored. */
    public static GameFolderValidator.Verdict validation(Context context) {
        return GameFolderValidator.validate(gamePath(context), generalsPath(context));
    }

    /** Whether the game can start now: access is held and the stored installation still validates. */
    public static boolean isReady(Context context) {
        return StorageAccess.hasAccess(context) && validation(context).isOk();
    }

    private static File selectedPath(File folder) {
        return GameFolderPath.resolve(folder != null ? folder.getAbsolutePath() : null,
                Environment.getExternalStorageDirectory());
    }

    /** Forgets the picked folders.  Nothing on disk is deleted: the player's installation is theirs. */
    public static void clear(Context context) {
        preferences(context).edit()
                .remove(KEY_GAME_PATH)
                .remove(KEY_GAME_NAME)
                .remove(KEY_GENERALS_PATH)
                .remove(KEY_GENERALS_NAME)
                .remove(KEY_LEGACY_TREE_URI)
                .remove(KEY_LEGACY_GENERALS_TREE_URI)
                .commit();
        Log.i(TAG, "SELECTED_GAME_STORAGE: forgotten");
    }
}
