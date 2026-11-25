/*
 * GameFolderStore for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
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
 * <p>{@link #isReady} is the start-up check: the grant is still held and the folder still validates
 * as a complete installation.  A revoked grant, a deleted or moved folder, or a missing base game
 * all make it false, and the launcher asks for the folder again.
 */
public final class GameFolderStore {

    private static final String TAG = "GeneralsAndroid";
    private static final String PREFERENCES = "game_folder";
    private static final String KEY_GAME_PATH = "game_path";
    private static final String KEY_GAME_NAME = "game_name";
    private static final String KEY_GENERALS_PATH = "generals_path";
    private static final String KEY_GENERALS_NAME = "generals_name";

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
        if (!preferences(context).edit()
                .putString(KEY_GAME_PATH, folder.getAbsolutePath())
                .putString(KEY_GAME_NAME, folder.getName())
                .commit()) {
            Log.e(TAG, "SELECTED_GAME_STORAGE: could not persist " + folder.getAbsolutePath());
        }
        Log.i(TAG, "SELECTED_GAME_STORAGE: remembered " + folder.getAbsolutePath());
    }

    /** Records a separately picked original Generals folder. */
    public static void rememberGenerals(Context context, File folder) {
        if (folder == null) {
            return;
        }
        if (!preferences(context).edit()
                .putString(KEY_GENERALS_PATH, folder.getAbsolutePath())
                .putString(KEY_GENERALS_NAME, folder.getName())
                .commit()) {
            Log.e(TAG, "SELECTED_GAME_STORAGE: could not persist the base game at " + folder.getAbsolutePath());
        }
        Log.i(TAG, "SELECTED_GAME_STORAGE: remembered the base game at " + folder.getAbsolutePath());
    }

    /** The picked Zero Hour folder, or null when none has been chosen. */
    public static File gamePath(Context context) {
        String value = preferences(context).getString(KEY_GAME_PATH, null);
        return value != null && !value.isEmpty() ? new File(value) : null;
    }

    /** The picked folder's display name, for the setup screen. */
    public static String sourceName(Context context) {
        return preferences(context).getString(KEY_GAME_NAME, null);
    }

    /** The separately chosen original Generals folder, or null when the base game is beside Zero Hour. */
    public static File generalsPath(Context context) {
        String value = preferences(context).getString(KEY_GENERALS_PATH, null);
        return value != null && !value.isEmpty() ? new File(value) : null;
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

    /** Forgets the picked folders.  Nothing on disk is deleted: the player's installation is theirs. */
    public static void clear(Context context) {
        preferences(context).edit()
                .remove(KEY_GAME_PATH)
                .remove(KEY_GAME_NAME)
                .remove(KEY_GENERALS_PATH)
                .remove(KEY_GENERALS_NAME)
                .commit();
        Log.i(TAG, "SELECTED_GAME_STORAGE: forgotten");
    }
}
