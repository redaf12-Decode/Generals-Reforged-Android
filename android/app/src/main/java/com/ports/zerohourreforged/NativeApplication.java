/*
 * NativeApplication for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.app.Application;
import android.util.Log;

public class NativeApplication extends Application {

    private static final String TAG = "GeneralsAndroid";

    /** Guards against installing the logger twice in a process that runs onCreate again. */
    private static boolean crashLoggerInstalled;

    @Override
    public void onCreate() {
        super.onCreate();

        // Install the Java crash handler before anything else can throw.  The process-start line is
        // written afterwards: if logging itself fails, the uncaught-exception handler still records
        // the stack instead of the process dying with no explanation.
        installCrashLogger();

        final String process = getProcessName();
        final int pid = android.os.Process.myPid();
        try {
            // One line that identifies the running build: an APK that was installed from a stale
            // artifact is otherwise indistinguishable from a fresh one, and the launcher is remote
            // from the build it came from. `adb logcat -s GeneralsAndroid` shows the commit it was
            // built from.
            Log.i(TAG, "NativeApplication.onCreate: process=" + process + " pid=" + pid
                    + " commit=" + BuildConfig.SOURCE_COMMIT);
            String abi = android.os.Build.SUPPORTED_ABIS != null
                    && android.os.Build.SUPPORTED_ABIS.length > 0
                    ? android.os.Build.SUPPORTED_ABIS[0] : "unknown";
            // The graphics test's :probe process is not a game launch.  Its PROCESS_START joined
            // the last launch attempt (it carries no run id), and because the probe never enters
            // the engine and exits on purpose, the launcher read it as "the game process ended
            // before the engine started" and showed the bad-folder dialog after every test.
            if (GameRunJournal.isProbeProcess(process)) {
                return;
            }
            GameRunJournal.record(getExternalFilesDir(null), GameRunJournal.PROCESS_START, pid,
                    "process=" + process + " commit=" + BuildConfig.SOURCE_COMMIT
                            + " abi=" + abi);
        } catch (RuntimeException e) {
            // Diagnostics must not be the reason a start-up dies.
            Log.e(TAG, "could not write the process-start record", e);
        }
    }

    /**
     * Logs an uncaught exception with its full stack trace, then hands it to the platform handler.
     *
     * <p>It exists because the launcher crashing during its first composition looks exactly like the
     * application closing itself: logcat holds the trace, but only if something writes it, and a
     * trace logged here is never filtered out of a report. Nothing is swallowed - the previous
     * handler still runs, so the process still dies exactly as it would have.
     */
    private void installCrashLogger() {
        if (crashLoggerInstalled) {
            return;
        }
        crashLoggerInstalled = true;
        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
            @Override
            public void uncaughtException(Thread thread, Throwable throwable) {
                Log.e(TAG, "FATAL: uncaught exception on thread '" + thread.getName() + "'", throwable);
                // A library that failed to load never reaches the native signal handler; this is
                // the Java half of the same crash.log, so the launcher can show and share it.
                LogFiles.javaCrash(getFilesDir(),
                        "uncaught exception on thread '" + thread.getName() + "'",
                        throwable, BuildConfig.SOURCE_COMMIT);
                try {
                    GameRunJournal.record(getExternalFilesDir(null), GameRunJournal.FAILED,
                            android.os.Process.myPid(), "java uncaught on " + thread.getName()
                                    + ": " + throwable.getClass().getName() + ": " + throwable.getMessage());
                } catch (RuntimeException ignored) {
                    // The Java crash record above is the primary evidence.
                }
                if (previous != null) {
                    previous.uncaughtException(thread, throwable);
                }
            }
        });
    }

    @Override
    public void onTerminate() {
        super.onTerminate();
        Log.i(TAG, "NativeApplication.onTerminate");
    }

    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        Log.i(TAG, "NativeApplication.onTrimMemory: " + level);
        // Native code can register a callback to handle this
    }

    @Override
    public void onLowMemory() {
        super.onLowMemory();
        Log.w(TAG, "NativeApplication.onLowMemory");
        // Native code should free non-essential resources
    }
}