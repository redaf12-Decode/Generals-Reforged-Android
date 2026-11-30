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
import java.util.Collections;
import java.util.List;

/**
 * What {@code libgpuinfo.so} answered: the probe's own outcome plus the physical devices it read.
 *
 * <p>The native side returns a {@code String[]} whose first element is a header
 * ({@code probe=2}, {@code status=...}, and on failure the {@code VkResult}) and whose remaining
 * elements are one report per physical device.  Keeping the encoding textual is what lets this
 * parsing - the part that decides "no Vulkan" from "could not ask" - be tested on the build host
 * with no device and no driver.
 *
 * <p>A probe that reports devices but whose reports cannot be read is an error, not an absence: the
 * difference matters, because "the driver said nothing we understand" must never be shown to a
 * player as "your device has no Vulkan".
 */
public final class VulkanProbeReport {

    /** The header's first key; a report without it predates the header and is read as devices. */
    static final String HEADER_KEY = "probe";

    /** The probe's outcome: the only source of "no Vulkan" and of "could not verify". */
    public final VulkanProbeOutcome outcome;

    /** The physical devices, in the order the loader listed them; never null. */
    public final List<VulkanDeviceInfo> devices;

    private VulkanProbeReport(VulkanProbeOutcome outcome, List<VulkanDeviceInfo> devices) {
        this.outcome = outcome;
        this.devices = Collections.unmodifiableList(devices);
    }

    /** The device to show, by {@link VulkanDeviceInfo#best(List)}'s rule; null when none. */
    public VulkanDeviceInfo best() {
        return VulkanDeviceInfo.best(devices);
    }

    /**
     * Reads the native answer.
     *
     * @param encoded the array the JNI probe returned, or null when the call itself failed.
     */
    public static VulkanProbeReport parse(String[] encoded) {
        if (encoded == null || encoded.length == 0) {
            return new VulkanProbeReport(
                    VulkanProbeOutcome.probeError("the probe returned no answer"),
                    new ArrayList<VulkanDeviceInfo>());
        }

        String header = encoded[0];
        boolean hasHeader = header != null && header.contains(HEADER_KEY + "=");
        if (!hasHeader) {
            // A library from before the header existed: every element is a device report, and an
            // empty answer is the only absence it can express.
            List<VulkanDeviceInfo> legacy = parseDevices(encoded, 0);
            return new VulkanProbeReport(legacy.isEmpty()
                    ? VulkanProbeOutcome.noDevice() : VulkanProbeOutcome.devicesFound(), legacy);
        }

        String status = null;
        int vkResult = 0;
        String vkResultName = null;
        String detail = null;
        int declaredDevices = -1;
        for (String line : header.split("\n")) {
            int equals = line.indexOf('=');
            if (equals <= 0) {
                continue;
            }
            String key = line.substring(0, equals).trim();
            String value = line.substring(equals + 1).trim();
            switch (key) {
                case "status": status = value; break;
                case "vkResult": vkResult = parseInt(value, 0); break;
                case "vkResultName": vkResultName = value; break;
                case "detail": detail = value; break;
                case "deviceCount": declaredDevices = parseInt(value, -1); break;
                default: break;
            }
        }

        VulkanProbeOutcome outcome =
                VulkanProbeOutcome.fromHeader(status, vkResult, vkResultName, detail);
        List<VulkanDeviceInfo> devices = parseDevices(encoded, 1);

        if (outcome.status == VulkanProbeOutcome.Status.DEVICES_FOUND && devices.isEmpty()) {
            // The loader listed something and none of it could be read: a probe fault, not an
            // absent GPU, and the count in the header says how much was lost.
            return new VulkanProbeReport(
                    VulkanProbeOutcome.probeError(declaredDevices > 0
                            ? "the probe listed " + declaredDevices
                                    + " device(s) that could not be read"
                            : "the probe reported devices but none could be read"),
                    devices);
        }
        if (outcome.status == VulkanProbeOutcome.Status.NO_DEVICE && !devices.isEmpty()) {
            // The reports are the stronger evidence: a header that says "none" beside a readable
            // device is a probe bug, and the device is still what the driver described.
            return new VulkanProbeReport(VulkanProbeOutcome.devicesFound(), devices);
        }
        return new VulkanProbeReport(outcome, devices);
    }

    private static List<VulkanDeviceInfo> parseDevices(String[] encoded, int firstIndex) {
        List<VulkanDeviceInfo> devices = new ArrayList<>();
        for (int i = firstIndex; i < encoded.length; i++) {
            VulkanDeviceInfo device = VulkanDeviceInfo.parseOne(encoded[i]);
            if (device != null) {
                devices.add(device);
            }
        }
        return devices;
    }

    private static int parseInt(String text, int fallback) {
        try {
            return Integer.parseInt(text.trim());
        } catch (NumberFormatException e) {
            return fallback;
        }
    }
}
