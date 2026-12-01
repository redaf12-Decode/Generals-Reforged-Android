/*
 * GraphicsSettings for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.Context;
import android.content.SharedPreferences;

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
    private static final String KEY_RESULT_PREFIX = "result_";

    private GraphicsSettings() {
    }

    /** The backend to start the game with, [GraphicsBackendValue.VULKAN] by default. */
    public static String backend(Context context) {
        if (GraphicsBackendValue.isGles(BuildConfig.DEFAULT_GRAPHICS_BACKEND)) {
            return GraphicsBackendValue.GLES;
        }
        return GraphicsBackendValue.normalise(
                preferences(context).getString(KEY_BACKEND, GraphicsBackendValue.VULKAN));
    }

    public static void setBackend(Context context, String backend) {
        preferences(context).edit()
                .putString(KEY_BACKEND, GraphicsBackendValue.normalise(backend))
                .apply();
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

    /** The last report for [backend], or an empty string when it has not been tested. */
    public static String result(Context context, String backend) {
        final String key = KEY_RESULT_PREFIX + GraphicsBackendValue.normalise(backend);
        final String value = preferences(context).getString(key, "");
        return value == null ? "" : value;
    }

    public static void setResult(Context context, String backend, String report) {
        final String key = KEY_RESULT_PREFIX + GraphicsBackendValue.normalise(backend);
        preferences(context).edit()
                .putString(key, report == null ? "" : report)
                .apply();
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }
}
