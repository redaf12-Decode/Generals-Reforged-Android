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
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Host tests for [GlesRenderer] and [GpuInfo]: the two rules that decide which GPU name the screen
 * shows, and the version strings it reads from a driver.
 */
class GpuInfoTest {

    private fun adreno() = GlesRenderer(
        "Adreno (TM) 740",
        "Qualcomm",
        "OpenGL ES 3.2 V@061.0 (GIT@b2c8d5f) (Date:01/01/24)",
        GlesRenderer.parseGlesVersion("OpenGL ES 3.2 V@061.0"),
    )

    private fun adrenoVulkan() = VulkanDeviceInfo(
        "Adreno (TM) 740",
        0x5143,
        0x07040001,
        VulkanDeviceInfo.DeviceType.INTEGRATED_GPU,
        AndroidRequirements.packVulkanVersion(1, 3, 0),
        0x00080100,
        "Qualcomm Proprietary",
        "Adreno 740",
        arrayOf("VK_KHR_swapchain", "VK_KHR_maintenance1"),
        emptyArray(),
        emptyArray(),
    )

    @Test
    fun theGlesVersionIsReadFromTheDriversOwnString() {
        assertEquals(0x00030002, GlesRenderer.parseGlesVersion("OpenGL ES 3.2 V@061.0"))
        assertEquals(0x00030000, GlesRenderer.parseGlesVersion("OpenGL ES 3.0"))
        assertEquals(0, GlesRenderer.parseGlesVersion("3.2"))
        assertEquals(0, GlesRenderer.parseGlesVersion(null))
        assertEquals(0, GlesRenderer.parseGlesVersion(""))
    }

    /** A driver that answered nothing is a value, not an exception or a blank name. */
    @Test
    fun anUnavailableRendererIsNotAvailable() {
        assertFalse(GlesRenderer.UNAVAILABLE.isAvailable())
        assertNull(GlesRenderer.UNAVAILABLE.renderer)
        assertTrue(GlesRenderer("Adreno (TM) 740", "", "", 0).isAvailable())
        assertNull(GlesRenderer("Adreno (TM) 740", "  ", " ", 0).vendor)
    }

    /**
     * The name follows the selected backend: a player on Vulkan is told what the Vulkan driver calls
     * the GPU, and a player on GLES what the GLES driver calls it.
     */
    @Test
    fun theSelectedBackendNamesTheGpu() {
        val vulkan = GpuInfo(GraphicsBackendValue.VULKAN, adreno(), adrenoVulkan(), true)
        val gles = GpuInfo(GraphicsBackendValue.GLES, adreno(), adrenoVulkan(), true)

        assertEquals("Adreno (TM) 740", vulkan.name())
        assertEquals(GpuInfo.Source.VULKAN, vulkan.source())
        assertEquals(GpuInfo.Source.OPENGL_ES, gles.source())
        assertEquals("Qualcomm", gles.vendor())
    }

    /** When the selected backend is silent the other API's name is still better than nothing. */
    @Test
    fun theOtherApiNamesTheGpuWhenTheSelectedOneCannot() {
        val glesOnly = GpuInfo(GraphicsBackendValue.VULKAN, adreno(), null, true)
        assertEquals("Adreno (TM) 740", glesOnly.name())
        assertEquals(GpuInfo.Source.OPENGL_ES, glesOnly.source())

        val vulkanOnly = GpuInfo(
            GraphicsBackendValue.GLES,
            GlesRenderer.UNAVAILABLE,
            adrenoVulkan(),
            true,
        )
        assertEquals("Adreno (TM) 740", vulkanOnly.name())
        assertEquals(GpuInfo.Source.VULKAN, vulkanOnly.source())
        assertEquals("Qualcomm", vulkanOnly.vendor())
    }

    /** Neither API answering is "unavailable", which the screen spells out rather than blanks. */
    @Test
    fun noAnswerIsUnavailableNotBlank() {
        val none = GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE, null, true)

        assertNull(none.name())
        assertEquals(GpuInfo.State.UNAVAILABLE, none.state())
        assertEquals(GpuInfo.Source.NONE, none.source())
        assertNull(none.vendor())
        assertEquals(GpuInfo.State.UNAVAILABLE, GpuInfo.UNAVAILABLE.state())
    }

    /** A software Vulkan device is called software; a GLES name never makes that claim. */
    @Test
    fun softwareRenderingIsDecidedByTheVulkanDeviceType() {
        val software = VulkanDeviceInfo(
            "SwiftShader",
            VulkanDeviceInfo.UNKNOWN_ID,
            VulkanDeviceInfo.UNKNOWN_ID,
            VulkanDeviceInfo.DeviceType.CPU,
            AndroidRequirements.packVulkanVersion(1, 1, 0),
            0,
            null,
            null,
            emptyArray(),
            emptyArray(),
            emptyArray(),
        )
        val vulkan = GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE, software, true)
        val gles = GpuInfo(GraphicsBackendValue.GLES, adreno(), software, true)

        assertTrue(vulkan.isSoftware())
        assertFalse(gles.isSoftware())
    }

    @Test
    fun theDriverVersionIsReadableWhenThereIsOne() {
        assertEquals(
            AndroidRequirements.formatVulkanVersion(0x00080100),
            GpuInfo(GraphicsBackendValue.VULKAN, adreno(), adrenoVulkan(), true)
                .vulkanDriverVersion(),
        )
        assertNull(GpuInfo(GraphicsBackendValue.VULKAN, adreno(), null, true).vulkanDriverVersion())
    }
}
