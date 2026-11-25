/*
 * GameDataRequirements for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.File;
import java.util.Locale;

/**
 * The files the upstream engine actually opens first, checked rather than assumed.
 *
 * <p>Zero Hour core detection is presence-only: a regular file named {@code INIZH.big} in the
 * selected folder counts as the core archive, even when its internal index cannot be parsed.  The
 * launcher must not reject an installation at this stage because of an unusual entry count or a
 * malformed header; the engine's real archive reader remains the authority once the game starts.
 *
 * <p>The base game is still checked as real BIGF archives: {@code Textures.big} must contain
 * {@code Art\Textures\TWWater01.dds} and {@code Terrain.big} must be a readable BIGF archive.
 * {@code Win32BIGFileSystem} names those two archives, and the engine needs the water texture.  The
 * two games therefore keep separate detection rules.  Pure Java and host-tested with synthetic
 * BIGF archives.
 */
public final class GameDataRequirements {

    /** Zero Hour's INI archive; {@code PosixInstallRoot.cpp}'s ZERO_HOUR_ARCHIVE. */
    public static final String ZERO_HOUR_ARCHIVE = "INIZH.big";

    /** The entry {@code GameEngine::init} requires at runtime; never checked during detection. */
    public static final String ZERO_HOUR_GAME_DATA = "Data/INI/Default/GameData.ini";

    /** The base game's archive; {@code Win32BIGFileSystem}'s BASE_GAME_ARCHIVE. */
    public static final String BASE_GAME_ARCHIVE = "Textures.big";

    /** The base game's terrain archive, named with Textures.big by GameEngine::init. */
    public static final String BASE_GAME_TERRAIN = "Terrain.big";

    /** The base-game texture GameEngine::init uses to prove the base game is installed. */
    public static final String BASE_GAME_WATER = "Art/Textures/TWWater01.dds";

    private GameDataRequirements() {
    }

    public enum State {
        /** Present and accepted by this check.  Zero Hour accepts any regular {@code INIZH.big};
         *  the base game's archives must also be valid BIGF archives with their required content. */
        OK,
        /** The required archive is absent. */
        MISSING,
        /** The name exists but is not a regular file, or a base-game archive is malformed. */
        INVALID
    }

    /** One category's result, with the exact path/archive/entry the player can act on. */
    public static final class Check {
        public final State state;
        public final String archive;
        public final String entry;
        public final String detail;

        Check(State state, String archive, String entry, String detail) {
            this.state = state;
            this.archive = archive;
            this.entry = entry;
            this.detail = detail;
        }

        public boolean ok() {
            return state == State.OK;
        }
    }

    /** Zero Hour's core archive: presence only, with no BIGF header or index check. */
    public static Check zeroHour(File folder) {
        if (folder == null || !folder.isDirectory()) {
            return new Check(State.INVALID, ZERO_HOUR_ARCHIVE, "",
                    "The selected path is not a readable folder.");
        }
        File[] children = folder.listFiles();
        if (children == null) {
            return new Check(State.INVALID, ZERO_HOUR_ARCHIVE, "",
                    "Could not enumerate " + folder.getAbsolutePath()
                            + ": the storage grant was withdrawn or the folder is unreadable.");
        }
        File archive = findChild(children, ZERO_HOUR_ARCHIVE);
        if (archive == null) {
            return new Check(State.MISSING, ZERO_HOUR_ARCHIVE, "",
                    "Missing " + ZERO_HOUR_ARCHIVE + " in " + folder.getAbsolutePath() + ".");
        }
        if (!archive.isFile()) {
            return new Check(State.INVALID, ZERO_HOUR_ARCHIVE, "",
                    archive.getAbsolutePath() + " is not a regular file.");
        }
        return new Check(State.OK, ZERO_HOUR_ARCHIVE, "", "");
    }

    /** The original Generals archives the engine needs, and the water texture it checks. */
    public static Check baseGame(File folder) {
        if (folder == null || !folder.isDirectory()) {
            return new Check(State.INVALID, BASE_GAME_ARCHIVE, BASE_GAME_WATER,
                    "The base game path is not a readable folder.");
        }
        File[] children = folder.listFiles();
        if (children == null) {
            return new Check(State.INVALID, BASE_GAME_ARCHIVE, BASE_GAME_WATER,
                    "Could not enumerate " + folder.getAbsolutePath()
                            + ": the storage grant was withdrawn or the folder is unreadable.");
        }
        File textures = findChild(children, BASE_GAME_ARCHIVE);
        if (textures == null) {
            return new Check(State.MISSING, BASE_GAME_ARCHIVE, BASE_GAME_WATER,
                    "Missing " + BASE_GAME_ARCHIVE + " in " + folder.getAbsolutePath() + ".");
        }
        String problem = BigArchive.problem(textures);
        if (problem != null) {
            return new Check(State.INVALID, BASE_GAME_ARCHIVE, BASE_GAME_WATER,
                    textures.getAbsolutePath() + " is not a usable Generals archive: " + problem + ".");
        }
        if (!BigArchive.contains(textures, BASE_GAME_WATER)) {
            return new Check(State.INVALID, BASE_GAME_ARCHIVE, BASE_GAME_WATER,
                    textures.getAbsolutePath() + " does not contain " + BASE_GAME_WATER
                            + "; the original Generals files are incomplete.");
        }
        File terrain = findChild(children, BASE_GAME_TERRAIN);
        if (terrain == null) {
            return new Check(State.MISSING, BASE_GAME_TERRAIN, "",
                    "Missing " + BASE_GAME_TERRAIN + " in " + folder.getAbsolutePath()
                            + "; the original Generals ground files are incomplete.");
        }
        problem = BigArchive.problem(terrain);
        if (problem != null) {
            return new Check(State.INVALID, BASE_GAME_TERRAIN, "",
                    terrain.getAbsolutePath() + " is not a usable Generals terrain archive: " + problem + ".");
        }
        return new Check(State.OK, BASE_GAME_ARCHIVE, BASE_GAME_WATER, "");
    }

    /** A child of {@code directory} whose name matches case-insensitively, or null. */
    static File findChild(File directory, String name) {
        return directory != null ? findChild(directory.listFiles(), name) : null;
    }

    /** The same lookup over an enumeration the caller already has, so an unreadable directory is
     *  distinguishable from an empty one. */
    private static File findChild(File[] children, String name) {
        if (children == null) {
            return null;
        }
        String wanted = name.toLowerCase(Locale.ROOT);
        for (File child : children) {
            if (child.getName().toLowerCase(Locale.ROOT).equals(wanted)) {
                return child;
            }
        }
        return null;
    }
}
