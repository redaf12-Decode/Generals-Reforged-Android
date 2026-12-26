/*
 * GraphicsBackendValue for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import java.util.ArrayList;
import java.util.List;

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
     * The renderers a build contains, from a comma-separated capability list (the unified APK
     * names both, a single-renderer APK names one).  Order is kept and duplicates dropped, so the
     * first entry is the build's default; an empty or unreadable list degrades to Vulkan, the
     * behaviour every installation had before the list existed.
     */
    public static List<String> bundled(String csv) {
        final List<String> backends = new ArrayList<>();
        if (csv != null) {
            for (String part : csv.split("[,\\s]+")) {
                if (part.isEmpty()) {
                    continue;
                }
                final String backend = normalise(part);
                if (!backends.contains(backend)) {
                    backends.add(backend);
                }
            }
        }
        if (backends.isEmpty()) {
            backends.add(VULKAN);
        }
        return backends;
    }

    /** Whether [requested] is one of the renderers a build contains. */
    public static boolean supportsBundled(String bundledCsv, String requested) {
        return bundled(bundledCsv).contains(normalise(requested));
    }

    /**
     * The report a probe writes when this build does not contain [requested], naming the renders it
     * does contain.  Never starts native code.
     */
    public static String unsupportedReport(List<String> available, String requested) {
        return "UNSUPPORTED\nbackend: " + normalise(requested)
                + "\ncompiled: " + (available == null || available.isEmpty() ? VULKAN : String.join(",", available))
                + "\nstage: capability\nreason: this build does not contain that renderer";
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
