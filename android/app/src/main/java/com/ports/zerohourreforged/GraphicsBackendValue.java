/*
 * GraphicsBackendValue for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

/**
 * The two graphics backend names, and the rule that reads one from a string.
 *
 * <p>Pure Java (no {@code android.*}) on purpose: the launcher, the preference store and the native
 * environment all have to agree on exactly which spellings mean GLES, and a rule that can only be
 * checked on a device is a rule that is not checked. {@code GraphicsBackendValueTest} runs this on
 * the host.
 */
public final class GraphicsBackendValue {

    /** The existing SDL_GPU path. */
    public static final String VULKAN = "vulkan";

    /** The new SDL OpenGL ES path. */
    public static final String GLES = "gles";

    private GraphicsBackendValue() {
    }

    /**
     * The canonical spelling of [value]: [GLES] for the OpenGL ES spellings, [VULKAN] otherwise.
     *
     * <p>Anything unrecognised is Vulkan, which keeps an existing installation on the behaviour it
     * had before the setting existed.
     */
    public static String normalise(String value) {
        if (value == null) {
            return VULKAN;
        }
        final String trimmed = value.trim();
        if (trimmed.equalsIgnoreCase(GLES)
                || trimmed.equalsIgnoreCase("gles3")
                || trimmed.equalsIgnoreCase("opengl")
                || trimmed.equalsIgnoreCase("opengles")
                || trimmed.equalsIgnoreCase("opengl es")
                || trimmed.equalsIgnoreCase("es")) {
            return GLES;
        }
        return VULKAN;
    }

    public static boolean isGles(String value) {
        return GLES.equals(normalise(value));
    }

    public static boolean isVulkan(String value) {
        return VULKAN.equals(normalise(value));
    }
}
