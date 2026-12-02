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

    /**
     * The renderer compiled into this APK.  BuildConfig is the capability the native library was
     * built with; a saved preference can name any string and therefore is never authoritative.
     */
    public static String compiled(String buildConfigValue) {
        return isGles(buildConfigValue) ? GLES : VULKAN;
    }

    /** Whether [requested] names the renderer [compiledBackend] actually contains. */
    public static boolean supports(String compiledBackend, String requested) {
        return compiled(compiledBackend).equals(normalise(requested));
    }

    /**
     * The only backend this APK may start: the compiled one.  An unsupported request is not
     * silently normalised into a different renderer; it resolves to the capability.
     */
    public static String resolve(String compiledBackend, String requested) {
        return supports(compiledBackend, requested)
                ? normalise(requested)
                : compiled(compiledBackend);
    }

    /** The report a probe writes when the APK has no such renderer, without starting native code. */
    public static String unsupportedReport(String compiledBackend, String requested) {
        return "UNSUPPORTED\nbackend: " + normalise(requested)
                + "\ncompiled: " + compiled(compiledBackend)
                + "\nstage: capability\nreason: this APK was built without that renderer";
    }
}
