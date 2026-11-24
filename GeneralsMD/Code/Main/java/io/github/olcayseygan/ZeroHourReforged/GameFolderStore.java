/*
 * GameFolderStore for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * Adapted from the Android port's setup screen (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/GameFolderStore.java): this port
 * runs the engine against the player's own folder (a real path, read with "all files access")
 * rather than against a staged copy, so the store remembers the folder instead of a staging
 * directory.
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.Properties;

/**
 * Remembers the folder the player picked, so the picker runs once.
 *
 * <p>What is persisted is the real path the picker's tree URI maps onto, the name the provider gave
 * it, and the tree URI itself (whose read grant is taken as a persistable grant, so it survives a
 * restart). The path is what the engine is rooted at; the grant is kept so the folder stays
 * readable through the provider even if "all files access" is revoked.
 *
 * <p>The record is a properties file in the application's files directory rather than
 * {@code SharedPreferences}: the launcher and the game run in separate processes (the game process
 * is replaced for every run, see {@code NativeActivity.onDestroy}), and a process caches its
 * preferences, so a write in one process is not reliably seen in the other. A small file read on
 * demand is always current, and the write is atomic (a temporary file renamed over the old one) so
 * a process death mid-write leaves the previous record intact.
 *
 * <p>{@link #isReady} is the start-up check: a folder that is still readable, whose Zero Hour and
 * base game still validate. A revoked permission, a deleted or moved folder, or an incomplete
 * install all make it false, and the setup screen asks for the folder again.
 */
public final class GameFolderStore {

    private static final String TAG = "ZeroHourReforged";
    private static final String FILE_NAME = "game_folder.properties";
    private static final String KEY_SOURCE_PATH = "source_path";
    private static final String KEY_SOURCE_NAME = "source_name";
    private static final String KEY_TREE_URI = "tree_uri";

    /**
     * The walk's limits. The Zero Hour folder is at most two levels below a picked parent (First
     * Decade), so a deeper or larger tree is not a game install; capping the walk keeps a folder
     * such as a whole SD card from turning the launcher's refresh into a scan of the volume.
     */
    private static final int MAX_WALK_DEPTH = 4;
    private static final int MAX_WALK_FILES = 20000;

    private GameFolderStore() {
    }

    private static File storeFile(Context context) {
        return new File(context.getFilesDir(), FILE_NAME);
    }

    private static Properties load(Context context) {
        Properties properties = new Properties();
        File file = storeFile(context);
        if (!file.isFile()) {
            return properties;
        }
        try (InputStream in = new FileInputStream(file)) {
            properties.load(in);
        } catch (IOException e) {
            Log.w(TAG, "could not read the remembered game folder", e);
        }
        return properties;
    }

    private static boolean save(Context context, Properties properties) {
        File file = storeFile(context);
        File temporary = new File(file.getParentFile(), file.getName() + ".tmp");
        try (OutputStream out = new FileOutputStream(temporary)) {
            properties.store(out, "Zero Hour Reforged game folder");
        } catch (IOException e) {
            Log.e(TAG, "could not write the game folder record", e);
            return false;
        }
        if (temporary.renameTo(file)) {
            return true;
        }
        return file.delete() && temporary.renameTo(file);
    }

    /**
     * Records a freshly picked folder and takes the read grant so it survives a restart. A grant
     * that cannot be persisted is not fatal: the path is readable this run through "all files
     * access", and the next launch asks again only if the folder itself became unreadable.
     */
    public static void remember(Context context, File sourceRoot, String sourceName, Uri treeUri) {
        if (sourceRoot == null) {
            return;
        }
        if (treeUri != null) {
            try {
                context.getContentResolver().takePersistableUriPermission(
                        treeUri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (SecurityException e) {
                Log.w(TAG, "the picked tree's read grant is not persistable", e);
            } catch (RuntimeException e) {
                Log.w(TAG, "could not persist the picked tree's read grant", e);
            }
        }
        Properties properties = load(context);
        properties.setProperty(KEY_SOURCE_PATH, sourceRoot.getAbsolutePath());
        properties.setProperty(KEY_SOURCE_NAME,
                sourceName != null && !sourceName.isEmpty() ? sourceName : sourceRoot.getName());
        if (treeUri != null) {
            properties.setProperty(KEY_TREE_URI, treeUri.toString());
        }
        save(context, properties);
    }

    /** The picked folder, or null when no folder has been chosen. */
    public static File sourceRoot(Context context) {
        String value = load(context).getProperty(KEY_SOURCE_PATH);
        return value != null && !value.isEmpty() ? new File(value) : null;
    }

    /** The picked folder's display name, for the setup screen. */
    public static String sourceName(Context context) {
        return load(context).getProperty(KEY_SOURCE_NAME);
    }

    /** The picked tree URI, or null when the folder was recorded without one. */
    public static Uri treeUri(Context context) {
        String value = load(context).getProperty(KEY_TREE_URI);
        return value != null && !value.isEmpty() ? Uri.parse(value) : null;
    }

    /** What the picked folder holds: Zero Hour, the base game, neither, and where to root it. */
    public static GameFolderValidator.Verdict validation(Context context) {
        File root = sourceRoot(context);
        if (root == null) {
            return GameFolderValidator.validate(new ArrayList<String>());
        }
        return GameFolderValidator.validate(relativeFiles(root));
    }

    /**
     * The real directory the engine is rooted at: the Zero Hour folder inside the picked folder. A
     * player who picked the Zero Hour folder itself is rooted at it; one who picked a folder that
     * holds it (Steam's two siblings) is rooted one level down, so the base game the engine looks
     * for with {@code ../} is still beside it. Null when nothing validates.
     */
    public static File engineRoot(Context context) {
        File source = sourceRoot(context);
        if (source == null) {
            return null;
        }
        GameFolderValidator.Verdict verdict = validation(context);
        String prefix = verdict.rootPrefix;
        if (prefix == null) {
            return null;
        }
        if (prefix.isEmpty()) {
            return source;
        }
        return new File(source, prefix.substring(0, prefix.length() - 1));
    }

    /**
     * Whether the game can start now: a folder was picked, it is still readable, and it still holds
     * Zero Hour and the base game. Anything else sends the player back to the setup screen.
     */
    public static boolean isReady(Context context) {
        File root = sourceRoot(context);
        if (root == null || !root.isDirectory() || !root.canRead()) {
            return false;
        }
        return validation(context).isOk();
    }

    /** Forgets the picked folder and its grant; nothing on disk is deleted. */
    public static void clear(Context context) {
        Uri uri = treeUri(context);
        if (uri != null) {
            try {
                context.getContentResolver().releasePersistableUriPermission(
                        uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (SecurityException ignored) {
                // not held any more: nothing to release
            } catch (RuntimeException e) {
                Log.w(TAG, "could not release the picked tree's grant", e);
            }
        }
        if (!storeFile(context).delete() && storeFile(context).exists()) {
            Log.w(TAG, "could not remove the game folder record");
        }
    }

    /** Every file below {@code root}, '/'-separated, bounded by the walk's limits. */
    private static List<String> relativeFiles(File root) {
        List<String> files = new ArrayList<>();
        collect(root, "", 0, files);
        return files;
    }

    private static void collect(File directory, String prefix, int depth, List<String> files) {
        if (depth > MAX_WALK_DEPTH || files.size() >= MAX_WALK_FILES) {
            return;
        }
        File[] children = directory.listFiles();
        if (children == null) {
            return;
        }
        for (File child : children) {
            if (files.size() >= MAX_WALK_FILES) {
                return;
            }
            String path = prefix + child.getName();
            if (child.isDirectory()) {
                collect(child, path + "/", depth + 1, files);
            } else {
                files.add(path);
            }
        }
    }
}
