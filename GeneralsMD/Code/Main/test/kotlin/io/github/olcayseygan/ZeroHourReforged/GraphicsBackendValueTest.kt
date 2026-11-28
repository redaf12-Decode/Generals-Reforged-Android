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

package io.github.olcayseygan.ZeroHourReforged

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
}
