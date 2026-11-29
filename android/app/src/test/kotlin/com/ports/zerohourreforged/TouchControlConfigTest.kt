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
import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * The shortcut layout's store: its default layout, its limits, its persistence and its migration.
 *
 * <p>These are the properties a player would notice breaking: a fresh install shows the reference's
 * ten keys, a saved layout survives a restart, an older document still loads, and a file that
 * cannot be read leaves the game starting on the default rather than crashing.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class TouchControlConfigTest {

    private lateinit var context: Context

    @Before
    fun setUp() {
        context = RuntimeEnvironment.getApplication()
        TouchControlConfig.reset(context)
    }

    @Test
    fun aFreshConfigurationIsTheReferencesDefaultLayout() {
        val config = TouchControlConfig.load(context)
        assertEquals(
            listOf("E", "Q", "W", "R", "A", "S", "D", "F", "SPACE", "ESC"),
            config.buttons.map { it.label },
        )
        assertEquals(
            listOf(
                KeyEvent.KEYCODE_E, KeyEvent.KEYCODE_Q, KeyEvent.KEYCODE_W, KeyEvent.KEYCODE_R,
                KeyEvent.KEYCODE_A, KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_D, KeyEvent.KEYCODE_F,
                KeyEvent.KEYCODE_SPACE, KeyEvent.KEYCODE_ESCAPE,
            ),
            config.buttons.map { it.keyCode },
        )
        assertFalse("the shortcut layer is off on a fresh install", config.enabled)
    }

    @Test
    fun anExplicitlySavedLayerStaysOnAcrossRestarts() {
        // Turning the layer on is a player decision: it must survive the next load, even though the
        // default is off.
        val config = TouchControlConfig.defaults()
        config.enabled = true
        config.save(context)

        val loaded = TouchControlConfig.load(context)
        assertTrue("a saved on value must not be reset to the default", loaded.enabled)
        assertEquals(10, loaded.buttons.size)
    }

    @Test
    fun aPreferencesFileWithoutTheLayerFlagKeepsItsButtonsAndStaysOff() {
        // The flag was added after the layout: an older file has the buttons but no "enabled" key.
        TouchControlConfig.defaults().apply {
            enabled = true
            save(context)
        }
        context.getSharedPreferences(TouchControlConfig.PREFS_NAME, Context.MODE_PRIVATE)
            .edit()
            .remove("enabled")
            .apply()

        val loaded = TouchControlConfig.load(context)
        assertFalse("a missing flag takes the off default", loaded.enabled)
        assertEquals("the saved buttons are untouched", 10, loaded.buttons.size)
        assertEquals(KeyEvent.KEYCODE_E, loaded.buttons[0].keyCode)
        assertTrue("individual buttons stay enabled", loaded.buttons.all { it.enabled })
    }

    @Test
    fun aSavedLayoutIsReadBackUnchanged() {
        val config = TouchControlConfig.defaults()
        config.enabled = false
        config.buttonScale = 1.25f
        config.buttonOpacity = 0.5f
        val moved = config.buttons[3]
        moved.x = 0.4f
        moved.y = 0.2f
        moved.widthDp = 70f
        moved.heightDp = 44f
        moved.shape = TouchButtonShape.POLYGON
        moved.polygonType = TouchButtonShape.POLY_OCTAGON
        moved.modifiers = TouchKeyCatalog.MOD_CTRL or TouchKeyCatalog.MOD_SHIFT
        moved.activationMode = TouchControlConfig.MODE_TOGGLE
        moved.label = "Attack"
        config.save(context)

        val loaded = TouchControlConfig.load(context)
        assertFalse(loaded.enabled)
        assertEquals(1.25f, loaded.buttonScale, 0.0001f)
        assertEquals(0.5f, loaded.buttonOpacity, 0.0001f)
        val read = loaded.buttons[3]
        assertEquals("Attack", read.label)
        assertEquals(0.4f, read.x, 0.0001f)
        assertEquals(0.2f, read.y, 0.0001f)
        assertEquals(70f, read.widthDp, 0.0001f)
        assertEquals(44f, read.heightDp, 0.0001f)
        assertEquals(TouchButtonShape.POLYGON, read.shape)
        assertEquals(TouchButtonShape.POLY_OCTAGON, read.polygonType)
        assertEquals(TouchKeyCatalog.MOD_CTRL or TouchKeyCatalog.MOD_SHIFT, read.modifiers)
        assertEquals(TouchControlConfig.MODE_TOGGLE, read.activationMode)
    }

    @Test
    fun anUnreadablePreferencesFileFallsBackToTheDefaultLayout() {
        context.getSharedPreferences(TouchControlConfig.PREFS_NAME, Context.MODE_PRIVATE)
            .edit()
            .putString("buttons", "{ this is not json")
            .apply()
        val config = TouchControlConfig.load(context)
        assertEquals(10, config.buttons.size)
        assertEquals(KeyEvent.KEYCODE_E, config.buttons[0].keyCode)
    }

    @Test
    fun anOlderDocumentKeepsItsButtonsAndGetsSafeDefaultsForTheNewFields() {
        // A version 1 document: the reference's first format, before shapes, opacity, activation
        // modes and per-button border widths existed.
        val v1 = """
            {"format":"${TouchControlConfig.FORMAT}","version":1,
             "buttons":[{"label":"A","key":29,"x":0.2,"y":0.6}]}
        """.trimIndent()
        val config = TouchControlConfig.fromJsonString(v1)
        assertEquals(1, config.buttons.size)
        val button = config.buttons[0]
        assertEquals(KeyEvent.KEYCODE_A, button.keyCode)
        assertEquals(TouchButtonShape.ROUNDED, button.shape)
        assertEquals(TouchControlConfig.MODE_TAP, button.activationMode)
        assertEquals(1f, button.opacity, 0.0001f)
        assertTrue("an older button is enabled", button.enabled)
        assertTrue(button.widthDp >= TouchControlConfig.MIN_SIZE_DP)
    }

    @Test
    fun aDocumentFromANewerBuildIsRefusedInsteadOfHalfRead() {
        val newer = """{"format":"${TouchControlConfig.FORMAT}","version":${TouchControlConfig.SCHEMA + 1},
            "buttons":[{"label":"A","key":29,"x":0.2,"y":0.6}]}"""
        var refused = false
        try {
            TouchControlConfig.fromJsonString(newer)
        } catch (expected: Exception) {
            refused = true
        }
        assertTrue(refused)
    }

    @Test
    fun jsonExportAndImportRoundTrip() {
        val config = TouchControlConfig.defaults()
        config.buttons[0].label = "Renamed"
        config.buttons[0].fillColor = 0xFF102030.toInt()
        val json = config.toJsonString()
        val imported = TouchControlConfig.fromJsonString(json)
        assertEquals(config.buttons.size, imported.buttons.size)
        assertEquals("Renamed", imported.buttons[0].label)
        assertEquals(0xFF102030.toInt(), imported.buttons[0].fillColor)
    }

    @Test
    fun noMoreThanFortyButtonsCanBeConfigured() {
        val config = TouchControlConfig.defaults()
        var added = 0
        while (config.buttons.size < TouchControlConfig.MAX_BUTTONS) {
            config.buttons.add(
                TouchControlConfig.ButtonSpec("A", KeyEvent.KEYCODE_A, 0, 0.5f, 0.5f),
            )
            ++added
        }
        assertEquals(TouchControlConfig.MAX_BUTTONS, config.buttons.size)
        assertTrue(added > 0)

        // A document that carries more is refused, not truncated.
        val tooMany = TouchControlConfig.defaults()
        while (tooMany.buttons.size <= TouchControlConfig.MAX_BUTTONS) {
            tooMany.buttons.add(
                TouchControlConfig.ButtonSpec("A", KeyEvent.KEYCODE_A, 0, 0.5f, 0.5f),
            )
        }
        var refused = false
        try {
            TouchControlConfig.fromJsonString(tooMany.toJsonString())
        } catch (expected: Exception) {
            refused = true
        }
        assertTrue(refused)
    }

    @Test
    fun clearingAKeyIsNotDeletingTheButtonOrResettingTheLayout() {
        val editor = TouchLayoutEditor(TouchControlConfig.defaults())
        editor.applyViewportTo(1000, 600, 1f)
        if (!editor.selectAt(65f, 405f)) {
            editor.select(0)
        }

        assertTrue(editor.clearSelectedKey())
        val cleared = editor.selectedButton()
        assertNotNull(cleared)
        assertEquals(KeyEvent.KEYCODE_UNKNOWN, cleared!!.keyCode)
        assertFalse("a cleared button is still a button", cleared.isAssigned)
        assertEquals("and it is still in the layout", 10, editor.buttons().size)
        assertEquals("and it is still drawn", 10, editor.working().inDrawOrder().size)

        // A cleared button keeps its place and its look, so it can be given a key again.
        assertTrue(editor.setSelectedKey(KeyEvent.KEYCODE_G))
        assertEquals(KeyEvent.KEYCODE_G, editor.selectedButton()!!.keyCode)
    }

    @Test
    fun resetForgetsEverythingAndTheDefaultLayoutComesBack() {
        val config = TouchControlConfig.defaults()
        config.enabled = false
        config.buttons.clear()
        config.save(context)
        TouchControlConfig.reset(context)
        val reloaded = TouchControlConfig.load(context)
        assertFalse("a reset returns to the default, which is off", reloaded.enabled)
        assertEquals(10, reloaded.buttons.size)
    }
}
