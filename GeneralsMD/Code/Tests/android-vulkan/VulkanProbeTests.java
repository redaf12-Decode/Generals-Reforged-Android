/*
 * VulkanProbeTests for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import java.util.List;

/**
 * Host tests for the launcher's Vulkan probe report: the text protocol {@code libgpuinfo.so}
 * answers with, and the rule that decides whether the answer describes the device or only the
 * probe's own failure.
 *
 * <p>This is the rule the whole screen depends on.  A device whose loader lists no physical device
 * has no Vulkan; a build without the probe library, a loader that refuses an instance and an
 * enumeration that fails all produce "no device" too, and none of them is a verdict on the device.
 * The distinction is asserted here, on the build host, with no phone and no driver, because a wrong
 * answer tells a player to switch renderer when the fault is this app's.
 *
 * <p>No JUnit and no Android types: the classes under test are pure Java on purpose.  Run with
 * {@code GeneralsMD/Code/Tests/run_android_vulkan_probe_tests.sh}.
 */
public final class VulkanProbeTests {

    private static int passed;
    private static int failed;

    private VulkanProbeTests() {
    }

    public static void main(String[] args) {
        deviceReports();
        absenceIsOnlyAnEmptyEnumeration();
        probeFailuresAreNotAbsence();
        unreadableAnswers();
        extensionAndFeatureFlags();
        outcomesCarriedByGpuInfo();

        System.out.println();
        System.out.println(passed + " passed, " + failed + " failed");
        if (failed != 0) {
            System.exit(1);
        }
    }

    // --- The device reports ---------------------------------------------------------------

    private static void deviceReports() {
        section("A header with devices is a device report");

        String header = "probe=2\nstatus=devices\ndeviceCount=2\ninstanceApi=4202496\n";
        String[] encoded = {
            header,
            "name=SwiftShader\nvendor=0x5143\ntype=4\napi=4206592\n"
                    + "ext=VK_KHR_swapchain:1\next=VK_KHR_maintenance1:1\n"
                    + "feature=independentBlend:1\nfeature=imageCubeArray:1\n"
                    + "feature=sampleRateShading:1\n",
            "name=Adreno (TM) 740\nvendor=0x5143\ndevice=0x7040001\ntype=1\napi=4206592\n"
                    + "driver=134283264\ndriverName=Qualcomm Proprietary\ndriverInfo=Adreno 740\n"
                    + "ext=VK_KHR_swapchain:1\next=VK_KHR_maintenance1:1\n"
                    + "feature=independentBlend:1\nfeature=imageCubeArray:1\n"
                    + "feature=sampleRateShading:1\n",
        };

        VulkanProbeReport report = VulkanProbeReport.parse(encoded);
        check("the probe ran", report.outcome.ran(), report.outcome);
        check("the status is devices found",
                report.outcome.status == VulkanProbeOutcome.Status.DEVICES_FOUND,
                report.outcome);
        check("both devices are read, not only the first", report.devices.size() == 2,
                report.devices.size());
        check("the hardware GPU is preferred over the software one",
                report.best() != null && "Adreno (TM) 740".equals(report.best().deviceName),
                report.best() == null ? "none" : report.best().deviceName);
        check("a device with everything required has nothing missing",
                report.best() != null && report.best().missingExtensions.length == 0
                        && report.best().missingFeatures.length == 0,
                report.best() == null ? "none" : join(report.best().missingExtensions));

        VulkanDeviceInfo adreno = report.devices.get(1);
        check("the vendor is read from the driver, not the name",
                "Qualcomm".equals(adreno.vendorName()), adreno.vendorName());
        check("the driver name is read", "Qualcomm Proprietary".equals(adreno.driverName),
                adreno.driverName);
        check("the device id is read", adreno.deviceId == 0x07040001,
                Integer.toHexString(adreno.deviceId));
    }

    // --- The one authoritative absence ----------------------------------------------------

    private static void absenceIsOnlyAnEmptyEnumeration() {
        section("Only an empty enumeration means \"this device has no Vulkan\"");

        VulkanProbeReport none = VulkanProbeReport.parse(
                new String[] {"probe=2\nstatus=no-device\ndeviceCount=0\ninstanceApi=4202496\n"});
        check("no-device is an answer, not a failure", none.outcome.ran(), none.outcome);
        check("no-device concludes the device has no Vulkan",
                none.outcome.canConcludeNoVulkan(), none.outcome);
        check("no-device is not a verification failure", !none.outcome.couldNotVerify(),
                none.outcome);
        check("no-device lists no device", none.devices.isEmpty(), none.devices.size());
        check("no-device has no best device", none.best() == null, "none");
    }

    // --- The failures that must never be read as absence -----------------------------------

    private static void probeFailuresAreNotAbsence() {
        section("A probe that could not answer is never \"no Vulkan\"");

        VulkanProbeReport instance = VulkanProbeReport.parse(new String[] {
            "probe=2\nstatus=create-instance-failed\nvkResult=-9\n"
                    + "vkResultName=VK_ERROR_INCOMPATIBLE_DRIVER\ndeviceCount=0\ninstanceApi=4194304\n",
        });
        check("a refused instance is its own status",
                instance.outcome.status == VulkanProbeOutcome.Status.INSTANCE_CREATE_FAILED,
                instance.outcome);
        check("a refused instance does not conclude there is no Vulkan",
                !instance.outcome.canConcludeNoVulkan(), instance.outcome);
        check("a refused instance is \"could not verify\"", instance.outcome.couldNotVerify(),
                instance.outcome);
        check("the VkResult code is kept", instance.outcome.vkResult == -9,
                instance.outcome.vkResult);
        check("the VkResult name is kept",
                "VK_ERROR_INCOMPATIBLE_DRIVER".equals(instance.outcome.failureLabel()),
                instance.outcome.failureLabel());
        check("the diagnostic quotes the code",
                instance.outcome.diagnostic().contains("VK_ERROR_INCOMPATIBLE_DRIVER"),
                instance.outcome.diagnostic());

        VulkanProbeReport enumeration = VulkanProbeReport.parse(new String[] {
            "probe=2\nstatus=enumerate-failed\nvkResult=-3\n"
                    + "vkResultName=VK_ERROR_INITIALIZATION_FAILED\ndeviceCount=0\n",
        });
        check("a failed enumeration is its own status",
                enumeration.outcome.status == VulkanProbeOutcome.Status.ENUMERATION_FAILED,
                enumeration.outcome);
        check("a failed enumeration does not conclude there is no Vulkan",
                !enumeration.outcome.canConcludeNoVulkan(), enumeration.outcome);

        VulkanProbeReport memory = VulkanProbeReport.parse(
                new String[] {"probe=2\nstatus=out-of-memory\nvkResult=-1\ndeviceCount=0\n"});
        check("an allocation failure is its own status",
                memory.outcome.status == VulkanProbeOutcome.Status.OUT_OF_MEMORY,
                memory.outcome);

        VulkanProbeOutcome missing = VulkanProbeOutcome.libraryUnavailable(
                "java.lang.UnsatisfiedLinkError: dlopen failed: library \"libgpuinfo.so\" not found");
        check("a missing library is its own status",
                missing.status == VulkanProbeOutcome.Status.LIBRARY_UNAVAILABLE, missing);
        check("a missing library does not conclude there is no Vulkan",
                !missing.canConcludeNoVulkan(), missing);
        check("a missing library keeps the loader's reason",
                missing.failureLabel() != null && missing.failureLabel().contains("libgpuinfo.so"),
                missing.failureLabel());
        check("a missing library differs from an empty device list",
                missing.status != VulkanProbeOutcome.noDevice().status,
                missing.status + " vs " + VulkanProbeOutcome.noDevice().status);
    }

    // --- Answers this version cannot use ---------------------------------------------------

    private static void unreadableAnswers() {
        section("An unreadable answer is an error, not an absence");

        VulkanProbeReport nothing = VulkanProbeReport.parse(null);
        check("no answer at all is a probe error",
                nothing.outcome.status == VulkanProbeOutcome.Status.PROBE_ERROR, nothing.outcome);
        check("no answer at all does not conclude there is no Vulkan",
                !nothing.outcome.canConcludeNoVulkan(), nothing.outcome);

        VulkanProbeReport empty = VulkanProbeReport.parse(new String[0]);
        check("an empty array is a probe error, not an empty enumeration",
                empty.outcome.status == VulkanProbeOutcome.Status.PROBE_ERROR, empty.outcome);

        VulkanProbeReport devicesThatCannotBeRead = VulkanProbeReport.parse(
                new String[] {"probe=2\nstatus=devices\ndeviceCount=1\n", "garbage"});
        check("a device report that cannot be read is a probe error",
                devicesThatCannotBeRead.outcome.status == VulkanProbeOutcome.Status.PROBE_ERROR,
                devicesThatCannotBeRead.outcome);
        check("the lost device count is named",
                devicesThatCannotBeRead.outcome.detail != null
                        && devicesThatCannotBeRead.outcome.detail.contains("1"),
                devicesThatCannotBeRead.outcome.detail);

        VulkanProbeReport unknown = VulkanProbeReport.parse(
                new String[] {"probe=2\nstatus=from-the-future\ndeviceCount=0\n"});
        check("an unknown status is not read as a device report",
                unknown.outcome.status == VulkanProbeOutcome.Status.PROBE_ERROR, unknown.outcome);

        // A library from before the header existed: every element is a device report.
        VulkanProbeReport legacy = VulkanProbeReport.parse(new String[] {
            "name=Adreno (TM) 740\nvendor=0x5143\ntype=1\napi=4206592\n",
        });
        check("a report without a header is still read as devices",
                legacy.outcome.status == VulkanProbeOutcome.Status.DEVICES_FOUND
                        && legacy.devices.size() == 1,
                legacy.outcome);
        VulkanProbeReport legacyEmpty = VulkanProbeReport.parse(new String[] {""});
        check("a headerless empty answer is an empty enumeration",
                legacyEmpty.outcome.status == VulkanProbeOutcome.Status.NO_DEVICE,
                legacyEmpty.outcome);
    }

    // --- The extension and feature flags the native side writes ----------------------------

    private static void extensionAndFeatureFlags() {
        section("Extensions and features are read with their present/absent flag");

        VulkanDeviceInfo present = VulkanDeviceInfo.parseOne(
                "name=GPU\nvendor=0x5143\ntype=1\napi=4206592\n"
                        + "ext=VK_KHR_swapchain:1\next=VK_KHR_maintenance1:1\n"
                        + "feature=independentBlend:1\nfeature=imageCubeArray:1\n"
                        + "feature=sampleRateShading:1\n");
        check("both required extensions are read",
                present != null && present.missingExtensions.length == 0,
                present == null ? "none" : join(present.missingExtensions));
        check("all required features are read",
                present != null && present.missingFeatures.length == 0,
                present == null ? "none" : join(present.missingFeatures));

        VulkanDeviceInfo absent = VulkanDeviceInfo.parseOne(
                "name=GPU\nvendor=0x5143\ntype=1\napi=4206592\n"
                        + "ext=VK_KHR_swapchain:1\next=VK_KHR_maintenance1:0\n"
                        + "feature=independentBlend:1\nfeature=imageCubeArray:0\n"
                        + "feature=sampleRateShading:1\n");
        check("an extension reported absent is missing",
                absent != null && absent.missingExtensions.length == 1
                        && "VK_KHR_maintenance1".equals(absent.missingExtensions[0]),
                absent == null ? "none" : join(absent.missingExtensions));
        check("a feature reported absent is missing",
                absent != null && absent.missingFeatures.length == 1
                        && "imageCubeArray".equals(absent.missingFeatures[0]),
                absent == null ? "none" : join(absent.missingFeatures));
        check("an absent extension is not listed as present",
                absent != null && !contains(absent.extensions, "VK_KHR_maintenance1"),
                absent == null ? "none" : join(absent.extensions));

        // The names must be the ones the renderer's requirements name, or the check is meaningless.
        VulkanDeviceInfo noExtensions = VulkanDeviceInfo.parseOne(
                "name=GPU\nvendor=0x5143\ntype=1\napi=4206592\n");
        check("a device that reports no extensions is missing all of them",
                noExtensions != null
                        && noExtensions.missingExtensions.length
                                == AndroidRequirements.REQUIRED_EXTENSIONS.length,
                noExtensions == null ? "none" : join(noExtensions.missingExtensions));
    }

    // --- The outcome travels with the GPU name --------------------------------------------

    private static void outcomesCarriedByGpuInfo() {
        section("GpuInfo carries the outcome, so the screen can tell the cases apart");

        VulkanDeviceInfo device = VulkanDeviceInfo.parseOne(
                "name=Adreno (TM) 740\nvendor=0x5143\ntype=1\napi=4206592\n"
                        + "ext=VK_KHR_swapchain:1\next=VK_KHR_maintenance1:1\n"
                        + "feature=independentBlend:1\nfeature=imageCubeArray:1\n"
                        + "feature=sampleRateShading:1\n");

        GpuInfo probed = new GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE,
                device, VulkanProbeOutcome.devicesFound());
        check("a probed device reports the probe ran", probed.vulkanProbed, probed.vulkanOutcome);

        GpuInfo absent = new GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE,
                null, VulkanProbeOutcome.noDevice());
        check("an empty enumeration reports the probe ran", absent.vulkanProbed,
                absent.vulkanOutcome);
        check("an empty enumeration is \"no Vulkan\"",
                absent.vulkanOutcome.canConcludeNoVulkan(), absent.vulkanOutcome);

        GpuInfo unverified = new GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE,
                null, VulkanProbeOutcome.libraryUnavailable("no libgpuinfo.so in this APK"));
        check("a missing probe library reports the probe did not run", !unverified.vulkanProbed,
                unverified.vulkanOutcome);
        check("a missing probe library is not \"no Vulkan\"",
                !unverified.vulkanOutcome.canConcludeNoVulkan(), unverified.vulkanOutcome);

        // The boolean form predates the outcome and must keep its meaning for older callers.
        GpuInfo legacyProbed = new GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE,
                null, true);
        check("the boolean form still means an empty enumeration",
                legacyProbed.vulkanOutcome.status == VulkanProbeOutcome.Status.NO_DEVICE,
                legacyProbed.vulkanOutcome);
        GpuInfo legacyUnprobed = new GpuInfo(GraphicsBackendValue.VULKAN,
                GlesRenderer.UNAVAILABLE, null, false);
        check("the boolean form still means the probe did not run",
                legacyUnprobed.vulkanOutcome.status == VulkanProbeOutcome.Status.NOT_RUN,
                legacyUnprobed.vulkanOutcome);

        List<VulkanDeviceInfo> devices = VulkanDeviceInfo.parse(new String[] {
            "name=Adreno (TM) 740\nvendor=0x5143\ntype=1\napi=4206592\n",
        });
        check("VulkanDeviceInfo.parse still reads device-only arrays", devices.size() == 1,
                devices.size());
    }

    // --- Helpers ---------------------------------------------------------------------------

    private static boolean contains(String[] values, String wanted) {
        for (String value : values) {
            if (wanted.equals(value)) {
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

    private static void section(String name) {
        System.out.println();
        System.out.println("== " + name);
    }

    private static void check(String what, boolean ok, Object detail) {
        if (ok) {
            passed++;
            System.out.println("  ok   " + what);
        } else {
            failed++;
            System.out.println("  FAIL " + what + "  [" + detail + "]");
        }
    }
}
