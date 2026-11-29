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

package com.ports.zerohourreforged;

/**
 * What an OpenGL ES context reported about the GPU behind it, read from {@code GL_RENDERER},
 * {@code GL_VENDOR} and {@code GL_VERSION} on a temporary off-screen context.
 *
 * <p>The renderer string is the only GPU name Android gives a launcher: it comes from the driver
 * itself, so it names the graphics processor rather than the phone.  It is never derived from
 * {@code Build.MODEL} - a phone's marketing name says nothing about which GPU its SoC carries.
 *
 * <p>{@link #UNAVAILABLE} is a real value, not an error: a device whose driver refused a context
 * reports that it could not be asked, and the screen says so instead of guessing.
 */
public final class GlesRenderer {

    /** The answer when no context could be created; {@link #isAvailable()} is false. */
    public static final GlesRenderer UNAVAILABLE = new GlesRenderer(null, null, null, 0);

    /** {@code GL_RENDERER}, e.g. {@code "Adreno (TM) 740"}; null when unavailable. */
    public final String renderer;

    /** {@code GL_VENDOR}, e.g. {@code "Qualcomm"}; null when unavailable. */
    public final String vendor;

    /** {@code GL_VERSION}, e.g. {@code "OpenGL ES 3.2 V@061.0 (GIT@...)"}; null when unavailable. */
    public final String version;

    /**
     * The version the driver's own string names, packed {@code major << 16 | minor} - the packing
     * {@code ConfigurationInfo.reqGlEsVersion} and {@link AndroidRequirements} use.  0 when the
     * string did not say.
     */
    public final int glesVersion;

    public GlesRenderer(String renderer, String vendor, String version, int glesVersion) {
        this.renderer = blankToNull(renderer);
        this.vendor = blankToNull(vendor);
        this.version = blankToNull(version);
        this.glesVersion = glesVersion;
    }

    /** Whether the driver answered with a renderer name. */
    public boolean isAvailable() {
        return renderer != null;
    }

    /**
     * The {@code major.minor} in a {@code GL_VERSION} string, packed the way {@code ConfigurationInfo}
     * packs it; 0 when the string does not start with {@code OpenGL ES x.y}.
     *
     * <p>Read rather than assumed: drivers append their own build tags to the string, and the first
     * token pair is the only part the specification fixes.
     */
    public static int parseGlesVersion(String glVersion) {
        if (glVersion == null) {
            return 0;
        }
        // "OpenGL ES 3.2 V@..." - the prefix is fixed by the GLES specification.
        final String prefix = "OpenGL ES ";
        String text = glVersion.trim();
        if (!text.startsWith(prefix)) {
            return 0;
        }
        text = text.substring(prefix.length());
        int major = 0;
        int minor = 0;
        int index = 0;
        int digits = 0;
        while (index < text.length() && Character.isDigit(text.charAt(index))) {
            major = major * 10 + (text.charAt(index) - '0');
            index++;
            digits++;
        }
        if (digits == 0 || index >= text.length() || text.charAt(index) != '.') {
            return 0;
        }
        index++;
        digits = 0;
        while (index < text.length() && Character.isDigit(text.charAt(index))) {
            minor = minor * 10 + (text.charAt(index) - '0');
            index++;
            digits++;
        }
        if (digits == 0 || major <= 0) {
            return 0;
        }
        return (major << 16) | (minor & 0xffff);
    }

    private static String blankToNull(String value) {
        if (value == null) {
            return null;
        }
        String trimmed = value.trim();
        return trimmed.isEmpty() ? null : trimmed;
    }
}
