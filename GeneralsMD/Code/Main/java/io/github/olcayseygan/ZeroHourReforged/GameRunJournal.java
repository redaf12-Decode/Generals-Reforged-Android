/*
 * GameRunJournal for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;

/**
 * A small append-only record of the game process's start-up stages.
 *
 * <p>The launcher and the game run in different Android processes ({@code :game}).  A Java static
 * cannot tell the launcher that the game died, and a process killed by {@code SIGKILL} writes no
 * crash report.  This journal therefore lives on disk, in the launcher log the player can already
 * open and share, and records the last stage reached before the process ended.  The launcher reads
 * it when it comes back to the front; a run that stopped before {@code RUNNING} is a start-up
 * failure with a reason, not a game that is still starting.
 *
 * <p>Records are plain text lines written through {@link LogFiles#launcher(File, String)}.  The
 * format is deliberately simple and parsed defensively: {@code GAME_RUN state=... t=... pid=...
 * detail...}.  A malformed line is ignored rather than allowed to take the launcher down.
 */
public final class GameRunJournal {

    public static final String PROCESS_START = "PROCESS_START";
    public static final String ACTIVITY_CREATE = "ACTIVITY_CREATE";
    public static final String ACTIVITY_READY = "ACTIVITY_READY";
    public static final String RESUME = "RESUME";
    public static final String RUNNING = "RUNNING";
    public static final String PAUSED = "PAUSED";
    public static final String FAILED = "FAILED";
    public static final String DESTROYED = "DESTROYED";
    public static final String DUPLICATE = "DUPLICATE";
    public static final String LAUNCH_REQUESTED = "LAUNCH_REQUESTED";

    private static final String MARKER = "GAME_RUN ";

    private GameRunJournal() {
    }

    /** One journal record. {@code pid} is 0 when it could not be read. */
    public static final class Run {
        public final String state;
        public final long timestamp;
        public final int pid;
        public final String detail;

        Run(String state, long timestamp, int pid, String detail) {
            this.state = state;
            this.timestamp = timestamp;
            this.pid = pid;
            this.detail = detail;
        }

        /** A state that means the run stopped before the engine reached its loop. */
        public boolean isStartupFailure() {
            return FAILED.equals(state) || "NATIVE_FAILED".equals(state)
                    || "PREPARE_FAILED".equals(state);
        }

        /** A state written before the native engine has reported that it is running. */
        public boolean isIncompleteStartup() {
            return PROCESS_START.equals(state) || ACTIVITY_CREATE.equals(state)
                    || ACTIVITY_READY.equals(state) || RESUME.equals(state);
        }

        public boolean isRunning() {
            return RUNNING.equals(state);
        }

        public boolean isDestroyed() {
            return DESTROYED.equals(state) || DUPLICATE.equals(state)
                    || PAUSED.equals(state);
        }

        public long ageMillis() {
            return Math.max(0, System.currentTimeMillis() - timestamp);
        }
    }

    /** Appends one stage. {@code externalFiles} is the application's external files directory. */
    public static void record(File externalFiles, String state, int pid, String detail) {
        if (externalFiles == null || state == null || state.isEmpty()) {
            return;
        }
        StringBuilder line = new StringBuilder(96);
        line.append(MARKER).append("state=").append(clean(state))
                .append(" t=").append(System.currentTimeMillis())
                .append(" pid=").append(pid);
        if (detail != null && !detail.isEmpty()) {
            line.append(' ').append(detail);
        }
        LogFiles.launcher(externalFiles, line.toString());
    }

    /** The last record, or null when the launcher log has none. */
    public static Run last(File externalFiles) {
        if (externalFiles == null) {
            return null;
        }
        File log = LogFiles.launcherFile(externalFiles);
        if (log == null || !log.isFile()) {
            return null;
        }
        Run last = null;
        try (BufferedReader reader = new BufferedReader(new FileReader(log))) {
            String line;
            while ((line = reader.readLine()) != null) {
                Run run = parse(line);
                if (run != null) {
                    last = run;
                }
            }
        } catch (IOException e) {
            return last;
        }
        return last;
    }

    static Run parse(String line) {
        if (line == null) {
            return null;
        }
        int marker = line.indexOf(MARKER);
        if (marker < 0) {
            return null;
        }
        String body = line.substring(marker + MARKER.length());
        String state = null;
        long timestamp = 0;
        int pid = 0;
        String remaining = body;
        while (!remaining.isEmpty()) {
            int space = remaining.indexOf(' ');
            String field = space < 0 ? remaining : remaining.substring(0, space);
            String rest = space < 0 ? "" : remaining.substring(space + 1);
            if (field.startsWith("state=")) {
                state = field.substring("state=".length());
            } else if (field.startsWith("t=")) {
                timestamp = parseLong(field.substring(2), 0);
            } else if (field.startsWith("pid=")) {
                pid = (int) parseLong(field.substring(4), 0);
            } else {
                break;
            }
            remaining = rest;
        }
        if (state == null || state.isEmpty()) {
            return null;
        }
        return new Run(state, timestamp, pid, remaining);
    }

    private static long parseLong(String text, long fallback) {
        try {
            return Long.parseLong(text);
        } catch (NumberFormatException e) {
            return fallback;
        }
    }

    private static String clean(String state) {
        StringBuilder result = new StringBuilder(state.length());
        for (int i = 0; i < state.length(); ++i) {
            char c = state.charAt(i);
            if ((c >= 'A' && c <= 'Z') || c == '_') {
                result.append(c);
            }
        }
        return result.toString();
    }
}
