/*
 * GameFolderValidator for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Ported from the Android port's storage implementation (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/GameFolderValidator.java).
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.File;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * Finds the Zero Hour installation inside a folder the player picked, and says whether it is
 * complete.
 *
 * <p>Zero Hour is detected by presence: a regular {@code INIZH.big} in the folder is enough.  Its
 * BIGF header and entry index are deliberately not checked here, so an unusual or unparseable
 * archive is accepted at installation detection.  The engine's runtime reader remains responsible
 * for reporting a real archive failure.  The base game is checked separately and is optional: an
 * existing {@code Textures.big} and {@code Terrain.big} are detected without parsing, and their
 * absence is a warning rather than a launch blocker.  This class adds the folder layouts the engine
 * accepts (beside Zero Hour, {@code ZH_Generals}, a sibling Generals folder, First Decade) and the
 * optional Reforged art status.
 *
 * <p>The player may pick the Zero Hour folder itself, or a folder that contains it (Steam installs
 * the two games as siblings). The collection-based overload is kept for the shared host layout
 * cases; both overloads check only file presence, never archive contents.
 */
public final class GameFolderValidator {

    private GameFolderValidator() {
    }

    /** Zero Hour's archive; the engine's {@code ZERO_HOUR_ARCHIVE} ({@code PosixInstallRoot.cpp}). */
    public static final String ZERO_HOUR_ARCHIVE = GameDataRequirements.ZERO_HOUR_ARCHIVE;

    /** The base game's archive; {@code Win32BIGFileSystem}'s {@code BASE_GAME_ARCHIVE}. */
    public static final String BASE_GAME_ARCHIVE = GameDataRequirements.BASE_GAME_ARCHIVE;

    /**
     * Where the base game's archives may sit, relative to the Zero Hour folder, lowercased: the
     * engine's {@code BASE_GAME_DIRECTORIES} and {@code FIRST_DECADE_GENERALS_FOLDER}. The
     * {@code ../} entries are resolved inside the picked tree, so a player who picked the folder
     * that holds both games is accepted.
     */
    private static final String[] BASE_GAME_FOLDERS = {
        "",
        "zh_generals/",
        "../command & conquer generals/",
        "../command and conquer generals/",
        "../command & conquer(tm) generals/",
    };

    /** The First Decade keeps the base game in a subfolder of its own folder. */
    private static final String FIRST_DECADE_GENERALS_FOLDER = "command & conquer(tm) generals/";

    /** The First Decade subfolder's name as it appears on disk (matching is case-insensitive). */
    private static final String FIRST_DECADE_DISPLAY_NAME = "Command & Conquer(tm) Generals";

    public enum Result {
        /** The folder holds Zero Hour and the base game the engine looks for. */
        OK,
        /** No regular {@code INIZH.big} anywhere in the picked folder. */
        NO_ZERO_HOUR,
        /** Zero Hour is there, but an optional base-game companion is absent.  This is a warning,
         *  not a launch blocker: the engine still mounts the Zero Hour core. */
        NO_BASE_GAME,
        /** The path is not a readable directory. */
        NOT_A_FOLDER
    }

    /** What the picked folder is, and where in it the engine should be rooted. */
    public static final class Verdict {
        public final Result result;
        /** {@code ""} when the Zero Hour folder is the picked folder, else its sub-path ending in
         * {@code /}; null when no Zero Hour folder was found. */
        public final String rootPrefix;
        /** The exact missing/invalid archive and path, or empty when OK. */
        public final String detail;

        Verdict(Result result, String rootPrefix) {
            this(result, rootPrefix, "");
        }

        Verdict(Result result, String rootPrefix, String detail) {
            this.result = result;
            this.rootPrefix = rootPrefix;
            this.detail = detail;
        }

        /** Whether the Zero Hour core is present and the launcher may start the game.  An absent
         *  optional base-game companion is accepted with a warning. */
        public boolean isOk() {
            return isLaunchable();
        }

        public boolean isLaunchable() {
            return result == Result.OK || result == Result.NO_BASE_GAME;
        }

        public boolean isComplete() {
            return result == Result.OK;
        }
    }

    /** The three independent states the launcher shows, plus the verdict they produce. */
    public static final class Report {
        public final Verdict verdict;
        public final GameDataRequirements.Check zeroHour;
        public final GameDataRequirements.Check generals;
        public final ReforgedArt.Report art;

        Report(Verdict verdict, GameDataRequirements.Check zeroHour,
               GameDataRequirements.Check generals, ReforgedArt.Report art) {
            this.verdict = verdict;
            this.zeroHour = zeroHour;
            this.generals = generals;
            this.art = art;
        }
    }

    /** Classifies a real installation folder and the optional art folder. */
    public static Report inspect(File zeroHourFolder, File generalsFolder, File artFolder) {
        return inspect(zeroHourFolder, generalsFolder, artFolder, null);
    }

    /**
     * The same classification, with the art report cached in {@code artCache} while the folder is
     * unchanged.  The launcher's status view uses this: verifying the art means reading gigabytes,
     * and it ran on the UI thread every time the launcher refreshed.
     */
    public static Report inspect(File zeroHourFolder, File generalsFolder, File artFolder, File artCache) {
        return classify(zeroHourFolder, generalsFolder, ReforgedArt.scan(artFolder, artCache));
    }

    /**
     * The classification a launch needs: the art archives are counted, not read.
     *
     * <p>Missing or damaged art is not a launch failure - the engine falls back to the retail
     * textures - so nothing is gained by hashing gigabytes between the Play press and the first
     * frame.  The status view reports damage; this only asks whether the folder is worth mounting.
     */
    public static Report inspectForLaunch(File zeroHourFolder, File generalsFolder, File artFolder) {
        return classify(zeroHourFolder, generalsFolder, ReforgedArt.presence(artFolder));
    }

    private static Report classify(File zeroHourFolder, File generalsFolder, ReforgedArt.Report art) {
        GameDataRequirements.Check zeroHour = GameDataRequirements.zeroHour(zeroHourFolder);
        if (zeroHourFolder == null || !zeroHourFolder.isDirectory()) {
            return new Report(new Verdict(Result.NOT_A_FOLDER, null, zeroHour.detail), zeroHour, null, art);
        }
        if (!zeroHour.ok()) {
            return new Report(new Verdict(Result.NO_ZERO_HOUR, null, zeroHour.detail), zeroHour, null, art);
        }
        GameDataRequirements.Check generals = findBaseGame(zeroHourFolder, generalsFolder);
        if (!generals.ok()) {
            return new Report(new Verdict(Result.NO_BASE_GAME, "", generals.detail), zeroHour, generals, art);
        }
        return new Report(new Verdict(Result.OK, "", ""), zeroHour, generals, art);
    }

    /** {@link #inspect(File, File, File)} without an art folder. */
    public static Report inspect(File zeroHourFolder, File generalsFolder) {
        return inspect(zeroHourFolder, generalsFolder, null);
    }

    /**
     * Classifies a real installation folder: the same rule the engine applies in
     * {@code PosixInstallRoot.cpp}, over {@link File} instead of a list of paths.  Both games are
     * presence-only; the base game is optional and its absence is a warning, not a launch blocker.
     * Names are matched without regard to case, as the engine's case-insensitive lookup does on a
     * case-sensitive volume.
     *
     * @param zeroHourFolder the folder the player picked as Zero Hour's installation
     * @param generalsFolder a separately chosen base-game folder, or null when it is beside Zero Hour
     */
    public static Verdict validate(File zeroHourFolder, File generalsFolder) {
        return inspect(zeroHourFolder, generalsFolder).verdict;
    }

    /** {@link #validate(File, File)} with the base game beside Zero Hour. */
    public static Verdict validate(File zeroHourFolder) {
        return validate(zeroHourFolder, null);
    }

    /** Whether a real folder is the original Generals installation (Textures.big and Terrain.big),
     *  either at its top or in the First Decade subfolder the engine also looks in.  Presence only;
     *  the archive headers are not parsed. */
    public static boolean isGeneralsFolder(File folder) {
        if (GameDataRequirements.baseGame(folder).ok()) {
            return true;
        }
        File firstDecade = GameDataRequirements.findChild(folder, FIRST_DECADE_DISPLAY_NAME);
        return firstDecade != null && GameDataRequirements.baseGame(firstDecade).ok();
    }

    /** The base-game check for a layout, including First Decade's subfolder of that layout. */
    private static GameDataRequirements.Check baseGameInLayout(File folder) {
        GameDataRequirements.Check check = GameDataRequirements.baseGame(folder);
        if (check.ok()) {
            return check;
        }
        File firstDecade = GameDataRequirements.findChild(folder, FIRST_DECADE_DISPLAY_NAME);
        if (firstDecade != null) {
            GameDataRequirements.Check nested = GameDataRequirements.baseGame(firstDecade);
            if (nested.ok()) {
                return nested;
            }
        }
        return check;
    }

    /** The first base-game layout that validates; the separately selected folder wins when present. */
    private static GameDataRequirements.Check findBaseGame(File zeroHourFolder, File generalsFolder) {
        if (generalsFolder != null) {
            return GameDataRequirements.baseGame(generalsFolder);
        }
        File parent = zeroHourFolder.getParentFile();
        GameDataRequirements.Check first = null;
        for (String folder : BASE_GAME_FOLDERS) {
            File base;
            if (folder.isEmpty()) {
                base = zeroHourFolder;
            } else if (folder.startsWith("../")) {
                base = GameDataRequirements.findChild(parent, trimSlash(folder.substring(3)));
            } else {
                base = GameDataRequirements.findChild(zeroHourFolder, trimSlash(folder));
            }
            GameDataRequirements.Check check = baseGameInLayout(base);
            if (check.ok()) {
                return check;
            }
            if (first == null && base != null && base.isDirectory()) {
                first = check;
            }
            File firstDecade = GameDataRequirements.findChild(base, FIRST_DECADE_DISPLAY_NAME);
            if (firstDecade != null) {
                check = GameDataRequirements.baseGame(firstDecade);
                if (check.ok()) {
                    return check;
                }
                if (first == null) {
                    first = check;
                }
            }
        }
        if (first != null) {
            return first;
        }
        return new GameDataRequirements.Check(GameDataRequirements.State.MISSING,
                GameDataRequirements.BASE_GAME_ARCHIVE, GameDataRequirements.BASE_GAME_WATER,
                "Missing " + GameDataRequirements.BASE_GAME_ARCHIVE + " in "
                        + zeroHourFolder.getAbsolutePath() + " or ZH_Generals beside it.",
                zeroHourFolder.getAbsolutePath());
    }

    private static String trimSlash(String name) {
        return name.endsWith("/") ? name.substring(0, name.length() - 1) : name;
    }

    /**
     * Classifies a picked tree. {@code relativePaths} are the tree's files, '/'-separated, relative
     * to the tree root (a file at the root has no '/'); case is ignored, as the engine's
     * {@code zh_access} resolves each path component without regard to case.
     */
    public static Verdict validate(Collection<String> relativePaths) {
        Set<String> files = new HashSet<>();
        Map<String, String> directories = new LinkedHashMap<>();
        directories.put("", "");
        for (String path : relativePaths) {
            files.add(path.toLowerCase(Locale.ROOT));
            for (String ancestor : ancestors(path)) {
                directories.putIfAbsent(ancestor.toLowerCase(Locale.ROOT), ancestor);
            }
        }

        List<String> candidates = new ArrayList<>();
        for (Map.Entry<String, String> directory : directories.entrySet()) {
            if (files.contains(directory.getKey() + ZERO_HOUR_ARCHIVE.toLowerCase(Locale.ROOT))) {
                candidates.add(directory.getKey());
            }
        }
        if (candidates.isEmpty()) {
            return new Verdict(Result.NO_ZERO_HOUR, null);
        }
        Collections.sort(candidates, (a, b) -> {
            int byDepth = Integer.compare(depth(a), depth(b));
            return byDepth != 0 ? byDepth : a.compareTo(b);
        });
        String zeroHourLower = candidates.get(0);
        String zeroHour = directories.get(zeroHourLower);

        for (String folder : BASE_GAME_FOLDERS) {
            String base = normalize(zeroHourLower + folder);
            if (files.contains(base + BASE_GAME_ARCHIVE.toLowerCase(Locale.ROOT))
                    || files.contains(base + FIRST_DECADE_GENERALS_FOLDER + BASE_GAME_ARCHIVE.toLowerCase(Locale.ROOT))) {
                return new Verdict(Result.OK, zeroHour);
            }
        }
        return new Verdict(Result.NO_BASE_GAME, zeroHour);
    }

    /**
     * Whether a picked tree is the original Generals folder: its {@code Textures.big} at the top
     * level, or in a First Decade subfolder.  Both overloads use presence only; this one follows the
     * shared layout contract.
     */
    public static boolean isGeneralsFolder(Collection<String> relativePaths) {
        Set<String> files = new HashSet<>();
        for (String path : relativePaths) {
            files.add(path.toLowerCase(Locale.ROOT));
        }
        return files.contains(BASE_GAME_ARCHIVE.toLowerCase(Locale.ROOT))
                || files.contains(FIRST_DECADE_GENERALS_FOLDER + BASE_GAME_ARCHIVE.toLowerCase(Locale.ROOT));
    }

    /** The '/' ancestors of a file path, excluding the path itself; a file at the root adds none. */
    private static List<String> ancestors(String path) {
        List<String> ancestors = new ArrayList<>();
        int at = path.indexOf('/');
        while (at >= 0) {
            ancestors.add(path.substring(0, at + 1));
            at = path.indexOf('/', at + 1);
        }
        return ancestors;
    }

    private static int depth(String directory) {
        int depth = 0;
        for (int i = 0; i < directory.length(); i++) {
            if (directory.charAt(i) == '/') {
                depth++;
            }
        }
        return depth;
    }

    /** Resolves {@code ../} and {@code ./} segments; a leading {@code ../} that escapes is kept. */
    private static String normalize(String path) {
        List<String> parts = new ArrayList<>();
        for (String part : path.split("/")) {
            if (part.isEmpty() || part.equals(".")) {
                continue;
            }
            if (part.equals("..")) {
                if (!parts.isEmpty() && !parts.get(parts.size() - 1).equals("..")) {
                    parts.remove(parts.size() - 1);
                } else {
                    parts.add(part);
                }
            } else {
                parts.add(part);
            }
        }
        StringBuilder out = new StringBuilder();
        for (String part : parts) {
            out.append(part).append('/');
        }
        return out.toString();
    }
}
