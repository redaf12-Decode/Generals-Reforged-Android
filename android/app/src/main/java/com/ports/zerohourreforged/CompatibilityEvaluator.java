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

import android.content.res.Resources;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Decides whether this device can run the renderer the player selected.
 *
 * <p>Three questions, and only three, because they are the ones the engine actually asks:
 *
 * <ul>
 *   <li>is the Android version new enough ({@link AndroidRequirements#MIN_SDK_INT});</li>
 *   <li>is the CPU ABI the one the native library was built for
 *       ({@link AndroidRequirements#SUPPORTED_ABI});</li>
 *   <li>does the selected graphics backend meet the floor the engine's shaders are written for -
 *       Vulkan 1.0 with {@link AndroidRequirements#REQUIRED_EXTENSIONS} and
 *       {@link AndroidRequirements#REQUIRED_FEATURES}, or OpenGL ES 3.1.</li>
 * </ul>
 *
 * <p>The third question is answered from the real driver when {@link GpuInfo} carries it: a Vulkan
 * physical device is asked for its extensions and features by {@code libgpuinfo.so}, so a device
 * that merely advertises Vulkan can still be found short of what the renderer needs. When the probe
 * could not run, the platform's own claim is used instead and the check reads "unable to verify" -
 * never "supported", because nobody asked.
 *
 * <p>The rule is a pure function of its arguments, so it is unit-tested on the host with no Android
 * types. It is deliberately conservative in one direction only: a fact that was not reported is
 * never counted as a pass.
 */
public final class CompatibilityEvaluator {

    private CompatibilityEvaluator() {
    }

    /** The four results the screen can show. */
    public enum Result {
        COMPATIBLE,
        PARTIALLY_COMPATIBLE,
        UNSUPPORTED,
        UNABLE_TO_VERIFY
    }

    /** One line of the evaluation: what was checked, what was found, and how it came out. */
    public static final class Check {
        public final String name;
        public final String detail;
        public final boolean mandatory;
        /** True when the check was satisfied; false when it failed or could not be verified. */
        public final boolean satisfied;
        /** True when the requirement is known to be missing (a hard failure). */
        public final boolean failed;
        /** True when the value could not be read (neither satisfied nor failed). */
        public final boolean unverified;

        Check(String name, String detail, boolean mandatory, boolean satisfied, boolean failed,
                boolean unverified) {
            this.name = name;
            this.detail = detail;
            this.mandatory = mandatory;
            this.satisfied = satisfied;
            this.failed = failed;
            this.unverified = unverified;
        }
    }

    /** The evaluation: the result and the per-check detail the screen lists. */
    public static final class Report {
        public final Result result;
        public final List<Check> checks;

        Report(Result result, List<Check> checks) {
            this.result = result;
            this.checks = checks;
        }
    }

    public static Report evaluate(DeviceCapabilities device) {
        return evaluate(device, null, GraphicsBackendValue.VULKAN, null);
    }

    /** Evaluates the device for the default backend, with no GPU detection. */
    public static Report evaluate(DeviceCapabilities device, Resources resources) {
        return evaluate(device, resources, GraphicsBackendValue.VULKAN, null);
    }

    /** Evaluates the device for {@code backend} with no GPU detection. */
    public static Report evaluate(DeviceCapabilities device, Resources resources, String backend) {
        return evaluate(device, resources, backend, null);
    }

    /**
     * Evaluates the device for the backend the player selected.
     *
     * <p>The backend decides which graphics requirement is mandatory: Vulkan's for a Vulkan
     * selection, OpenGL ES's for a GLES one. A device that has only GLES is therefore supported with
     * GLES selected and unsupported with Vulkan selected, which is the truth rather than a
     * one-size-fits-all verdict. The other API is not mentioned at all - listing a requirement the
     * player's backend does not need is how the old screen implied Vulkan was mandatory.
     *
     * @param gpu what the drivers reported, or null when detection has not run or failed.
     */
    public static Report evaluate(DeviceCapabilities device, Resources resources, String backend,
            GpuInfo gpu) {
        final boolean gles = GraphicsBackendValue.isGles(backend);
        List<Check> checks = new ArrayList<>();
        // A "core" fact is one the platform API is expected to answer. If one of these is missing
        // there is not enough information to reach any verdict; a missing optional fact only makes
        // the verdict partial.
        boolean coreUnverified = false;

        // --- Android version ---
        if (device.sdkInt <= 0) {
            checks.add(unverified(
                    t(resources, R.string.compat_check_android_version, "Android version"),
                    t(resources, R.string.compat_detail_android_missing,
                            "The platform did not report its Android version."), true));
            coreUnverified = true;
        } else if (device.sdkInt < AndroidRequirements.MIN_SDK_INT) {
            checks.add(failed(
                    t(resources, R.string.compat_check_android_version, "Android version"),
                    t(resources, R.string.compat_detail_android_too_old,
                            "Android %1$d; %2$s or newer is required.", device.sdkInt,
                            AndroidRequirements.MIN_ANDROID_NAME), true));
        } else {
            checks.add(ok(
                    t(resources, R.string.compat_check_android_version, "Android version"),
                    t(resources, R.string.compat_detail_android_ok, "Android %1$d.",
                            device.sdkInt),
                    true));
        }

        // --- CPU ABI ---
        if (device.supportedAbis == null || device.supportedAbis.length == 0) {
            checks.add(unverified(
                    t(resources, R.string.compat_check_cpu_abi, "CPU architecture"),
                    t(resources, R.string.compat_detail_abi_missing,
                            "The device did not report its CPU architecture."), true));
            coreUnverified = true;
        } else if (contains(device.supportedAbis, AndroidRequirements.SUPPORTED_ABI)) {
            checks.add(ok(
                    t(resources, R.string.compat_check_cpu_abi, "CPU architecture"),
                    t(resources, R.string.compat_detail_abi_ok, "%1$s, 64-bit.",
                            AndroidRequirements.SUPPORTED_ABI), true));
        } else {
            checks.add(failed(
                    t(resources, R.string.compat_check_cpu_abi, "CPU architecture"),
                    t(resources, R.string.compat_detail_abi_unsupported,
                            "This device is not %1$s (reported: %2$s).",
                            AndroidRequirements.SUPPORTED_ABI, join(device.supportedAbis)), true));
        }

        // The selected renderer's requirement is the question this screen exists to answer, so an
        // unread answer to it is not enough for a verdict - whatever the reason it could not be read.
        Check graphics = gles
                ? glesCheck(device, resources, gpu)
                : vulkanCheck(device, resources, gpu);
        checks.add(graphics);
        if (graphics.unverified) {
            coreUnverified = true;
        }

        // --- Emulator: information, never a reason to call a device unsupported ---
        if (device.emulator) {
            checks.add(unverified(
                    t(resources, R.string.compat_check_emulator, "Emulator"),
                    t(resources, R.string.compat_detail_emulator,
                            "This looks like an emulator. Graphics behaviour on an emulator is not "
                                    + "the same as on a phone, so compatibility is not claimed."),
                    false));
        }

        boolean mandatoryFailed = false;
        boolean anyUnverified = false;
        for (Check check : checks) {
            if (check.mandatory && check.failed) {
                mandatoryFailed = true;
            }
            if (check.unverified) {
                anyUnverified = true;
            }
        }

        Result result;
        if (mandatoryFailed) {
            result = Result.UNSUPPORTED;
        } else if (coreUnverified) {
            result = Result.UNABLE_TO_VERIFY;
        } else if (anyUnverified) {
            result = Result.PARTIALLY_COMPATIBLE;
        } else {
            result = Result.COMPATIBLE;
        }
        return new Report(result, checks);
    }

    /** The OpenGL ES requirement, answered from the driver when it spoke. */
    private static Check glesCheck(DeviceCapabilities device, Resources resources, GpuInfo gpu) {
        final String name = t(resources, R.string.compat_check_gles, "OpenGL ES");
        int version = gpu != null ? gpu.glesVersion() : 0;
        if (version == 0) {
            version = device.glesVersion;
        }
        if (version <= 0) {
            return unverified(name, t(resources, R.string.compat_detail_gles_unknown,
                    "The device did not report its OpenGL ES version."), true);
        }
        if (version < AndroidRequirements.REQUIRED_GLES_VERSION) {
            return failed(name, t(resources, R.string.compat_detail_gles_old,
                    "The device reports OpenGL ES %1$s; %2$s or newer is required.",
                    AndroidRequirements.formatGlesVersion(version),
                    AndroidRequirements.REQUIRED_GLES_NAME), true);
        }
        return ok(name, t(resources, R.string.compat_detail_gles_ok,
                "OpenGL ES %1$s.", AndroidRequirements.formatGlesVersion(version)), true);
    }

    /**
     * The Vulkan requirement, answered from the physical device when the probe could reach it.
     *
     * <p>This is the check the platform API could not make: a device advertises "Vulkan 1.1" and can
     * still lack {@code VK_KHR_maintenance1} or {@code independentBlend}, which the renderer needs.
     * Only when the probe did not run does the check fall back to the advertised version and say it
     * could not verify the rest.
     *
     * <p>Every way the probe can end has its own answer, and only one of them is "no Vulkan":
     * a missing library, a refused instance and a failed enumeration are "could not verify", with
     * the reason the loader gave, because none of them says anything about the device.
     */
    private static Check vulkanCheck(DeviceCapabilities device, Resources resources, GpuInfo gpu) {
        final String name = t(resources, R.string.compat_check_vulkan, "Vulkan");
        VulkanDeviceInfo physical = gpu == null ? null : gpu.vulkan;
        VulkanProbeOutcome outcome = gpu == null ? null : gpu.vulkanOutcome;

        if (physical == null) {
            // The loader answered and listed no physical device: the one authoritative absence.
            if (outcome != null && outcome.canConcludeNoVulkan()) {
                return failed(name, t(resources, R.string.compat_detail_vulkan_absent,
                        "This device reports no Vulkan. Select OpenGL ES in Settings, Graphics to "
                                + "render through GLES instead."), true);
            }
            // The platform itself says this device has no Vulkan feature at all.
            if (device.vulkanSupported == DeviceCapabilities.FieldState.ABSENT) {
                return failed(name, t(resources, R.string.compat_detail_vulkan_absent,
                        "This device reports no Vulkan. Select OpenGL ES in Settings, Graphics to "
                                + "render through GLES instead."), true);
            }
            // The probe ran and could not answer, or could not be loaded at all.
            if (outcome != null && (outcome.couldNotVerify()
                    || outcome.status == VulkanProbeOutcome.Status.DEVICES_FOUND)) {
                return unverified(name, probeFailureDetail(resources, outcome), true);
            }
            if (device.vulkanSupported == DeviceCapabilities.FieldState.UNKNOWN) {
                return unverified(name, t(resources, R.string.compat_detail_vulkan_unknown,
                        "The device did not report whether it has Vulkan."), true);
            }
            if (device.vulkanHardwareVersion > 0
                    && device.vulkanHardwareVersion < AndroidRequirements.REQUIRED_VULKAN_API_VERSION) {
                return failed(name, t(resources, R.string.compat_detail_vulkan_version_old,
                        "The device advertises Vulkan %1$s; %2$s or newer is required.",
                        AndroidRequirements.formatVulkanVersion(device.vulkanHardwareVersion),
                        AndroidRequirements.REQUIRED_VULKAN_NAME), true);
            }
            return unverified(name, t(resources, R.string.compat_detail_vulkan_unprobed,
                    "The device advertises Vulkan, but this app could not read the graphics "
                            + "driver's own report, so the extensions and features the renderer "
                            + "needs are unconfirmed."), true);
        }

        if (physical.isSoftware()) {
            return failed(name, t(resources, R.string.compat_detail_vulkan_software,
                    "Vulkan is running on the CPU (%1$s) rather than on the GPU. The renderer needs "
                            + "a hardware driver.", orUnknown(physical.deviceName)), true);
        }
        if (physical.apiVersion > 0
                && physical.apiVersion < AndroidRequirements.REQUIRED_VULKAN_API_VERSION) {
            return failed(name, t(resources, R.string.compat_detail_vulkan_version_old,
                    "The device advertises Vulkan %1$s; %2$s or newer is required.",
                    AndroidRequirements.formatVulkanVersion(physical.apiVersion),
                    AndroidRequirements.REQUIRED_VULKAN_NAME), true);
        }
        if (physical.missingExtensions.length > 0) {
            return failed(name, t(resources, R.string.compat_detail_vulkan_extensions_missing,
                    "%1$s is missing %2$s.", orUnknown(physical.deviceName),
                    join(physical.missingExtensions)), true);
        }
        if (physical.missingFeatures.length > 0) {
            return failed(name, t(resources, R.string.compat_detail_vulkan_features_missing,
                    "%1$s does not support %2$s.", orUnknown(physical.deviceName),
                    join(physical.missingFeatures)), true);
        }
        return ok(name, t(resources, R.string.compat_detail_vulkan_ok,
                "%1$s reports Vulkan %2$s with the extensions and features the renderer needs.",
                orUnknown(physical.deviceName),
                AndroidRequirements.formatVulkanVersion(physical.apiVersion)), true);
    }

    /**
     * The sentence for a probe that ran and could not answer.
     *
     * <p>Each reason gets its own wording, because they send the player in different directions: a
     * missing probe library is this build's fault, a refused instance or a failed enumeration is the
     * loader's, and neither is a verdict on the device.  The technical part - the {@code VkResult}
     * the loader returned - is kept in one parenthetical so the message stays readable.
     */
    private static String probeFailureDetail(Resources resources, VulkanProbeOutcome outcome) {
        String reason = outcome.failureLabel();
        if (reason == null) {
            reason = outcome.status.name();
        }
        switch (outcome.status) {
            case LIBRARY_UNAVAILABLE:
                return t(resources, R.string.compat_detail_vulkan_probe_missing,
                        "Vulkan is present, but this build does not carry the GPU probe library, so "
                                + "the extensions and features the renderer needs are unconfirmed. "
                                + "Install the full build to check them.");
            case INSTANCE_CREATE_FAILED:
                return t(resources, R.string.compat_detail_vulkan_instance_failed,
                        "The Vulkan loader refused to create an instance (%1$s), so the driver's "
                                + "extensions and features could not be read. This is not a verdict "
                                + "on the device.", reason);
            case ENUMERATION_FAILED:
                return t(resources, R.string.compat_detail_vulkan_enumeration_failed,
                        "The Vulkan loader could not list the physical devices (%1$s), so the "
                                + "extensions and features the renderer needs are unconfirmed.",
                        reason);
            default:
                return t(resources, R.string.compat_detail_vulkan_probe_failed,
                        "The GPU probe failed (%1$s), so the extensions and features the renderer "
                                + "needs are unconfirmed.", reason);
        }
    }

    /** A localized string, or the English fallback when no resources were supplied. */
    private static String t(Resources resources, int id, String fallback, Object... args) {
        return resources != null ? resources.getString(id, args)
                : String.format(Locale.ROOT, fallback, args);
    }

    private static String orUnknown(String value) {
        return value == null ? "This GPU" : value;
    }

    private static Check ok(String name, String detail, boolean mandatory) {
        return new Check(name, detail, mandatory, true, false, false);
    }

    private static Check failed(String name, String detail, boolean mandatory) {
        return new Check(name, detail, mandatory, false, true, false);
    }

    private static Check unverified(String name, String detail, boolean mandatory) {
        return new Check(name, detail, mandatory, false, false, true);
    }

    private static boolean contains(String[] values, String wanted) {
        for (String value : values) {
            if (wanted.equalsIgnoreCase(value)) {
                return true;
            }
        }
        return false;
    }

    private static String join(String[] values) {
        StringBuilder text = new StringBuilder();
        for (int i = 0; i < values.length; i++) {
            if (i != 0) {
                text.append(", ");
            }
            text.append(values[i]);
        }
        return text.toString();
    }
}
