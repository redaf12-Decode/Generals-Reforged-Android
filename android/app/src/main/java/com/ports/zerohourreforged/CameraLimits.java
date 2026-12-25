/*
 * CameraLimits for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

/**
 * How far the player's own zoom may reach, as two percentages of the game's own limits.
 *
 * <p>The engine gave the wheel one fixed range per map: out to 2.9 times the map's camera height, in
 * to 1.25 times {@code GameData.ini}'s {@code MinCameraHeight}, and the touch pinch out to the map's
 * height. On a phone that range is the difference between seeing a base and seeing one squad, so the
 * launcher hands the engine {@code -cameraZoomOut} and {@code -cameraZoomIn} and the player sets both
 * here. 100% is the game's own reach, which is also the default and what a run without these switches
 * does; {@link #ZOOM_OUT_MIN} is 100 because a cap tighter than the height the map opens at would cut
 * into the framing its author chose, and the engine holds the same floor.
 *
 * <p>Zoom-in reads the other way round - the engine divides by it - so 200% on that row means "twice
 * as close as the game allowed", which is the question a player is actually asking.
 *
 * <p>Pure Java, no {@code android.*}: the host tests in {@code Tests/android-storage} drive these
 * ranges and {@link LaunchArguments} without a device, and the engine's own {@code CommandLine.cpp}
 * clamps to the same 25..400 window.
 */
public final class CameraLimits {

    /** The game's own limits: no switch is passed, and 100% is what this means on both rows. */
    public static final int DEFAULT = 100;

    public static final int ZOOM_OUT_MIN = 100;
    public static final int ZOOM_OUT_MAX = 300;
    public static final int ZOOM_IN_MIN = 50;
    public static final int ZOOM_IN_MAX = 300;

    /** One slider step's worth of change; the two rows use the same ladder. */
    public static final int STEP = 25;

    private CameraLimits() {
    }

    /** The furthest the pinch may go, as a percentage of the game's own ceiling. */
    public static int normaliseZoomOut(int percent) {
        return snap(percent, ZOOM_OUT_MIN, ZOOM_OUT_MAX);
    }

    /** How close the wheel may get, as a percentage of the game's own closest zoom. */
    public static int normaliseZoomIn(int percent) {
        return snap(percent, ZOOM_IN_MIN, ZOOM_IN_MAX);
    }

    /** Whether this value is the game's own reach, in which case no switch is passed. */
    public static boolean isDefault(int percent) {
        return percent == DEFAULT;
    }

    /** How many steps a row's ladder holds, for a slider's {@code steps} count. */
    public static int steps(int min, int max) {
        return (max - min) / STEP;
    }

    private static int snap(int percent, int min, int max) {
        if (percent <= min) {
            return min;
        }
        if (percent >= max) {
            return max;
        }
        final int snapped = min + Math.round((percent - min) / (float) STEP) * STEP;
        return snapped < min ? min : Math.min(snapped, max);
    }
}
