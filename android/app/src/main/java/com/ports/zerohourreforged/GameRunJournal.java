/*
 * GameRunJournal for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Random;

/**
 * A small append-only record of one launch attempt's progress, from the Play button to the end of
 * the session.
 *
 * <p>The launcher and the game run in different Android processes ({@code :game}).  A Java static
 * cannot tell the launcher that the game died, and a process killed by {@code SIGKILL} writes no
 * crash report.  This journal therefore lives on disk, in the launcher log the player can already
 * open and share, and records the stages a launch actually reached.  The launcher reads it when it
 * comes back to the front and only reports a start-up failure when the evidence says the engine
 * never got going.
 *
 * <p>Two things make that judgement safe:
 *
 * <ul>
 *   <li><b>The states mean what they say.</b>  {@link #RUNNING} is written by the native engine
 *       after it has presented a frame, never by Java because SDL arguments were built or because
 *       {@code onResume} ran.  {@link #ENGINE_READY} and {@link #FIRST_FRAME_PRESENTED} separate
 *       "the engine finished initialising" from "a frame reached the display", because the black
 *       screen between them is what the player actually sees.
 *   <li><b>Records belong to a launch attempt.</b>  The launcher writes {@link #LAUNCH_REQUESTED}
 *       with a fresh run id and hands the same id to the game activity; every record the game
 *       process writes carries it.  A record from an earlier session can therefore never be read as
 *       the result of this one, and a session that reached the engine is never called a failed
 *       start just because its final record is missing.
 * </ul>
 *
 * <p>Records are plain text lines written through {@link LogFiles#launcher(File, String)}.  The
 * format is deliberately simple and parsed defensively: {@code GAME_RUN state=... t=... pid=...
 * run=... detail...}.  A malformed line is ignored rather than allowed to take the launcher down.
 */
public final class GameRunJournal {

    /** The launcher's own record: this press of Play, and the run id that names it. */
    public static final String LAUNCH_REQUESTED = "LAUNCH_REQUESTED";

    public static final String PROCESS_START = "PROCESS_START";
    public static final String ACTIVITY_CREATE = "ACTIVITY_CREATE";
    /** The renderer resolved from the APK's build capability, before SDL creates a window. */
    public static final String GRAPHICS_BACKEND = "GRAPHICS_BACKEND";
    public static final String ACTIVITY_READY = "ACTIVITY_READY";
    public static final String RESUME = "RESUME";
    /** SDL's arguments were built.  This is not the engine running, and must never be read as it. */
    public static final String SDL_ARGUMENTS_READY = "SDL_ARGUMENTS_READY";
    /** The native entry point ({@code SDL_main}) was entered, on SDL's own thread. */
    public static final String NATIVE_MAIN_ENTERED = "NATIVE_MAIN_ENTERED";
    /** {@code GameEngine::init} is running. */
    public static final String ENGINE_INIT = "ENGINE_INIT";
    /** {@code GameEngine::init} returned successfully; no frame has been drawn yet. */
    public static final String ENGINE_READY = "ENGINE_READY";
    /** A frame reached the swapchain: the first picture the player can see. */
    public static final String FIRST_FRAME_PRESENTED = "FIRST_FRAME_PRESENTED";
    /**
     * The load screen drew its first picture, the load bar the start-up skeleton stands in for.
     * Written by the engine after that draw (LoadScreen::update), not derived from it.
     */
    public static final String LOADING_SCREEN = "LOADING_SCREEN";
    /** The engine's main loop is iterating and presenting frames. */
    public static final String RUNNING = "RUNNING";
    public static final String PAUSED = "PAUSED";
    /** The native engine returned normally: the player ended the session. */
    public static final String EXITED = "EXITED";
    public static final String FAILED = "FAILED";
    /** The activity was destroyed; the last record of a launch that was torn down. */
    public static final String DESTROYED = "DESTROYED";
    public static final String DUPLICATE = "DUPLICATE";

    /** The Intent extra that carries the launcher's run id to the game activity. */
    public static final String EXTRA_RUN_ID = "com.ports.zerohourreforged.run_id";

    /** The Intent extra that carries the launcher's monotonic Play time (elapsedRealtimeNanos). */
    public static final String EXTRA_LAUNCH_NANOS = "com.ports.zerohourreforged.launch_nanos";

    private static final String MARKER = "GAME_RUN ";

    private static final Random RANDOM = new Random();

    private GameRunJournal() {
    }

    /** A fresh identifier for one launch attempt: time plus randomness, no spaces. */
    public static String newRunId() {
        return Long.toString(System.currentTimeMillis(), 36) + "-"
                + Integer.toString(RANDOM.nextInt(Integer.MAX_VALUE), 36);
    }

    /** One journal record. {@code pid} is 0 when it could not be read, {@code run} empty when none. */
    public static final class Run {
        public final String state;
        public final long timestamp;
        public final int pid;
        public final String run;
        public final String detail;

        Run(String state, long timestamp, int pid, String run, String detail) {
            this.state = state;
            this.timestamp = timestamp;
            this.pid = pid;
            this.run = run == null ? "" : run;
            this.detail = detail == null ? "" : detail;
        }

        /** A state that means the run stopped before the engine reached its loop, with a reason. */
        public boolean isStartupFailure() {
            return FAILED.equals(state) || "NATIVE_FAILED".equals(state)
                    || "PREPARE_FAILED".equals(state);
        }

        /** A state written before the native engine has reported that it is running. */
        public boolean isIncompleteStartup() {
            return PROCESS_START.equals(state) || ACTIVITY_CREATE.equals(state)
                    || GRAPHICS_BACKEND.equals(state) || ACTIVITY_READY.equals(state)
                    || RESUME.equals(state) || SDL_ARGUMENTS_READY.equals(state)
                    || NATIVE_MAIN_ENTERED.equals(state) || ENGINE_INIT.equals(state);
        }

        /** A state that only the engine itself writes, after a frame reached the display. */
        public boolean isRunning() {
            return RUNNING.equals(state);
        }

        /** A state that ends a session without a failure. */
        public boolean isDestroyed() {
            return DESTROYED.equals(state) || DUPLICATE.equals(state)
                    || PAUSED.equals(state) || EXITED.equals(state);
        }

        public long ageMillis() {
            return Math.max(0, System.currentTimeMillis() - timestamp);
        }

        @Override
        public String toString() {
            return state + " pid=" + pid + " run=" + run + " t=" + timestamp + " " + detail;
        }
    }

    /** What a launch attempt amounts to, from the launcher's point of view. */
    public enum Outcome {
        /** No record at all: nothing to report. */
        NOTHING,
        /** The game process is alive and has not reported the engine ready: still starting. */
        STILL_STARTING,
        /** The game process is alive and the engine is running: a session in progress. */
        RUNNING,
        /** The engine ran and the session ended, with or without a final record. */
        SUCCEEDED,
        /** The process ended before the native entry point was even entered. */
        ENDED_BEFORE_ENGINE,
        /** The native entry point ran, but the engine never became ready. */
        ENDED_BEFORE_LOOP,
        /** A stage reported a failure with a reason. */
        FAILED,
        /**
         * The engine ran, the process is gone, and no final record was written (force-stop, a kill,
         * process death).  That is not evidence of a failed start, so it is not reported as one; it
         * is not evidence of a clean exit either.
         */
        UNKNOWN;

        /** Whether this outcome is a start-up failure the player should be told about. */
        public boolean isStartupFailure() {
            return this == FAILED || this == ENDED_BEFORE_ENGINE || this == ENDED_BEFORE_LOOP;
        }

        /** Whether the engine is known to have been running (or to be running now). */
        public boolean isKnownGood() {
            return this == RUNNING || this == SUCCEEDED || this == UNKNOWN;
        }
    }

    /** One launch attempt: the record the launcher wrote and the ones the game process wrote. */
    public static final class Session {
        public final String runId;
        public final int launcherPid;
        /** The game process's pid, 0 when no record from it was found. */
        public final int gamePid;
        /** The last record of the attempt, or null when there is none. */
        public final Run last;
        /** The last {@link #FAILED} record of the attempt, or null. */
        public final Run failure;
        /** The last {@link #EXITED}/{@link #DESTROYED} record of the attempt, or null. */
        public final Run terminal;
        public final boolean reachedNativeMain;
        public final boolean reachedEngineReady;
        /** A frame reached the display.  Only FIRST_FRAME_PRESENTED sets it: a loop that iterates
         *  without presenting anything is reachedRunning and not this. */
        public final boolean reachedFirstFrame;
        public final boolean reachedRunning;

        Session(String runId, int launcherPid, int gamePid, Run last, Run failure, Run terminal,
                boolean reachedNativeMain, boolean reachedEngineReady, boolean reachedFirstFrame,
                boolean reachedRunning) {
            this.runId = runId == null ? "" : runId;
            this.launcherPid = launcherPid;
            this.gamePid = gamePid;
            this.last = last;
            this.failure = failure;
            this.terminal = terminal;
            this.reachedNativeMain = reachedNativeMain;
            this.reachedEngineReady = reachedEngineReady;
            this.reachedFirstFrame = reachedFirstFrame;
            this.reachedRunning = reachedRunning;
        }

        /** A stable key for "this attempt as far as it has got", for the launcher's "already shown". */
        public String key() {
            return runId + "@" + (last != null ? last.timestamp : 0L);
        }

        /**
         * What the attempt amounts to, given whether the game process is still alive.
         *
         * <p>A run that reached the engine is never a start-up failure, whatever its final record
         * says or does not say.  A run that produced no record from the game process is not
         * evidence of anything either: the launcher reports the starts it cannot make itself.
         */
        public Outcome outcome(boolean processAlive) {
            if (last == null) {
                return Outcome.NOTHING;
            }
            if (failure != null) {
                return Outcome.FAILED;
            }
            if (reachedRunning || reachedFirstFrame || reachedEngineReady) {
                if (processAlive && terminal == null) {
                    return Outcome.RUNNING;
                }
                return terminal != null ? Outcome.SUCCEEDED : Outcome.UNKNOWN;
            }
            if (gamePid == 0) {
                // No record from the game process: the launcher's own start is the only evidence,
                // and it reports the starts it cannot make itself.
                return Outcome.STILL_STARTING;
            }
            if (processAlive) {
                return Outcome.STILL_STARTING;
            }
            return reachedNativeMain ? Outcome.ENDED_BEFORE_LOOP : Outcome.ENDED_BEFORE_ENGINE;
        }
    }

    /** Appends one stage. {@code externalFiles} is the application's external files directory. */
    public static void record(File externalFiles, String state, int pid, String detail) {
        record(externalFiles, state, pid, "", detail);
    }

    /** Appends one stage of the launch attempt {@code runId}. */
    public static void record(File externalFiles, String state, int pid, String runId, String detail) {
        if (externalFiles == null || state == null || state.isEmpty()) {
            return;
        }
        StringBuilder line = new StringBuilder(96);
        line.append(MARKER).append("state=").append(clean(state))
                .append(" t=").append(System.currentTimeMillis())
                .append(" pid=").append(pid)
                .append(" run=").append(clean(runId));
        if (detail != null && !detail.isEmpty()) {
            line.append(' ').append(detail);
        }
        LogFiles.launcher(externalFiles, line.toString());
    }

    /** The last record, or null when the launcher log has none. */
    public static Run last(File externalFiles) {
        List<Run> runs = all(externalFiles);
        return runs.isEmpty() ? null : runs.get(runs.size() - 1);
    }

    /** Every record in the log, oldest first. */
    public static List<Run> all(File externalFiles) {
        List<Run> runs = new ArrayList<>();
        if (externalFiles == null) {
            return runs;
        }
        File log = LogFiles.launcherFile(externalFiles);
        if (log == null || !log.isFile()) {
            return runs;
        }
        try (BufferedReader reader = new BufferedReader(new FileReader(log))) {
            String line;
            while ((line = reader.readLine()) != null) {
                Run run = parse(line);
                if (run != null) {
                    runs.add(run);
                }
            }
        } catch (IOException e) {
            // Whatever was read before the error is still evidence.
        }
        return runs;
    }

    /** The graphics test's process (GraphicsProbeActivity, android:process=":probe"). */
    public static boolean isProbeProcess(String processName) {
        return processName != null && processName.endsWith(":probe");
    }

    /** A record the :probe process wrote (journals from builds before it stopped writing them). */
    static boolean isProbeRecord(Run run) {
        return run != null && run.detail.contains(":probe");
    }

    /**
     * The most recent launch attempt, or null when the journal has no record.
     *
     * <p>The attempt starts at the last {@link #LAUNCH_REQUESTED} the launcher wrote.  Records
     * carrying another run id belong to an older session and are ignored, so a previous launch can
     * never decide this one.  Without a launch request (an older build's journal, or a start made
     * outside the launcher) the trailing records of the last process that wrote are used.
     */
    public static Session session(File externalFiles) {
        List<Run> runs = new ArrayList<>();
        for (Run run : all(externalFiles)) {
            // A graphics test is not a launch attempt: judged as one, its deliberate exit is a
            // failed start.
            if (!isProbeRecord(run)) {
                runs.add(run);
            }
        }
        if (runs.isEmpty()) {
            return null;
        }
        int start = -1;
        for (int i = runs.size() - 1; i >= 0; --i) {
            if (LAUNCH_REQUESTED.equals(runs.get(i).state)) {
                start = i;
                break;
            }
        }

        List<Run> attempt = new ArrayList<>();
        String runId = "";
        int launcherPid = 0;
        if (start >= 0) {
            Run request = runs.get(start);
            runId = request.run;
            launcherPid = request.pid;
            attempt.add(request);
            for (int i = start + 1; i < runs.size(); ++i) {
                Run run = runs.get(i);
                if (!run.run.isEmpty() && !run.run.equals(runId)) {
                    continue;
                }
                attempt.add(run);
            }
        } else {
            int lastPid = runs.get(runs.size() - 1).pid;
            int from = runs.size() - 1;
            while (from > 0 && runs.get(from - 1).pid == lastPid) {
                --from;
            }
            attempt.addAll(runs.subList(from, runs.size()));
        }

        Run last = null;
        Run failure = null;
        Run terminal = null;
        int gamePid = 0;
        boolean nativeMain = false;
        boolean engineReady = false;
        boolean firstFrame = false;
        boolean running = false;
        for (Run run : attempt) {
            last = run;
            if (run.pid > 0 && (launcherPid == 0 || run.pid != launcherPid)) {
                gamePid = run.pid;
            }
            if (run.isStartupFailure()) {
                failure = run;
            }
            if (EXITED.equals(run.state) || DESTROYED.equals(run.state)) {
                terminal = run;
            }
            if (NATIVE_MAIN_ENTERED.equals(run.state) || ENGINE_INIT.equals(run.state)) {
                nativeMain = true;
            }
            if (ENGINE_READY.equals(run.state) || FIRST_FRAME_PRESENTED.equals(run.state)
                    || RUNNING.equals(run.state)) {
                engineReady = true;
            }
            // A frame is claimed by the frame, not by the loop: RUNNING says the engine iterates,
            // which it can do without handing the display a picture.
            if (FIRST_FRAME_PRESENTED.equals(run.state)) {
                firstFrame = true;
            }
            if (RUNNING.equals(run.state)) {
                running = true;
            }
        }
        return new Session(runId, launcherPid, gamePid, last, failure, terminal,
                nativeMain, engineReady, firstFrame, running);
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
        String run = "";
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
            } else if (field.startsWith("run=")) {
                run = field.substring("run=".length());
            } else {
                break;
            }
            remaining = rest;
        }
        if (state == null || state.isEmpty()) {
            return null;
        }
        return new Run(state, timestamp, pid, run, remaining);
    }

    private static long parseLong(String text, long fallback) {
        try {
            return Long.parseLong(text);
        } catch (NumberFormatException e) {
            return fallback;
        }
    }

    private static String clean(String state) {
        if (state == null) {
            return "";
        }
        StringBuilder result = new StringBuilder(state.length());
        for (int i = 0; i < state.length(); ++i) {
            char c = state.charAt(i);
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                    || c == '_' || c == '-' || c == '.') {
                result.append(c);
            }
        }
        return result.toString();
    }
}
