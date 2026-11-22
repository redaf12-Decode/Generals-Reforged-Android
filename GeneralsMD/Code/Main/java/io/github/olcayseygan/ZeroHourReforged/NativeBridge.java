/*
 * NativeBridge for Zero Hour Reforged JNI callbacks
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.util.Log;

public class NativeBridge {

    private static final String TAG = "ZeroHourReforged";
    private static NativeActivity sActivity;
    private static FolderPickerCallback sFolderCallback;

    public interface FolderPickerCallback {
        void onFolderChosen(String path);
        void onFolderError(String error);
    }

    public static void setActivity(NativeActivity activity) {
        sActivity = activity;
    }

    public static NativeActivity getActivity() {
        return sActivity;
    }

    /**
     * Called from native code to pick Zero Hour folder
     */
    public static void pickZeroHourFolder(FolderPickerCallback callback) {
        if (sActivity == null) {
            Log.e(TAG, "NativeActivity not set");
            if (callback != null) callback.onFolderError("Activity not initialized");
            return;
        }
        sActivity.pickZeroHourFolder(callback);
    }

    /**
     * Called from native code to pick Generals folder
     */
    public static void pickGeneralsFolder(FolderPickerCallback callback) {
        if (sActivity == null) {
            Log.e(TAG, "NativeActivity not set");
            if (callback != null) callback.onFolderError("Activity not initialized");
            return;
        }
        sActivity.pickGeneralsFolder(callback);
    }

    /**
     * Called from native code to vibrate
     */
    public static void vibrate(long durationMs) {
        if (sActivity != null) {
            sActivity.vibrate(durationMs);
        }
    }

    /**
     * Called from native code to open URL
     */
    public static void openUrl(String url) {
        if (sActivity != null) {
            sActivity.openUrl(url);
        }
    }

    /**
     * Called from native code to show toast
     */
    public static void showToast(String message) {
        if (sActivity != null) {
            sActivity.showToast(message);
        }
    }

    /**
     * JNI callback: SAF folder picker returned a folder
     */
    public static void onFolderChosen(String path) {
        Log.i(TAG, "onFolderChosen: " + path);
        if (sFolderCallback != null) {
            sFolderCallback.onFolderChosen(path);
            sFolderCallback = null;
        }
    }

    /**
     * JNI callback: SAF folder picker error
     */
    public static void onFolderError(String error) {
        Log.e(TAG, "onFolderError: " + error);
        if (sFolderCallback != null) {
            sFolderCallback.onFolderError(error);
            sFolderCallback = null;
        }
    }

    /**
     * Set folder picker callback (called from native before launching picker)
     */
    public static void setFolderPickerCallback(FolderPickerCallback callback) {
        sFolderCallback = callback;
    }

    /**
     * Get internal data directory path
     */
    public static String getInternalDataPath() {
        if (sActivity != null) {
            return sActivity.getFilesDir().getAbsolutePath();
        }
        return "";
    }

    /**
     * Get cache directory path
     */
    public static String getCachePath() {
        if (sActivity != null) {
            return sActivity.getCacheDir().getAbsolutePath();
        }
        return "";
    }

    /**
     * Check if external storage is available
     */
    public static boolean isExternalStorageAvailable() {
        return android.os.Environment.getExternalStorageState().equals(android.os.Environment.MEDIA_MOUNTED);
    }

    /**
     * Get external storage directory (legacy, may not work on Android 10+)
     */
    public static String getExternalStoragePath() {
        return android.os.Environment.getExternalStorageDirectory().getAbsolutePath();
    }
}