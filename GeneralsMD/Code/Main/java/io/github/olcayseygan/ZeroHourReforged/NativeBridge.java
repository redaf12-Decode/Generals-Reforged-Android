/*
 * NativeBridge for Zero Hour Reforged JNI callbacks
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.util.Log;

/**
 * The static door between the game's C++ and the activity.  Native code calls pickFolder and
 * pickGeneralsFolder; the activity answers through the three native methods below, which are
 * implemented in PosixInstallRoot.cpp and wake the game thread waiting on the picker.
 */
public final class NativeBridge {

    private static final String TAG = "ZeroHourReforged";
    private static NativeActivity sActivity;

    private NativeBridge() {
    }

    public static void setActivity(NativeActivity activity) {
        sActivity = activity;
    }

    public static NativeActivity getActivity() {
        return sActivity;
    }

    /** Asks for the Zero Hour folder. */
    public static void pickFolder(String title) {
        NativeActivity activity = sActivity;
        if (activity == null) {
            Log.e(TAG, "no activity to pick a folder with");
            nativeOnFolderError("The game's activity is not running.");
            return;
        }
        activity.requestFolderPick(title, false);
    }

    /** Asks for the original Generals folder, when Zero Hour's base game is elsewhere. */
    public static void pickGeneralsFolder(String title) {
        NativeActivity activity = sActivity;
        if (activity == null) {
            Log.e(TAG, "no activity to pick a folder with");
            nativeOnFolderError("The game's activity is not running.");
            return;
        }
        activity.requestFolderPick(title, true);
    }

    public static String getInternalDataPath() {
        NativeActivity activity = sActivity;
        return activity != null ? activity.getFilesDir().getAbsolutePath() : "";
    }

    // Implemented in GameEngineDevice/Source/PosixDevice/Install/PosixInstallRoot.cpp.
    public static native void nativeOnFolderChosen(String path);

    public static native void nativeOnGeneralsFolderChosen(String path);

    public static native void nativeOnFolderError(String error);
}
