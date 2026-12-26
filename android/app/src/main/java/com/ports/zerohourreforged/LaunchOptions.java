/*
 * LaunchOptions for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.Context;
import android.content.SharedPreferences;

/**
 * The Home page's launch switches: the two checkboxes that add a switch to the engine's command line.
 *
 * <p>Its own preferences file, and {@code MODE_PRIVATE}, like the graphics store: the launcher writes
 * these and {@link NativeActivity} reads them when it builds SDL's arguments, before the game process
 * starts. The engine reads both switches at start-up, so a running session cannot change them, and
 * neither is ever written into the game's own {@code Options.ini}.
 *
 * <p>They are stored rather than passed as the launch Intent's {@code args} extra because that extra
 * is the developer's own line: a switch a player can flip belongs beside the camera and render-size
 * rows, which are persisted the same way and read by the same {@code getArguments()}.
 */
public final class LaunchOptions {

    private static final String PREFERENCES = "launch";
    private static final String KEY_QUICK_START = "quick_start";
    private static final String KEY_SKIP_INTRO = "skip_intro";

    private LaunchOptions() {
    }

    /**
     * Whether the engine is started with {@code -quickstart}: no shell map and no window animation.
     * The player's choice from the launcher's Home page; false by default, so the command line is
     * the one a player started before the checkbox existed.
     */
    public static boolean quickStart(Context context) {
        return preferences(context).getBoolean(KEY_QUICK_START, false);
    }

    public static void setQuickStart(Context context, boolean enabled) {
        preferences(context).edit().putBoolean(KEY_QUICK_START, enabled).apply();
    }

    /**
     * Whether the engine is started with {@code -nologo}: straight to the menu, with no logo and no
     * opening video. False by default, so the intro plays unless the player turns it off.
     */
    public static boolean skipIntro(Context context) {
        return preferences(context).getBoolean(KEY_SKIP_INTRO, false);
    }

    public static void setSkipIntro(Context context, boolean enabled) {
        preferences(context).edit().putBoolean(KEY_SKIP_INTRO, enabled).apply();
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
    }
}
