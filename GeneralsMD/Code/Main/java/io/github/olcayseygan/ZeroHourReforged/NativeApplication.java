/*
 * NativeApplication for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.app.Application;
import android.util.Log;

public class NativeApplication extends Application {

    private static final String TAG = "ZeroHourReforged";

    @Override
    public void onCreate() {
        super.onCreate();
        Log.i(TAG, "NativeApplication.onCreate");

        // Initialize any global state here
        // Set up crash reporting, analytics, etc.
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