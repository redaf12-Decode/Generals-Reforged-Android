/*
 * GeneralsSdlActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.util.Log;

import org.libsdl.app.SDLActivity;

/**
 * The part of the native start-up contract every SDL Activity in this app must provide.
 *
 * <p>{@code AndroidMain.cpp}'s {@code androidSetupJni()} runs for the game and for the graphics
 * probe. It reads the writable roots and the Play timestamp from the current Activity by name, so
 * both activities have to answer the same three methods. Keeping them here means the probe cannot
 * drift from the game's storage rules: both call {@link GameBootstrap}, which is the one place
 * those paths are chosen.
 *
 * <p>This class deliberately does not override SDL's lifecycle. Each subclass keeps its own
 * {@code onCreate}, process suffix and native start-up checks.
 */
public abstract class GeneralsSdlActivity extends SDLActivity {

    private static final String TAG = "GeneralsAndroid";

    /**
     * The Play press, in {@link android.os.SystemClock#elapsedRealtimeNanos()}. NativeActivity
     * fills it from the launcher's Intent; a probe started by the launcher's test button has no
     * Play timestamp and correctly reports zero.
     */
    protected long launchNanos;

    /** The application's own external files directory, or "" when Android did not provide one. */
    public String getAppStoragePath() {
        String path = GameBootstrap.appStoragePath(this);
        return path != null ? path : "";
    }

    /** The engine's user-data directory, or "" when shared storage is unavailable. */
    public String getUserDataPath() {
        String path = GameBootstrap.userDataPath(this);
        return path != null ? path : "";
    }

    /** Zero for the probe; NativeActivity sets it from {@link GameRunJournal#EXTRA_LAUNCH_NANOS}. */
    public long getLaunchElapsedNanos() {
        return launchNanos;
    }

    /**
     * Native progress for an Activity that has no run journal of its own, such as the probe. The
     * game overrides this in NativeActivity; the default is still a real method so the JNI lookup
     * cannot fail with NoSuchMethodError.
     */
    public void reportRunStage(String state, String detail) {
        Log.i(TAG, "NATIVE_STAGE " + (state == null ? "" : state)
                + (detail == null || detail.isEmpty() ? "" : " " + detail));
    }

    /** A native start-up failure. The game overrides this and returns to the launcher. */
    public void reportStartupFailure(String problem) {
        Log.e(TAG, "native start-up failed: " + (problem == null ? "no reason given" : problem));
    }
}
