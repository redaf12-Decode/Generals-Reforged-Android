/*
 * GraphicsProbeActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.List;

/**
 * Runs one graphics test and finishes.
 *
 * <p>An {@link GeneralsSdlActivity} of its own, because the probe needs what only SDLActivity has:
 * the Android surface and the thread that runs {@code SDL_main}. The native probe mode reads
 * {@code ZH_GRAPHICS_PROBE} at the top of {@code SDL_main}, creates the same backend the game
 * would, draws a frame, presents it, writes its report, and returns - the engine never starts.
 *
 * <p>It inherits the native start-up contract ({@code getAppStoragePath}, {@code getUserDataPath},
 * {@code getLaunchElapsedNanos}, {@code reportRunStage}, {@code reportStartupFailure}) from
 * {@link GeneralsSdlActivity}. Those are the same methods NativeActivity answers, so the probe
 * cannot hit a missing JNI method before it reaches {@code GRAPHICS_PROBE}.
 *
 * <p>This Activity exists so a test can run without a validated game folder and without touching
 * {@link NativeActivity}'s one-engine-per-process gate. It is started by the launcher for a result
 * and finishes as soon as the report file appears; the launcher then reads the report.
 */
public class GraphicsProbeActivity extends GeneralsSdlActivity {

    private static final String TAG = "GeneralsAndroid";

    /** The backend to test: [GraphicsBackendValue.VULKAN] or [GraphicsBackendValue.GLES]. */
    public static final String EXTRA_BACKEND = "zh.graphics.probe.backend";

    /** How long the probe may take before this Activity gives up waiting for its report. */
    private static final long REPORT_TIMEOUT_MS = 20000;

    private String backend = GraphicsBackendValue.VULKAN;
    private long startedNanos;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        final Intent intent = getIntent();
        if (intent != null) {
            backend = GraphicsBackendValue.normalise(intent.getStringExtra(EXTRA_BACKEND));
        }
        final List<String> bundled = GraphicsSettings.bundledBackends(this);
        if (!GraphicsSettings.supportsBackend(this, backend)) {
            // This APK has no such renderer.  Write the capability report and stop before
            // super.onCreate: calling it would make SDL create a window for another backend,
            // and returning without it would make Activity.performCreate throw SuperNotCalled.
            Log.e(TAG, "GraphicsProbeActivity: " + backend + " is not in this APK; bundled=" + bundled);
            writeUnsupportedReport(bundled, backend);
            throw new IllegalStateException(
                    "graphics probe " + backend + " is not in this APK (" + bundled + ")");
        }
        // Both variables are read natively: the backend selects the device, the probe tells
        // SDL_main to run the test instead of the game. Set before super.onCreate, where
        // SDLActivity loads libgenerals and its static initialisers can read the environment.
        setEnvironment("ZH_GRAPHICS_BACKEND", backend);
        setEnvironment("ZH_GRAPHICS_PROBE", backend);
        final String appStorage = GameBootstrap.appStoragePath(this);
        final String userData = GameBootstrap.userDataPath(this);
        if (appStorage != null && !appStorage.isEmpty()) {
            setEnvironment("ZH_APP_STORAGE", appStorage);
            setEnvironment("HOME", appStorage);
        }
        if (userData != null && !userData.isEmpty()) {
            setEnvironment("ZH_USER_DATA_DIR", userData);
        }
        // A report left by an earlier run would let the poll below finish on stale text.
        final File stale = reportFile();
        if (stale != null && stale.exists() && !stale.delete()) {
            Log.w(TAG, "GraphicsProbeActivity: could not delete the old report at " + stale);
        }
        Log.i(TAG, "GraphicsProbeActivity: backend=" + backend + " appStorage=" + appStorage);
        super.onCreate(savedInstanceState);
    }

    @Override
    protected void onResume() {
        super.onResume();
        startedNanos = SystemClock.elapsedRealtimeNanos();
        waitForReport();
    }

    /**
     * Ends the :probe process with the test.  SDLActivity runs SDL_main once per process: a second
     * test in the same process finds mSDLMainFinished (or the native run counter) set and calls
     * System.exit(0) from onCreate, which is the "closes a second after it opens" the player saw.
     * The report is already on disk and the result already delivered, so nothing is lost, and the
     * next test starts in a fresh process.
     */
    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (GameRunJournal.isProbeProcess(currentProcessName())) {
            Log.i(TAG, "GraphicsProbeActivity: test finished; ending the :probe process");
            android.os.Process.killProcess(android.os.Process.myPid());
        }
    }

    private static String currentProcessName() {
        if (android.os.Build.VERSION.SDK_INT >= 28) {
            return android.app.Application.getProcessName();
        }
        return "";
    }

    private void writeUnsupportedReport(List<String> bundled, String requested) {
        final File report = reportFile();
        if (report == null) {
            Log.w(TAG, "GraphicsProbeActivity: no app storage for the unsupported-backend report");
            return;
        }
        try {
            final File parent = report.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                Log.w(TAG, "GraphicsProbeActivity: could not create " + parent);
                return;
            }
            Files.write(report.toPath(),
                    GraphicsBackendValue.unsupportedReport(bundled, requested)
                            .getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.e(TAG, "GraphicsProbeActivity: could not write the unsupported-backend report", e);
        }
    }

    /**
     * Finishes when the native probe has written its report.  Polling the file rather than
     * guessing a delay: the probe's duration depends on the driver, and the report appearing is
     * exactly the event the launcher needs.
     */
    private void waitForReport() {
        final Handler handler = new Handler(Looper.getMainLooper());
        final File report = reportFile();
        handler.post(new Runnable() {
            @Override
            public void run() {
                final boolean timedOut =
                        (SystemClock.elapsedRealtimeNanos() - startedNanos) / 1000000L > REPORT_TIMEOUT_MS;
                if (report != null && report.isFile() || timedOut) {
                    setResult(RESULT_OK);
                    finish();
                    return;
                }
                handler.postDelayed(this, 250);
            }
        });
    }

    private File reportFile() {
        final String appStorage = GameBootstrap.appStoragePath(this);
        if (appStorage == null || appStorage.isEmpty()) {
            return null;
        }
        return new File(new File(appStorage, AppStorage.CONFIG_DIR),
                "graphics-probe-" + backend + ".txt");
    }

    private static void setEnvironment(String name, String value) {
        try {
            android.system.Os.setenv(name, value, true);
        } catch (Exception e) {
            Log.e(TAG, "GraphicsProbeActivity: could not set " + name, e);
        }
    }

    /**
     * SDL loads the engine here, at the point SDLActivity already turns a link failure into a
     * dialog.  A build without the engine - the lightweight test APK - therefore fails with the
     * reason in that dialog instead of the linker's message, and never reaches SDL_main.
     */
    @Override
    public void loadLibraries() {
        if (!EngineLibraries.available(this, backend)) {
            throw new UnsatisfiedLinkError(getString(BuildConfig.TEST_BUILD
                    ? R.string.test_build_engine_missing
                    : R.string.setup_error_engine_missing));
        }
        super.loadLibraries();
    }

    /** The probe loads the library of the backend it was asked to test, not the game's choice. */
    @Override
    protected String[] getLibraries() {
        return new String[] { EngineLibraries.engineLibraryBaseName(backend) };
    }

    @Override
    protected String getMainSharedObject() {
        return getApplicationInfo().nativeLibraryDir + "/"
                + EngineLibraries.engineLibraryFileName(backend);
    }

    @Override
    protected String getMainFunction() {
        return "SDL_main";
    }

    @Override
    protected String[] getArguments() {
        return new String[0];
    }
}
