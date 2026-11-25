/*
 * NativeApplication for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.app.Application;
import android.util.Log;

public class NativeApplication extends Application {

    private static final String TAG = "GeneralsAndroid";

    /** Guards against installing the logger twice in a process that runs onCreate again. */
    private static boolean crashLoggerInstalled;

    @Override
    public void onCreate() {
        super.onCreate();
        // One line that identifies the running build: an APK that was installed from a stale
        // artifact is otherwise indistinguishable from a fresh one, and the launcher is remote from
        // the build it came from. `adb logcat -s ZeroHourReforged` shows the commit it was built
        // from.
        Log.i(TAG, "NativeApplication.onCreate: process=" + getProcessName()
                + " commit=" + BuildConfig.SOURCE_COMMIT);
        LogFiles.launcher(getExternalFilesDir(null), "NativeApplication.onCreate: process="
                + getProcessName() + " commit=" + BuildConfig.SOURCE_COMMIT);
        installCrashLogger();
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