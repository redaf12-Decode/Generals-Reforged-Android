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
 * Writes the launcher's render size into the engine's {@code Options.ini}.
 *
 * <p>The launcher already stores the choice for its own UI and passes {@code -xres/-yres} on the
 * command line.  {@code Options.ini} is the engine's persistent record of the same choice: the
 * in-game options screen reads and writes it, and a later start without the flags would otherwise
 * fall back to the engine's 800x600 default.  Only the {@code Resolution} line changes; every other
 * setting, comment and blank line is kept.
 *
 * <p>A missing file is seeded from the APK's {@code Assets/DefaultOptions.ini} first.  Writing a
 * file that contains only {@code Resolution} would stop the engine's own first-run seed and lose
 * every default, so a missing template leaves the file alone.
 */
public final class GameOptionsFile {

    private static final String TAG = "GeneralsAndroid";

    static final String FILE_NAME = "Options.ini";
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

    /**
     * The file-level half, separate from Android so the host tests can drive it.  {@code template}
     * is used only when {@code options} does not exist.
     */
    static boolean writeResolution(File options, String template, String resolution) {
        final List<String> current;
        if (options.isFile()) {
            current = readLines(options);
            if (current == null) {
                return false;
            }
        } else if (template != null) {
            current = linesOf(template);
        } else {
            return false;
        }
        final List<String> updated = updateResolution(current, resolution);
        if (updated.equals(current) && options.isFile()) {
            return true;
        }
        return writeLines(options, updated);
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
        final boolean automatic = DisplayResolution.isAuto(normalised);
        final String value = "Resolution = " + DisplayResolution.width(normalised) + " "
                + DisplayResolution.height(normalised);
        final List<String> updated = new ArrayList<>(lines.size() + 1);
        boolean wrote = false;
        for (String line : lines) {
            if (!"Resolution".equalsIgnoreCase(keyOf(line))) {
                updated.add(line);
                continue;
            }
            if (!automatic && !wrote) {
                updated.add(value);
                wrote = true;
            }
        }
        if (!automatic && !wrote) {
            updated.add(value);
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
