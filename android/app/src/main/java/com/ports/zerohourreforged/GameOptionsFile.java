/*
 * GameOptionsFile for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.Context;
import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * Writes the launcher's render size and screen fit into the engine's {@code Options.ini}.
 *
 * <p>The launcher already stores the choice for its own UI and passes {@code -xres/-yres} on the
 * command line.  {@code Options.ini} is the engine's persistent record of the same choice: the
 * in-game options screen reads and writes it, and a later start without the flags would otherwise
 * fall back to the engine's 800x600 default.  The screen fit has no flag at all - {@code
 * FullscreenScaling} is the engine's own key for it, 1 keeping the picture's shape with black bars
 * and 0 stretching it - so the file is the only place the renderer can read it from.  Only those
 * two lines change; every other setting, comment and blank line is kept.
 *
 * <p>A missing file is seeded from the APK's {@code Assets/DefaultOptions.ini} first.  Writing a
 * file that contains only {@code Resolution} would stop the engine's own first-run seed and lose
 * every default, so a missing template leaves the file alone.
 */
public final class GameOptionsFile {

    private static final String TAG = "GeneralsAndroid";

    static final String FILE_NAME = "Options.ini";
    static final String SCALING_KEY = "FullscreenScaling";
    static final String TEMPLATE_ASSET = "Assets/DefaultOptions.ini";

    private GameOptionsFile() {
    }

    /** The engine's user-data {@code Options.ini}, or null when shared storage is unavailable. */
    static File file(Context context) {
        final String path = GameBootstrap.userDataPath(context);
        return path == null ? null : new File(path, FILE_NAME);
    }

    /**
     * Persists the selected size.  Returns false only when the file could not be written; a missing
     * template or storage grant is logged and left for the engine's own first-run seed.
     */
    public static boolean writeResolution(Context context, String resolution) {
        final File options = file(context);
        if (options == null) {
            Log.w(TAG, "OPTIONS_RESOLUTION: no user-data directory");
            return false;
        }
        final String template = options.isFile() ? null : template(context);
        if (!options.isFile() && template == null) {
            Log.w(TAG, "OPTIONS_RESOLUTION: no " + options + " and no " + TEMPLATE_ASSET);
            return false;
        }
        return writeResolution(options, template, resolution);
    }

    /** Persists the screen fit ({@code bars} or {@code stretch}), as {@link #writeResolution}. */
    public static boolean writeScaling(Context context, String scaling) {
        final File options = file(context);
        if (options == null) {
            Log.w(TAG, "OPTIONS_SCALING: no user-data directory");
            return false;
        }
        final String template = options.isFile() ? null : template(context);
        if (!options.isFile() && template == null) {
            Log.w(TAG, "OPTIONS_SCALING: no " + options + " and no " + TEMPLATE_ASSET);
            return false;
        }
        return writeScaling(options, template, scaling);
    }

    /**
     * The file-level half, separate from Android so the host tests can drive it.  {@code template}
     * is used only when {@code options} does not exist.
     */
    static boolean writeResolution(File options, String template, String resolution) {
        final List<String> current = linesFor(options, template);
        if (current == null) {
            return false;
        }
        final List<String> updated = updateResolution(current, resolution);
        if (updated.equals(current) && options.isFile()) {
            return true;
        }
        return writeLines(options, updated);
    }

    /** The file-level half of the screen fit, as {@link #writeResolution(File, String, String)}. */
    static boolean writeScaling(File options, String template, String scaling) {
        final List<String> current = linesFor(options, template);
        if (current == null) {
            return false;
        }
        final List<String> updated = updateScaling(current, scaling);
        if (updated.equals(current) && options.isFile()) {
            return true;
        }
        return writeLines(options, updated);
    }

    /** The file's own lines, or the template's when it is missing; null when there is neither. */
    private static List<String> linesFor(File options, String template) {
        if (options.isFile()) {
            return readLines(options);
        }
        return template != null ? linesOf(template) : null;
    }

    /**
     * The new line list.  Pure, so the host tests cover the formatting without a device.
     *
     * <p>Automatic removes the key: with no {@code Resolution} line the engine resolves the panel's
     * own size, which is what Automatic means.  Duplicate keys collapse to one, because the engine
     * stores preferences in a map and a second line would be an ambiguity the player never chose.
     */
    static List<String> updateResolution(List<String> lines, String resolution) {
        final String normalised = DisplayResolution.normalise(resolution);
        if (DisplayResolution.isAuto(normalised)) {
            return withoutKey(lines, "Resolution");
        }
        return withKey(lines, "Resolution",
                DisplayResolution.width(normalised) + " " + DisplayResolution.height(normalised));
    }

    /**
     * The new line list for the screen fit.  Pure, and always a line: both choices are the player's,
     * where Automatic was the absence of one.
     */
    static List<String> updateScaling(List<String> lines, String scaling) {
        return withKey(lines, SCALING_KEY, DisplayScaling.engineValue(scaling));
    }

    private static List<String> withKey(List<String> lines, String key, String value) {
        final List<String> updated = new ArrayList<>(lines.size() + 1);
        boolean wrote = false;
        for (String line : lines) {
            if (!key.equalsIgnoreCase(keyOf(line))) {
                updated.add(line);
                continue;
            }
            if (!wrote) {
                updated.add(key + " = " + value);
                wrote = true;
            }
        }
        if (!wrote) {
            updated.add(key + " = " + value);
        }
        return updated;
    }

    private static List<String> withoutKey(List<String> lines, String key) {
        final List<String> updated = new ArrayList<>(lines.size());
        for (String line : lines) {
            if (!key.equalsIgnoreCase(keyOf(line))) {
                updated.add(line);
            }
        }
        return updated;
    }

    private static String keyOf(String line) {
        if (line == null) {
            return "";
        }
        final int separator = line.indexOf('=');
        return separator < 0 ? "" : line.substring(0, separator).trim();
    }

    private static List<String> linesOf(String text) {
        final List<String> lines = new ArrayList<>();
        if (text == null || text.isEmpty()) {
            return lines;
        }
        final String[] split = text.split("\r?\n", -1);
        for (int i = 0; i < split.length; i++) {
            // A trailing newline produces one empty element; it is not a blank line of its own.
            if (i == split.length - 1 && split[i].isEmpty()) {
                break;
            }
            lines.add(split[i]);
        }
        return lines;
    }

    private static List<String> readLines(File file) {
        final List<String> lines = new ArrayList<>();
        try (BufferedReader reader = new BufferedReader(
                new InputStreamReader(new FileInputStream(file), StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) {
                lines.add(line);
            }
            return lines;
        } catch (IOException e) {
            Log.w(TAG, "OPTIONS_RESOLUTION: cannot read " + file, e);
            return null;
        }
    }

    private static String template(Context context) {
        try (InputStream input = context.getAssets().open(TEMPLATE_ASSET)) {
            final StringBuilder text = new StringBuilder();
            final char[] buffer = new char[4096];
            try (InputStreamReader reader = new InputStreamReader(input, StandardCharsets.UTF_8)) {
                int read;
                while ((read = reader.read(buffer)) > 0) {
                    text.append(buffer, 0, read);
                }
            }
            return text.toString();
        } catch (IOException e) {
            Log.w(TAG, "OPTIONS_RESOLUTION: cannot read " + TEMPLATE_ASSET, e);
            return null;
        }
    }

    private static boolean writeLines(File file, List<String> lines) {
        final File parent = file.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
            Log.w(TAG, "OPTIONS_RESOLUTION: cannot create " + parent);
            return false;
        }
        final File temporary = new File(file.getPath() + ".tmp");
        try (OutputStreamWriter writer = new OutputStreamWriter(
                new FileOutputStream(temporary), StandardCharsets.UTF_8)) {
            for (String line : lines) {
                writer.write(line);
                writer.write('\n');
            }
        } catch (IOException e) {
            temporary.delete();
            Log.w(TAG, "OPTIONS_RESOLUTION: cannot write " + temporary, e);
            return false;
        }
        try {
            java.nio.file.Files.move(
                    temporary.toPath(),
                    file.toPath(),
                    java.nio.file.StandardCopyOption.REPLACE_EXISTING,
                    java.nio.file.StandardCopyOption.ATOMIC_MOVE);
            return true;
        } catch (IOException | UnsupportedOperationException atomicFailed) {
            try {
                java.nio.file.Files.move(
                        temporary.toPath(),
                        file.toPath(),
                        java.nio.file.StandardCopyOption.REPLACE_EXISTING);
                return true;
            } catch (IOException e) {
                temporary.delete();
                Log.w(TAG, "OPTIONS_RESOLUTION: cannot replace " + file, e);
                return false;
            }
        }
    }
}
