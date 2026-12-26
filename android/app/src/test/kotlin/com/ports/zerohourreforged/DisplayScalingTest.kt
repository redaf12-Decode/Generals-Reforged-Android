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

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import com.ports.zerohourreforged.ui.screens.launcher.scalingOptionLabel
import com.ports.zerohourreforged.ui.screens.launcher.scalingOptions
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.util.Locale

/**
 * The screen-fit setting end to end: the entries the screen draws, the value the launcher stores
 * and the {@code FullscreenScaling} line the renderer reads. The engine's own numbering is the one
 * that must reach the file, or the picture and the launcher would disagree.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class DisplayScalingTest {

    private val context = ApplicationProvider.getApplicationContext<NativeApplication>()

    @After
    fun forgetThePreference() {
        context.getSharedPreferences("graphics", Context.MODE_PRIVATE).edit().clear().commit()
    }

    @Test
    fun blackBarsIsTheDefault() {
        assertEquals(DisplayScaling.BARS, GraphicsSettings.scaling(context))
        assertEquals(DisplayScaling.BARS, DisplayScaling.normalise(null))
        assertEquals(DisplayScaling.BARS, DisplayScaling.normalise("not a choice"))
        assertEquals(DisplayScaling.BARS, DisplayScaling.normalise(""))
        assertFalse(DisplayScaling.isStretch(DisplayScaling.BARS))
        assertTrue(DisplayScaling.isStretch(DisplayScaling.STRETCH))
    }

    @Test
    fun aChosenFitIsStoredAndReadBack() {
        GraphicsSettings.setScaling(context, DisplayScaling.STRETCH)
        assertEquals(DisplayScaling.STRETCH, GraphicsSettings.scaling(context))
        GraphicsSettings.setScaling(context, "nonsense")
        assertEquals(DisplayScaling.BARS, GraphicsSettings.scaling(context))
    }

    @Test
    fun theEngineReadsItsOwnNumbers() {
        // Options.ini's FullscreenScaling: 1 keeps the picture's shape, 0 stretches it over the screen.
        assertEquals("1", DisplayScaling.engineValue(DisplayScaling.BARS))
        assertEquals("0", DisplayScaling.engineValue(DisplayScaling.STRETCH))
        assertEquals("1", DisplayScaling.engineValue(null))
        // A stored engine value is understood too, so a hand-edited file reads as the choice it means.
        assertEquals(DisplayScaling.STRETCH, DisplayScaling.normalise("0"))
    }

    @Test
    fun everyOfferedFitHasATranslatedLabel() {
        val arabic = context.createConfigurationContext(
            android.content.res.Configuration(context.resources.configuration).apply {
                setLocale(Locale("ar"))
            },
        )
        for (option in scalingOptions()) {
            val englishText = context.getString(option.labelRes)
            val arabicText = arabic.getString(option.labelRes)
            assertTrue("the English label for ${option.key} is empty", englishText.isNotBlank())
            assertTrue("the Arabic label for ${option.key} is empty", arabicText.isNotBlank())
            assertNotEquals("${option.key} is not translated", englishText, arabicText)
        }
    }

    @Test
    fun theDropdownOffersBothFitsAndNothingElse() {
        val options = scalingOptions()
        assertEquals(listOf(DisplayScaling.BARS, DisplayScaling.STRETCH), options.map { it.key })
        assertEquals("every entry names its own label", 2, options.map { it.labelRes }.toSet().size)
        assertEquals(R.string.graphics_scaling_bars, scalingOptionLabel(DisplayScaling.BARS))
        assertEquals(R.string.graphics_scaling_stretch, scalingOptionLabel(DisplayScaling.STRETCH))
        assertEquals(
            "an unknown stored value reads as the default the engine uses",
            R.string.graphics_scaling_bars,
            scalingOptionLabel("not a choice"),
        )
    }
}
