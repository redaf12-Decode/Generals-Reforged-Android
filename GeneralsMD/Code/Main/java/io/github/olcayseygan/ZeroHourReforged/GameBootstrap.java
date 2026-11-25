/*
 * GameBootstrap for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Ported from the Android port's storage implementation (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/GameBootstrap.java).
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
import android.util.Log;

import java.io.File;

/**
 * Everything that has to be true before the engine starts, in one place.
 *
 * <p>The order matters and is the point of this class: the game folder must exist and be complete
 * (the engine is rooted at it), the packaged defaults must be in it (the engine reads them from its
 * working directory), and the user data directory and its subdirectories must be writable (the
 * engine writes saves, replays, logs and its settings there). Any of those failing is reported as the
 * exact path, so the launcher can show the player what to fix.
 *
 * <p>The native start-up repeats the checks and is the authority; this is the last look the
 * application takes, with a message the player can read.
 */
public final class GameBootstrap {

    private static final String TAG = "ZH.GameBootstrap";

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
     * Prepares the game folder, the packaged defaults and the user data directory for this launch.
     * Idempotent: on a later launch it copies nothing and creates nothing.
     */
    public static Result prepare(Context context) {
        File gameRoot = GameFolderStore.engineRoot(context);

        StoragePreflight.Result game = StoragePreflight.verifyGameData(gameRoot);
        if (!game.ok) {
            Log.e(TAG, game.failure);
            return new Result(false, game.failure, gameRoot);
        }

        // The engine is about to be rooted here, and it checks the same layouts (PosixInstallRoot.cpp
        // and the shared install-layout cases).  A staged copy missing the base game's Textures.big
        // must stop here, with the launcher's words, not after the engine has started.
        GameFolderValidator.Verdict staged = GameFolderStore.stagedValidation(context);
        if (!staged.isOk()) {
            String failure = "The staged copy is incomplete. " + messageFor(staged.result);
            Log.e(TAG, failure);
            return new Result(false, failure, gameRoot);
        }
        Log.i(TAG, "the staged copy holds both games; the engine is rooted at "
                + gameRoot.getAbsolutePath());

        AssetDeployer.Result deployed = AssetDeployer.deploy(context, gameRoot);
        if (!deployed.ok) {
            Log.e(TAG, deployed.failure);
            return new Result(false, deployed.failure, gameRoot);
        }

        StoragePreflight.Result userData = StoragePreflight.prepare(context.getFilesDir());
        if (!userData.ok) {
            Log.e(TAG, userData.failure);
            return new Result(false, userData.failure, gameRoot);
        }
        return new Result(true, null, gameRoot);
    }

    /** The words for a verdict the staged copy got, for the launcher to show. */
    public static String messageFor(GameFolderValidator.Result result) {
        switch (result) {
            case NO_ZERO_HOUR:
                return "No " + GameFolderValidator.ZERO_HOUR_ARCHIVE + " was found in that folder. "
                        + "Pick the folder Command & Conquer Generals Zero Hour is installed in - "
                        + "the one that holds INIZH.big.";
            case NO_BASE_GAME:
                return "Zero Hour is there, but the original Command & Conquer Generals' "
                        + GameFolderValidator.BASE_GAME_ARCHIVE + " is not beside it. Pick the "
                        + "folder that holds both games, or the Zero Hour folder with Generals in "
                        + "the same parent.";
            default:
                return "";
        }
    }
}
