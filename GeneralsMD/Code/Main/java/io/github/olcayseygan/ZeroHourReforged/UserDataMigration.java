/*
 * UserDataMigration for Zero Hour Reforged (Android)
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

/**
 * Moves the pre-lower-case user-data folder to the canonical
 * {@code /storage/emulated/0/zerohourreforged} without losing a player's settings or saves.
 *
 * <p>The old build used {@code zerohourReforged}.  Android's shared storage is case-sensitive on
 * some devices and case-insensitive on others, so treating the two spellings as the same folder is
 * not safe.  The migration renames when it can (one filesystem, atomic), and otherwise copies only
 * the files the new folder does not already have.  It never overwrites a file in the new folder and
 * never deletes the old folder: a failed or partial migration leaves the original intact for the
 * next launch.
 *
 * <p>Pure Java, so the rule is host-tested.
 */
public final class UserDataMigration {

    private UserDataMigration() {
    }

    /** What the migration did, in words the launcher can log. */
    public static final class Result {
        public final boolean ok;
        public final boolean moved;
        public final boolean merged;
        public final int copied;
        public final String failure;

        Result(boolean ok, boolean moved, boolean merged, int copied, String failure) {
            this.ok = ok;
            this.moved = moved;
            this.merged = merged;
            this.copied = copied;
            this.failure = failure;
        }

        public boolean changed() {
            return moved || copied > 0;
        }
    }

    /**
     * Migrates {@code zerohourReforged} to {@code zerohourreforged}.  A no-op when there is no old
     * folder; the canonical folder is created by {@link StoragePreflight} afterwards.
     */
    public static Result migrate(File sharedStorageRoot) {
        if (sharedStorageRoot == null) {
            return new Result(true, false, false, 0, null);
        }
        File legacy = AppStorage.legacyUserDataRoot(sharedStorageRoot);
        File canonical = AppStorage.userDataRoot(sharedStorageRoot);
        if (!legacy.isDirectory() || legacy.equals(canonical)) {
            return new Result(true, false, false, 0, null);
        }
        if (!canonical.exists()) {
            if (legacy.renameTo(canonical)) {
                return new Result(true, true, false, 0, null);
            }
        }
        if (!canonical.isDirectory() && !canonical.mkdirs() && !canonical.isDirectory()) {
            return new Result(false, false, false, 0,
                    "Could not create " + canonical.getAbsolutePath() + " while migrating "
                            + legacy.getAbsolutePath() + ".");
        }
        int[] copied = {0};
        String failure = copyMissing(legacy, canonical, copied);
        if (failure != null) {
            return new Result(false, false, true, copied[0], failure);
        }
        return new Result(true, false, true, copied[0], null);
    }

    /** Copies every file under {@code from} that is missing under {@code to}; never overwrites. */
    private static String copyMissing(File from, File to, int[] copied) {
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
            } else if (child.isFile() && !target.exists()) {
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

    private static void copy(File from, File to) throws IOException {
        File parent = to.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs() && !parent.isDirectory()) {
            throw new IOException("cannot create " + parent.getAbsolutePath());
        }
        try (InputStream in = new FileInputStream(from);
             OutputStream out = new FileOutputStream(to)) {
            byte[] buffer = new byte[65536];
            int read;
            while ((read = in.read(buffer)) > 0) {
                out.write(buffer, 0, read);
            }
        }
        if (!to.setLastModified(from.lastModified())) {
            // Not fatal: the contents are what matter, and a failed timestamp is not data loss.
        }
    }
}
