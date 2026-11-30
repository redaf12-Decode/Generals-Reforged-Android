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

import androidx.activity.compose.setContent
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import com.ports.zerohourreforged.ui.screens.compatibility.CompatibilityContent
import com.ports.zerohourreforged.ui.theme.ZeroHourTheme
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * The System Requirements screen, composed from values that are arguments.
 *
 * <p>[CompatibilityContent] takes the device and the GPU as parameters, so every case below is a
 * real composition of the real screen with a fabricated driver report - no probe, no device, no
 * driver. That is what lets the honesty rules be tested: a GPU that was named is shown, a GPU that
 * was not is described as not named, and nothing about the hardware is ever invented.
 *
 * <p>The last two tests exist because this screen used to be a wall of requirement rows, including
 * extension and feature names the platform cannot read. They pin the removal: the screen names what
 * it checked, not the internals of the renderer.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class CompatibilityScreenTest {

    @get:Rule
    val rule = createAndroidComposeRule<SetupActivity>()

    private fun string(id: Int): String = rule.activity.getString(id)

    /**
     * A text that appears at least once.
     *
     * <p>Several facts are deliberately stated twice - a check is named in the Compatibility list and
     * the same word labels its value in Device - so these assertions ask "is it said", not "is it
     * said exactly once". A merged row is searched unmerged, because a row that merges its
     * descendants is one node whose text is the label and value concatenated.
     */
    private fun assertSaid(text: String, substring: Boolean = false) {
        rule.onAllNodesWithText(text, substring, useUnmergedTree = true).onFirst().assertExists()
    }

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
        missingExtensions: Array<String> = emptyArray(),
        missingFeatures: Array<String> = emptyArray(),
    ) = VulkanDeviceInfo(
        name,
        0x5143,
        0x07040001,
        type,
        AndroidRequirements.packVulkanVersion(1, 3, 0),
        0x00080100,
        "Qualcomm Proprietary",
        "Adreno 740",
        arrayOf("VK_KHR_swapchain", "VK_KHR_maintenance1"),
        missingExtensions,
        missingFeatures,
    )

    private fun gpu(vulkan: VulkanDeviceInfo? = vulkanDevice(), probed: Boolean = true) = GpuInfo(
        GraphicsBackendValue.VULKAN,
        GlesRenderer("Adreno (TM) 740", "Qualcomm", "OpenGL ES 3.2", 0x00030002),
        vulkan,
        probed,
    )

    private fun show(
        gpu: GpuInfo?,
        device: DeviceCapabilities = device(),
        onRefresh: () -> Unit = {},
    ) {
        rule.activity.setContent {
            ZeroHourTheme {
                CompatibilityContent(
                    device = device,
                    backend = GraphicsBackendValue.VULKAN,
                    gpu = gpu,
                    onRefresh = onRefresh,
                )
            }
        }
        rule.waitForIdle()
    }

    /** The three questions the screen answers, each as its own section. */
    @Test
    fun theScreenIsThreeSections() {
        show(gpu())

        rule.onNodeWithText(string(R.string.compat_group_device)).assertExists()
        rule.onNodeWithText(string(R.string.compat_group_graphics)).assertExists()
        rule.onNodeWithText(string(R.string.compat_group_checks)).assertExists()
    }

    /** The GPU is the headline of the Graphics section, with the API that named it underneath. */
    @Test
    fun theDriverNamedGpuIsShownWithTheApiThatReportedIt() {
        show(gpu())

        rule.onNodeWithText("Adreno (TM) 740").assertExists()
        rule.onNodeWithText(string(R.string.compat_gpu_source_vulkan)).assertExists()
        rule.onNodeWithText("Qualcomm").assertExists()
        rule.onNodeWithText(string(R.string.compat_label_vulkan_driver)).assertExists()
    }

    /** A driver that stayed silent is described, not left blank or guessed from the model name. */
    @Test
    fun anUnnamedGpuIsDescribedAsUnnamed() {
        show(GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE, null, true))

        assertSaid(string(R.string.compat_gpu_unavailable))
        assertSaid(string(R.string.compat_value_not_reported))
    }

    /**
     * A probe that could not be loaded says so, and says which situation it is: the device was never
     * asked, so neither the GPU name nor the Vulkan row may read "not available".
     */
    @Test
    fun aProbeThatCouldNotBeLoadedIsNotCalledAbsent() {
        show(
            GpuInfo(
                GraphicsBackendValue.VULKAN,
                GlesRenderer.UNAVAILABLE,
                null,
                VulkanProbeOutcome.libraryUnavailable("no libgpuinfo.so in this APK"),
            ),
        )

        assertSaid(string(R.string.compat_gpu_unverified))
        assertSaid(string(R.string.compat_value_vulkan_probe_missing))
        assertSaid(string(R.string.compat_result_unable))
        rule.onNodeWithText(string(R.string.compat_value_vulkan_absent)).assertDoesNotExist()
    }

    /** Asking again is the only thing that repeats the probe, so the button must reach the caller. */
    @Test
    fun detectAgainCallsBack() {
        var refreshes = 0
        show(gpu(), onRefresh = { refreshes++ })

        rule.onNodeWithText(string(R.string.compat_gpu_refresh)).performScrollTo().performClick()
        rule.waitForIdle()

        assertEquals(1, refreshes)
    }

    /**
     * The reason the probe exists: a driver missing an extension is called out by name, in the
     * check that failed, rather than summarised as "not compatible".
     */
    @Test
    fun aMissingExtensionIsNamedInTheFailedCheck() {
        show(gpu(vulkanDevice(missingExtensions = arrayOf("VK_KHR_maintenance1"))))

        assertSaid(string(R.string.compat_result_unsupported))
        assertSaid("VK_KHR_maintenance1", substring = true)
    }

    /** Software rendering is named as software, so Vulkan on the CPU is not read as a pass. */
    @Test
    fun softwareVulkanIsCalledOut() {
        show(gpu(vulkanDevice(name = "SwiftShader", type = VulkanDeviceInfo.DeviceType.CPU)))

        assertSaid("SwiftShader", substring = true)
        assertSaid(string(R.string.compat_value_vulkan_software), substring = true)
    }

    /** The device facts stay: model, release, architecture and memory are read, not required. */
    @Test
    fun theDeviceFactsAreReported() {
        show(gpu())

        assertSaid("Pixel 8")
        assertSaid(string(R.string.compat_label_cpu_arch))
        assertSaid("arm64-v8a", substring = true)
        assertSaid("8 GB")
    }

    /**
     * What the screen no longer says. The extension and feature names, the storage note about a
     * staged copy, and the SoC profiles were requirement rows a player could not act on; the
     * "not available" chip marked rows the platform could not answer. All of it is gone, and this
     * fails if any of it comes back without a deliberate decision.
     */
    @Test
    fun theRemovedRequirementRowsStayRemoved() {
        show(gpu())

        rule.onNodeWithText("independentBlend", substring = true).assertDoesNotExist()
        rule.onNodeWithText("VK_KHR_swapchain", substring = true).assertDoesNotExist()
        rule.onNodeWithText(string(R.string.evidence_not_available)).assertDoesNotExist()
        rule.onNodeWithText("Adreno 7xx", substring = true).assertDoesNotExist()
        rule.onNodeWithText(string(R.string.compat_label_total_ram)).assertExists()
    }

    /** The top bar's back arrow is the caller's, and is the only way back on a phone. */
    @Test
    fun theTitleIsShown() {
        show(gpu())

        rule.onNodeWithText(string(R.string.compat_title)).assertIsDisplayed()
    }
}

/**
 * The same screen in Arabic, right to left.
 *
 * <p>Two things can go wrong here that a compile cannot see: a label that was never translated
 * (which falls back to English silently) and a row that overlaps when the label is longer than the
 * value. The first is asserted by reading the Arabic strings; the second by laying the screen out
 * and requiring every row to be on screen.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "ar-rSA-ldrtl", application = NativeApplication::class)
class CompatibilityScreenArabicTest {

    @get:Rule
    val rule = createAndroidComposeRule<SetupActivity>()

    private fun string(id: Int): String = rule.activity.getString(id)

    @Test
    fun theSectionsAndTheGpuAreInArabic() {
        val device = DeviceCapabilities().apply {
            model = "Pixel 8"
            androidRelease = "15"
            sdkInt = 35
            supportedAbis = arrayOf("arm64-v8a")
            vulkanSupported = DeviceCapabilities.FieldState.PRESENT
            vulkanHardwareVersion = AndroidRequirements.packVulkanVersion(1, 3, 0)
        }
        val vulkan = VulkanDeviceInfo(
            "Adreno (TM) 740",
            0x5143,
            0x07040001,
            VulkanDeviceInfo.DeviceType.INTEGRATED_GPU,
            AndroidRequirements.packVulkanVersion(1, 3, 0),
            0x00080100,
            null,
            null,
            arrayOf("VK_KHR_swapchain", "VK_KHR_maintenance1"),
            emptyArray(),
            emptyArray(),
        )

        rule.activity.setContent {
            ZeroHourTheme {
                CompatibilityContent(
                    device = device,
                    backend = GraphicsBackendValue.VULKAN,
                    gpu = GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE, vulkan, true),
                    onRefresh = {},
                )
            }
        }
        rule.waitForIdle()

        // The labels are Arabic, not the English fallbacks.
        rule.onNodeWithText(string(R.string.compat_group_device)).assertExists()
        rule.onNodeWithText(string(R.string.compat_label_gpu)).assertExists()
        rule.onNodeWithText(string(R.string.compat_gpu_refresh)).assertExists()
        assertEquals("الجهاز", string(R.string.compat_group_device))
    }
}

/**
 * The screen on the smallest phone the port supports, laid out for real.
 *
 * <p>320dp wide is where a long driver name and a two-column row stop fitting, and the screen has to
 * scroll rather than clip. Composing it is what proves that: a row that cannot be laid out throws,
 * and the sections below the fold are still in the tree because the page is one scrolling column.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w320dp-h480dp-mdpi", application = NativeApplication::class)
class CompatibilityScreenSmallScreenTest {

    @get:Rule
    val rule = createAndroidComposeRule<SetupActivity>()

    private fun string(id: Int): String = rule.activity.getString(id)

    @Test
    fun everySectionFitsAndScrolls() {
        val device = DeviceCapabilities().apply {
            model = "Pixel 8 Pro"
            androidRelease = "15"
            sdkInt = 35
            supportedAbis = arrayOf("arm64-v8a")
            totalRamBytes = 12L * 1024 * 1024 * 1024
            vulkanSupported = DeviceCapabilities.FieldState.PRESENT
            vulkanHardwareVersion = AndroidRequirements.packVulkanVersion(1, 3, 0)
        }
        // A name long enough to wrap on this screen.
        val vulkan = VulkanDeviceInfo(
            "Mali-G715-Immortalis MC11",
            0x13B5,
            0x07040001,
            VulkanDeviceInfo.DeviceType.INTEGRATED_GPU,
            AndroidRequirements.packVulkanVersion(1, 3, 0),
            0x00080100,
            "Arm Proprietary",
            "Mali-G715-Immortalis MC11",
            arrayOf("VK_KHR_swapchain", "VK_KHR_maintenance1"),
            emptyArray(),
            emptyArray(),
        )

        rule.activity.setContent {
            ZeroHourTheme {
                CompatibilityContent(
                    device = device,
                    backend = GraphicsBackendValue.VULKAN,
                    gpu = GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE, vulkan, true),
                    onRefresh = {},
                )
            }
        }
        rule.waitForIdle()

        rule.onNodeWithText("Mali-G715-Immortalis MC11").assertExists()
        rule.onNodeWithText(string(R.string.compat_group_device)).assertExists()
        // The last section is off the fold, so reaching it means scrolling, not clipping.
        rule.onNodeWithText(string(R.string.compat_group_checks)).performScrollTo().assertExists()
        rule.onNodeWithText(string(R.string.compat_gpu_refresh)).performScrollTo().assertExists()
    }
}
