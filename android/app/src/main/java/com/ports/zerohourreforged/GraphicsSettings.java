/*
 * GraphicsSettings for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.List;

/**
 * The player's graphics choices: which backend the game starts with, and the last report of each
 * graphics test.
 *
 * <p>Its own preferences file so it never collides with the appearance or game-folder stores, and
 * {@code MODE_PRIVATE} so another application cannot change what the game renders with. The value
 * is written by the launcher and read by {@link NativeActivity} before the game process starts; the
 * game never reads it again, so a running session cannot change its device.
 */
public final class GraphicsSettings {

    private static final String PREFERENCES = "graphics";
    private static final String KEY_BACKEND = "backend";
    private static final String KEY_RESOLUTION = "resolution";
    private static final String KEY_SCALING = "scaling";
    private static final String KEY_RESULT_PREFIX = "result_";
    private static final String KEY_CAMERA_ZOOM_OUT = "camera_zoom_out";
    private static final String KEY_CAMERA_ZOOM_IN = "camera_zoom_in";

    private GraphicsSettings() {
    }

    /** The renderer a fresh installation starts with: the build's preferred one. */
    public static String compiledBackend() {
        return defaultBackend();
    }

    /** The renderers this APK contains, in the build's order; the first is the default. */
    public static List<String> bundledBackends() {
        return GraphicsBackendValue.bundled(BuildConfig.GRAPHICS_BACKENDS);
    }

    /** {@link #bundledBackends()} for callers that hold a Context; the list is a build capability. */
    public static List<String> bundledBackends(Context context) {
        return bundledBackends();
    }

    /** The renderer the build prefers when the player has not chosen one. */
    public static String defaultBackend() {
        final List<String> bundled = bundledBackends();
        final String preferred = GraphicsBackendValue.normalise(BuildConfig.DEFAULT_GRAPHICS_BACKEND);
        return bundled.contains(preferred) ? preferred : bundled.get(0);
    }

    /** Whether this APK contains [backend]. */
    public static boolean supportsBackend(String backend) {
        return GraphicsBackendValue.supportsBundled(BuildConfig.GRAPHICS_BACKENDS, backend);
    }

    /** {@link #supportsBackend(String)} for a caller that holds a Context. */
    public static boolean supportsBackend(Context context, String backend) {
        return supportsBackend(backend);
    }

    /**
     * The backend to start the game with: the player's saved choice when this APK contains it, and
     * the build's default otherwise.  A single-renderer APK therefore still starts the renderer it
     * was built with, however old the preference is; a unified APK honours the choice.
     */
    public static String backend(Context context) {
        final String stored = GraphicsBackendValue.normalise(
                preferences(context).getString(KEY_BACKEND, defaultBackend()));
        return supportsBackend(stored) ? stored : defaultBackend();
    }

    /** The preference the installation held, for diagnostics only; never used to start the game. */
    public static String requestedBackend(Context context) {
        return GraphicsBackendValue.normalise(
                preferences(context).getString(KEY_BACKEND, defaultBackend()));
    }

    /** The one line the startup journal and logcat carry for the renderer decision. */
    public static String backendDiagnostic(Context context) {
        final String requested = requestedBackend(context);
        final String selected = backend(context);
        return "bundled=" + String.join(",", bundledBackends()) + " default=" + compiledBackend()
                + " requested=" + requested + " selected=" + selected;
    }

    /**
     * Persists a choice only when this APK contains that renderer.  Returns false for an
     * unsupported choice instead of writing a value the native library cannot honour.
     */
    public static boolean setBackend(Context context, String backend) {
        if (!supportsBackend(backend)) {
            preferences(context).edit().remove(KEY_BACKEND).apply();
            return false;
        }
        preferences(context).edit()
                .putString(KEY_BACKEND, GraphicsBackendValue.normalise(backend))
                .apply();
        return true;
    }

    /**
     * The render size the game should draw at, a [DisplayResolution] key or
     * [DisplayResolution#AUTO] (the default) for the panel's own resolution.
     */
    public static String resolution(Context context) {
        return DisplayResolution.normalise(
                preferences(context).getString(KEY_RESOLUTION, DisplayResolution.AUTO));
    }

    public static void setResolution(Context context, String resolution) {
        preferences(context).edit()
                .putString(KEY_RESOLUTION, DisplayResolution.normalise(resolution))
                .apply();
    }

    /**
     * How the picture fills the screen when its shape is not the panel's: a [DisplayScaling] key,
     * [DisplayScaling#BARS] (the default) or [DisplayScaling#STRETCH].
     */
    public static String scaling(Context context) {
        return DisplayScaling.normalise(
                preferences(context).getString(KEY_SCALING, DisplayScaling.BARS));
    }

    public static void setScaling(Context context, String scaling) {
        preferences(context).edit()
                .putString(KEY_SCALING, DisplayScaling.normalise(scaling))
                .apply();
    }

    /** The zoom-out cap, as a percentage of the game's own furthest zoom ({@link CameraLimits}). */
    public static int cameraZoomOut(Context context) {
        return CameraLimits.normaliseZoomOut(
                preferences(context).getInt(KEY_CAMERA_ZOOM_OUT, CameraLimits.DEFAULT));
    }

    public static void setCameraZoomOut(Context context, int percent) {
        preferences(context).edit()
                .putInt(KEY_CAMERA_ZOOM_OUT, CameraLimits.normaliseZoomOut(percent))
                .apply();
    }

    /** The zoom-in cap, as a percentage of the game's own closest zoom ({@link CameraLimits}). */
    public static int cameraZoomIn(Context context) {
        return CameraLimits.normaliseZoomIn(
                preferences(context).getInt(KEY_CAMERA_ZOOM_IN, CameraLimits.DEFAULT));
    }

    public static void setCameraZoomIn(Context context, int percent) {
        preferences(context).edit()
                .putInt(KEY_CAMERA_ZOOM_IN, CameraLimits.normaliseZoomIn(percent))
                .apply();
    }

    /** The last report for [backend], or an empty string when it has not been tested. */
    public static String result(Context context, String backend) {
        if (!supportsBackend(backend)) {
            return "";
        }
        final String key = KEY_RESULT_PREFIX + GraphicsBackendValue.normalise(backend);
        final String value = preferences(context).getString(key, "");
        return value == null ? "" : value;
    }

    public static void setResult(Context context, String backend, String report) {
        if (!supportsBackend(backend)) {
            return;
        }
        final String key = KEY_RESULT_PREFIX + GraphicsBackendValue.normalise(backend);
        preferences(context).edit()
                .putString(key, report == null ? "" : report)
                .apply();
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }
}
