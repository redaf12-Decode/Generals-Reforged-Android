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

import android.app.Activity
import android.os.SystemClock
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * Who owns a touch: the overlay, or the battlefield underneath it.
 *
 * <p>This is the rule that decides whether the game is playable with the layer on. A finger that
 * lands on a button belongs to the button; a finger that lands anywhere else must be refused
 * outright, so SDL receives the whole gesture and camera panning, box selection and pinch still
 * work. The lookups asserted here are the ones the real touch path calls, and the refusal is
 * asserted through the real `onTouchEvent` return value.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class HotkeyOverlayTouchRoutingTest {

    private lateinit var activity: Activity
    private lateinit var overlay: HotkeyOverlayView

    private val width = 1000
    private val height = 600

    @Before
    fun setUp() {
        val context = RuntimeEnvironment.getApplication()
        TouchControlConfig.reset(context)
        // Two buttons at known fractions, big enough to hit without pixel-perfect arithmetic.
        val config = TouchControlConfig.defaults()
        config.buttons.clear()
        config.buttons.add(
            TouchControlConfig.ButtonSpec("A", KeyEvent.KEYCODE_A, 0, 0.25f, 0.5f).also {
                it.widthDp = 80f
                it.heightDp = 80f
                it.zOrder = 0
            },
        )
        config.buttons.add(
            TouchControlConfig.ButtonSpec("B", KeyEvent.KEYCODE_B, 0, 0.75f, 0.5f).also {
                it.widthDp = 80f
                it.heightDp = 80f
                it.zOrder = 1
            },
        )
        config.save(context)

        activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        overlay = HotkeyOverlayView.attach(activity)
        overlay.measure(
            View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY),
        )
        overlay.layout(0, 0, width, height)
    }

    private fun event(action: Int, x: Float, y: Float): MotionEvent {
        val now = SystemClock.uptimeMillis()
        return MotionEvent.obtain(now, now, action, x, y, 0)
    }

    @Test
    fun aFingerOnAButtonFindsThatButton() {
        assertEquals(0, overlay.buttonAtForTest(250f, 300f))
        assertEquals(1, overlay.buttonAtForTest(750f, 300f))
    }

    @Test
    fun aFingerOutsideEveryButtonFindsNothing() {
        assertEquals(-1, overlay.buttonAtForTest(500f, 100f))
        assertEquals(-1, overlay.buttonAtForTest(10f, 590f))
    }

    @Test
    fun aTouchOutsideTheButtonsIsRefusedSoSdlGetsTheWholeGesture() {
        val down = event(MotionEvent.ACTION_DOWN, 500f, 100f)
        assertFalse("the battlefield keeps this gesture", overlay.onTouchEvent(down))
        down.recycle()
    }

    @Test
    fun theHitTestUsesTheSameGeometryTheButtonIsDrawnWith() {
        // The circle's box corner is outside the circle, so a corner touch must fall through to
        // the battlefield while the centre is the button's.
        val context = RuntimeEnvironment.getApplication()
        val config = TouchControlConfig.load(context)
        config.buttons[0].shape = TouchButtonShape.CIRCLE
        config.save(context)
        overlay.reload()

        val rect = overlay.buttonRectForTest(0)
        assertNotNull(rect)
        assertEquals(0, overlay.buttonAtForTest(rect!!.centerX(), rect.centerY()))
        assertEquals(
            "a circle does not claim its bounding box's corner",
            -1,
            overlay.buttonAtForTest(rect.left + 2f, rect.top + 2f),
        )
    }

    @Test
    fun aDisabledButtonIsNotTouchableButStaysInTheLayout() {
        val context = RuntimeEnvironment.getApplication()
        val config = TouchControlConfig.load(context)
        config.buttons[0].enabled = false
        config.save(context)
        overlay.reload()

        assertEquals(-1, overlay.buttonAtForTest(250f, 300f))
        assertEquals("the other button still works", 1, overlay.buttonAtForTest(750f, 300f))
        assertEquals(2, TouchControlConfig.load(context).buttons.size)
    }

    @Test
    fun withTheLayerOffNoButtonTakesATouch() {
        val context = RuntimeEnvironment.getApplication()
        val config = TouchControlConfig.load(context)
        config.enabled = false
        config.save(context)
        overlay.reload()

        assertEquals(View.GONE, overlay.visibility)
        val down = event(MotionEvent.ACTION_DOWN, 250f, 300f)
        assertFalse(overlay.onTouchEvent(down))
        down.recycle()
    }

    @Test
    fun theEditorOwnsEveryTouchIncludingEmptySpace() {
        overlay.enterEditor()
        assertTrue(overlay.isEditing())
        val down = event(MotionEvent.ACTION_DOWN, 500f, 100f)
        assertTrue("an edit gesture must not leak to the battlefield", overlay.onTouchEvent(down))
        down.recycle()
        overlay.leaveEditor()
        assertFalse(overlay.isEditing())
    }
}
