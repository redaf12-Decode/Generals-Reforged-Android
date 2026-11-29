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
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * The floating toolbox's own store: off until it is asked for, and never mixed up with the buttons.
 *
 * <p>Two rules are easy to break and impossible to notice until a player loses their layout: the
 * toolbox must start hidden, and one game's settings must not overwrite the other's. The third rule
 * here — that hiding the toolbox leaves the buttons alone — is why the two live in separate
 * preferences files.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class ToolboxConfigTest {

    private lateinit var context: Context

    @Before
    fun setUp() {
        context = RuntimeEnvironment.getApplication()
        ToolboxConfig.reset(context, "zh")
        ToolboxConfig.reset(context, "generals")
    }

    @Test
    fun theToolboxIsOffUntilThePlayerTurnsItOn() {
        val config = ToolboxConfig.load(context, "zh")
        assertFalse("the floating toolbox is off by default", config.enabled)
        assertFalse(config.panelOpen)
        assertFalse(config.hasDefaultLayout())
        assertEquals(ToolboxConfig.STYLE_ROUNDED, config.style)
        assertEquals(ToolboxConfig.SIZE_MEDIUM, config.size)
    }

    @Test
    fun oneGamesToolboxDoesNotOverwriteTheOthers() {
        val zh = ToolboxConfig.load(context, "zh")
        zh.enabled = true
        zh.style = ToolboxConfig.STYLE_DIAMOND
        zh.size = ToolboxConfig.SIZE_LARGE
        zh.x = 0.1f
        zh.y = 0.8f
        zh.panelOpen = true
        zh.save(context, "zh")

        val generals = ToolboxConfig.load(context, "generals")
        assertFalse("Generals' toolbox is untouched", generals.enabled)
        assertEquals(ToolboxConfig.STYLE_ROUNDED, generals.style)
        assertFalse(generals.panelOpen)

        val zhAgain = ToolboxConfig.load(context, "zh")
        assertTrue(zhAgain.enabled)
        assertEquals(ToolboxConfig.STYLE_DIAMOND, zhAgain.style)
        assertEquals(ToolboxConfig.SIZE_LARGE, zhAgain.size)
        assertEquals(0.1f, zhAgain.x, 0.0001f)
        assertEquals(0.8f, zhAgain.y, 0.0001f)
        assertTrue(zhAgain.panelOpen)
    }

    @Test
    fun resettingOneGameLeavesTheOtherAlone() {
        ToolboxConfig.load(context, "zh").also {
            it.enabled = true
            it.save(context, "zh")
        }
        ToolboxConfig.load(context, "generals").also {
            it.enabled = true
            it.save(context, "generals")
        }

        ToolboxConfig.reset(context, "zh")

        assertFalse(ToolboxConfig.load(context, "zh").enabled)
        assertTrue("Generals keeps its toolbox", ToolboxConfig.load(context, "generals").enabled)
    }

    @Test
    fun hidingTheToolboxDoesNotTouchTheButtons() {
        // "Hide toolbox" writes the toolbox flag; the shortcut layer has its own file and its own
        // enabled flag, so hiding the icon cannot hide a button.
        TouchControlConfig.reset(context)
        val buttons = TouchControlConfig.defaults()
        buttons.enabled = true
        buttons.save(context)
        assertTrue(TouchControlConfig.load(context).enabled)

        val toolbox = ToolboxConfig.load(context, "zh")
        toolbox.enabled = false
        toolbox.save(context, "zh")

        val after = TouchControlConfig.load(context)
        assertTrue("hiding the toolbox must not change the shortcut layer", after.enabled)
        assertEquals(buttons.buttons.size, after.buttons.size)
    }

    @Test
    fun aSavedDefaultLayoutRoundTripsAndAnUnreadableOneIsReportedAsMissing() {
        val toolbox = ToolboxConfig.load(context, "zh")
        toolbox.defaultLayoutJson = TouchControlConfig.defaults().toJsonString()
        toolbox.save(context, "zh")
        assertTrue(ToolboxConfig.load(context, "zh").hasDefaultLayout())
        assertEquals(10, ToolboxConfig.load(context, "zh").loadDefaultLayout()!!.buttons.size)

        toolbox.defaultLayoutJson = "{ not a layout"
        toolbox.save(context, "zh")
        assertNull("a broken snapshot is not half-applied", toolbox.loadDefaultLayout())
    }

    @Test
    fun anOutOfRangeStoredStyleFallsBackInsteadOfDrawingNothing() {
        context.getSharedPreferences(ToolboxConfig.PREFS_NAME, Context.MODE_PRIVATE)
            .edit()
            .putInt("zh.icon_style", 99)
            .putInt("zh.icon_size", -3)
            .putFloat("zh.icon_opacity", 12f)
            .apply()
        val config = ToolboxConfig.load(context, "zh")
        assertEquals(ToolboxConfig.STYLE_ROUNDED, config.style)
        assertEquals(ToolboxConfig.SIZE_MEDIUM, config.size)
        assertTrue("opacity is clamped", config.opacity <= 1f)
    }
}
