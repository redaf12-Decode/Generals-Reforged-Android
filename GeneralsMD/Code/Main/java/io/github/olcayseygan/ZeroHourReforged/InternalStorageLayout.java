/*
 * InternalStorageLayout for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Ported from the Android port's storage implementation (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/InternalStorageLayout.java).
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * The two directories the engine works from on Android, and the rule that puts the packaged default
 * assets into one of them.
 *
 * <p>Everything lives under the application's internal files directory
 * ({@code Context.getFilesDir()}), the one place the app may always read and write with no storage
 * permission:
 *
 * <pre>
 * &lt;internal files&gt;/gamedata/                                   the game installation: the copy of the
 *                                                              folder the player picked through the
 *                                                              SAF picker (SafTreeStager)
 * &lt;internal files&gt;/Command and Conquer Generals Zero Hour Data/  the engine's own user data:
 *     Save/  Replays/  ArchivedReplays/  Logs/                    the names the engine reads from
 *     Options.ini  Registry.ini                                   its own sources
 * </pre>
 *
 * <p>The user data leaf is not a choice made here: it is the one the engine composes, and
 * {@code AndroidMain.cpp} names this directory to the engine as {@code ZH_USER_DATA_DIR} before the
 * engine starts, so {@code composeUserDataDirectory} ({@code EarlyOptions.h}) returns exactly this
 * path instead of guessing one from {@code HOME}, which an Android app does not have. The names of
 * the four subdirectories are the engine's own ({@code GameState::getSaveDirectory},
 * {@code RecorderClass::getReplayDir}, {@code RecorderClass::getReplayArchiveDir},
 * {@code getLogDirectory}). The two sides must agree, and they do by construction: the Java side
 * makes this layout, the native side is handed it.
 *
 * <p>The class has no Android types on purpose: the layout and the deployment plan are rules, and a
 * rule that can only be checked on a device is a rule that is not checked. {@link AssetDeployer}
 * reads the APK's assets and calls {@link #deploymentPlan}; this class decides what has to happen.
 */
public final class InternalStorageLayout {

    /** The game installation's directory name, under the internal files directory. */
    public static final String GAME_DATA_DIR = "gamedata";

    /** The engine's user data directory name, as the engine composes it from {@code HOME}. */
    public static final String USER_DATA_DIR = "Command and Conquer Generals Zero Hour Data";

    /**
     * The engine's user data subdirectories, in the order the native start-up makes them. Each is
     * created before the engine can need it, so a folder that cannot hold a save fails at launch
     * with its path instead of mid-game.
     */
    public static final String[] USER_DATA_SUBDIRECTORIES = {
        "Save", "Replays", "ArchivedReplays", "Logs",
    };

    /** The packaged defaults, relative to the APK's assets root. */
    public static final String PACKAGED_GAME_DATA = "gamedata";

    private InternalStorageLayout() {
    }

    /** The directory the SAF transfer fills: {@code <internal files>/gamedata}. */
    public static File gameDataRoot(File filesDir) {
        return new File(filesDir, GAME_DATA_DIR);
    }

    /** The engine's user data directory: {@code <internal files>/Command and Conquer Generals Zero Hour Data}. */
    public static File userDataRoot(File filesDir) {
        return new File(filesDir, USER_DATA_DIR);
    }

    /** The user data directory and the four subdirectories the engine writes into. */
    public static List<File> userDataDirectories(File filesDir) {
        List<File> directories = new ArrayList<>();
        File root = userDataRoot(filesDir);
        directories.add(root);
        for (String name : USER_DATA_SUBDIRECTORIES) {
            directories.add(new File(root, name));
        }
        return directories;
    }

    /**
     * Whether a packaged asset's relative path can be appended to a directory: not empty, not
     * absolute, no {@code ".."} segment and no backslash (a separator in the engine's spelling, not
     * in a POSIX path). A path that fails this is not deployed at all.
     */
    public static boolean isSafeRelativeAssetPath(String relativePath) {
        if (relativePath == null || relativePath.isEmpty()) {
            return false;
        }
        if (relativePath.charAt(0) == '/' || relativePath.indexOf('\\') >= 0) {
            return false;
        }
        for (String segment : relativePath.split("/", -1)) {
            if (segment.isEmpty() || segment.equals(".") || segment.equals("..")) {
                return false;
            }
        }
        return true;
    }

    /** What the deployment has to do with one packaged file. */
    public enum Action {
        /** The destination has nothing at this path: copy it. */
        COPY,
        /** The destination holds the copy this app deployed and it is unchanged: replace it. */
        UPDATE,
        /** The destination holds a file this app did not deploy, or one that was edited: leave it. */
        KEEP,
    }

    /** One packaged file and what to do with it. */
    public static final class DeploymentStep {
        public final String path;
        public final Action action;

        DeploymentStep(String path, Action action) {
            this.path = path;
            this.action = action;
        }
    }

    /**
     * What to do with one packaged file.
     *
     * <p>The destination is the copy of the player's own game folder, so a file there may be theirs.
     * Three cases, and the third is why the app keeps a record of what it wrote
     * ({@link #parseManifest}):
     *
     * <ul>
     *   <li>Nothing at the path: copy ({@link Action#COPY}).
     *   <li>Our own file, unchanged since we wrote it (its hash is the one in the record): replace it
     *       when the packaged copy differs, so a fix the port ships reaches an install that already
     *       has the old version ({@link Action#UPDATE}).
     *   <li>Anything else - the player's own file, a file from their install, or one of ours they
     *       edited: leave it alone ({@link Action#KEEP}). A packaged default never overwrites game
     *       data.
     * </ul>
     */
    public static Action decide(boolean present, String packagedHash, String presentHash, String deployedHash) {
        if (!present) {
            return Action.COPY;
        }
        if (deployedHash == null || presentHash == null || !deployedHash.equals(presentHash)) {
            return Action.KEEP;
        }
        if (packagedHash == null || packagedHash.equals(presentHash)) {
            return Action.KEEP;
        }
        return Action.UPDATE;
    }

    /**
     * The whole deployment, sorted by path so the order does not depend on the asset manager or the
     * filesystem.
     *
     * <p>Repeat-safe: a second run over an unchanged install finds every file ours and identical and
     * plans nothing. Update-safe: a file that was never deployed is copied, and one of ours that has
     * changed is replaced. The player's files are never in the plan.
     *
     * @param packaged the packaged files, path to SHA-256
     * @param present the destination files that exist, path to SHA-256
     * @param deployed what the last deployment wrote, path to SHA-256 (from the record)
     */
    public static List<DeploymentStep> deploymentPlan(Map<String, String> packaged,
            Map<String, String> present, Map<String, String> deployed) {
        List<DeploymentStep> plan = new ArrayList<>();
        if (packaged == null || packaged.isEmpty()) {
            return plan;
        }
        Map<String, String> have = present != null ? present : Collections.<String, String>emptyMap();
        Map<String, String> wrote = deployed != null ? deployed : Collections.<String, String>emptyMap();
        List<String> paths = new ArrayList<>(packaged.keySet());
        Collections.sort(paths);
        Set<String> seen = new HashSet<>();
        for (String path : paths) {
            if (path == null || !isSafeRelativeAssetPath(path) || !seen.add(path)) {
                continue;
            }
            Action action = decide(have.containsKey(path), packaged.get(path), have.get(path), wrote.get(path));
            if (action != Action.KEEP) {
                plan.add(new DeploymentStep(path, action));
            }
        }
        return plan;
    }

    /**
     * Reads the record of what the last deployment wrote: one {@code <sha256> <path>} per line.
     * Unreadable lines are skipped rather than failing the launch - a damaged record only means the
     * files it named are treated as the player's, which is the safe direction.
     */
    public static Map<String, String> parseManifest(String text) {
        Map<String, String> deployed = new HashMap<>();
        if (text == null) {
            return deployed;
        }
        for (String line : text.split("\n")) {
            String trimmed = line.trim();
            if (trimmed.isEmpty() || trimmed.startsWith("#")) {
                continue;
            }
            int space = trimmed.indexOf(' ');
            if (space <= 0 || space + 1 >= trimmed.length()) {
                continue;
            }
            String hash = trimmed.substring(0, space);
            String path = trimmed.substring(space + 1);
            if (isSafeRelativeAssetPath(path) && hash.length() == 64) {
                deployed.put(path, hash);
            }
        }
        return deployed;
    }

    /** The record in the format {@link #parseManifest} reads, sorted by path. */
    public static String formatManifest(Map<String, String> deployed) {
        StringBuilder text = new StringBuilder();
        if (deployed != null) {
            List<String> paths = new ArrayList<>(deployed.keySet());
            Collections.sort(paths);
            for (String path : paths) {
                text.append(deployed.get(path)).append(' ').append(path).append('\n');
            }
        }
        return text.toString();
    }
}
