/*
 * GameLaunchGate for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.util.Log;

import java.util.concurrent.atomic.AtomicBoolean;

/**
 * The process-wide answer to "is a game already running?", so one process never starts two.
 *
 * <p>The engine is a single global instance: its start-up takes a process-wide lock file, installs
 * signal handlers and keeps its state in globals. A second {@code NativeActivity} in the same
 * process would start a second engine on top of the first, which is why the manifest makes the game
 * activity {@code singleTop} and this gate is the second line of defence (a task restore, a stale
 * shortcut, or a bug that starts it twice all land here).
 *
 * <p>Two flags, both process-scoped and holding no Activity:
 *
 * <ul>
 *   <li>{@link #beginLaunch()} is the launcher's "I am starting the game" claim. It stops a double
 *       tap from starting two activities, and is released when the launcher comes back to the front
 *       (or the start fails).
 *   <li>{@link #claimGameStart()} is the game activity's "this process now owns the engine" claim,
 *       released when the game activity is destroyed.
 * </ul>
 */
public final class GameLaunchGate {

    private static final String TAG = "ZeroHourReforged";

    private static final AtomicBoolean sLaunchInFlight = new AtomicBoolean(false);
    private static final AtomicBoolean sGameStarted = new AtomicBoolean(false);

    private GameLaunchGate() {
    }

    /** Claims the launcher's start. False when a start is already in flight: do nothing. */
    public static boolean beginLaunch() {
        return sLaunchInFlight.compareAndSet(false, true);
    }

    /** Releases a start that did not happen (a validation failure, or no picker available). */
    public static void cancelLaunch() {
        sLaunchInFlight.set(false);
    }

    /** The launcher is in front again: the previous start is over, whatever its outcome. */
    public static void launcherResumed() {
        sLaunchInFlight.set(false);
    }

    /**
     * Claims the engine for this process. False when a game is already running here, which the
     * caller treats as a duplicate launch and does not initialize.
     */
    public static boolean claimGameStart() {
        boolean claimed = sGameStarted.compareAndSet(false, true);
        if (!claimed) {
            Log.w(TAG, "a game is already running in this process: not starting another");
        }
        return claimed;
    }

    /** The game activity is gone: the next launch may initialize the engine again. */
    public static void releaseGameStart() {
        sGameStarted.set(false);
    }

    /** Whether a game activity owns the engine in this process. */
    public static boolean gameStarted() {
        return sGameStarted.get();
    }
}
