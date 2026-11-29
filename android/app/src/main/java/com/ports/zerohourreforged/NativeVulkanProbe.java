/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2025 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

package com.ports.zerohourreforged;

import android.util.Log;

import java.util.List;

/**
 * The Vulkan half of GPU identification: one call into {@code libgpuinfo.so}, which creates a Vulkan
 * instance, enumerates the physical devices and destroys the instance again.
 *
 * <p>Kept as a thin wrapper so everything above it - parsing, classification, presentation - is
 * plain Java that runs in a host test.  The library is loaded lazily and once; a device whose system
 * has no Vulkan loader makes {@code System.loadLibrary} throw, which is a real answer ("no Vulkan
 * runtime") rather than an error to propagate.
 *
 * <p>Nothing here is allowed to reach the player as an exception: every failure becomes
 * {@link Result#unavailable()}, and the caller falls back to the OpenGL ES probe.
 */
final class NativeVulkanProbe {

    private static final String TAG = "ZH.GpuProbe";
    private static final String LIBRARY = "gpuinfo";

    /** Whether {@code System.loadLibrary} has been attempted, and with what outcome. */
    private static Boolean loaded;

    private NativeVulkanProbe() {
    }

    /** The outcome of one enumeration: the devices found, and whether the loader could be asked. */
    static final class Result {
        /** The physical devices, best first; empty when none was found. */
        final List<VulkanDeviceInfo> devices;
        /** False when the library or the loader was unavailable, so "no Vulkan" is not a conclusion. */
        final boolean probed;

        Result(List<VulkanDeviceInfo> devices, boolean probed) {
            this.devices = devices;
            this.probed = probed;
        }

        static Result unavailable() {
            return new Result(java.util.Collections.<VulkanDeviceInfo>emptyList(), false);
        }

        VulkanDeviceInfo best() {
            return VulkanDeviceInfo.best(devices);
        }
    }

    /** Enumerates the physical devices.  Never throws; see the class comment. */
    static Result enumerate() {
        if (!loadLibrary()) {
            return Result.unavailable();
        }
        try {
            String[] encoded = nativeEnumerate();
            if (encoded == null) {
                // The loader is present but refused an instance or an enumeration.
                Log.w(TAG, "Vulkan is present but reported no instance");
                return Result.unavailable();
            }
            return new Result(VulkanDeviceInfo.parse(encoded), true);
        } catch (Throwable t) {
            // A driver that crashes its own enumeration must not take the launcher with it.
            Log.w(TAG, "Vulkan enumeration failed", t);
            return Result.unavailable();
        }
    }

    private static synchronized boolean loadLibrary() {
        if (loaded != null) {
            return loaded;
        }
        try {
            System.loadLibrary(LIBRARY);
            loaded = true;
        } catch (Throwable t) {
            // UnsatisfiedLinkError on a build without the library (Android Studio's own builds) and
            // on a device without a Vulkan loader; both mean "cannot ask".
            Log.i(TAG, "no GPU information library: " + t);
            loaded = false;
        }
        return loaded;
    }

    private static native String[] nativeEnumerate();
}
