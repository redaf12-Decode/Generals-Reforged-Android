/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2025 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.

package com.ports.zerohourreforged;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;

/**
 * The render sizes the launcher offers, and how one is stored.
 *
 * <p>These are the game's own resolutions, not the display's: the phone's surface is always the
 * panel's size, and the engine renders into a back buffer of the chosen size which the Vulkan and
 * GLES presenters scale up to the panel. A smaller buffer is therefore faster and softer, and
 * "Automatic" asks for no buffer at all - the game draws at the panel's own resolution, which is
 * what it did before this setting existed.
 *
 * <p>This is the engine's own list too: {@code GeneralsMD/Code/GameEngine/Include/Common/
 * RenderSizes.h} holds the same sizes, the game's options menu offers them back and draws each one
 * as asked. The two are compared by {@code GeneralsMD/Code/Tests/run_render_sizes_test.sh}, so a
 * size added here alone would be a choice the game cannot show. Nothing under 800x600 is offered:
 * that is the size the game's layouts were drawn at, and the engine keeps a font at its designed
 * size below it, so the lettering would overflow its boxes.
 *
 * <p>Stored as the size itself ({@code "1280x720"}), not as an index: the list may grow or be
 * reordered, and a stored index would then silently change the player's choice. Anything not in
 * the list - including {@code null}, an empty string and a hand-edited value - normalises to
 * {@link #AUTO}, which is also the default.
 *
 * <p>Pure Java on purpose (no {@code android.*}, no {@code R}): {@code Tests/android-storage} runs
 * this on the host, and the launcher's Kotlin resolves each mode's label from {@link Mode#id}.
 */
public final class DisplayResolution {

    /** Render at the panel's own resolution: the engine's default, and the default here. */
    public static final String AUTO = "auto";

    /** One offered size. {@link #id} is what the launcher's string lookup keys on. */
    public static final class Mode {
        public final String id;
        public final int width;
        public final int height;

        Mode(String id, int width, int height) {
            this.id = id;
            this.width = width;
            this.height = height;
        }

        /** The stored form: {@code "1280x720"}. */
        public String key() {
            return width + "x" + height;
        }

        @Override
        public String toString() {
            return key();
        }
    }

    private static final List<Mode> MODES;

    static {
        List<Mode> modes = new ArrayList<>();
        modes.add(new Mode("svga", 800, 600));
        modes.add(new Mode("xga", 1024, 768));
        modes.add(new Mode("xga_plus", 1152, 864));
        modes.add(new Mode("hd", 1280, 720));
        modes.add(new Mode("wxga", 1280, 800));
        modes.add(new Mode("sxga_minus", 1280, 960));
        modes.add(new Mode("sxga", 1280, 1024));
        modes.add(new Mode("fwxga", 1366, 768));
        modes.add(new Mode("wxga_plus", 1440, 900));
        modes.add(new Mode("hd_plus", 1600, 900));
        modes.add(new Mode("uxga", 1600, 1200));
        modes.add(new Mode("wsxga_plus", 1680, 1050));
        modes.add(new Mode("fhd", 1920, 1080));
        modes.add(new Mode("wuxga", 1920, 1200));
        modes.add(new Mode("qhd", 2560, 1440));
        modes.add(new Mode("uhd", 3840, 2160));
        MODES = Collections.unmodifiableList(modes);
    }

    private DisplayResolution() {
    }

    /** Every offered size, in the order the launcher draws them: smallest first. */
    public static List<Mode> modes() {
        return MODES;
    }

    /** The mode with this {@link Mode#id}, or null. */
    public static Mode modeWithId(String id) {
        for (Mode mode : MODES) {
            if (mode.id.equals(id)) {
                return mode;
            }
        }
        return null;
    }

    /** The accepted forms of a stored value, normalised to {@link #AUTO} or a mode's key. */
    public static String normalise(String value) {
        if (value == null) {
            return AUTO;
        }
        final String trimmed = value.trim();
        if (trimmed.isEmpty() || trimmed.equalsIgnoreCase(AUTO)) {
            return AUTO;
        }
        final Mode mode = parse(trimmed);
        return mode != null ? mode.key() : AUTO;
    }

    /**
     * The mode a key names, accepting any separator and any spacing ({@code "1280x720"},
     * {@code "1280 X 720"}, {@code "1280×720"}); null when the size is not one of the offered ones.
     */
    public static Mode parse(String value) {
        if (value == null) {
            return null;
        }
        final String[] parts = value.trim().toLowerCase(Locale.US).split("[x×*\\s]+");
        if (parts.length != 2) {
            return null;
        }
        final int width;
        final int height;
        try {
            width = Integer.parseInt(parts[0].trim());
            height = Integer.parseInt(parts[1].trim());
        } catch (NumberFormatException notANumber) {
            return null;
        }
        for (Mode mode : MODES) {
            if (mode.width == width && mode.height == height) {
                return mode;
            }
        }
        return null;
    }

    /** Whether this value asks for no separate buffer at all. */
    public static boolean isAuto(String value) {
        return AUTO.equals(normalise(value));
    }

    /** The buffer's width, or 0 when the value is {@link #AUTO} or unknown. */
    public static int width(String value) {
        final Mode mode = parse(normalise(value));
        return mode != null ? mode.width : 0;
    }

    /** The buffer's height, or 0 when the value is {@link #AUTO} or unknown. */
    public static int height(String value) {
        final Mode mode = parse(normalise(value));
        return mode != null ? mode.height : 0;
    }
}
