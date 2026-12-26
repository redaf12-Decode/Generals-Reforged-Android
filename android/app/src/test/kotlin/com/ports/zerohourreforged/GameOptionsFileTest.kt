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
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/**
 * The Options.ini half of the render-size and screen-fit settings: the lines the launcher rewrites,
 * the other settings they must not disturb, and the first-run seed that must not be replaced by a
 * partial file.
 */
class GameOptionsFileTest {

    @get:Rule
    val temporary = TemporaryFolder()

    private fun existing(text: String): File {
        val file = temporary.newFile(GameOptionsFile.FILE_NAME)
        file.writeText(text)
        return file
    }

    private fun missing(): File = File(temporary.newFolder(), GameOptionsFile.FILE_NAME)

    @Test
    fun anExistingResolutionIsRewrittenAndEverythingElseSurvives() {
        val file = existing("Gamma = 50\nResolution = 800 600\nUseTrees = yes\n")
        assertTrue(GameOptionsFile.writeResolution(file, null, "1280x720"))
        assertEquals(
            "Gamma = 50\nResolution = 1280 720\nUseTrees = yes\n",
            file.readText(),
        )
    }

    @Test
    fun theKeyIsCaseInsensitiveAndCommentsAreKept() {
        val file = existing("; the player's settings\nresolution   =   800 600\nUseTrees = yes\n")
        assertTrue(GameOptionsFile.writeResolution(file, null, "1024x768"))
        assertEquals(
            "; the player's settings\nResolution = 1024 768\nUseTrees = yes\n",
            file.readText(),
        )
    }

    @Test
    fun aMissingResolutionIsAppended() {
        val file = existing("Gamma = 50\nUseTrees = yes\n")
        assertTrue(GameOptionsFile.writeResolution(file, null, "1280x720"))
        assertEquals(
            "Gamma = 50\nUseTrees = yes\nResolution = 1280 720\n",
            file.readText(),
        )
    }

    @Test
    fun automaticRemovesTheLineSoTheEngineUsesThePanelSize() {
        val file = existing("Gamma = 50\nResolution = 800 600\nUseTrees = yes\n")
        assertTrue(GameOptionsFile.writeResolution(file, null, DisplayResolution.AUTO))
        assertEquals("Gamma = 50\nUseTrees = yes\n", file.readText())
    }

    @Test
    fun duplicateResolutionLinesCollapseToOne() {
        val file = existing("Resolution = 800 600\nResolution = 640 480\n")
        assertTrue(GameOptionsFile.writeResolution(file, null, "1280x720"))
        assertEquals("Resolution = 1280 720\n", file.readText())
    }

    @Test
    fun aMissingFileIsSeededFromTheTemplate() {
        val file = missing()
        assertTrue(
            GameOptionsFile.writeResolution(file, "Gamma = 50\nUseTrees = yes\n", "1280x720"),
        )
        assertEquals(
            "Gamma = 50\nUseTrees = yes\nResolution = 1280 720\n",
            file.readText(),
        )
    }

    @Test
    fun aMissingFileWithoutATemplateIsNotCreated() {
        val file = missing()
        assertFalse(GameOptionsFile.writeResolution(file, null, "1280x720"))
        assertFalse("a partial Options.ini would suppress the engine's defaults", file.exists())
    }

    @Test
    fun theScreenFitIsWrittenAsTheEnginesOwnKey() {
        val file = existing("Gamma = 50\nResolution = 800 600\nUseTrees = yes\n")
        assertTrue(GameOptionsFile.writeScaling(file, null, DisplayScaling.STRETCH))
        assertEquals(
            "Gamma = 50\nResolution = 800 600\nUseTrees = yes\nFullscreenScaling = 0\n",
            file.readText(),
        )
        assertTrue(GameOptionsFile.writeScaling(file, null, DisplayScaling.BARS))
        assertEquals(
            "Gamma = 50\nResolution = 800 600\nUseTrees = yes\nFullscreenScaling = 1\n",
            file.readText(),
        )
    }

    @Test
    fun aScreenFitLineTheGameWroteIsReplacedNotDuplicated() {
        val file = existing("FullscreenScaling = 0\nFullscreenScaling = 0\nGamma = 50\n")
        assertTrue(GameOptionsFile.writeScaling(file, null, DisplayScaling.BARS))
        assertEquals("FullscreenScaling = 1\nGamma = 50\n", file.readText())
    }

    @Test
    fun theTwoLinesAreWrittenIndependently() {
        val file = existing("Resolution = 800 600\n")
        assertTrue(GameOptionsFile.writeScaling(file, null, DisplayScaling.STRETCH))
        assertTrue(GameOptionsFile.writeResolution(file, null, "1280x720"))
        assertEquals("Resolution = 1280 720\nFullscreenScaling = 0\n", file.readText())
    }

    @Test
    fun aScreenFitForAMissingFileIsSeededFromTheTemplate() {
        val file = missing()
        assertTrue(GameOptionsFile.writeScaling(file, "Gamma = 50\n", DisplayScaling.STRETCH))
        assertEquals("Gamma = 50\nFullscreenScaling = 0\n", file.readText())
        assertFalse("a missing file without a template stays missing", run {
            val bare = missing()
            GameOptionsFile.writeScaling(bare, null, DisplayScaling.STRETCH)
            bare.exists()
        })
    }

    @Test
    fun anUnknownValueReadsAsAutomatic() {
        val file = existing("Resolution = 800 600\n")
        assertTrue(GameOptionsFile.writeResolution(file, null, "not a size"))
        assertEquals("", file.readText())
    }
}
