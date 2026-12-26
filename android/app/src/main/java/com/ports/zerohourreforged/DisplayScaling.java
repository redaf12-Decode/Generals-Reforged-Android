/*
 * DisplayScaling for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

/**
 * How the picture fills the screen when its shape is not the panel's.
 *
 * <p>The engine's render size is the game's own resolution, and the presenters scale that frame up
 * to the panel. A frame of another shape - 800x600 on a 20:9 phone - can either keep its shape and
 * leave black bars beside it, which is how the game has looked since the size became a setting, or
 * be stretched over the whole screen, which a player who would rather fill the panel may prefer.
 *
 * <p>Stored as the name itself ({@code "bars"}, {@code "stretch"}), not as an index, so the list may
 * grow without changing the player's choice; {@code null} and a hand-edited value normalise to
 * {@link #BARS}, the default. The engine reads the same choice from {@code Options.ini}'s
 * {@code FullscreenScaling} line, which is the engine's own key for it (1 keeps the aspect, 0
 * stretches), so the launcher and the game's options screen cannot disagree.
 *
 * <p>Pure Java on purpose (no {@code android.*}, no {@code R}): {@code Tests/android-storage} runs
 * this on the host, and the launcher keys each choice's label on these constants.
 */
public final class DisplayScaling {

    /** The picture keeps its own shape, with black bars beside it. The default. */
    public static final String BARS = "bars";

    /** The picture fills the whole screen, whatever shape it is. */
    public static final String STRETCH = "stretch";

    private DisplayScaling() {
    }

    /** The accepted forms of a stored value, normalised to {@link #BARS} or {@link #STRETCH}. */
    public static String normalise(String value) {
        if (value == null) {
            return BARS;
        }
        final String trimmed = value.trim();
        if (trimmed.equalsIgnoreCase(STRETCH) || trimmed.equals("0")) {
            return STRETCH;
        }
        return BARS;
    }

    /** Whether this value asks for the picture to fill the screen. */
    public static boolean isStretch(String value) {
        return STRETCH.equals(normalise(value));
    }

    /** The {@code Options.ini} value for this choice: {@code "1"} keeps the aspect, {@code "0"} stretches. */
    public static String engineValue(String value) {
        return isStretch(value) ? "0" : "1";
    }
}
