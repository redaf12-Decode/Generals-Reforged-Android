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

import android.media.AudioManager
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * The audio-focus cases that decide whether the native thread pauses.
 *
 * <p>A transient loss must keep the focus request alive: abandoning it is what left the game paused
 * for good, because the platform then had no request to send the gain to.  A duck request is a
 * notification or a navigation prompt and must not pause the game at all.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class AudioFocusControllerTest {

    private class Recorder : AudioFocusController.Listener {
        val losses = mutableListOf<Boolean>()
        var gains = 0

        override fun onAudioInterrupted(permanentLoss: Boolean) {
            losses += permanentLoss
        }

        override fun onAudioResumed() {
            gains++
        }
    }

    private fun controller(recorder: Recorder): AudioFocusController =
        AudioFocusController(RuntimeEnvironment.getApplication(), recorder)

    @Test
    fun aTransientLossPausesWithoutGivingUpTheRequest() {
        val recorder = Recorder()
        val focus = controller(recorder)

        focus.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT)

        assertEquals(listOf(false), recorder.losses)
        assertTrue(focus.isInterrupted())
    }

    @Test
    fun aPermanentLossIsReportedAsPermanent() {
        val recorder = Recorder()
        val focus = controller(recorder)

        focus.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS)

        assertEquals(listOf(true), recorder.losses)
        assertTrue(focus.isInterrupted())
    }

    @Test
    fun aDuckRequestDoesNotPauseTheGame() {
        val recorder = Recorder()
        val focus = controller(recorder)

        focus.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK)

        assertTrue(recorder.losses.isEmpty())
        assertFalse(focus.isInterrupted())
    }

    @Test
    fun aGainAfterATransientLossResumesOnce() {
        val recorder = Recorder()
        val focus = controller(recorder)

        focus.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT)
        focus.onAudioFocusChange(AudioManager.AUDIOFOCUS_GAIN)

        assertEquals(listOf(false), recorder.losses)
        assertEquals(1, recorder.gains)
        assertFalse(focus.isInterrupted())
    }

    @Test
    fun aGainAfterAnIgnoredDuckDoesNotResume() {
        val recorder = Recorder()
        val focus = controller(recorder)

        focus.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK)
        focus.onAudioFocusChange(AudioManager.AUDIOFOCUS_GAIN)

        assertTrue(recorder.losses.isEmpty())
        assertEquals(0, recorder.gains)
        assertFalse(focus.isInterrupted())
    }
}
