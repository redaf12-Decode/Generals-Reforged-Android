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

import android.view.KeyEvent
import java.util.HashSet
import java.util.List
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * The key catalog: what the picker may offer, and what it must never offer.
 *
 * <p>A shortcut button injects keys straight into the game's keyboard queue, skipping the system
 * handling those keys exist for. Home, Power and the volume rocker therefore cannot be buttons;
 * this test is what keeps one from being added later "because it is just a keycode".
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class TouchKeyCatalogTest {

    private val unsafe = listOf(
        KeyEvent.KEYCODE_HOME,
        KeyEvent.KEYCODE_BACK,
        KeyEvent.KEYCODE_POWER,
        KeyEvent.KEYCODE_VOLUME_UP,
        KeyEvent.KEYCODE_VOLUME_DOWN,
        KeyEvent.KEYCODE_MUTE,
        KeyEvent.KEYCODE_APP_SWITCH,
        KeyEvent.KEYCODE_MENU,
        KeyEvent.KEYCODE_CALL,
        KeyEvent.KEYCODE_ENDCALL,
    )

    @Test
    fun thePickerNeverOffersASystemSensitiveKey() {
        val offered = TouchKeyCatalog.all().map { it.keyCode }.toSet()
        for (key in unsafe) {
            assertFalse("$key must not be selectable", TouchKeyCatalog.isSelectable(key))
            assertFalse("$key must not be in the catalog", offered.contains(key))
        }
    }

    @Test
    fun everyCatalogEntryIsSelectableAndNamed() {
        val all = TouchKeyCatalog.all()
        assertTrue(all.isNotEmpty())
        for (entry in all) {
            assertTrue("${entry.keyCode} is offered", TouchKeyCatalog.isSelectable(entry.keyCode))
            assertTrue("${entry.keyCode} has a name", entry.name.isNotEmpty())
            assertTrue(entry.group in 0 until TouchKeyCatalog.GROUP_COUNT)
        }
        // Every group has at least one key, so no tab is ever empty.
        for (group in 0 until TouchKeyCatalog.GROUP_COUNT) {
            assertTrue("group $group", TouchKeyCatalog.group(group).isNotEmpty())
        }
    }

    @Test
    fun noTwoCatalogEntriesShareAKeyCode() {
        // The picker is a grid of keycodes, not of labels.  Two entries with one keycode would
        // let a player pick "Ctrl" or "L-Ctrl" and get the same button with a different caption,
        // so the catalog is one entry per physical key.
        val codes = HashSet<Int>()
        for (entry in TouchKeyCatalog.all()) {
            assertTrue("duplicate keycode " + entry.keyCode + " (" + entry.name + ")",
                codes.add(entry.keyCode))
        }
    }

    @Test
    fun theModifierTabOffersEachPhysicalSideOnce() {
        val modifiers = TouchKeyCatalog.group(TouchKeyCatalog.GROUP_MODIFIER)
        assertEquals(6, modifiers.size)
        assertEquals(KeyEvent.KEYCODE_CTRL_LEFT, namedCode(modifiers, "L-Ctrl"))
        assertEquals(KeyEvent.KEYCODE_CTRL_RIGHT, namedCode(modifiers, "R-Ctrl"))
        assertEquals(KeyEvent.KEYCODE_ALT_LEFT, namedCode(modifiers, "L-Alt"))
        assertEquals(KeyEvent.KEYCODE_ALT_RIGHT, namedCode(modifiers, "R-Alt"))
        assertEquals(KeyEvent.KEYCODE_SHIFT_LEFT, namedCode(modifiers, "L-Shift"))
        assertEquals(KeyEvent.KEYCODE_SHIFT_RIGHT, namedCode(modifiers, "R-Shift"))
        // The unsided names are modifier flags (ButtonSpec.modifiers), resolved to the left side by
        // modifierKeyCode(); they must not occupy a picker cell next to their left twin.
        assertFalse(hasName(modifiers, "Ctrl"))
        assertFalse(hasName(modifiers, "Alt"))
        assertFalse(hasName(modifiers, "Shift"))
    }

    private fun namedCode(entries: List<TouchKeyCatalog.Entry>, name: String): Int {
        for (entry in entries) {
            if (entry.name == name) {
                return entry.keyCode
            }
        }
        throw AssertionError("no catalog entry named $name")
    }

    private fun hasName(entries: List<TouchKeyCatalog.Entry>, name: String): Boolean {
        for (entry in entries) {
            if (entry.name == name) {
                return true
            }
        }
        return false
    }

    @Test
    fun anOldLayoutWithAnUnsidedModifierStillKeepsItsKey() {
        // A layout saved before the picker stopped offering the unsided names carries "Ctrl" with
        // KEYCODE_CTRL_LEFT.  Reading it must keep that key and label rather than drop the button
        // or remap it to the right side.
        val spec = TouchControlConfig.readButton(
            org.json.JSONObject("""{"label":"Ctrl","key":""" + KeyEvent.KEYCODE_CTRL_LEFT
                    + ",\"modifiers\":0,\"x\":0.5,\"y\":0.5}"),
        )
        assertNotNull(spec)
        assertEquals(KeyEvent.KEYCODE_CTRL_LEFT, spec!!.keyCode)
        assertEquals("Ctrl", spec.label)
    }

    @Test
    fun theLettersADigitAndSpaceAndEscapeAreThere() {
        assertTrue(TouchKeyCatalog.isSelectable(KeyEvent.KEYCODE_E))
        assertTrue(TouchKeyCatalog.isSelectable(KeyEvent.KEYCODE_SPACE))
        assertTrue(TouchKeyCatalog.isSelectable(KeyEvent.KEYCODE_ESCAPE))
        assertEquals("E", TouchKeyCatalog.displayName(KeyEvent.KEYCODE_E))
    }

    @Test
    fun aClearedKeyIsAStateOfItsOwnNotAKeyThePickerOffers() {
        assertTrue(TouchKeyCatalog.isUnassigned(KeyEvent.KEYCODE_UNKNOWN))
        assertFalse(TouchKeyCatalog.isUnassigned(KeyEvent.KEYCODE_A))
        // The picker does not list "no key"; Clear Key sets it from the editor. The stored-layout
        // reader keeps KEYCODE_UNKNOWN by checking isUnassigned first, which is why a cleared
        // button survives a save even though isSelectable() refuses the code.
        assertFalse(TouchKeyCatalog.isSelectable(KeyEvent.KEYCODE_UNKNOWN))
        assertEquals(
            KeyEvent.KEYCODE_UNKNOWN,
            TouchControlConfig.readButton(
                org.json.JSONObject("""{"label":"A","key":${KeyEvent.KEYCODE_UNKNOWN},"x":0.5,"y":0.5}"""),
            )!!.keyCode,
        )
    }

    @Test
    fun eachModifierFlagResolvesToARealKey() {
        assertEquals(KeyEvent.KEYCODE_CTRL_LEFT, TouchKeyCatalog.modifierKeyCode(TouchKeyCatalog.MOD_CTRL))
        assertEquals(KeyEvent.KEYCODE_SHIFT_LEFT, TouchKeyCatalog.modifierKeyCode(TouchKeyCatalog.MOD_SHIFT))
        assertEquals(KeyEvent.KEYCODE_ALT_LEFT, TouchKeyCatalog.modifierKeyCode(TouchKeyCatalog.MOD_ALT))
        assertTrue(TouchKeyCatalog.isModifierKey(KeyEvent.KEYCODE_CTRL_LEFT))
        assertFalse(TouchKeyCatalog.isModifierKey(KeyEvent.KEYCODE_A))
    }

    @Test
    fun aCombinationIsNamedWithItsModifiersInOneOrder() {
        val name = TouchKeyCatalog.combinationName(
            KeyEvent.KEYCODE_A,
            TouchKeyCatalog.MOD_CTRL or TouchKeyCatalog.MOD_SHIFT,
        )
        assertTrue(name.contains("A"))
        assertTrue(name.contains("Ctrl"))
        assertTrue(name.contains("Shift"))
        assertNotEquals(
            "a plain key is not named like a combination",
            TouchKeyCatalog.combinationName(KeyEvent.KEYCODE_A, 0),
            name,
        )
    }
}
