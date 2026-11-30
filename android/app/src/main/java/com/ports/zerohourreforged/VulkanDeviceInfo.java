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

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * One Vulkan physical device, as {@code VkPhysicalDeviceProperties} and the device's own extension
 * and feature queries reported it.
 *
 * <p>This is what the Vulkan loader says, not what Android's package manager claims: the platform
 * only publishes "Vulkan hardware is present, at version X".  The name, the vendor and device IDs,
 * the driver version and the presence of the extensions and features the renderer needs all come
 * from {@code vkEnumeratePhysicalDevices} and its follow-up queries, which is why a device that
 * advertises Vulkan can still be found unsupported here.
 *
 * <p>Every value is nullable or zero-initialised rather than defaulted: an unknown vendor is
 * {@link #UNKNOWN_ID}, not "Qualcomm".
 */
public final class VulkanDeviceInfo {

    /** The value of a vendor or device ID the driver did not report. */
    public static final int UNKNOWN_ID = -1;

    /** {@code VkPhysicalDeviceType}, in the order the Vulkan header defines it. */
    public enum DeviceType {
        OTHER,
        INTEGRATED_GPU,
        DISCRETE_GPU,
        VIRTUAL_GPU,
        CPU,
        UNKNOWN;

        /** The enum for a {@code VkPhysicalDeviceType} value; {@link #UNKNOWN} for anything else. */
        public static DeviceType fromVulkan(int value) {
            switch (value) {
                case 0: return OTHER;
                case 1: return INTEGRATED_GPU;
                case 2: return DISCRETE_GPU;
                case 3: return VIRTUAL_GPU;
                case 4: return CPU;
                default: return UNKNOWN;
            }
        }
    }

    /** {@code VkPhysicalDeviceProperties::deviceName}, e.g. {@code "Adreno (TM) 740"}. */
    public final String deviceName;
    /** {@code VkPhysicalDeviceProperties::vendorID}, or {@link #UNKNOWN_ID}. */
    public final int vendorId;
    /** {@code VkPhysicalDeviceProperties::deviceID}, or {@link #UNKNOWN_ID}. */
    public final int deviceId;
    /** {@code VkPhysicalDeviceProperties::deviceType}. */
    public final DeviceType deviceType;
    /** {@code VkPhysicalDeviceProperties::apiVersion}, packed as a Vulkan version. */
    public final int apiVersion;
    /** {@code VkPhysicalDeviceProperties::driverVersion}, in the vendor's own encoding. */
    public final int driverVersion;
    /** {@code VkPhysicalDeviceDriverProperties::driverName} when {@code VK_KHR_driver_properties}
     * was reported, else null. */
    public final String driverName;
    /** {@code VkPhysicalDeviceDriverProperties::driverInfo}, the same condition. */
    public final String driverInfo;
    /** The {@link AndroidRequirements#REQUIRED_EXTENSIONS} this device reports; never null. */
    public final String[] extensions;
    /** The extensions in {@link AndroidRequirements#REQUIRED_EXTENSIONS} this device lacks. */
    public final String[] missingExtensions;
    /** The features in {@link AndroidRequirements#REQUIRED_FEATURES} this device lacks. */
    public final String[] missingFeatures;

    public VulkanDeviceInfo(String deviceName, int vendorId, int deviceId, DeviceType deviceType,
            int apiVersion, int driverVersion, String driverName, String driverInfo,
            String[] extensions, String[] missingExtensions, String[] missingFeatures) {
        this.deviceName = deviceName == null || deviceName.trim().isEmpty()
                ? null : deviceName.trim();
        this.vendorId = vendorId;
        this.deviceId = deviceId;
        this.deviceType = deviceType == null ? DeviceType.UNKNOWN : deviceType;
        this.apiVersion = apiVersion;
        this.driverVersion = driverVersion;
        this.driverName = driverName == null || driverName.trim().isEmpty()
                ? null : driverName.trim();
        this.driverInfo = driverInfo == null || driverInfo.trim().isEmpty()
                ? null : driverInfo.trim();
        this.extensions = extensions == null ? new String[0] : extensions;
        this.missingExtensions = missingExtensions == null ? new String[0] : missingExtensions;
        this.missingFeatures = missingFeatures == null ? new String[0] : missingFeatures;
    }

    /**
     * Whether this is a CPU implementation - SwiftShader and the like - rather than a GPU.
     *
     * <p>Decided from {@code VkPhysicalDeviceType}, which the driver itself declares, never from the
     * name: a renderer called "SwiftShader" that a driver reports as an integrated GPU is a driver
     * claim, and a GPU whose name happens to contain a software vendor's word is not software.
     */
    public boolean isSoftware() {
        return deviceType == DeviceType.CPU;
    }

    /** The vendor's name from {@code vendorID}; null when the ID is unknown or unlisted. */
    public String vendorName() {
        return vendorName(vendorId);
    }

    /**
     * The PCI vendor ID behind a Vulkan {@code vendorID}, or null when the ID is unknown.
     *
     * <p>Only IDs that identify one vendor are listed.  Vulkan allocates its own range for vendors
     * outside PCI, so an unlisted ID means "not known here", not "unknown vendor".
     */
    public static String vendorName(int vendorId) {
        switch (vendorId) {
            case 0x5143: return "Qualcomm";
            case 0x13B5: return "Arm";
            case 0x1010: return "Imagination Technologies";
            case 0x1002: return "AMD";
            case 0x10DE: return "NVIDIA";
            case 0x8086: return "Intel";
            default: return null;
        }
    }

    /**
     * {@code driverVersion} in a readable form.  NVIDIA packs it as four 8-bit fields, Intel as a
     * different four-field split, and everyone else follows {@code VK_MAKE_VERSION}, so the vendor
     * decides the decoding - there is no single correct reading of this integer.
     */
    public String formattedDriverVersion() {
        return formatDriverVersion(vendorId, driverVersion);
    }

    /** {@link #formattedDriverVersion()} for a raw value; null when nothing was reported. */
    public static String formatDriverVersion(int vendorId, int driverVersion) {
        if (driverVersion == 0) {
            return null;
        }
        switch (vendorId) {
            case 0x10DE: // NVIDIA: (10, 8, 8, 6) from the most significant field down
                return String.format(Locale.ROOT, "%d.%d.%d.%d",
                        (driverVersion >>> 22) & 0x3ff,
                        (driverVersion >>> 14) & 0xff,
                        (driverVersion >>> 6) & 0xff,
                        driverVersion & 0x3f);
            case 0x8086: // Intel: (8, 8, 6, 10) with the build in the top field
                return String.format(Locale.ROOT, "%d.%d.%d.%d",
                        (driverVersion >>> 24) & 0xff,
                        (driverVersion >>> 16) & 0xff,
                        (driverVersion >>> 8) & 0xff,
                        driverVersion & 0xff);
            default: // VK_MAKE_VERSION
                return AndroidRequirements.formatVulkanVersion(driverVersion);
        }
    }

    /**
     * The physical device to show: a hardware GPU in preference to a CPU implementation, then the
     * highest Vulkan API version, then enumeration order.
     *
     * <p>A device that offers both - a Vulkan driver plus SwiftShader - must not be described by the
     * software one, which is what enumeration order alone would do on some emulators.
     */
    public static VulkanDeviceInfo best(List<VulkanDeviceInfo> devices) {
        if (devices == null || devices.isEmpty()) {
            return null;
        }
        VulkanDeviceInfo best = null;
        for (VulkanDeviceInfo candidate : devices) {
            if (best == null || better(candidate, best)) {
                best = candidate;
            }
        }
        return best;
    }

    private static boolean better(VulkanDeviceInfo candidate, VulkanDeviceInfo current) {
        if (candidate.isSoftware() != current.isSoftware()) {
            return !candidate.isSoftware();
        }
        return candidate.apiVersion > current.apiVersion;
    }

    /** The same values as {@code key=value} lines, the form the JNI probe returns. */
    public static List<VulkanDeviceInfo> parse(String[] encoded) {
        List<VulkanDeviceInfo> devices = new ArrayList<>();
        if (encoded == null) {
            return devices;
        }
        for (String text : encoded) {
            VulkanDeviceInfo device = parseOne(text);
            if (device != null) {
                devices.add(device);
            }
        }
        return devices;
    }

    /**
     * One device from its encoded lines.  A line this version does not know is ignored, so a probe
     * that learns to report more does not break an older parser.
     */
    static VulkanDeviceInfo parseOne(String text) {
        if (text == null || text.isEmpty()) {
            return null;
        }
        String name = null;
        String driverName = null;
        String driverInfo = null;
        int vendorId = UNKNOWN_ID;
        int deviceId = UNKNOWN_ID;
        int deviceType = -1;
        int apiVersion = 0;
        int driverVersion = 0;
        List<String> extensions = new ArrayList<>();
        List<String> presentFeatures = new ArrayList<>();
        for (String line : text.split("\n")) {
            int equals = line.indexOf('=');
            if (equals <= 0) {
                continue;
            }
            String key = line.substring(0, equals);
            String value = line.substring(equals + 1);
            switch (key) {
                case "name": name = value; break;
                case "vendor": vendorId = parseInt(value, UNKNOWN_ID); break;
                case "device": deviceId = parseInt(value, UNKNOWN_ID); break;
                case "type": deviceType = parseInt(value, -1); break;
                case "api": apiVersion = parseInt(value, 0); break;
                case "driver": driverVersion = parseInt(value, 0); break;
                case "driverName": driverName = value; break;
                case "driverInfo": driverInfo = value; break;
                case "ext": {
                    // "ext=NAME:1" when the driver reports it present; a library from before the
                    // flag reported only the names it had.
                    int colon = value.lastIndexOf(':');
                    if (colon > 0) {
                        if ("1".equals(value.substring(colon + 1).trim())) {
                            extensions.add(value.substring(0, colon));
                        }
                    } else if (!value.trim().isEmpty()) {
                        extensions.add(value.trim());
                    }
                    break;
                }
                case "feature": {
                    int colon = value.indexOf(':');
                    if (colon > 0 && "1".equals(value.substring(colon + 1))) {
                        presentFeatures.add(value.substring(0, colon));
                    }
                    break;
                }
                default: break;
            }
        }
        if (name == null && vendorId == UNKNOWN_ID && apiVersion == 0) {
            return null;
        }
        return new VulkanDeviceInfo(
                name,
                vendorId,
                deviceId,
                deviceType < 0 ? DeviceType.UNKNOWN : DeviceType.fromVulkan(deviceType),
                apiVersion,
                driverVersion,
                driverName,
                driverInfo,
                extensions.toArray(new String[0]),
                AndroidRequirements.missingFrom(AndroidRequirements.REQUIRED_EXTENSIONS, extensions),
                AndroidRequirements.missingFrom(AndroidRequirements.REQUIRED_FEATURES,
                        presentFeatures));
    }

    private static int parseInt(String text, int fallback) {
        try {
            String trimmed = text.trim();
            if (trimmed.startsWith("0x") || trimmed.startsWith("0X")) {
                return (int) Long.parseLong(trimmed.substring(2), 16);
            }
            return Integer.parseInt(trimmed);
        } catch (NumberFormatException e) {
            return fallback;
        }
    }
}
