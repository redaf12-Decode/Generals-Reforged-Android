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

    /** The engine's shared library: SDL3 and the whole game are linked into this one file. */
    public static final String ENGINE_LIBRARY = "libgenerals.so";

    /** {@code lib/<abi>/libgenerals.so}, matched by suffix so the ABI is not hard-coded here. */
    private static final String ENTRY_PREFIX = "lib/";
    private static final String ENTRY_SUFFIX = "/" + ENGINE_LIBRARY;

    /** The answer for this process: the APK cannot change while it runs. */
    private static Boolean available;

    private EngineLibraries() {
    }

    /**
     * Whether the engine is packaged in the APK this application was installed from.
     *
     * <p>Cached: the check opens the APK, and the launcher asks on every refresh.
     */
    public static synchronized boolean available(Context context) {
        if (available != null) {
            return available;
        }
        ApplicationInfo info = context == null ? null : context.getApplicationInfo();
        String source = info == null ? null : info.sourceDir;
        if (source == null || source.isEmpty()) {
            Log.w(TAG, "the application's APK path is unknown; assuming the engine is absent");
            available = false;
            return false;
        }
        available = presentIn(new File(source));
        Log.i(TAG, "ENGINE_LIBRARY: " + ENGINE_LIBRARY + " packaged=" + available
                + " apk=" + source);
        return available;
    }

    /**
     * Whether {@code apk} contains {@code lib/<abi>/libgenerals.so}.
     *
     * <p>Package-visible and free of Android types so the host tests can run it against a zip they
     * build themselves.
     */
    static boolean presentIn(File apk) {
        if (apk == null || !apk.isFile()) {
            return false;
        }
        try (ZipFile zip = new ZipFile(apk)) {
            Enumeration<? extends ZipEntry> entries = zip.entries();
            while (entries.hasMoreElements()) {
                String name = entries.nextElement().getName();
                if (name.startsWith(ENTRY_PREFIX) && name.endsWith(ENTRY_SUFFIX)) {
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
        available = null;
    }
}
