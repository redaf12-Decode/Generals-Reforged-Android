/*
 * StoragePreflight for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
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
 * Makes the directories the engine needs before it starts, and proves each one can hold a file.
 *
 * <p>Nothing here touches a file it did not create: the probe writes one name of its own, reads it
 * back, and removes it.  An existing save, replay, {@code Options.ini} or {@code Registry.ini} is
 * left exactly as it is - the directories are only ever made, never cleared.
 *
 * <p>Pure Java, so the rule is unit-tested on the host (the probe is the same {@link File} API the
 * device uses).
 */
public final class StoragePreflight {

    /**
     * The probe's prefix.  The name is made unique by {@link File#createTempFile}, which also
     * creates it exclusively: a fixed name could truncate and delete a player's own file.
     */
    public static final String PROBE_PREFIX = ".storage-probe-";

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
     * Creates each directory and proves it can hold a file: write, read back, compare, remove.
     *
     * <p>Every directory is checked rather than only the root, because that is what the engine
     * uses: a {@code Save} that exists but cannot be written is the failure this is for, and
     * {@code mkdir} succeeding does not prove it.
     */
    public static Result prepare(List<File> directories) {
        List<String> created = new ArrayList<>();
        if (directories == null || directories.isEmpty()) {
            return new Result(false, "No storage directory was given.", created);
        }
        for (File directory : directories) {
            if (directory == null) {
                return new Result(false, "A required storage directory is missing.", created);
            }
            if (directory.isDirectory()) {
                continue;
            }
            if (!directory.mkdirs() && !directory.isDirectory()) {
                return new Result(false, "Could not create " + directory.getAbsolutePath()
                        + ". Shared storage is unavailable or full.", created);
            }
            created.add(directory.getAbsolutePath());
        }
        for (File directory : directories) {
            String failure = probe(directory);
            if (failure != null) {
                return new Result(false, failure, created);
            }
        }
        return new Result(true, null, created);
    }

    /** Writes, reads back and removes a uniquely named probe; null when the directory can hold a file. */
    private static String probe(File directory) {
        File probe = null;
        try {
            probe = File.createTempFile(PROBE_PREFIX, ".tmp", directory);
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
            // Only the file this probe created: a pre-existing file of any name is never touched.
            if (probe != null && probe.exists() && !probe.delete()) {
                probe.deleteOnExit();
            }
        }
        return null;
    }
}
