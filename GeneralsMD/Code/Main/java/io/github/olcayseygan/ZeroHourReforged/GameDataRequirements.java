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
 * <p>{@code GameEngine::init} opens {@code Data\INI\Default\GameData.ini} from the Zero Hour
 * archives and stops with "Zero Hour's game files are not in ..." when no archive holds it.  It then
 * opens the base game's {@code Art\Textures\TWWater01.dds}; without it the shell map is magenta and
 * the game says the original Generals files are missing.  {@code Win32BIGFileSystem} names
 * {@code Textures.big} and {@code Terrain.big} as the base game's own archives.  Those are the
 * requirements encoded here, not a list copied from an unrelated port.
 *
 * <p>A file named {@code INIZH.big} that is a directory, empty, truncated or not a BIGF archive is
 * not an installation; each check says which of those it found.  Pure Java and host-tested with
 * synthetic BIGF archives.
 */
public final class GameDataRequirements {

    /** Zero Hour's INI archive; {@code PosixInstallRoot.cpp}'s ZERO_HOUR_ARCHIVE. */
    public static final String ZERO_HOUR_ARCHIVE = "INIZH.big";

    /** The entry {@code GameEngine::init} requires from the Zero Hour archives. */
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
        /** Present, regular, readable, non-empty, and contains what the engine needs. */
        OK,
        /** The required archive is absent. */
        MISSING,
        /** The name exists but is a directory, unreadable, empty, truncated or the wrong format. */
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

    /** Zero Hour's required archive and the INI entry the engine opens first. */
    public static Check zeroHour(File folder) {
        if (folder == null || !folder.isDirectory()) {
            return new Check(State.INVALID, ZERO_HOUR_ARCHIVE, ZERO_HOUR_GAME_DATA,
                    "The selected path is not a readable folder.");
        }
        File[] children = folder.listFiles();
        if (children == null) {
            return new Check(State.INVALID, ZERO_HOUR_ARCHIVE, ZERO_HOUR_GAME_DATA,
                    "Could not enumerate " + folder.getAbsolutePath()
                            + ": the storage grant was withdrawn or the folder is unreadable.");
        }
        File archive = findChild(children, ZERO_HOUR_ARCHIVE);
        if (archive == null) {
            return new Check(State.MISSING, ZERO_HOUR_ARCHIVE, ZERO_HOUR_GAME_DATA,
                    "Missing " + ZERO_HOUR_ARCHIVE + " in " + folder.getAbsolutePath() + ".");
        }
        String problem = BigArchive.problem(archive);
        if (problem != null) {
            return new Check(State.INVALID, ZERO_HOUR_ARCHIVE, ZERO_HOUR_GAME_DATA,
                    archive.getAbsolutePath() + " is not a usable Zero Hour archive: " + problem + ".");
        }
        if (!BigArchive.contains(archive, ZERO_HOUR_GAME_DATA)) {
            return new Check(State.INVALID, ZERO_HOUR_ARCHIVE, ZERO_HOUR_GAME_DATA,
                    archive.getAbsolutePath() + " does not contain " + ZERO_HOUR_GAME_DATA
                            + "; this is not a complete Zero Hour installation.");
        }
        return new Check(State.OK, ZERO_HOUR_ARCHIVE, ZERO_HOUR_GAME_DATA, "");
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
