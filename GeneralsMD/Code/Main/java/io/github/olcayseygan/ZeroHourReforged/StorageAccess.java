/*
 * StorageAccess for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.Settings;
import android.util.Log;

/**
 * The one place that answers whether the app may read the player's game folder and write the
 * user-data directory, and the one place that asks for it.
 *
 * <p>The engine is a POSIX program: it {@code chdir}s into its install root and opens archives with
 * {@code open}/{@code stat}/{@code opendir}.  A Storage Access Framework {@code content://} tree
 * cannot be that root, and a full JNI virtual filesystem over every {@code fopen} in a twenty-year
 * old engine is not something this port has.  The reference Android port
 * ({@code Generals-Android-Port}, branch {@code Afork}) makes the same decision for the same
 * reason: the folder picker is a real-path browser and the app holds "All files access", so the
 * path handed to the engine is a real filesystem path.
 *
 * <p>Distribution implication: {@code MANAGE_EXTERNAL_STORAGE} is a restricted permission on Google
 * Play (it is allowed for file managers, backup and document apps, and requires a declaration
 * form).  This port is distributed as a sideloaded/F-Droid APK, where the permission is granted by
 * the user from Settings.  The alternative - copying gigabytes of the player's own files into app
 * storage on every install - is what this change removes.
 *
 * <p>No media permission is requested: {@code READ_MEDIA_IMAGES} and its siblings grant access to
 * media collections, not to an arbitrary game installation.
 */
public final class StorageAccess {

    private static final String TAG = "GeneralsAndroid";

    private StorageAccess() {
    }

    /** Whether the app currently holds the access the engine's real-path reads and writes need. */
    public static boolean hasAccess(Context context) {
        if (context == null) {
            return false;
        }
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                return Environment.isExternalStorageManager();
            }
            return context.checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE)
                    == PackageManager.PERMISSION_GRANTED;
        } catch (RuntimeException e) {
            // A framework that cannot answer (a host test's shadow, a vendor build) is not a grant.
            Log.w(TAG, "could not read the storage grant", e);
            return false;
        }
    }

    /**
     * Sends the player to the system screen that grants this app access to shared storage.  The
     * caller must re-check {@link #hasAccess} in {@code onResume}: the settings screen returns
     * without a result.
     */
    public static void request(Activity activity) {
        if (activity == null) {
            return;
        }
        Log.i(TAG, "SELECTED_GAME_STORAGE: requesting All files access");
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                intent.setData(Uri.parse("package:" + activity.getPackageName()));
                activity.startActivity(intent);
                return;
            } catch (RuntimeException e) {
                Log.w(TAG, "the per-app All files access screen is unavailable", e);
            }
            try {
                activity.startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                return;
            } catch (RuntimeException e) {
                Log.e(TAG, "no All files access screen on this device", e);
            }
        }
        try {
            activity.startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS)
                    .setData(Uri.parse("package:" + activity.getPackageName())));
        } catch (RuntimeException e) {
            Log.e(TAG, "no application settings screen on this device", e);
        }
    }

    /** The state of the grant, for the startup log. */
    public static String describe(Context context) {
        return hasAccess(context) ? "granted" : "not granted";
    }
}
