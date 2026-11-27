/*
 * TouchDebugMarker for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.IOException;

/**
 * The opt-in switch for the gesture layer's {@code [gxtouch]} diagnostics.
 *
 * <p>The native side reads its switch once, from a marker file in the game folder (see
 * {@code SdlTouchGesture.cpp}), because the engine has already changed directory into the selected
 * game data by the time a finger arrives and it has no other channel to the launcher. So the switch
 * this class writes is that file: creating it turns the overlay and the log lines on, deleting it
 * turns them off on the next launch. Nothing is kept in preferences, because a second copy of the
 * answer could disagree with the file the engine actually reads.
 *
 * <p>This is the battlefield's diagnostic overlay - gesture phase, finger, engine pointer and
 * camera anchor - and it is unrelated to the floating shortcut toolbox.
 */
final class TouchDebugMarker {

    private static final String TAG = "GeneralsAndroid";

    /** The name the native side looks for, relative to the game folder. */
    static final String FILE_NAME = "gx_touch_debug.txt";

    private TouchDebugMarker() {
    }

    /** The marker for a game folder, or null when no folder is remembered. */
    static File fileFor(File gameRoot) {
        return gameRoot == null ? null : new File(gameRoot, FILE_NAME);
    }

    /**
     * Whether the marker exists for the remembered game folder. A launcher without a folder has no
     * marker, which is also what the engine would see.
     */
    static boolean isEnabled(Context context) {
        File marker = fileFor(GameFolderStore.gamePath(context));
        return marker != null && marker.isFile();
    }

    /**
     * Creates or deletes the marker. Returns false when it could not be done - an unwritable folder,
     * or no folder at all - so the switch can be left showing what is really there.
     */
    static boolean setEnabled(Context context, boolean enabled) {
        File marker = fileFor(GameFolderStore.gamePath(context));
        if (marker == null) {
            return false;
        }
        try {
            if (enabled) {
                File parent = marker.getParentFile();
                if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                    return false;
                }
                return marker.isFile() || marker.createNewFile();
            }
            return !marker.exists() || marker.delete();
        } catch (IOException | SecurityException e) {
            Log.w(TAG, "could not change " + FILE_NAME, e);
            return false;
        }
    }
}
