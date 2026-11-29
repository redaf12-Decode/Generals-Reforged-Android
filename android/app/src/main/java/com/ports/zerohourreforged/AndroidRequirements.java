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

/**
 * The application's requirements, as one place both the in-app screen and
 * {@link CompatibilityEvaluator} read.
 *
 * <p>Every value here is derived from the Android build itself, not chosen: the SDK floor, ABI,
 * Vulkan and OpenGL ES requirement sets, and the drop order of the optional Vulkan features are
 * the numbers the native build and the renderers are written against. The evidence, per value, is in
 * {@code docs/porting/android-status.md} and the Vulkan device-feature header the renderer uses,
 * which restate the same values.
 *
 * <p>This class is pure Java (no Android types) so the requirements can be read and tested on the
 * host. It mirrors {@code android/app/build.gradle.kts} ({@code minSdk}, {@code abiFilters}) and
 * {@code SdlGpuDeviceFeatures.h} (the optional-feature drop order).
 */
public final class AndroidRequirements {

    private AndroidRequirements() {
    }

    /** {@code minSdk} in {@code android/app/build.gradle.kts}; the native engine's NDK API floor. */
    public static final int MIN_SDK_INT = 34;

    /** The Android release {@link #MIN_SDK_INT} names, for display. */
    public static final String MIN_ANDROID_NAME = "Android 14 (API 34)";

    /** The only ABI the port builds ({@code abiFilters 'arm64-v8a'}). */
    public static final String SUPPORTED_ABI = "arm64-v8a";

    /**
     * The lowest Vulkan API version the renderer needs: SDL3 3.4.16's GPU floor
     * ({@code SDL_gpu.h:221-231}). Packed as {@code VK_MAKE_VERSION(major, minor, patch)} =
     * {@code (major << 22) | (minor << 12) | patch}, the same packing Android reports through
     * {@code PackageManager.FEATURE_VULKAN_HARDWARE_VERSION}.
     */
    public static final int REQUIRED_VULKAN_API_VERSION = packVulkanVersion(1, 0, 0);

    /** Display name of {@link #REQUIRED_VULKAN_API_VERSION}. */
    public static final String REQUIRED_VULKAN_NAME = "Vulkan 1.0";

    /** The device extensions SDL3 GPU requires. */
    public static final String[] REQUIRED_EXTENSIONS = {
        "VK_KHR_swapchain",
        "VK_KHR_maintenance1",
    };

    /**
     * The device features SDL3 GPU requires.  Read from the physical device by
     * {@code libgpuinfo.so}; the Android platform API exposes none of them.
     */
    public static final String[] REQUIRED_FEATURES = {
        "independentBlend",
        "imageCubeArray",
        "sampleRateShading",
    };

    /**
     * The optional features the port drops, one at a time, when a driver lacks them, in the order it
     * drops them ({@code SdlGpuDeviceFeatures.h}). A device missing one of these is still supported.
     */
    public static final String[] OPTIONAL_FEATURES = {
        "shaderClipDistance",
        "drawIndirectFirstInstance",
        "depthClamp",
        "samplerAnisotropy",
    };

    /**
     * The lowest OpenGL ES version the GLES backend needs: ES 3.1, which is what the shaders are
     * written for (GLSL ES 3.10) and what the renderer's instanced and base-vertex draws require.
     * Packed as {@code major << 16 | minor}, the same packing {@code ConfigurationInfo} uses.
     */
    public static final int REQUIRED_GLES_VERSION = 0x00030001;

    /** Display name of {@link #REQUIRED_GLES_VERSION}. */
    public static final String REQUIRED_GLES_NAME = "OpenGL ES 3.1";

    /** The {@code major.minor} of a packed GLES version; e.g. {@code "3.2"}. */
    public static String formatGlesVersion(int packed) {
        if (packed <= 0) {
            return "unknown";
        }
        return ((packed >> 16) & 0xffff) + "." + (packed & 0xffff);
    }

    /**
     * The entries of {@code required} that {@code reported} does not contain, in {@code required}'s
     * order; empty when everything required was reported.
     *
     * <p>Names are compared case-sensitively: Vulkan extension and feature names are fixed
     * spellings, and a near miss is a different name, not a match.
     */
    public static String[] missingFrom(String[] required, java.util.List<String> reported) {
        java.util.ArrayList<String> missing = new java.util.ArrayList<>();
        for (String name : required) {
            if (!reported.contains(name)) {
                missing.add(name);
            }
        }
        return missing.toArray(new String[0]);
    }

    /** {@code VK_MAKE_VERSION}'s packing. */
    public static int packVulkanVersion(int major, int minor, int patch) {
        return (major << 22) | (minor << 12) | patch;
    }

    /** The major.minor.patch of a packed Vulkan version, for display; e.g. {@code "1.0.0"}. */
    public static String formatVulkanVersion(int packed) {
        return ((packed >> 22) & 0x3ff) + "." + ((packed >> 12) & 0x3ff) + "." + (packed & 0xfff);
    }
}
