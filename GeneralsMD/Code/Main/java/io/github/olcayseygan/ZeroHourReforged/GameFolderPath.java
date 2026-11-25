/*
 * GameFolderPath for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.File;
import java.io.IOException;
import java.util.Locale;

/**
 * Turns a selected or persisted folder reference into the real path the engine will use.
 *
 * <p>The picker supplies an absolute path already; this class only canonicalizes it and repairs the
 * one bad shape an older selection could leave behind: a path with the primary-storage root's
 * {@code storage/} component duplicated.  A SAF {@code content://} URI is never turned into a
 * filesystem path; it is reported as an unsupported selection so the caller can ask for a real
 * folder instead of claiming that a game file is missing.
 *
 * <p>Pure Java, so the path rule is host-tested.
 */
public final class GameFolderPath {

    private GameFolderPath() {
    }

    /** Whether a stored value is a SAF tree/document URI rather than a filesystem path. */
    public static boolean isSafUri(String raw) {
        return raw != null && raw.trim().toLowerCase(Locale.ROOT).startsWith("content://");
    }

    /** The canonical path of a file, falling back to the absolute path when canonicalization fails. */
    public static File canonical(File folder) {
        if (folder == null) {
            return null;
        }
        try {
            return folder.getCanonicalFile();
        } catch (IOException e) {
            return folder.getAbsoluteFile();
        }
    }

    /**
     * Resolves a selected path against the device's primary-storage root.  Returns null for an
     * empty value or a SAF URI; the caller must report those separately from a missing file.
     */
    public static File resolve(String raw, File externalRoot) {
        if (raw == null) {
            return null;
        }
        String text = raw.trim();
        if (text.isEmpty() || isSafUri(text)) {
            return null;
        }
        return repairDuplicateStorage(canonical(new File(text)), canonical(externalRoot));
    }

    /** Prefer the real folder when a saved path repeats the primary-storage root's name. */
    public static File repairDuplicateStorage(File folder, File externalRoot) {
        if (folder == null || externalRoot == null) {
            return folder;
        }
        String duplicated = externalRoot.getAbsolutePath() + File.separator + "storage" + File.separator;
        String path = folder.getAbsolutePath();
        if (path.startsWith(duplicated)) {
            File candidate = canonical(new File(externalRoot, path.substring(duplicated.length())));
            if (candidate.isDirectory()) {
                return candidate;
            }
        }
        return folder;
    }
}
