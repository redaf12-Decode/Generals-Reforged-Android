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

import android.content.Context
import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * The layout editor's model: a working copy, and the rule that only Save writes it.
 *
 * <p>Both entry points — the launcher's full-screen editor and the in-game one — drive this same
 * class, so a property proved here holds for both. The cases are the operations a player performs
 * on a button, and the two that must not persist anything: Cancel, and merely selecting.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class TouchLayoutEditorTest {

    private lateinit var context: Context

    @Before
    fun setUp() {
        context = RuntimeEnvironment.getApplication()
        TouchControlConfig.reset(context)
    }

    private fun editor(): TouchLayoutEditor =
        TouchLayoutEditor(TouchControlConfig.load(context)).also {
            it.applyViewportTo(1000, 600, 1f)
        }

    @Test
    fun selectingAButtonChangesNothingAboutIt() {
        val editor = editor()
        val before = editor.buttons()[0]
        val fill = before.fillColor
        val border = before.borderColor
        val text = before.textColor

        editor.select(0)
        assertEquals(0, editor.selectedIndex())
        assertEquals(fill, editor.selectedButton()!!.fillColor)
        assertEquals(border, editor.selectedButton()!!.borderColor)
        assertEquals(text, editor.selectedButton()!!.textColor)
        assertFalse("selection is not an edit", editor.isDirty())

        editor.clearSelection()
        assertNull(editor.selectedButton())
        assertFalse(editor.isDirty())
    }

    @Test
    fun aHitTestFindsTheTopmostButtonAndEmptySpaceFindsNothing() {
        val editor = editor()
        val first = editor.buttons()[0]
        val rect = android.graphics.RectF()
        editor.bounds(first, rect)
        assertEquals(0, editor.hitTest(rect.centerX(), rect.centerY()))

        assertEquals(-1, editor.hitTest(5f, 5f))
    }

    @Test
    fun draggingMovesTheButtonAndMarksTheLayoutDirty() {
        val editor = editor()
        editor.select(0)
        val rect = android.graphics.RectF()
        editor.bounds(editor.selectedButton()!!, rect)
        val startX = rect.centerX()
        val startY = rect.centerY()

        assertTrue(editor.beginDrag(startX, startY))
        editor.dragTo(startX + 100f, startY + 40f)
        val moved = android.graphics.RectF()
        editor.bounds(editor.selectedButton()!!, moved)
        assertEquals(startX + 100f, moved.centerX(), 1f)
        assertEquals(startY + 40f, moved.centerY(), 1f)
        assertTrue(editor.isDirty())
    }

    @Test
    fun resizingKeepsTheCornerOppositeTheHandleStill() {
        val editor = editor()
        editor.select(0)
        val rect = android.graphics.RectF()
        editor.bounds(editor.selectedButton()!!, rect)
        val left = rect.left
        val top = rect.top

        assertTrue(editor.beginResize(rect.right, rect.bottom))
        editor.resizeTo(rect.right + 40f, rect.bottom + 40f)

        val resized = android.graphics.RectF()
        editor.bounds(editor.selectedButton()!!, resized)
        assertEquals("the anchored corner does not move", left, resized.left, 1f)
        assertEquals("the anchored corner does not move", top, resized.top, 1f)
        assertTrue(resized.width() > rect.width())
    }

    @Test
    fun addingAButtonSelectsItAndSendsItsKey() {
        val editor = editor()
        val count = editor.buttons().size
        assertTrue(editor.addButton(KeyEvent.KEYCODE_G, TouchKeyCatalog.MOD_ALT))
        assertEquals(count + 1, editor.buttons().size)
        val added = editor.selectedButton()
        assertNotNull(added)
        assertEquals(KeyEvent.KEYCODE_G, added!!.keyCode)
        assertEquals(TouchKeyCatalog.MOD_ALT, added.modifiers)
        assertTrue(editor.isDirty())
    }

    @Test
    fun addingRefusesAKeyThePickerWouldNotOffer() {
        val editor = editor()
        val count = editor.buttons().size
        assertFalse(editor.addButton(KeyEvent.KEYCODE_HOME, 0))
        assertEquals(count, editor.buttons().size)
    }

    @Test
    fun addingStopsAtTheMaximum() {
        val editor = editor()
        var key = KeyEvent.KEYCODE_A
        while (editor.canAddButton()) {
            assertTrue(editor.addButton(key, 0))
            key = if (key == KeyEvent.KEYCODE_Z) KeyEvent.KEYCODE_A else key + 1
        }
        assertEquals(TouchControlConfig.MAX_BUTTONS, editor.buttons().size)
        assertFalse(editor.addButton(KeyEvent.KEYCODE_A, 0))
    }

    @Test
    fun deletingRemovesTheSelectedButtonOnly() {
        val editor = editor()
        editor.select(2)
        val doomed = editor.selectedButton()!!.label
        val count = editor.buttons().size
        assertTrue(editor.deleteSelected())
        assertEquals(count - 1, editor.buttons().size)
        assertFalse("the deleted button is gone", editor.buttons().any { it.label == doomed })
        assertNull(editor.selectedButton())
    }

    @Test
    fun bringingToFrontRaisesTheDrawOrderWithoutMovingTheButton() {
        val editor = editor()
        editor.select(0)
        val rect = android.graphics.RectF()
        editor.bounds(editor.selectedButton()!!, rect)
        assertTrue(editor.bringSelectedToFront())
        val front = editor.working().inDrawOrder().last()
        assertEquals(editor.selectedButton(), front)
        val after = android.graphics.RectF()
        editor.bounds(editor.selectedButton()!!, after)
        assertEquals(rect.centerX(), after.centerX(), 1f)
        assertEquals(rect.centerY(), after.centerY(), 1f)
    }

    @Test
    fun onlySaveWritesTheWorkingCopy() {
        val editor = editor()
        editor.select(0)
        editor.setSelectedLabel("Changed")
        editor.moveSelectedBy(30f, 0f)
        assertTrue(editor.isDirty())

        // Cancel is "discard": the stored layout is what comes back.
        editor.cancel(context)
        assertEquals("E", editor.buttons()[0].label)
        assertFalse(editor.isDirty())

        editor.select(0)
        editor.setSelectedLabel("Saved")
        assertTrue(editor.save(context))
        assertEquals("Saved", TouchControlConfig.load(context).buttons[0].label)
        assertFalse("nothing left to save", editor.save(context))
    }

    @Test
    fun appearanceEditsSurviveASaveAndReload() {
        val editor = editor()
        editor.select(1)
        assertTrue(editor.setSelectedShape(TouchButtonShape.POLYGON))
        assertTrue(editor.setSelectedPolygonType(TouchButtonShape.POLY_TRIANGLE))
        assertTrue(editor.setSelectedFillColor(0xFF203040.toInt()))
        assertTrue(editor.setSelectedBorderColor(0xFF00FF00.toInt()))
        assertTrue(editor.setSelectedTextColor(0xFFFF0000.toInt()))
        assertTrue(editor.setSelectedBorderWidthDp(5f))
        assertTrue(editor.setSelectedCornerDp(20f))
        assertTrue(editor.setSelectedOpacity(0.4f))
        assertTrue(editor.setSelectedActivationMode(TouchControlConfig.MODE_HOLD))
        assertTrue(editor.save(context))

        val reloaded = TouchControlConfig.load(context).buttons[1]
        assertEquals(TouchButtonShape.POLYGON, reloaded.shape)
        assertEquals(TouchButtonShape.POLY_TRIANGLE, reloaded.polygonType)
        assertEquals(0xFF203040.toInt(), reloaded.fillColor)
        assertEquals(0xFF00FF00.toInt(), reloaded.borderColor)
        assertEquals(0xFFFF0000.toInt(), reloaded.textColor)
        assertEquals(5f, reloaded.borderWidthDp, 0.0001f)
        assertEquals(20f, reloaded.cornerDp, 0.0001f)
        assertEquals(0.4f, reloaded.opacity, 0.0001f)
        assertEquals(TouchControlConfig.MODE_HOLD, reloaded.activationMode)
    }

    @Test
    fun modifiersToggleOnAndOffOneFlagAtATime() {
        val editor = editor()
        editor.select(0)
        assertTrue(editor.toggleSelectedModifier(TouchKeyCatalog.MOD_CTRL))
        assertEquals(TouchKeyCatalog.MOD_CTRL, editor.selectedButton()!!.modifiers)
        assertTrue(editor.toggleSelectedModifier(TouchKeyCatalog.MOD_SHIFT))
        assertEquals(
            TouchKeyCatalog.MOD_CTRL or TouchKeyCatalog.MOD_SHIFT,
            editor.selectedButton()!!.modifiers,
        )
        assertTrue(editor.toggleSelectedModifier(TouchKeyCatalog.MOD_CTRL))
        assertEquals(TouchKeyCatalog.MOD_SHIFT, editor.selectedButton()!!.modifiers)
    }

    @Test
    fun disablingAButtonKeepsItInTheLayout() {
        val editor = editor()
        editor.select(0)
        assertTrue(editor.toggleSelectedEnabled())
        assertFalse(editor.selectedButton()!!.enabled)
        assertEquals(10, editor.buttons().size)
        assertTrue(editor.save(context))
        val stored = TouchControlConfig.load(context)
        assertEquals(10, stored.buttons.size)
        assertFalse(stored.buttons[0].enabled)
        // The editor still finds it -- that is how a disabled button is selected and switched back
        // on. Refusing it in the match is the overlay's rule, tested there.
        assertEquals(0, editor.hitTest(editor.centerX(stored.buttons[0]), editor.centerY(stored.buttons[0])))
    }

    @Test
    fun restoreDefaultsPutsTheShippedLayoutInTheWorkingCopyWithoutSaving() {
        val editor = editor()
        editor.select(0)
        editor.deleteSelected()
        assertTrue(editor.isDirty())

        editor.restoreDefaults()
        assertEquals(10, editor.buttons().size)
        // Still unsaved: what is stored is untouched until save().
        editor.cancel(context)
        assertEquals(10, TouchControlConfig.load(context).buttons.size)
    }

    @Test
    fun theSelectedIndicatorNeverWritesAButtonsColours() {
        // The editor draws a selection outline instead of recolouring the button, so an edit
        // session cannot leave a button looking selected after it closes.
        val editor = editor()
        val original = editor.buttons()[4]
        val fill = original.fillColor
        val border = original.borderColor
        val text = original.textColor
        editor.select(4)
        editor.clearSelection()
        editor.select(4)
        val now = editor.buttons()[4]
        assertEquals(fill, now.fillColor)
        assertEquals(border, now.borderColor)
        assertEquals(text, now.textColor)
    }
}
