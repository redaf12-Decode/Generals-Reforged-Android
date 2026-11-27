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

import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * What a finger on a button sends, and — the part that matters — what it stops sending.
 *
 * <p>The presser is the only place that decides when a key goes down and comes back up, so every
 * stuck-key path is driven here: a tap's deferred release, a drag off a button, an interrupted
 * gesture, a shared modifier, and the three activation modes.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class TouchKeyPresserTest {

    private class RecordingSink : TouchKeyPresser.Sink {
        val events = ArrayList<String>()

        override fun keyDown(keyCode: Int) {
            events.add("down:$keyCode")
        }

        override fun keyUp(keyCode: Int) {
            events.add("up:$keyCode")
        }
    }

    private class ManualScheduler : TouchKeyPresser.Scheduler {
        val pending = LinkedHashMap<Runnable, Long>()

        override fun postDelayed(task: Runnable, delayMs: Long) {
            pending[task] = delayMs
        }

        override fun cancel(task: Runnable) {
            pending.remove(task)
        }

        fun runPending() {
            val tasks = ArrayList(pending.keys)
            pending.clear()
            tasks.forEach { it.run() }
        }
    }

    private lateinit var sink: RecordingSink
    private lateinit var scheduler: ManualScheduler
    private lateinit var presser: TouchKeyPresser

    private fun spec(
        keyCode: Int,
        modifiers: Int = 0,
        mode: Int = TouchControlConfig.MODE_TAP,
    ) = TouchControlConfig.ButtonSpec("X", keyCode, modifiers, 0.5f, 0.5f).also {
        it.activationMode = mode
    }

    @org.junit.Before
    fun setUp() {
        sink = RecordingSink()
        scheduler = ManualScheduler()
        presser = TouchKeyPresser(sink, scheduler)
    }

    @Test
    fun aTapPressesAndSchedulesTheReleaseTheEngineNeedsToSee() {
        presser.press(0, spec(KeyEvent.KEYCODE_E))
        assertEquals(listOf("down:${KeyEvent.KEYCODE_E}"), sink.events)
        assertEquals(1, scheduler.pending.size)
        assertEquals(TouchKeyPresser.TAP_HOLD_MS, scheduler.pending.values.first())

        scheduler.runPending()
        assertEquals(listOf("down:${KeyEvent.KEYCODE_E}", "up:${KeyEvent.KEYCODE_E}"), sink.events)
        assertFalse(presser.isButtonDown(0))
    }

    @Test
    fun aHoldStaysDownUntilTheFingerLifts() {
        val hold = spec(KeyEvent.KEYCODE_W, mode = TouchControlConfig.MODE_HOLD)
        presser.press(0, hold)
        assertTrue(scheduler.pending.isEmpty())
        assertTrue(presser.isButtonDown(0))

        presser.release(0, hold)
        assertEquals(listOf("down:${KeyEvent.KEYCODE_W}", "up:${KeyEvent.KEYCODE_W}"), sink.events)
        assertFalse(presser.isButtonDown(0))
    }

    @Test
    fun aToggleLatchesUntilItIsTappedAgain() {
        val toggle = spec(KeyEvent.KEYCODE_ALT_LEFT, mode = TouchControlConfig.MODE_TOGGLE)
        presser.press(0, toggle)
        presser.release(0, toggle)
        assertEquals("releasing the finger does not release a toggle", 1, sink.events.size)
        assertTrue(presser.isButtonDown(0))

        presser.press(0, toggle)
        presser.release(0, toggle)
        assertEquals(
            listOf("down:${KeyEvent.KEYCODE_ALT_LEFT}", "up:${KeyEvent.KEYCODE_ALT_LEFT}"),
            sink.events,
        )
        assertFalse(presser.isButtonDown(0))
    }

    @Test
    fun modifiersGoDownBeforeTheKeyAndComeUpAfterIt() {
        val ctrl = TouchKeyCatalog.MOD_CTRL
        val combined = spec(KeyEvent.KEYCODE_A, ctrl)
        presser.press(0, combined)
        scheduler.runPending()
        assertEquals(
            listOf(
                "down:${KeyEvent.KEYCODE_CTRL_LEFT}",
                "down:${KeyEvent.KEYCODE_A}",
                "up:${KeyEvent.KEYCODE_A}",
                "up:${KeyEvent.KEYCODE_CTRL_LEFT}",
            ),
            sink.events,
        )
    }

    @Test
    fun twoButtonsSharingCtrlDoNotReleaseItWhileEitherHoldsIt() {
        val ctrl = TouchKeyCatalog.MOD_CTRL
        val first = spec(KeyEvent.KEYCODE_A, ctrl, TouchControlConfig.MODE_HOLD)
        val second = spec(KeyEvent.KEYCODE_B, ctrl, TouchControlConfig.MODE_HOLD)
        presser.press(0, first)
        presser.press(1, second)
        assertEquals(
            "the second button does not press Ctrl twice",
            listOf(
                "down:${KeyEvent.KEYCODE_CTRL_LEFT}", "down:${KeyEvent.KEYCODE_A}",
                "down:${KeyEvent.KEYCODE_B}",
            ),
            sink.events,
        )

        presser.release(0, first)
        assertFalse(
            "the other button still holds Ctrl, so it must stay down",
            sink.events.contains("up:${KeyEvent.KEYCODE_CTRL_LEFT}"),
        )

        presser.release(1, second)
        assertEquals(
            listOf(
                "down:${KeyEvent.KEYCODE_CTRL_LEFT}", "down:${KeyEvent.KEYCODE_A}",
                "down:${KeyEvent.KEYCODE_B}", "up:${KeyEvent.KEYCODE_A}", "up:${KeyEvent.KEYCODE_B}",
                "up:${KeyEvent.KEYCODE_CTRL_LEFT}",
            ),
            sink.events,
        )
    }

    @Test
    fun releasingAButtonThatIsNotDownSendsNothing() {
        val hold = spec(KeyEvent.KEYCODE_Q, mode = TouchControlConfig.MODE_HOLD)
        presser.release(7, hold)
        assertTrue(sink.events.isEmpty())
    }

    @Test
    fun aClearedButtonPressesNothingAtAll() {
        val cleared = spec(KeyEvent.KEYCODE_UNKNOWN, TouchKeyCatalog.MOD_CTRL)
        assertEquals(0, TouchKeyPresser.keysFor(cleared).size)
        presser.press(0, cleared)
        presser.release(0, cleared)
        assertTrue("no key, not even the modifier", sink.events.isEmpty())
    }

    @Test
    fun releaseAllDropsEveryKeyAndEveryPendingTap() {
        val hold = spec(KeyEvent.KEYCODE_S, TouchKeyCatalog.MOD_SHIFT, TouchControlConfig.MODE_HOLD)
        val tap = spec(KeyEvent.KEYCODE_D)
        val toggle = spec(KeyEvent.KEYCODE_F, mode = TouchControlConfig.MODE_TOGGLE)
        presser.press(0, hold)
        presser.press(1, tap)
        presser.press(2, toggle)
        sink.events.clear()

        presser.releaseAll()

        assertTrue(scheduler.pending.isEmpty())
        assertFalse(presser.isButtonDown(0))
        assertFalse(presser.isButtonDown(2))
        // Every key that went down before releaseAll came back up, and nothing was left pending.
        val downs = listOf(
            KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_SHIFT_LEFT, KeyEvent.KEYCODE_D, KeyEvent.KEYCODE_F,
        ).map { "down:$it" }
        val ups = downs.map { it.replace("down:", "up:") }
        assertEquals(ups.toSet(), sink.events.toSet())
        assertEquals(ups.size, sink.events.size)
    }

    @Test
    fun aSecondTapOnTheSameButtonCancelsTheFirstPendingRelease() {
        val tap = spec(KeyEvent.KEYCODE_R)
        presser.press(0, tap)
        val firstRelease = scheduler.pending.keys.first()
        presser.press(0, tap)
        assertFalse("the first release must not fire after a second press", scheduler.pending.containsKey(firstRelease))
    }

    @Test
    fun aTapDraggedOffAButtonStillReleasesOnItsOwnTimer() {
        val tap = spec(KeyEvent.KEYCODE_E)
        presser.press(0, tap)
        // Dragging off is a release() from the overlay; a Tap owns its own timer, so the key comes
        // back up when that fires rather than staying down because the finger left early.
        presser.release(0, tap)
        assertTrue(presser.isButtonDown(0))
        scheduler.runPending()
        assertEquals(listOf("down:${KeyEvent.KEYCODE_E}", "up:${KeyEvent.KEYCODE_E}"), sink.events)
        assertFalse(presser.isButtonDown(0))
    }
}
