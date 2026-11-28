/*
 * UserDataMigration for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

/**
 * Moves the user-data folders earlier builds wrote into the current one,
 * {@code /storage/emulated/0/Documents/Generals/Reforged}, without losing a player's settings,
 * saves or replays.
 *
 * <p>The old locations are {@code zerohourreforged} (the lower-case folder the previous build wrote)
 * and {@code zerohourReforged} (the spelling before that).  Android's shared storage is
 * case-sensitive on some devices and case-insensitive on others, so the two spellings are treated as
 * two separate candidates and each is asked whether it exists; on a case-insensitive device the
 * second question answers no once the first folder has been moved, which is exactly right.
 *
 * <p>The rules, because this runs at start-up on data the player cannot re-download:
 *
 * <ul>
 *   <li>A folder is renamed into place when the destination does not exist yet - one filesystem, so
 *       the rename is atomic and the whole folder arrives or none of it does.
 *   <li>Otherwise the folder is merged: only files the destination does not already have are copied,
 *       so a newer save in the new location is never replaced by an older one from the old one.
 *   <li>A file is written to a temporary name beside its destination and renamed into place, so an
 *       interrupted run leaves either no copy or the whole file - never a truncated save that the
 *       next run would then skip.
 *   <li>The old folder is never deleted by the merge path, and never cleaned up afterwards: it is
 *       the player's own directory, and leaving it costs nothing but disk space.
 * </ul>
 *
 * <p>Pure Java, so the rule is host-tested ({@code Tests/android-storage/StorageTests}).
 */
public final class UserDataMigration {

    /** Suffix of the temporary file a copy is written to before it is renamed into place. */
    public static final String PARTIAL_SUFFIX = ".zh-partial";

    private UserDataMigration() {
    }

    /** What the migration did, in words the launcher logs. */
    public static final class Result {
        public final boolean ok;
        /** A legacy folder was renamed into place. */
        public final boolean moved;
        /** Files were copied from a legacy folder into an existing destination. */
        public final boolean merged;
        public final int copied;
        /** The exact failing path and the reason, when {@code ok} is false. */
        public final String failure;
        /** One line for the run journal: moved, merged, or that there was nothing to do. */
        public final String status;

        Result(boolean ok, boolean moved, boolean merged, int copied, String failure, String status) {
            this.ok = ok;
            this.moved = moved;
            this.merged = merged;
            this.copied = copied;
            this.failure = failure;
            this.status = status;
        }

        public boolean changed() {
            return moved || copied > 0;
        }
    }

    /** What one legacy folder's migration did. */
    private static final class Attempt {
        boolean ok;
        boolean moved;
        int copied;
        String failure;

        static Attempt failure(String reason) {
            Attempt attempt = new Attempt();
            attempt.failure = reason;
            return attempt;
        }
    }

    /**
     * Migrates every legacy user-data folder into {@link AppStorage#userDataRoot(File)}.  A no-op
     * when there is no legacy folder; the destination's subdirectories are created by
     * {@link StoragePreflight} afterwards.
     */
    public static Result migrate(File sharedStorageRoot) {
        if (sharedStorageRoot == null) {
            return new Result(true, false, false, 0, null, "no shared storage to migrate");
        }
        File destination = AppStorage.userDataRoot(sharedStorageRoot);
        List<String> done = new ArrayList<>();
        boolean anyMoved = false;
        int copiedTotal = 0;
        for (File legacy : AppStorage.legacyUserDataRoots(sharedStorageRoot)) {
            if (!legacy.isDirectory() || legacy.equals(destination)) {
                continue;
            }
            Attempt attempt = moveOrMerge(legacy, destination);
            if (!attempt.ok) {
                return new Result(false, anyMoved, copiedTotal > 0, copiedTotal, attempt.failure,
                        describe(done));
            }
            if (attempt.moved) {
                anyMoved = true;
                done.add("moved " + legacy.getName());
            } else {
                copiedTotal += attempt.copied;
                done.add("merged " + attempt.copied + " file(s) from " + legacy.getName());
            }
        }
        return new Result(true, anyMoved, copiedTotal > 0, copiedTotal, null, describe(done));
    }

    private static String describe(List<String> done) {
        return done.isEmpty() ? "nothing to migrate" : String.join("; ", done);
    }

    /** Renames {@code legacy} into place, or merges what the destination lacks into it. */
    private static Attempt moveOrMerge(File legacy, File destination) {
        Attempt attempt = new Attempt();
        if (!destination.exists()) {
            // The rename needs the parent chain - Documents/Generals - and is the one operation that
            // cannot leave a half-moved folder behind.
            File parent = destination.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs() && !parent.isDirectory()) {
                return Attempt.failure("Could not create " + parent.getAbsolutePath()
                        + " while migrating " + legacy.getAbsolutePath() + ".");
            }
            if (legacy.renameTo(destination) && destination.isDirectory()) {
                attempt.ok = true;
                attempt.moved = true;
                return attempt;
            }
        }
        if (!destination.isDirectory() && !destination.mkdirs() && !destination.isDirectory()) {
            return Attempt.failure("Could not create " + destination.getAbsolutePath()
                    + " while migrating " + legacy.getAbsolutePath() + ".");
        }
        int[] copied = {0};
        String failure = copyMissing(legacy, destination, copied);
        if (failure != null) {
            attempt.failure = failure;
            return attempt;
        }
        attempt.ok = true;
        attempt.copied = copied[0];
        return attempt;
    }

    /** Copies every file under {@code from} that is missing under {@code to}; never overwrites. */
    static String copyMissing(File from, File to, int[] copied) {
        File[] children = from.listFiles();
        if (children == null) {
            return "Could not read " + from.getAbsolutePath() + " while migrating user data.";
        }
        for (File child : children) {
            File target = new File(to, child.getName());
            if (child.isDirectory()) {
                if (!target.isDirectory() && !target.mkdirs() && !target.isDirectory()) {
                    return "Could not create " + target.getAbsolutePath() + " while migrating user data.";
                }
                String failure = copyMissing(child, target, copied);
                if (failure != null) {
                    return failure;
                }
            } else if (child.isFile() && !target.exists()
                    && !child.getName().endsWith(PARTIAL_SUFFIX)) {
                try {
                    copy(child, target);
                    ++copied[0];
                } catch (IOException e) {
                    return "Could not copy " + child.getAbsolutePath() + " to "
                            + target.getAbsolutePath() + ": " + e.getMessage();
                }
            }
        }
        return null;
    }

    /**
     * Copies through {@code <target>.zh-partial} and renames, so an interruption leaves either no
     * copy or the whole file.  A partial left by a killed run is removed rather than left behind.
     */
    private static void copy(File from, File to) throws IOException {
        File parent = to.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs() && !parent.isDirectory()) {
            throw new IOException("cannot create " + parent.getAbsolutePath());
        }
        File partial = new File(to.getPath() + PARTIAL_SUFFIX);
        try {
            try (InputStream in = new FileInputStream(from);
                 OutputStream out = new FileOutputStream(partial)) {
                byte[] buffer = new byte[65536];
                int read;
                while ((read = in.read(buffer)) > 0) {
                    out.write(buffer, 0, read);
                }
            }
            if (!partial.renameTo(to)) {
                throw new IOException("cannot rename " + partial.getAbsolutePath() + " to "
                        + to.getAbsolutePath());
            }
        } finally {
            if (partial.exists()) {
                // The rename did not happen, so the destination is untouched and nothing was lost.
                partial.delete();
            }
        }
        if (!to.setLastModified(from.lastModified())) {
            // Not fatal: the contents are what matter, and a failed timestamp is not data loss.
        }
    }
}
