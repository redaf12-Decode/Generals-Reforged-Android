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
 * Host tests for [GraphicsBackendValue]: the one rule the launcher, the preference store and the
 * native environment all have to agree on.
 *
 * <p>Vulkan is the default on purpose - an installation that predates the setting must keep the
 * device it had - so an unknown or missing value has to resolve to Vulkan, never to GLES.
 */
class GraphicsBackendValueTest {

    @Test
    fun glesSpellingsResolveToGles() {
        for (spelling in listOf("gles", "GLES", "gles3", "opengl", "OpenGLES", "opengl es", "es")) {
            assertEquals(spelling, GraphicsBackendValue.GLES, GraphicsBackendValue.normalise(spelling))
            assertTrue(spelling, GraphicsBackendValue.isGles(spelling))
        }
    }

    @Test
    fun vulkanIsTheDefault() {
        assertEquals(GraphicsBackendValue.VULKAN, GraphicsBackendValue.normalise(null))
        assertEquals(GraphicsBackendValue.VULKAN, GraphicsBackendValue.normalise(""))
        assertEquals(GraphicsBackendValue.VULKAN, GraphicsBackendValue.normalise("vulkan"))
        assertEquals(GraphicsBackendValue.VULKAN, GraphicsBackendValue.normalise("something else"))
        assertFalse(GraphicsBackendValue.isGles("vulkan"))
    }

    @Test
    fun surroundingSpaceIsIgnored() {
        assertEquals(GraphicsBackendValue.GLES, GraphicsBackendValue.normalise("  gles  "))
        assertEquals(GraphicsBackendValue.VULKAN, GraphicsBackendValue.normalise("  vulkan  "))
    }

    @Test
    fun theCompiledRendererIsTheCapability() {
        assertEquals(GraphicsBackendValue.GLES, GraphicsBackendValue.compiled("gles"))
        assertEquals(GraphicsBackendValue.VULKAN, GraphicsBackendValue.compiled("vulkan"))
        assertTrue(GraphicsBackendValue.supports("vulkan", "VULKAN"))
        assertTrue(GraphicsBackendValue.supports("gles", "opengl es"))
        assertFalse(GraphicsBackendValue.supports("vulkan", "gles"))
        assertFalse(GraphicsBackendValue.supports("gles", "vulkan"))
    }

    @Test
    fun anOldPreferenceNeverOverridesTheCompiledRenderer() {
        // Vulkan APK with a saved GLES preference.
        assertEquals(GraphicsBackendValue.VULKAN, GraphicsBackendValue.resolve("vulkan", "gles"))
        // GLES APK with a saved Vulkan preference.
        assertEquals(GraphicsBackendValue.GLES, GraphicsBackendValue.resolve("gles", "vulkan"))
        // The matching preference is kept, but it is still the compiled value.
        assertEquals(GraphicsBackendValue.VULKAN, GraphicsBackendValue.resolve("vulkan", "vulkan"))
        assertEquals(GraphicsBackendValue.GLES, GraphicsBackendValue.resolve("gles", "gles"))
    }

    @Test
    fun anUnsupportedProbeWritesACapabilityReport() {
        val report = GraphicsBackendValue.unsupportedReport("vulkan", "gles")
        assertTrue(report.startsWith("UNSUPPORTED"))
        assertTrue(report.contains("backend: gles"))
        assertTrue(report.contains("compiled: vulkan"))
        assertTrue(report.contains("stage: capability"))
    }

    @Test
    fun aBundledListKeepsBothRenderersInOrder() {
        assertEquals(
            listOf(GraphicsBackendValue.VULKAN, GraphicsBackendValue.GLES),
            GraphicsBackendValue.bundled("vulkan,gles"),
        )
        assertEquals(
            listOf(GraphicsBackendValue.GLES, GraphicsBackendValue.VULKAN),
            GraphicsBackendValue.bundled(" opengl , VULKAN "),
        )
        assertEquals(listOf(GraphicsBackendValue.VULKAN), GraphicsBackendValue.bundled(null))
        assertEquals(listOf(GraphicsBackendValue.VULKAN), GraphicsBackendValue.bundled(""))
        assertEquals(
            listOf(GraphicsBackendValue.VULKAN),
            GraphicsBackendValue.bundled("vulkan,vulkan"),
        )
    }

    @Test
    fun aUnifiedBuildSupportsBothRenderers() {
        assertTrue(GraphicsBackendValue.supportsBundled("vulkan,gles", "vulkan"))
        assertTrue(GraphicsBackendValue.supportsBundled("vulkan,gles", "gles"))
        assertTrue(GraphicsBackendValue.supportsBundled("vulkan,gles", "OpenGL ES"))
        assertFalse(GraphicsBackendValue.supportsBundled("vulkan", "gles"))
        assertFalse(GraphicsBackendValue.supportsBundled("gles", "vulkan"))
    }

    @Test
    fun aCapabilityReportNamesTheBundledRenderers() {
        val glesOnly = GraphicsBackendValue.unsupportedReport(listOf(GraphicsBackendValue.GLES), "vulkan")
        assertTrue(glesOnly.startsWith("UNSUPPORTED"))
        assertTrue(glesOnly.contains("backend: vulkan"))
        assertTrue(glesOnly.contains("compiled: gles"))

        val both = GraphicsBackendValue.unsupportedReport(
            listOf(GraphicsBackendValue.VULKAN, GraphicsBackendValue.GLES), "gles")
        assertTrue(both.contains("compiled: vulkan,gles"))
    }
}
