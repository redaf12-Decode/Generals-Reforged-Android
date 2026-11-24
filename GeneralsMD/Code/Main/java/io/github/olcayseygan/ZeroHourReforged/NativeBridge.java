/*
 * NativeBridge for Zero Hour Reforged JNI callbacks
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.util.Log;

import java.lang.ref.WeakReference;

/**
 * The static door between the game's C++ and the activity. Native code calls pickFolder and
 * pickGeneralsFolder; the activity answers through the three native methods below, which are
 * implemented in PosixInstallRoot.cpp and wake the game thread waiting on the picker.
 *
 * <p>The activity is held through a {@link WeakReference} on purpose. This class is static by
 * necessity (JNI resolves {@code NativeBridge} by name and calls static methods), and a static
 * strong reference to an Activity is a leak: the reference outlives the activity, keeps its whole
 * view hierarchy alive, and would hand native code a destroyed instance after a recreation. The
 * activity registers itself in {@code onCreate} and clears itself in {@code onDestroy}; a native
 * call that arrives in between a destroy and the next create reports that the activity is not
 * running instead of touching a dead one.
 */
public final class NativeBridge {

    private static final String TAG = "ZeroHourReforged";

    private static volatile WeakReference<NativeActivity> sActivity = new WeakReference<>(null);

    private NativeBridge() {
    }

    public static void setActivity(NativeActivity activity) {
        sActivity = new WeakReference<>(activity);
    }

    /** Clears the reference, but only when it is still this activity's: never a newer instance's. */
    public static void clearActivity(NativeActivity activity) {
        NativeActivity current = sActivity.get();
        if (current == activity) {
            sActivity = new WeakReference<>(null);
        }
    }

    public static NativeActivity getActivity() {
        return sActivity.get();
    }

    /** Asks for the Zero Hour folder. */
    public static void pickFolder(String title) {
        NativeActivity activity = sActivity.get();
        if (activity == null) {
            Log.e(TAG, "no activity to pick a folder with");
            nativeOnFolderError("The game's activity is not running.");
            return;
        }
        activity.requestFolderPick(title, false);
    }

    /** Asks for the original Generals folder, when Zero Hour's base game is elsewhere. */
    public static void pickGeneralsFolder(String title) {
        NativeActivity activity = sActivity.get();
        if (activity == null) {
            Log.e(TAG, "no activity to pick a folder with");
            nativeOnFolderError("The game's activity is not running.");
            return;
        }
        activity.requestFolderPick(title, true);
    }

    public static String getInternalDataPath() {
        NativeActivity activity = sActivity.get();
        return activity != null ? activity.getFilesDir().getAbsolutePath() : "";
    }

    // Implemented in GameEngineDevice/Source/PosixDevice/Install/PosixInstallRoot.cpp.
    public static native void nativeOnFolderChosen(String path);

    public static native void nativeOnGeneralsFolderChosen(String path);

    public static native void nativeOnFolderError(String error);
}
