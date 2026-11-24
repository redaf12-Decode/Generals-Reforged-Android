/*
 * StoragePreflight for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Ported from the Android port's storage implementation (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/StoragePreflight.java).
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

/**
 * Makes the engine's storage ready before the engine starts, and says which path failed when it
 * cannot.
 *
 * <p>The native start-up ({@code PosixMain.cpp}, {@code establishUserDataStorage}) does the same
 * work and is the authority - it is the code that actually runs on a device, and it reports the
 * {@code errno}. This class runs first, in the launcher, for two reasons: a failure reaches the
 * player as a message on the setup screen instead of a silent exit, and the write/read/delete test
 * happens before the activity switch rather than inside the game's start-up.
 *
 * <p>Nothing here touches a file it did not create: the probe writes one name of its own, reads it
 * back, and removes it. An existing save, replay, {@code Options.ini} or {@code Registry.ini} is left
 * exactly as it is - the directories are only ever made, never cleared.
 *
 * <p>Pure Java, so the rule is unit-tested on the host (the probe is the same {@link File} API the
 * device uses).
 */
public final class StoragePreflight {

    /** The probe's file name in each directory it checks. */
    public static final String PROBE_NAME = ".storage-probe";

    private static final byte[] PROBE_CONTENTS = "zh-storage-probe\n".getBytes(java.nio.charset.StandardCharsets.UTF_8);

    private StoragePreflight() {
    }

    /** What the preparation did. {@code failure} is null exactly when {@code ok}. */
    public static final class Result {
        public final boolean ok;
        /** The exact failing path and the reason, in words, when {@code ok} is false. */
        public final String failure;
        /** The directories this run had to make; empty on every later launch. */
        public final List<String> created;

        Result(boolean ok, String failure, List<String> created) {
            this.ok = ok;
            this.failure = failure;
            this.created = created;
        }
    }

    /**
     * Creates the user data directory and its four subdirectories and proves each one can hold a
     * file: write, read back, compare, remove.
     *
     * <p>All five are checked rather than only the root, because that is what the engine uses: a
     * {@code Save} that exists but cannot be written is the failure this is for, and {@code mkdir}
     * succeeding does not prove it.
     */
    public static Result prepare(File filesDir) {
        List<String> created = new ArrayList<>();
        if (filesDir == null) {
            return new Result(false, "No internal storage directory was given.", created);
        }
        for (File directory : InternalStorageLayout.userDataDirectories(filesDir)) {
            if (directory.isDirectory()) {
                continue;
            }
            if (!directory.mkdirs() && !directory.isDirectory()) {
                return new Result(false, "Could not create " + directory.getAbsolutePath()
                        + ". The app's internal storage is unavailable or full.", created);
            }
            created.add(directory.getAbsolutePath());
        }
        for (File directory : InternalStorageLayout.userDataDirectories(filesDir)) {
            String failure = probe(directory);
            if (failure != null) {
                return new Result(false, failure, created);
            }
        }
        return new Result(true, null, created);
    }

    /**
     * Whether the staged game folder can be played from: it is a directory, and Zero Hour's
     * {@code INIZH.big} is in it.
     *
     * <p>The archive test is case-insensitive, matching the engine's own case-insensitive lookup
     * ({@code zh_access}) and {@link GameFolderValidator}. The base game is checked by
     * {@link GameFolderValidator} when the folder is picked, and by the engine when it loads; this is
     * the last look before the engine starts.
     */
    public static Result verifyGameData(File gameRoot) {
        List<String> none = new ArrayList<>();
        if (gameRoot == null) {
            return new Result(false, "No game folder is staged.", none);
        }
        if (!gameRoot.isDirectory()) {
            return new Result(false, "The game folder " + gameRoot.getAbsolutePath()
                    + " does not exist. Pick the Zero Hour folder again.", none);
        }
        String[] children = gameRoot.list();
        if (children == null) {
            return new Result(false, "The game folder " + gameRoot.getAbsolutePath()
                    + " cannot be read. Pick the Zero Hour folder again.", none);
        }
        for (String child : children) {
            if (child.equalsIgnoreCase(GameFolderValidator.ZERO_HOUR_ARCHIVE)) {
                return new Result(true, null, none);
            }
        }
        return new Result(false, "The game folder " + gameRoot.getAbsolutePath()
                + " has no " + GameFolderValidator.ZERO_HOUR_ARCHIVE
                + ". The copy is incomplete; pick the Zero Hour folder again.", none);
    }

    /** Writes, reads back and removes the probe; null when the directory can hold a file. */
    private static String probe(File directory) {
        File probe = new File(directory, PROBE_NAME);
        try {
            try (OutputStream out = new FileOutputStream(probe)) {
                out.write(PROBE_CONTENTS);
            }
            byte[] readBack = new byte[PROBE_CONTENTS.length];
            int read;
            try (InputStream in = new FileInputStream(probe)) {
                read = in.read(readBack);
            }
            if (read != PROBE_CONTENTS.length || !java.util.Arrays.equals(readBack, PROBE_CONTENTS)) {
                return "The file written to " + probe.getAbsolutePath()
                        + " did not read back unchanged. The storage is not reliable.";
            }
        } catch (IOException e) {
            return "Could not write to " + directory.getAbsolutePath() + ": " + e.getMessage();
        } finally {
            // Only ever this file: a delete failure is not a save's problem.
            if (probe.exists() && !probe.delete()) {
                probe.deleteOnExit();
            }
        }
        return null;
    }
}
