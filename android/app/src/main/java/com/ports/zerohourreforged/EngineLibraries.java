/*
 * EngineLibraries for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Whether this APK carries the game engine.
 *
 * <p>The launcher is useful without the engine: its screens, the folder picker, the graphics and
 * language settings and the diagnostics all run in the application's process and need no native
 * code.  A lightweight test APK - built without the engine, the game assets and the native
 * libraries - is therefore a normal launcher that cannot start a game, and it has to say so
 * instead of dying with an {@link UnsatisfiedLinkError} in the game process.
 *
 * <p>The answer is read from the APK itself, not from the filesystem: {@code extractNativeLibs} is
 * false, so {@code ApplicationInfo.nativeLibraryDir} is not a directory of extracted libraries and
 * a {@code File.exists()} there would report "no engine" for a complete installation.  The APK's
 * zip index is the one place that says what will actually be loaded.
 *
 * <p>An unreadable APK is reported as "no engine": the caller's response to that is a message
 * rather than a crash, which is the safe direction for a question that cannot be answered.
 */
public final class EngineLibraries {

    private static final String TAG = "GeneralsAndroid";

    /** The Vulkan engine's shared library: SDL3 and the whole game are linked into this one file. */
    public static final String ENGINE_LIBRARY = "libgenerals.so";

    /** The GLES engine's shared library, built and isolated from the Vulkan one. */
    public static final String GLES_ENGINE_LIBRARY = "libgenerals_gles.so";

    /** {@code lib/<abi>/...}, matched by suffix so the ABI is not hard-coded here. */
    private static final String ENTRY_PREFIX = "lib/";

    /** The answer for this process, per library: the APK cannot change while it runs. */
    private static final Map<String, Boolean> available = new HashMap<>();

    private EngineLibraries() {
    }

    /** The engine file the launcher loads for [backend]: one library per renderer. */
    public static String engineLibraryFileName(String backend) {
        return GraphicsBackendValue.isGles(backend) ? GLES_ENGINE_LIBRARY : ENGINE_LIBRARY;
    }

    /** The same name without "lib"/".so", which is what {@code System.loadLibrary} takes. */
    public static String engineLibraryBaseName(String backend) {
        final String file = engineLibraryFileName(backend);
        return file.substring("lib".length(), file.length() - ".so".length());
    }

    /**
     * Whether the engine for the backend this process starts is packaged in the APK.
     *
     * <p>Cached per library: the check opens the APK, and a unified APK asks about the backend the
     * player selected, which changes between launches but not inside one.
     */
    public static synchronized boolean available(Context context) {
        return available(context, context == null
                ? GraphicsSettings.defaultBackend()
                : GraphicsSettings.backend(context));
    }

    /** Whether the engine for [backend] is packaged in the APK this application was installed from. */
    public static synchronized boolean available(Context context, String backend) {
        final String library = engineLibraryFileName(backend);
        final Boolean cached = available.get(library);
        if (cached != null) {
            return cached;
        }
        ApplicationInfo info = context == null ? null : context.getApplicationInfo();
        String source = info == null ? null : info.sourceDir;
        if (source == null || source.isEmpty()) {
            Log.w(TAG, "the application's APK path is unknown; assuming " + library + " is absent");
            available.put(library, false);
            return false;
        }
        final boolean present = presentIn(new File(source), library);
        available.put(library, present);
        Log.i(TAG, "ENGINE_LIBRARY: " + library + " packaged=" + present + " apk=" + source);
        return present;
    }

    /**
     * Whether {@code apk} contains {@code lib/<abi>/libgenerals.so}.
     *
     * <p>Package-visible and free of Android types so the host tests can run it against a zip they
     * build themselves.
     */
    static boolean presentIn(File apk) {
        return presentIn(apk, ENGINE_LIBRARY);
    }

    /** Whether {@code apk} contains {@code lib/<abi>/<library>}; the ABI is not hard-coded. */
    static boolean presentIn(File apk, String library) {
        if (apk == null || !apk.isFile() || library == null || library.isEmpty()) {
            return false;
        }
        final String suffix = "/" + library;
        try (ZipFile zip = new ZipFile(apk)) {
            Enumeration<? extends ZipEntry> entries = zip.entries();
            while (entries.hasMoreElements()) {
                String name = entries.nextElement().getName();
                if (name.startsWith(ENTRY_PREFIX) && name.endsWith(suffix)) {
                    return true;
                }
            }
        } catch (IOException e) {
            Log.w(TAG, "could not read " + apk + " to look for the engine", e);
        }
        return false;
    }

    /** Forgets the cached answer.  Test-only: nothing in the application changes its own APK. */
    static synchronized void forget() {
        available.clear();
    }
}
