/*
 * LogFiles for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.io.Reader;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.nio.CharBuffer;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.TimeZone;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * The diagnostic files the launcher can share without adb, and the rules that keep them away from
 * the player's game data.
 *
 * <ul>
 *   <li>{@code crash.log} and {@code crash-prev.log} in the app's private files directory, written
 *       by the native signal handler at library-load time (and by the Java uncaught-exception
 *       handler when a library never loads).</li>
 *   <li>{@code logs/generals-stderr.log} and {@code logs/generals-stderr-prev.log} in the app's
 *       external files directory, written by the engine's stderr redirect.</li>
 *   <li>{@code logs/launcher.log} and {@code logs/launcher-prev.log}, the launcher's own events.</li>
 * </ul>
 *
 * <p>No path here is the game installation, the APK overlay, or USER_DATA_STORAGE.  Clearing logs
 * deletes only these six names.
 *
 * <p>Pure Java (no {@code android.*}), so the reader, ZIP writer and clear rule are host-tested.
 */
public final class LogFiles {

    public static final String CRASH = "crash.log";
    public static final String CRASH_PREV = "crash-prev.log";
    public static final String ENGINE = "generals-stderr.log";
    public static final String ENGINE_PREV = "generals-stderr-prev.log";
    public static final String LAUNCHER = "launcher.log";
    public static final String LAUNCHER_PREV = "launcher-prev.log";

    /** Launcher log rotation: small enough to share, large enough for a start-up. */
    private static final long MAX_LAUNCHER_BYTES = 1024 * 1024;

    /**
     * The lock that makes one append plus its rotation atomic.  The launcher and the game are two
     * processes appending to the same log; without it a rotation could rename the file between the
     * game's last record and the launcher's read, and the newest record would end up in
     * {@code launcher-prev.log} where nothing looks for it.
     */
    public static final String LAUNCHER_LOCK = "launcher.log.lock";

    private LogFiles() {
    }

    /** One section of the diagnostics export.  {@code file} may not exist; the report says so. */
    public static final class Source {
        public final String title;
        public final String fileName;
        public final File file;

        public Source(String title, String fileName, File file) {
            this.title = title;
            this.fileName = fileName;
            this.file = file;
        }

        public boolean exists() {
            return file != null && file.isFile();
        }

        public long size() {
            return exists() ? file.length() : 0;
        }

        public long lastModified() {
            return exists() ? file.lastModified() : 0;
        }
    }

    public static File crashFile(File internalFiles) {
        return new File(internalFiles, CRASH);
    }

    public static File crashPreviousFile(File internalFiles) {
        return new File(internalFiles, CRASH_PREV);
    }

    public static File engineFile(File externalFiles) {
        return new File(new File(externalFiles, AppStorage.LOGS_DIR), ENGINE);
    }

    public static File enginePreviousFile(File externalFiles) {
        return new File(new File(externalFiles, AppStorage.LOGS_DIR), ENGINE_PREV);
    }

    public static File launcherFile(File externalFiles) {
        return new File(new File(externalFiles, AppStorage.LOGS_DIR), LAUNCHER);
    }

    public static File launcherPreviousFile(File externalFiles) {
        return new File(new File(externalFiles, AppStorage.LOGS_DIR), LAUNCHER_PREV);
    }

    /** Every source the diagnostics export includes, in the order the report lists them. */
    public static List<Source> sources(File internalFiles, File externalFiles) {
        List<Source> sources = new ArrayList<>();
        sources.add(new Source("Current crash log", CRASH, crashFile(internalFiles)));
        sources.add(new Source("Previous crash log", CRASH_PREV, crashPreviousFile(internalFiles)));
        sources.add(new Source("Current engine log", ENGINE, engineFile(externalFiles)));
        sources.add(new Source("Previous engine log", ENGINE_PREV, enginePreviousFile(externalFiles)));
        sources.add(new Source("Launcher log", LAUNCHER, launcherFile(externalFiles)));
        sources.add(new Source("Previous launcher log", LAUNCHER_PREV, launcherPreviousFile(externalFiles)));
        return sources;
    }

    /**
     * The file's text, or null when it does not exist.  Over {@code maxChars} the beginning and the
     * end are kept, joined by a marker; the exported ZIP always contains the whole file.
     */
    public static String readForDisplay(File file, int maxChars) {
        if (file == null || !file.isFile()) {
            return null;
        }
        if (maxChars <= 0) {
            return "";
        }
        try (Reader reader = new FileReader(file)) {
            long length = file.length();
            if (length <= maxChars) {
                return readChars(reader, (int) length);
            }
            int head = maxChars * 3 / 10;
            int tail = maxChars - head;
            String first = readChars(reader, head);
            long skip = length - head - tail;
            skipFully(reader, skip);
            String last = readChars(reader, tail);
            return first + "\n\n[... " + skip + " characters omitted; Share exports the complete file ...]\n\n" + last;
        } catch (IOException e) {
            return "Could not read " + file.getAbsolutePath() + ": " + e.getMessage();
        }
    }

    /** A human description of the file's presence, size and time, for the section header. */
    public static String describe(Source source) {
        if (!source.exists()) {
            return "Missing: " + source.file.getAbsolutePath();
        }
        SimpleDateFormat format = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US);
        format.setTimeZone(TimeZone.getDefault());
        return source.size() + " bytes, modified " + format.format(new Date(source.lastModified()))
                + " - " + source.file.getAbsolutePath();
    }

    /** Writes every existing source into one ZIP; returns how many log files were added. */
    public static int zipAll(File zip, List<Source> sources) throws IOException {
        return zipAll(zip, sources, null, null);
    }

    /**
     * As {@link #zipAll(File, List)}, plus one generated text entry (the diagnostics summary) when
     * {@code extraText} is non-null.  The generated entry is not counted: the caller uses the count
     * to say how many log files were shared.
     */
    public static int zipAll(File zip, List<Source> sources, String extraName, String extraText)
            throws IOException {
        int count = 0;
        try (ZipOutputStream out = new ZipOutputStream(new FileOutputStream(zip, false))) {
            if (extraName != null && !extraName.isEmpty() && extraText != null) {
                out.putNextEntry(new ZipEntry(extraName));
                out.write(extraText.getBytes(StandardCharsets.UTF_8));
                out.closeEntry();
            }
            for (Source source : sources) {
                if (!source.exists()) {
                    continue;
                }
                out.putNextEntry(new ZipEntry(source.fileName.replace('/', '_')));
                try (InputStream in = new FileInputStream(source.file)) {
                    byte[] buffer = new byte[65536];
                    int read;
                    while ((read = in.read(buffer)) > 0) {
                        out.write(buffer, 0, read);
                    }
                }
                out.closeEntry();
                ++count;
            }
        }
        return count;
    }

    /** Deletes only the six diagnostic files; never a save, replay, Options.ini or overlay file. */
    public static void clear(File internalFiles, File externalFiles) {
        for (File file : new File[] {
                crashFile(internalFiles), crashPreviousFile(internalFiles),
                engineFile(externalFiles), enginePreviousFile(externalFiles),
                launcherFile(externalFiles), launcherPreviousFile(externalFiles),
                new File(new File(externalFiles, AppStorage.LOGS_DIR), LAUNCHER_LOCK),
        }) {
            if (file.isFile() && !file.delete()) {
                file.deleteOnExit();
            }
        }
    }

    /** Appends one launcher event, rotating a large previous log first.  Credentials are redacted. */
    public static void launcher(File externalFiles, String event) {
        if (externalFiles == null || event == null) {
            return;
        }
        File directory = new File(externalFiles, AppStorage.LOGS_DIR);
        if (!directory.isDirectory() && !directory.mkdirs() && !directory.isDirectory()) {
            return;
        }
        File log = launcherFile(externalFiles);
        File lock = new File(directory, LAUNCHER_LOCK);
        String line = "[" + timestamp() + "] " + redact(event) + "\n";
        try (RandomAccessFile lockFile = new RandomAccessFile(lock, "rw")) {
            FileChannel channel = lockFile.getChannel();
            FileLock held = channel.lock();
            try {
                if (log.length() > MAX_LAUNCHER_BYTES) {
                    File previous = launcherPreviousFile(externalFiles);
                    if (previous.exists()) {
                        previous.delete();
                    }
                    log.renameTo(previous);
                }
                append(log, line);
            } finally {
                held.release();
            }
        } catch (IOException | RuntimeException e) {
            // A log that cannot be locked is still worth writing: the record is the evidence.
            append(log, line);
        }
    }

    /** Appends a Java-side crash to crash.log; used when a library never loads. */
    public static void javaCrash(File internalFiles, String event, Throwable throwable) {
        javaCrash(internalFiles, event, throwable, "unknown");
    }

    /** {@link #javaCrash(File, String, Throwable)} with the APK's build commit. */
    public static void javaCrash(File internalFiles, String event, Throwable throwable, String build) {
        if (internalFiles == null) {
            return;
        }
        File log = crashFile(internalFiles);
        StringBuilder text = new StringBuilder();
        text.append("=== Zero Hour Reforged Java crash ===\n");
        text.append("timestamp=").append(timestamp()).append('\n');
        text.append("event=").append(redact(event == null ? "uncaught exception" : event)).append('\n');
        text.append("build=").append(build == null ? "unknown" : build).append('\n');
        if (throwable != null) {
            java.io.StringWriter writer = new java.io.StringWriter();
            throwable.printStackTrace(new java.io.PrintWriter(writer));
            text.append(redact(writer.toString())).append('\n');
        }
        text.append("=== end Java crash ===\n");
        append(log, text.toString());
    }

    private static void append(File file, String text) {
        try (FileOutputStream out = new FileOutputStream(file, true)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        } catch (IOException ignored) {
            // Diagnostics must never take the launcher down.
        }
    }

    /** Removes values that look like credentials; logs are meant to be shared. */
    public static String redact(String text) {
        if (text == null) {
            return "";
        }
        return text.replaceAll(
                "(?i)(password|passwd|token|secret|authorization|bearer|api[_-]?key)\\s*[:=]\\s*\\S+",
                "$1=<redacted>");
    }

    private static String timestamp() {
        return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.US).format(new Date());
    }

    private static String readChars(Reader reader, int count) throws IOException {
        if (count <= 0) {
            return "";
        }
        CharBuffer buffer = CharBuffer.allocate(count);
        while (buffer.hasRemaining() && reader.read(buffer) != -1) {
            // keep reading
        }
        buffer.flip();
        return buffer.toString();
    }

    private static void skipFully(Reader reader, long count) throws IOException {
        long remaining = count;
        while (remaining > 0) {
            long skipped = reader.skip(remaining);
            if (skipped <= 0) {
                break;
            }
            remaining -= skipped;
        }
    }
}
