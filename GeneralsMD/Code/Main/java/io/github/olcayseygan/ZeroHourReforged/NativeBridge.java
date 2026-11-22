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
    private static int sPickerType; // 0 = Zero Hour, 1 = Generals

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
     * Called from native code to pick Zero Hour folder (static callback version)
     * @param title Dialog title
     */
    public static void pickFolder(String title) {
        if (sActivity == null) {
            Log.e(TAG, "NativeActivity not set");
            return;
        }
        sPickerType = 0;
        sActivity.pickZeroHourFolder(new NativeActivity.FolderPickerCallback() {
            @Override
            public void onFolderChosen(String path) {
                onFolderChosen(path);
            }

            @Override
            public void onFolderError(String error) {
                onFolderError(error);
            }
        });
    }

    /**
     * Called from native code to pick Generals folder (static callback version)
     * @param title Dialog title
     */
    public static void pickGeneralsFolder(String title) {
        if (sActivity == null) {
            Log.e(TAG, "NativeActivity not set");
            return;
        }
        sPickerType = 1;
        sActivity.pickGeneralsFolder(new NativeActivity.FolderPickerCallback() {
            @Override
            public void onFolderChosen(String path) {
                onGeneralsFolderChosen(path);
            }

            @Override
            public void onFolderError(String error) {
                onFolderError(error);
            }
        });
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
     * JNI callback: SAF folder picker returned a folder (Zero Hour)
     */
    public static void onFolderChosen(String path) {
        Log.i(TAG, "onFolderChosen: " + path);
        if (sFolderCallback != null) {
            sFolderCallback.onFolderChosen(path);
            sFolderCallback = null;
        }
    }

    /**
     * JNI callback: SAF folder picker returned a folder (Generals)
     */
    public static void onGeneralsFolderChosen(String path) {
        Log.i(TAG, "onGeneralsFolderChosen: " + path);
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