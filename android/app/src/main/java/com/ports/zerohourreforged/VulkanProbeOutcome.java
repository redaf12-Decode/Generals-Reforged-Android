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
 * Why the Vulkan probe ended as it did, and whether the answer describes the device at all.
 *
 * <p>Six outcomes are possible and only one of them is "this device has no Vulkan".  The rest mean
 * the question was never answered - the probe library is missing from this build, the loader refused
 * an instance, the device list could not be read - and reporting any of those as "no Vulkan" would
 * blame the device for a failure in this app.  {@link #canConcludeNoVulkan()} is the single place
 * that distinction is made, so the screen and the evaluator cannot disagree about it.
 *
 * <p>Pure Java, no Android types: this is parsed and asserted on the build host.
 */
public final class VulkanProbeOutcome {

    /** The outcome of one attempt to ask the Vulkan loader. */
    public enum Status {
        /** Nothing has been asked yet, or the answer predates the probe. */
        NOT_RUN,
        /** {@code libgpuinfo.so} could not be loaded, so no Vulkan call was made at all. */
        LIBRARY_UNAVAILABLE,
        /** {@code vkCreateInstance} failed; {@link #vkResult} is the code it returned. */
        INSTANCE_CREATE_FAILED,
        /** {@code vkEnumeratePhysicalDevices} failed; {@link #vkResult} is the code it returned. */
        ENUMERATION_FAILED,
        /** The probe could not allocate its own working memory. */
        OUT_OF_MEMORY,
        /** The native call threw or answered something this version cannot read. */
        PROBE_ERROR,
        /** The loader answered and lists no physical device: this device really has no Vulkan GPU. */
        NO_DEVICE,
        /** The loader answered with at least one physical device. */
        DEVICES_FOUND,
    }

    /** The status, which decides what the screen is allowed to claim. */
    public final Status status;
    /** The raw {@code VkResult} of the failing call, or 0 when the status has no such call. */
    public final int vkResult;
    /** That code's Vulkan name, e.g. {@code "VK_ERROR_INCOMPATIBLE_DRIVER"}; null when unknown. */
    public final String vkResultName;
    /** Free text for a failure that has no code - an exception class, or what was unreadable. */
    public final String detail;

    private VulkanProbeOutcome(Status status, int vkResult, String vkResultName, String detail) {
        this.status = status == null ? Status.PROBE_ERROR : status;
        this.vkResult = vkResult;
        this.vkResultName = vkResultName == null || vkResultName.trim().isEmpty()
                ? null : vkResultName.trim();
        this.detail = detail == null || detail.trim().isEmpty() ? null : detail.trim();
    }

    public static VulkanProbeOutcome notRun() {
        return new VulkanProbeOutcome(Status.NOT_RUN, 0, null, null);
    }

    public static VulkanProbeOutcome libraryUnavailable(String detail) {
        return new VulkanProbeOutcome(Status.LIBRARY_UNAVAILABLE, 0, null, detail);
    }

    public static VulkanProbeOutcome instanceCreateFailed(int vkResult, String vkResultName) {
        return new VulkanProbeOutcome(Status.INSTANCE_CREATE_FAILED, vkResult, vkResultName, null);
    }

    public static VulkanProbeOutcome enumerationFailed(int vkResult, String vkResultName) {
        return new VulkanProbeOutcome(Status.ENUMERATION_FAILED, vkResult, vkResultName, null);
    }

    public static VulkanProbeOutcome outOfMemory(int vkResult, String vkResultName) {
        return new VulkanProbeOutcome(Status.OUT_OF_MEMORY, vkResult, vkResultName, null);
    }

    public static VulkanProbeOutcome probeError(String detail) {
        return new VulkanProbeOutcome(Status.PROBE_ERROR, 0, null, detail);
    }

    public static VulkanProbeOutcome noDevice() {
        return new VulkanProbeOutcome(Status.NO_DEVICE, 0, null, null);
    }

    public static VulkanProbeOutcome devicesFound() {
        return new VulkanProbeOutcome(Status.DEVICES_FOUND, 0, null, null);
    }

    /**
     * The outcome a probe header names, or {@link Status#PROBE_ERROR} for a status this version does
     * not know: a newer library must not be read as a device report.
     */
    static VulkanProbeOutcome fromHeader(String statusToken, int vkResult, String vkResultName,
            String detail) {
        String token = statusToken == null ? "" : statusToken.trim();
        switch (token) {
            case "devices":
                return devicesFound();
            case "no-device":
                return noDevice();
            case "create-instance-failed":
                return instanceCreateFailed(vkResult, vkResultName);
            case "enumerate-failed":
                return enumerationFailed(vkResult, vkResultName);
            case "out-of-memory":
                return outOfMemory(vkResult, vkResultName);
            default:
                return probeError(token.isEmpty() ? "the probe reported no status"
                        : "the probe reported an unknown status: " + token);
        }
    }

    /** Whether the loader actually answered: it either found devices or found none. */
    public boolean ran() {
        return status == Status.NO_DEVICE || status == Status.DEVICES_FOUND;
    }

    /**
     * Whether "this device has no Vulkan" may be concluded.
     *
     * <p>Only a successful enumeration that returned nothing says that.  A missing library, a
     * refused instance and a failed enumeration are all "could not ask", and must be reported as
     * such even though none of them produced a device.
     */
    public boolean canConcludeNoVulkan() {
        return status == Status.NO_DEVICE;
    }

    /** Whether the probe ran but could not read the driver's report. */
    public boolean couldNotVerify() {
        return status == Status.LIBRARY_UNAVAILABLE
                || status == Status.INSTANCE_CREATE_FAILED
                || status == Status.ENUMERATION_FAILED
                || status == Status.OUT_OF_MEMORY
                || status == Status.PROBE_ERROR;
    }

    /**
     * The failure in a form a message can quote: the Vulkan error name, the number when the name is
     * not known, or null when there is no code to show.
     */
    public String failureLabel() {
        if (vkResultName != null) {
            return vkResultName;
        }
        if (status == Status.INSTANCE_CREATE_FAILED || status == Status.ENUMERATION_FAILED
                || status == Status.OUT_OF_MEMORY) {
            return "VkResult " + vkResult;
        }
        return detail;
    }

    /** One line for the log and for a bug report: the status, the code and the detail, if any. */
    public String diagnostic() {
        StringBuilder text = new StringBuilder(status.name());
        String label = failureLabel();
        if (label != null) {
            text.append(" (").append(label);
            if (vkResultName != null && vkResult != 0) {
                text.append(", VkResult ").append(vkResult);
            }
            text.append(')');
        }
        return text.toString();
    }

    @Override
    public String toString() {
        return diagnostic();
    }
}
