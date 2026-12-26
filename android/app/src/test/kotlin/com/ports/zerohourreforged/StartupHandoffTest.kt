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

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The start-up skeleton's hand-off rule.
 *
 * <p>The skeleton must stand in for the black screen only until the load bar is on the display. A
 * first presented frame is not enough: the engine can present a black clear before the load screen,
 * so only [GameRunJournal.LOADING_SCREEN] - written after the load screen's first draw - ends the
 * skeleton. A session with no load screen falls back to [GameRunJournal.RUNNING] after a grace, so
 * the skeleton never stays up over a menu.
 *
 * <p>Plain JUnit on the host JVM: [StartupHandoff] imports no Android type, which is why the rule
 * can be asserted without a device.
 */
class StartupHandoffTest {

    @Test
    fun theLoadBarEndsTheSkeletonNow() {
        assertTrue(StartupHandoff.endsNow(GameRunJournal.LOADING_SCREEN))
    }

    @Test
    fun aFailureOrExitEndsTheSkeletonNow() {
        assertTrue(StartupHandoff.endsNow(GameRunJournal.FAILED))
        assertTrue(StartupHandoff.endsNow(GameRunJournal.EXITED))
    }

    @Test
    fun aPresentedFrameAloneDoesNotEndTheSkeleton() {
        assertFalse(StartupHandoff.endsNow(GameRunJournal.FIRST_FRAME_PRESENTED))
    }

    @Test
    fun anIteratingEngineEndsTheSkeletonAfterAGraceInsteadOfImmediately() {
        assertFalse(StartupHandoff.endsNow(GameRunJournal.RUNNING))
        assertTrue(StartupHandoff.schedulesFallback(GameRunJournal.RUNNING))
    }

    @Test
    fun onlyOneRuleAppliesAtATime() {
        assertFalse(StartupHandoff.schedulesFallback(GameRunJournal.LOADING_SCREEN))
        assertFalse(StartupHandoff.endsNow(GameRunJournal.ENGINE_READY))
        assertFalse(StartupHandoff.schedulesFallback(GameRunJournal.ENGINE_READY))
        assertFalse(StartupHandoff.endsNow(null))
        assertFalse(StartupHandoff.schedulesFallback(null))
    }

    @Test
    fun theGraceIsPositive() {
        assertTrue(StartupHandoff.RUNNING_GRACE_MS > 0)
    }
}
