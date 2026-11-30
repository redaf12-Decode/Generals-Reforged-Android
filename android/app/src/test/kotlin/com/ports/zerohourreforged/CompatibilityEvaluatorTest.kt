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

package com.ports.zerohourreforged

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Host tests for [CompatibilityEvaluator].
 *
 * <p>The properties worth pinning are the ones a wrong answer would mislead a player about: the
 * selected backend decides the graphics requirement, a device that merely advertises Vulkan is not
 * called supported when its driver lacks what the renderer needs, and an unread fact never becomes
 * a pass. No resources are passed, so the English fallbacks are the strings under test.
 */
class CompatibilityEvaluatorTest {

    private fun device() = DeviceCapabilities().apply {
        model = "Pixel 8"
        androidRelease = "15"
        sdkInt = 35
        supportedAbis = arrayOf("arm64-v8a")
        totalRamBytes = 8L * 1024 * 1024 * 1024
        vulkanSupported = DeviceCapabilities.FieldState.PRESENT
        vulkanHardwareVersion = AndroidRequirements.packVulkanVersion(1, 3, 0)
        vulkanHardwareLevel = 1
    }

    private fun vulkanDevice(
        name: String = "Adreno (TM) 740",
        type: VulkanDeviceInfo.DeviceType = VulkanDeviceInfo.DeviceType.INTEGRATED_GPU,
        api: Int = AndroidRequirements.packVulkanVersion(1, 3, 0),
        missingExtensions: Array<String> = emptyArray(),
        missingFeatures: Array<String> = emptyArray(),
    ) = VulkanDeviceInfo(
        name,
        0x5143,
        0x07040001,
        type,
        api,
        0x00080100,
        null,
        null,
        arrayOf("VK_KHR_swapchain", "VK_KHR_maintenance1"),
        missingExtensions,
        missingFeatures,
    )

    private fun gpu(
        backend: String,
        vulkan: VulkanDeviceInfo? = vulkanDevice(),
        glesVersion: Int = 0x00030002,
        probed: Boolean = true,
    ) = GpuInfo(
        backend,
        GlesRenderer("Adreno (TM) 740", "Qualcomm", "OpenGL ES 3.2", glesVersion),
        vulkan,
        probed,
    )

    private fun evaluate(
        device: DeviceCapabilities = device(),
        backend: String = GraphicsBackendValue.VULKAN,
        gpu: GpuInfo? = gpu(backend),
    ) = CompatibilityEvaluator.evaluate(device, null, backend, gpu)

    private fun CompatibilityEvaluator.Report.checkNamed(name: String) =
        checks.first { it.name == name }

    /** The whole point of the probe: a device with everything the renderer needs is compatible. */
    @Test
    fun aVerifiedDeviceIsCompatible() {
        assertEquals(CompatibilityEvaluator.Result.COMPATIBLE, evaluate().result)
    }

    /**
     * The check the platform API could never make. The device advertises Vulkan 1.3; its driver
     * does not have the extension the renderer needs, so it is unsupported and the message names it.
     */
    @Test
    fun aDriverMissingAnExtensionIsUnsupportedAndSaysWhich() {
        val report = evaluate(
            gpu = gpu(GraphicsBackendValue.VULKAN, vulkanDevice(missingExtensions = arrayOf("VK_KHR_maintenance1"))),
        )
        val vulkan = report.checkNamed("Vulkan")

        assertEquals(CompatibilityEvaluator.Result.UNSUPPORTED, report.result)
        assertTrue(vulkan.failed)
        assertTrue(vulkan.detail.contains("VK_KHR_maintenance1"))
    }

    @Test
    fun aDriverMissingAFeatureIsUnsupportedAndSaysWhich() {
        val report = evaluate(
            gpu = gpu(GraphicsBackendValue.VULKAN, vulkanDevice(missingFeatures = arrayOf("imageCubeArray"))),
        )

        assertEquals(CompatibilityEvaluator.Result.UNSUPPORTED, report.result)
        assertTrue(report.checkNamed("Vulkan").detail.contains("imageCubeArray"))
    }

    /** SwiftShader satisfies Vulkan on paper; the renderer needs a GPU, so it does not count. */
    @Test
    fun aSoftwareVulkanDeviceIsUnsupported() {
        val report = evaluate(
            gpu = gpu(
                GraphicsBackendValue.VULKAN,
                vulkanDevice(name = "SwiftShader", type = VulkanDeviceInfo.DeviceType.CPU),
            ),
        )

        assertEquals(CompatibilityEvaluator.Result.UNSUPPORTED, report.result)
        assertTrue(report.checkNamed("Vulkan").detail.contains("SwiftShader"))
    }

    /**
     * With no probe, the platform's own claim is all there is, and it cannot answer the extension
     * and feature question: that is "unable to verify", never "supported".
     */
    @Test
    fun anUnprobedVulkanDeviceIsUnverifiedNotSupported() {
        val report = evaluate(gpu = null)
        val vulkan = report.checkNamed("Vulkan")

        assertTrue(vulkan.unverified)
        assertFalse(vulkan.satisfied)
        assertEquals(CompatibilityEvaluator.Result.UNABLE_TO_VERIFY, report.result)
    }

    /**
     * The three ways a probe can fail without asking the device anything are all "could not
     * verify", each with its own reason: a missing library is this build's fault, a refused
     * instance and a failed enumeration are the loader's. None of them is "no Vulkan".
     */
    @Test
    fun aProbeThatCouldNotAnswerIsUnverifiedNeverAbsent() {
        val missing = evaluate(
            gpu = GpuInfo(
                GraphicsBackendValue.VULKAN,
                GlesRenderer.UNAVAILABLE,
                null,
                VulkanProbeOutcome.libraryUnavailable("no libgpuinfo.so in this APK"),
            ),
        )
        assertTrue(missing.checkNamed("Vulkan").unverified)
        assertFalse(missing.checkNamed("Vulkan").failed)
        assertEquals(CompatibilityEvaluator.Result.UNABLE_TO_VERIFY, missing.result)
        assertTrue(
            missing.checkNamed("Vulkan").detail,
            missing.checkNamed("Vulkan").detail.contains("probe library"),
        )

        val instance = evaluate(
            gpu = GpuInfo(
                GraphicsBackendValue.VULKAN,
                GlesRenderer.UNAVAILABLE,
                null,
                VulkanProbeOutcome.instanceCreateFailed(-9, "VK_ERROR_INCOMPATIBLE_DRIVER"),
            ),
        )
        assertTrue(instance.checkNamed("Vulkan").unverified)
        assertEquals(CompatibilityEvaluator.Result.UNABLE_TO_VERIFY, instance.result)
        assertTrue(
            instance.checkNamed("Vulkan").detail,
            instance.checkNamed("Vulkan").detail.contains("VK_ERROR_INCOMPATIBLE_DRIVER"),
        )

        val enumeration = evaluate(
            gpu = GpuInfo(
                GraphicsBackendValue.VULKAN,
                GlesRenderer.UNAVAILABLE,
                null,
                VulkanProbeOutcome.enumerationFailed(-3, "VK_ERROR_INITIALIZATION_FAILED"),
            ),
        )
        assertTrue(enumeration.checkNamed("Vulkan").unverified)
        assertEquals(CompatibilityEvaluator.Result.UNABLE_TO_VERIFY, enumeration.result)
    }

    /** The one authoritative absence still fails, and says so. */
    @Test
    fun anEmptyDeviceListFailsTheVulkanRequirement() {
        val report = evaluate(
            gpu = GpuInfo(
                GraphicsBackendValue.VULKAN,
                GlesRenderer.UNAVAILABLE,
                null,
                VulkanProbeOutcome.noDevice(),
            ),
        )

        assertEquals(CompatibilityEvaluator.Result.UNSUPPORTED, report.result)
        assertTrue(report.checkNamed("Vulkan").failed)
        assertFalse(report.checkNamed("Vulkan").unverified)
    }

    /** A reported absence is a failure, not an unknown. */
    @Test
    fun aDeviceWithoutVulkanFailsTheVulkanRequirement() {
        val noVulkan = device().apply {
            vulkanSupported = DeviceCapabilities.FieldState.ABSENT
            vulkanHardwareVersion = 0
        }
        val report = evaluate(device = noVulkan, gpu = null)

        assertEquals(CompatibilityEvaluator.Result.UNSUPPORTED, report.result)
        assertTrue(report.checkNamed("Vulkan").failed)
    }

    /**
     * The backend decides which requirement is mandatory: the same device is unsupported on Vulkan
     * and supported on GLES, and the GLES verdict does not mention Vulkan at all.
     */
    @Test
    fun theSelectedBackendDecidesTheGraphicsRequirement() {
        val glesOnly = device().apply {
            vulkanSupported = DeviceCapabilities.FieldState.ABSENT
            vulkanHardwareVersion = 0
        }
        val onGles = evaluate(device = glesOnly, backend = GraphicsBackendValue.GLES, gpu = gpu(GraphicsBackendValue.GLES, vulkan = null))

        assertEquals(CompatibilityEvaluator.Result.COMPATIBLE, onGles.result)
        assertTrue(onGles.checks.none { it.name == "Vulkan" })
        assertTrue(onGles.checks.any { it.name == "OpenGL ES" })
    }

    /** The GLES floor is 3.1; the driver's own string is preferred over the platform's claim. */
    @Test
    fun anOldGlesVersionFailsAndAnUnknownOneIsUnverified() {
        val old = evaluate(
            device = device().apply { glesVersion = 0x00030002 },
            backend = GraphicsBackendValue.GLES,
            gpu = gpu(GraphicsBackendValue.GLES, vulkan = null, glesVersion = 0x00030000),
        )
        assertEquals(CompatibilityEvaluator.Result.UNSUPPORTED, old.result)
        assertTrue(old.checkNamed("OpenGL ES").failed)

        val unknown = evaluate(
            backend = GraphicsBackendValue.GLES,
            gpu = GpuInfo(GraphicsBackendValue.GLES, GlesRenderer.UNAVAILABLE, null, true),
        )
        assertEquals(CompatibilityEvaluator.Result.UNABLE_TO_VERIFY, unknown.result)
        assertTrue(unknown.checkNamed("OpenGL ES").unverified)
    }

    @Test
    fun a32BitDeviceIsUnsupported() {
        val report = evaluate(
            device = device().apply { supportedAbis = arrayOf("armeabi-v7a") },
        )

        assertEquals(CompatibilityEvaluator.Result.UNSUPPORTED, report.result)
        assertTrue(report.checkNamed("CPU architecture").failed)
    }

    @Test
    fun anOldAndroidVersionIsUnsupported() {
        val report = evaluate(device = device().apply { sdkInt = 29 })

        assertEquals(CompatibilityEvaluator.Result.UNSUPPORTED, report.result)
        assertTrue(report.checkNamed("Android version").failed)
    }

    /** An emulator is worth a word, but it is never the reason a device is called unsupported. */
    @Test
    fun anEmulatorIsNotedButNeverUnsupported() {
        val report = evaluate(device = device().apply { emulator = true })

        assertEquals(CompatibilityEvaluator.Result.PARTIALLY_COMPATIBLE, report.result)
        assertTrue(report.checks.none { it.failed })
        assertTrue(report.checkNamed("Emulator").unverified)
        assertFalse(report.checkNamed("Emulator").mandatory)
    }

    /** The three questions the engine asks, and no more: the screen lists exactly these. */
    @Test
    fun theReportHoldsTheRequirementsAndNothingElse() {
        val names = evaluate().checks.map { it.name }

        assertEquals(listOf("Android version", "CPU architecture", "Vulkan"), names)
    }
}
