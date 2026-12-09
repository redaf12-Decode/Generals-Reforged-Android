/*
 * GeneralsSdlActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.Context;
import android.util.Log;
import android.view.SurfaceHolder;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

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

    /**
     * SDL's surface, with the GPU device's handshake around it. Android takes the surface away on
     * its UI thread, and SDL releases the Vulkan window there; the frame must let the window go
     * first, or a draw in between meets a lost surface. The native side waits until it has
     * (SdlGpuFrame.cpp). A GLES build has no such functions, and the calls are ignored there.
     */
    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context) {
            @Override
            public void surfaceDestroyed(SurfaceHolder holder) {
                callNativeSurfaceGoing();
                super.surfaceDestroyed(holder);
            }

            @Override
            public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                super.surfaceChanged(holder, format, width, height);
                callNativeSurfaceBack();
            }
        };
    }

    private static native void nativeSurfaceGoing();

    private static native void nativeSurfaceBack();

    private static boolean surfaceHooksMissing;

    private static void callNativeSurfaceGoing() {
        try {
            nativeSurfaceGoing();
        } catch (UnsatisfiedLinkError e) {
            reportMissingSurfaceHooks("nativeSurfaceGoing");
        }
    }

    private static void callNativeSurfaceBack() {
        try {
            nativeSurfaceBack();
        } catch (UnsatisfiedLinkError e) {
            reportMissingSurfaceHooks("nativeSurfaceBack");
        }
    }

    private static void reportMissingSurfaceHooks(String name) {
        if (!surfaceHooksMissing) {
            surfaceHooksMissing = true;
            Log.i(TAG, "no " + name + " in this build: the surface is SDL's alone");
        }
    }
}
