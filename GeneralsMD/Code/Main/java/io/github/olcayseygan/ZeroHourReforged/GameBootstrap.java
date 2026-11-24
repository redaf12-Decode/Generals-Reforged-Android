/*
 * GameBootstrap for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Adapted from the Android port's setup screen (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/GameBootstrap.java). That port
 * staged the picked folder into internal storage and deployed packaged defaults; this port runs
 * the engine against the player's own folder, and the engine extracts its own overlay, so what is
 * left to check is the folder the engine is about to be rooted at.
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
import android.util.Log;

import java.io.File;

/**
 * Everything that has to be true before the engine starts, in one place.
 *
 * <p>The order matters: the picked folder must still validate (Zero Hour and the base game, as
 * {@link GameFolderValidator} defines it), and the folder the engine will be rooted at must exist
 * and be readable. A failure is reported as the exact path, so the launcher can show the player
 * what to fix instead of the game closing without a word.
 *
 * <p>The native start-up repeats its own checks and is the authority; this is the last look the
 * application takes, with a message the player can read.
 */
public final class GameBootstrap {

    private static final String TAG = "ZeroHourReforged";

    private GameBootstrap() {
    }

    /** What was prepared, and what stopped it. */
    public static final class Result {
        public final boolean ok;
        /** The exact failing path and the reason, when {@code ok} is false. */
        public final String failure;
        public final File gameRoot;

        Result(boolean ok, String failure, File gameRoot) {
            this.ok = ok;
            this.failure = failure;
            this.gameRoot = gameRoot;
        }
    }

    /**
     * Verifies the folder the engine is about to be rooted at. Idempotent and read-only: the
     * engine treats its install as read-only, so nothing here writes to it.
     */
    public static Result prepare(Context context) {
        GameFolderValidator.Verdict verdict = GameFolderStore.validation(context);
        if (!verdict.isOk()) {
            return new Result(false, messageFor(verdict.result), null);
        }
        File gameRoot = GameFolderStore.engineRoot(context);
        if (gameRoot == null) {
            return new Result(false, "The Zero Hour folder could not be found inside the picked "
                    + "folder. Pick the folder again.", null);
        }
        if (!gameRoot.isDirectory()) {
            return new Result(false, "The game folder " + gameRoot.getAbsolutePath()
                    + " does not exist. Pick the Zero Hour folder again.", gameRoot);
        }
        if (!gameRoot.canRead()) {
            return new Result(false, "The game folder " + gameRoot.getAbsolutePath()
                    + " cannot be read. Grant \"All files access\" to Zero Hour Reforged, or pick "
                    + "the folder again.", gameRoot);
        }
        if (!containsArchive(gameRoot)) {
            return new Result(false, "The game folder " + gameRoot.getAbsolutePath() + " has no "
                    + GameFolderValidator.ZERO_HOUR_ARCHIVE
                    + ". The folder is incomplete; pick the Zero Hour folder again.", gameRoot);
        }
        Log.i(TAG, "game folder ready: " + gameRoot.getAbsolutePath());
        return new Result(true, null, gameRoot);
    }

    /** The player-facing reason a folder did not validate. */
    public static String messageFor(GameFolderValidator.Result result) {
        switch (result) {
            case NO_ZERO_HOUR:
                return "That folder does not hold Zero Hour: no "
                        + GameFolderValidator.ZERO_HOUR_ARCHIVE
                        + " in it or in a folder inside it. Pick the folder Command & Conquer "
                        + "Generals Zero Hour is installed in.";
            case NO_BASE_GAME:
                return "Zero Hour is there, but not the original Command & Conquer Generals it needs. "
                        + "Pick the folder that holds both games (Steam installs them as siblings), "
                        + "or the First Decade folder.";
            default:
                return "";
        }
    }

    /** Zero Hour's archive at the folder's top level, matched without regard to case. */
    private static boolean containsArchive(File gameRoot) {
        String[] children = gameRoot.list();
        if (children == null) {
            return false;
        }
        for (String child : children) {
            if (child.equalsIgnoreCase(GameFolderValidator.ZERO_HOUR_ARCHIVE)) {
                return true;
            }
        }
        return false;
    }
}
