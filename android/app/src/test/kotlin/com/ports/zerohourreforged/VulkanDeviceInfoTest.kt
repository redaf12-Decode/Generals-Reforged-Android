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
 * Host tests for [VulkanDeviceInfo]: the parser that turns the JNI probe's text into a device, and
 * the two rules that decide what the screen is allowed to claim about it.
 *
 * <p>Pure Java, no Android types: the same code runs in the APK and here.
 */
class VulkanDeviceInfoTest {

    private fun encoded(vararg lines: String) = lines.joinToString("\n")

    @Test
    fun aReportedDeviceIsParsedFieldByField() {
        val device = VulkanDeviceInfo.parseOne(
            encoded(
                "name=Adreno (TM) 740",
                "vendor=0x5143",
                "device=0x7040001",
                "type=1",
                "api=${AndroidRequirements.packVulkanVersion(1, 3, 0)}",
                "driver=134283264",
                "driverName=Qualcomm Proprietary",
                "driverInfo=Adreno 740",
                "ext=VK_KHR_swapchain",
                "ext=VK_KHR_maintenance1",
                "feature=independentBlend:1",
                "feature=imageCubeArray:1",
                "feature=sampleRateShading:1",
            ),
        )!!

        assertEquals("Adreno (TM) 740", device.deviceName)
        assertEquals(0x5143, device.vendorId)
        assertEquals(0x07040001, device.deviceId)
        assertEquals(VulkanDeviceInfo.DeviceType.INTEGRATED_GPU, device.deviceType)
        assertEquals(AndroidRequirements.packVulkanVersion(1, 3, 0), device.apiVersion)
        assertEquals("Qualcomm Proprietary", device.driverName)
        assertEquals("Adreno 740", device.driverInfo)
        assertEquals("Qualcomm", device.vendorName())
        assertFalse(device.isSoftware())
        assertEquals(0, device.missingExtensions.size)
        assertEquals(0, device.missingFeatures.size)
    }

    /**
     * The reason this class exists: a device can advertise Vulkan and still be short of what the
     * renderer needs, and only the driver's own extension and feature lists say so.
     */
    @Test
    fun aMissingExtensionOrFeatureIsReportedByName() {
        val device = VulkanDeviceInfo.parseOne(
            encoded(
                "name=Mali-G710",
                "vendor=0x13B5",
                "type=1",
                "api=${AndroidRequirements.packVulkanVersion(1, 1, 0)}",
                "ext=VK_KHR_swapchain",
                "feature=independentBlend:1",
            ),
        )!!

        assertEquals(listOf("VK_KHR_maintenance1"), device.missingExtensions.toList())
        assertEquals(
            listOf("imageCubeArray", "sampleRateShading"),
            device.missingFeatures.toList(),
        )
    }

    /** A feature the driver reports as absent is missing, not "unknown". */
    @Test
    fun aFeatureReportedAsAbsentCountsAsMissing() {
        val device = VulkanDeviceInfo.parseOne(
            encoded(
                "name=Some GPU",
                "vendor=0x5143",
                "type=1",
                "api=${AndroidRequirements.packVulkanVersion(1, 0, 0)}",
                "ext=VK_KHR_swapchain",
                "ext=VK_KHR_maintenance1",
                "feature=independentBlend:1",
                "feature=imageCubeArray:0",
                "feature=sampleRateShading:1",
            ),
        )!!

        assertEquals(listOf("imageCubeArray"), device.missingFeatures.toList())
    }

    /** Software rendering is the driver's own declaration, never a guess from the name. */
    @Test
    fun aCpuDeviceIsSoftwareAndAGpuWithASoftwareNameIsNot() {
        val cpu = VulkanDeviceInfo.parseOne(
            encoded("name=SwiftShader Device", "vendor=0x5143", "type=4", "api=4198400"),
        )!!
        val gpu = VulkanDeviceInfo.parseOne(
            encoded("name=SwiftShader Lookalike", "vendor=0x5143", "type=1", "api=4198400"),
        )!!

        assertTrue(cpu.isSoftware())
        assertFalse(gpu.isSoftware())
    }

    /**
     * An emulator that offers both a real driver and SwiftShader must be described by the hardware
     * one: enumeration order alone would pick whichever the loader listed first.
     */
    @Test
    fun theBestDeviceIsHardwareBeforeSoftwareThenNewestApi() {
        val software = VulkanDeviceInfo.parseOne(
            encoded("name=SwiftShader", "vendor=0x5143", "type=4", "api=4206592"),
        )!!
        val older = VulkanDeviceInfo.parseOne(
            encoded("name=Older GPU", "vendor=0x5143", "type=1", "api=4198400"),
        )!!
        val newer = VulkanDeviceInfo.parseOne(
            encoded("name=Newer GPU", "vendor=0x5143", "type=1", "api=4206592"),
        )!!

        assertEquals("Older GPU", VulkanDeviceInfo.best(listOf(software, older))!!.deviceName)
        assertEquals("Newer GPU", VulkanDeviceInfo.best(listOf(older, newer))!!.deviceName)
        assertNull(VulkanDeviceInfo.best(emptyList()))
    }

    /** An empty array is a real answer from the loader and must not become a phantom device. */
    @Test
    fun anEmptyReportYieldsNoDevices() {
        assertEquals(0, VulkanDeviceInfo.parse(emptyArray()).size)
        assertEquals(0, VulkanDeviceInfo.parse(arrayOf("")).size)
    }

    /** Driver versions are vendor-encoded, so one decoder cannot be right for all of them. */
    @Test
    fun driverVersionsAreDecodedPerVendor() {
        // NVIDIA packs (10, 8, 8, 6) bits from the most significant field down.
        assertEquals(
            "536.23.1.0",
            VulkanDeviceInfo.formatDriverVersion(0x10DE, (536 shl 22) or (23 shl 14) or (1 shl 6)),
        )
        // Everyone else follows VK_MAKE_VERSION.
        assertEquals(
            AndroidRequirements.formatVulkanVersion(AndroidRequirements.packVulkanVersion(1, 2, 3)),
            VulkanDeviceInfo.formatDriverVersion(0x5143, AndroidRequirements.packVulkanVersion(1, 2, 3)),
        )
        assertNull(VulkanDeviceInfo.formatDriverVersion(0x5143, 0))
    }

    @Test
    fun anUnlistedVendorIdIsNotGuessed() {
        assertNull(VulkanDeviceInfo.vendorName(0x42424242))
        assertEquals("Arm", VulkanDeviceInfo.vendorName(0x13B5))
    }
}
