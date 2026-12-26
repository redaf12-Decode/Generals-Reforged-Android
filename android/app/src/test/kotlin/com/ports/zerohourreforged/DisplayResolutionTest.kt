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
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.

package com.ports.zerohourreforged

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import com.ports.zerohourreforged.ui.screens.launcher.resolutionLabel
import com.ports.zerohourreforged.ui.screens.launcher.resolutionOptionLabel
import com.ports.zerohourreforged.ui.screens.launcher.resolutionOptions
import java.util.Locale

/**
 * The render-size setting end to end: the table the screen draws, the value the launcher stores and
 * the flags the engine is started with. A size the engine would not accept must not be storable, and
 * Automatic must add nothing at all.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class DisplayResolutionTest {

    private val context = ApplicationProvider.getApplicationContext<NativeApplication>()

    @After
    fun forgetThePreference() {
        context.getSharedPreferences("graphics", Context.MODE_PRIVATE).edit().clear().commit()
    }

    @Test
    fun automaticIsTheDefault() {
        assertEquals(DisplayResolution.AUTO, GraphicsSettings.resolution(context))
        assertEquals(DisplayResolution.AUTO, DisplayResolution.normalise("not a size"))
        assertTrue(DisplayResolution.isAuto(null))
        assertEquals(0, DisplayResolution.width(DisplayResolution.AUTO))
    }

    @Test
    fun aChosenSizeIsStoredAndReadBack() {
        GraphicsSettings.setResolution(context, "1280x720")
        assertEquals("1280x720", GraphicsSettings.resolution(context))
        assertEquals(1280, DisplayResolution.width(GraphicsSettings.resolution(context)))
        assertEquals(720, DisplayResolution.height(GraphicsSettings.resolution(context)))

        GraphicsSettings.setResolution(context, "nonsense")
        assertEquals(DisplayResolution.AUTO, GraphicsSettings.resolution(context))
    }

    @Test
    fun everyOfferedSizeIsTheEngineArgument() {
        // The engine's own list (RenderSizes.h) holds the same sixteen; GeneralsMD/Code/Tests/
        // run_render_sizes_test.sh fails when the two disagree.
        assertEquals(16, DisplayResolution.modes().size)
        for (mode in DisplayResolution.modes()) {
            assertTrue("${mode.key()} is under the game's 800x600 floor", mode.width >= 800 && mode.height >= 600)
            assertEquals(
                "the flags for ${mode.key()}",
                listOf("-root", "/games/Zero Hour", "-xres", "${mode.width}", "-yres", "${mode.height}"),
                LaunchArguments.forEngine(null, "/games/Zero Hour", null, mode.key()).toList(),
            )
        }
    }

    @Test
    fun everyOfferedSizeHasATranslatedLabel() {
        val arabic = context.createConfigurationContext(
            android.content.res.Configuration(context.resources.configuration).apply {
                setLocale(Locale("ar"))
            },
        )
        for (mode in DisplayResolution.modes()) {
            val id = resolutionLabel(mode.id)
            val englishText = context.getString(id)
            val arabicText = arabic.getString(id)
            assertTrue("the English label for ${mode.key()} is empty", englishText.isNotBlank())
            assertTrue("the Arabic label for ${mode.key()} is empty", arabicText.isNotBlank())
            assertNotEquals("${mode.key()} is not translated", englishText, arabicText)
        }
    }

    @Test
    fun theDropdownOffersAutomaticAndEveryOfferedSize() {
        val options = resolutionOptions()
        assertEquals(
            "Automatic plus every mode, and nothing else",
            DisplayResolution.modes().size + 1,
            options.size,
        )
        assertEquals(DisplayResolution.AUTO, options.first().key)
        assertEquals(
            DisplayResolution.modes().map { it.key() },
            options.drop(1).map { it.key },
        )
        assertEquals("every entry names a label", options.size, options.map { it.labelRes }.toSet().size)
    }

    @Test
    fun theDropdownSelectsTheStoredSizeAndFallsBackToAutomatic() {
        assertEquals(R.string.graphics_resolution_auto, resolutionOptionLabel(DisplayResolution.AUTO))
        for (mode in DisplayResolution.modes()) {
            assertEquals(
                "the field shows ${mode.key()}",
                resolutionLabel(mode.id),
                resolutionOptionLabel(mode.key()),
            )
            // The accepted alternative spellings resolve to the same entry.
            assertEquals(resolutionLabel(mode.id), resolutionOptionLabel("${mode.width} × ${mode.height}"))
        }
        assertEquals(
            "an unknown stored value reads as Automatic, as it does in the engine",
            R.string.graphics_resolution_auto,
            resolutionOptionLabel("not a size"),
        )
    }
}
