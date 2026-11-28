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

package com.ports.zerohourreforged.ui.screens.launcher

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The launcher's reading of a probe report. The verdict is the report's own first word and the
 * detail is what the probe wrote, so a backend nobody has tested reads "not tested" and never
 * "passed".
 */
class GraphicsTestReportTest {

    @Test
    fun anAbsentReportIsNotTested() {
        assertEquals(GraphicsTestVerdict.NOT_TESTED, graphicsTestVerdict(null))
        assertEquals(GraphicsTestVerdict.NOT_TESTED, graphicsTestVerdict(""))
        assertEquals(GraphicsTestVerdict.NOT_TESTED, graphicsTestVerdict("   "))
        assertNull(graphicsTestDetail(null))
    }

    @Test
    fun theFirstWordIsTheVerdict() {
        assertEquals(GraphicsTestVerdict.PASSED, graphicsTestVerdict("PASS\nbackend: gles"))
        assertEquals(GraphicsTestVerdict.FAILED, graphicsTestVerdict("FAIL\nbackend: gles\nstage: draw"))
        assertEquals(GraphicsTestVerdict.UNSUPPORTED, graphicsTestVerdict("UNSUPPORTED\nbackend: vulkan"))
        assertEquals(GraphicsTestVerdict.PASSED, graphicsTestVerdict("pass\r\nbackend: gles"))
    }

    @Test
    fun aWordThatIsNotAVerdictIsNotTested() {
        assertEquals(GraphicsTestVerdict.NOT_TESTED, graphicsTestVerdict("created the context"))
    }

    @Test
    fun theDetailKeepsWhatTheProbeSaid() {
        val report = "FAIL\nbackend: gles\nstage: create context\nerror: EGL_BAD_CONFIG\n"
        assertEquals(
            "backend: gles\nstage: create context\nerror: EGL_BAD_CONFIG",
            graphicsTestDetail(report),
        )

        val passed = "PASS\nbackend: gles\ndevice: Adreno (TM) 740\nGL_VENDOR: Qualcomm\npresent: ok"
        val detail = graphicsTestDetail(passed)!!
        assertTrue(detail, detail.startsWith("backend: gles"))
        assertTrue(detail, detail.contains("GL_VENDOR: Qualcomm"))
        assertTrue(detail, detail.endsWith("present: ok"))
    }

    @Test
    fun aVerdictWithNoBodyHasNoDetail() {
        assertNull(graphicsTestDetail("FAIL"))
        assertNull(graphicsTestDetail("PASS\n\n  \n"))
    }
}
