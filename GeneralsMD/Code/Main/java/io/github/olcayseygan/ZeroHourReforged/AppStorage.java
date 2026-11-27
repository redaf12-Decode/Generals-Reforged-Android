/*
 * AppStorage for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * The three storage roots the Android port uses, and the rule that keeps them apart.
 *
 * <pre>
 * APPLICATION_STORAGE  Context.getExternalFilesDir(null)
 *                      /storage/emulated/0/Android/data/&lt;applicationId&gt;/files
 *                      the app's own working files: the extracted APK overlay, logs,
 *                      launcher configuration and generated metadata.  Never the game
 *                      installation and never a second copy of it.
 *
 * SELECTED_GAME_STORAGE the folder the player picked (with All Files Access).  The engine
 *                      reads the original .big archives, maps and art from here.  Nothing is
 *                      copied into APPLICATION_STORAGE.
 *
 * USER_DATA_STORAGE    /storage/emulated/0/zerohourreforged
 *                      the engine's own user files: Options.ini, Registry.ini, Save/,
 *                      Replays/, ArchivedReplays/, Logs/ and the optional ReforgedArt/.
 *                      A separate user-visible location, not redirected into
 *                      APPLICATION_STORAGE.  The old "zerohourReforged" spelling is
 *                      migrated on first launch and is never written again.
 * </pre>
 *
 * <p>Pure Java (no {@code android.*}) on purpose: the layout is a rule, and a rule that can only be
 * checked on a device is a rule that is not checked.  {@code Tests/android-storage/StorageTests}
 * runs this on the host.
 */
public final class AppStorage {

    /** The application-owned overlay, extracted from {@code assets/overlay}. */
    public static final String OVERLAY_DIR = "overlay";

    /** Application-owned diagnostics. */
    public static final String LOGS_DIR = "logs";

    /** Application-owned launcher configuration and generated metadata. */
    public static final String CONFIG_DIR = "config";

    /** The player's upscaled-art overlay, when one is installed (below USER_DATA_STORAGE). */
    public static final String ART_DIR = "ReforgedArt";

    /** The engine's user-data directory, below the shared-storage root. */
    public static final String USER_DATA_DIR = "zerohourreforged";

    /** The spelling used before the lower-case canonical name; read once, then migrated. */
    public static final String LEGACY_USER_DATA_DIR = "zerohourReforged";

    /** The subdirectories the engine writes into, in the order the native start-up makes them. */
    public static final String[] USER_DATA_SUBDIRECTORIES = {
        "Save", "Replays", "ArchivedReplays", "Logs",
    };

    private AppStorage() {
    }

    /** The application-owned overlay directory. */
    public static File overlayDir(File externalFilesDir) {
        return new File(externalFilesDir, OVERLAY_DIR);
    }

    /** The application-owned log directory. */
    public static File logsDir(File externalFilesDir) {
        return new File(externalFilesDir, LOGS_DIR);
    }

    /** The application-owned configuration directory. */
    public static File configDir(File externalFilesDir) {
        return new File(externalFilesDir, CONFIG_DIR);
    }

    /** The cached answer of the Reforged art verification (see {@link ReforgedArt#scan(File, File)}). */
    public static File artVerifyCache(File externalFilesDir) {
        return new File(configDir(externalFilesDir), "reforged-art.txt");
    }

    /**
     * The player's art overlay: a user-owned folder below USER_DATA_STORAGE, never the app's
     * overlay and never the game installation.
     */
    public static File artDir(File externalStorageRoot) {
        return new File(userDataRoot(externalStorageRoot), ART_DIR);
    }

    /** Every directory the application owns and creates at start-up. */
    public static List<File> appDirectories(File externalFilesDir) {
        List<File> directories = new ArrayList<>();
        directories.add(externalFilesDir);
        directories.add(overlayDir(externalFilesDir));
        directories.add(logsDir(externalFilesDir));
        directories.add(configDir(externalFilesDir));
        return directories;
    }

    /**
     * The engine's user-data directory: {@code <shared storage>/zerohourreforged}.  The engine's
     * logical spelling is {@code 0/zerohourreforged}; the {@code 0} is the shared-storage volume
     * name, not a directory, so the absolute path is the volume's own root plus this leaf.
     */
    public static File userDataRoot(File externalStorageRoot) {
        return new File(externalStorageRoot, USER_DATA_DIR);
    }

    /** The old spelling, read once for migration and never written by the current build. */
    public static File legacyUserDataRoot(File externalStorageRoot) {
        return new File(externalStorageRoot, LEGACY_USER_DATA_DIR);
    }

    /** The user-data root, the four engine subdirectories and the optional art overlay. */
    public static List<File> userDataDirectories(File externalStorageRoot) {
        List<File> directories = new ArrayList<>();
        File root = userDataRoot(externalStorageRoot);
        directories.add(root);
        for (String name : USER_DATA_SUBDIRECTORIES) {
            directories.add(new File(root, name));
        }
        directories.add(artDir(externalStorageRoot));
        return directories;
    }

    /**
     * Whether {@code child} is {@code parent} or below it, comparing canonical paths so a
     * {@code ..} segment cannot make an outside path look inside.
     */
    public static boolean isUnder(File child, File parent) {
        if (child == null || parent == null) {
            return false;
        }
        try {
            String childPath = child.getCanonicalPath();
            String parentPath = parent.getCanonicalPath();
            return childPath.equals(parentPath) || childPath.startsWith(parentPath + File.separator);
        } catch (java.io.IOException e) {
            return false;
        }
    }

    /**
     * Whether a packaged asset's relative path can be appended to a directory: not empty, not
     * absolute, no {@code ".."} segment and no backslash (a separator in the engine's spelling, not
     * in a POSIX path).  A path that fails this is not deployed at all.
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
}
