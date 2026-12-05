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

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

/**
 * Host tests for [GpuDetectionCoordinator]: the rules that decide how often the drivers are asked.
 *
 * <p>Every test drives the real coordinator with a probe that is a lambda, so what is asserted is the
 * production code path - one probe at a time, callers sharing an in-flight probe, "Detect again"
 * really asking again, and a slow answer never replacing a newer one - and not a re-implementation
 * of it.  The latches are what make the interleavings deterministic: a probe blocks until the test
 * releases it, so no assertion depends on a sleep being long enough.
 */
class GpuDetectionCoordinatorTest {

    private fun scope() = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    /** Callers that arrive while a probe is running wait for it instead of starting another. */
    @Test
    fun callersShareOneInFlightProbe() = runBlocking {
        val calls = AtomicInteger()
        val started = CountDownLatch(1)
        val release = CountDownLatch(1)
        val coordinator = GpuDetectionCoordinator<String>(scope()) {
            calls.incrementAndGet()
            started.countDown()
            release.await(5, TimeUnit.SECONDS)
            "detected"
        }

        val callers = (1..5).map { async(Dispatchers.Default) { coordinator.get() } }
        assertTrue("the probe never started", started.await(5, TimeUnit.SECONDS))
        release.countDown()

        assertEquals(List(5) { "detected" }, callers.awaitAll())
        assertEquals("five callers started more than one probe", 1, calls.get())
    }

    /** Two drivers are never initialised at once, even when every caller asks for a fresh probe. */
    @Test
    fun probesNeverRunAtTheSameTime() = runBlocking {
        val running = AtomicInteger()
        val peak = AtomicInteger()
        val calls = AtomicInteger()
        val coordinator = GpuDetectionCoordinator<Int>(scope()) {
            val now = running.incrementAndGet()
            peak.accumulateAndGet(now) { a, b -> maxOf(a, b) }
            Thread.sleep(20)
            running.decrementAndGet()
            calls.incrementAndGet()
        }

        val results = (1..4)
            .map { async(Dispatchers.Default) { coordinator.get(refresh = true) } }
            .awaitAll()

        assertEquals("two probes overlapped", 1, peak.get())
        assertEquals("each refresh must run its own probe", 4, calls.get())
        assertEquals("each refresh must return its own answer", 4, results.distinct().size)
    }

    /**
     * The whole point of the button: it asks again. A cached answer is returned to plain [get]
     * calls, and a refresh ignores it, clears the other probe's cache and publishes the new answer.
     */
    @Test
    fun refreshRunsANewProbeAndPublishesIt() = runBlocking {
        val calls = AtomicInteger()
        val clears = AtomicInteger()
        val coordinator = GpuDetectionCoordinator<Int>(
            scope = scope(),
            probe = { calls.incrementAndGet() },
            onRefresh = { clears.incrementAndGet() },
        )

        assertNull("nothing has been detected yet", coordinator.peek())
        assertEquals(1, coordinator.get())
        assertEquals(1, coordinator.get())
        assertEquals("the cached answer must not re-run the probe", 1, calls.get())

        assertEquals(2, coordinator.get(refresh = true))
        assertEquals(2, calls.get())
        assertEquals("a refresh must clear the other probe's cache", 1, clears.get())
        assertEquals(2, coordinator.peek())
    }

    /**
     * A probe that was already running when "Detect again" was pressed must not publish: its answer
     * belongs to the request that has been superseded, and showing it would undo the refresh.
     */
    @Test
    fun aSlowProbeCannotReplaceANewerAnswer() = runBlocking {
        val calls = AtomicInteger()
        val started = CountDownLatch(1)
        val release = CountDownLatch(1)
        val refreshed = CountDownLatch(1)
        val coordinator = GpuDetectionCoordinator<Int>(
            scope = scope(),
            probe = {
                val call = calls.incrementAndGet()
                if (call == 1) {
                    started.countDown()
                    release.await(5, TimeUnit.SECONDS)
                }
                call
            },
            onRefresh = { refreshed.countDown() },
        )

        val slow = async(Dispatchers.Default) { coordinator.get() }
        assertTrue("the probe never started", started.await(5, TimeUnit.SECONDS))
        val again = async(Dispatchers.Default) { coordinator.get(refresh = true) }
        // The refresh has bumped the generation by now, which is what makes the slow answer stale.
        assertTrue("the refresh never arrived", refreshed.await(5, TimeUnit.SECONDS))
        release.countDown()

        assertEquals("the first caller still gets its own answer", 1, slow.await())
        assertEquals("the refresh must run a second probe", 2, again.await())
        assertEquals("the stale answer must not be cached", 2, coordinator.peek())
        assertEquals(2, calls.get())
    }

    /**
     * A probe that fails is not an answer: nothing is cached, the failure reaches the caller that
     * was waiting, and the next call probes again instead of awaiting the failed task.
     */
    @Test
    fun aFailedProbeIsNotCachedAndIsRetried() = runBlocking {
        val calls = AtomicInteger()
        val coordinator = GpuDetectionCoordinator<Int>(scope()) {
            if (calls.incrementAndGet() == 1) {
                throw IllegalStateException("boom")
            }
            7
        }

        try {
            coordinator.get()
            fail("the probe failure was swallowed")
        } catch (expected: IllegalStateException) {
            assertEquals("boom", expected.message)
        }
        assertNull("a failure must not be cached", coordinator.peek())

        assertEquals(7, coordinator.get())
        assertEquals(7, coordinator.peek())
        assertEquals("the retry must run a new probe", 2, calls.get())
    }

    /**
     * A caller that goes away (the screen is closed) must not leave a task behind that the next
     * caller waits on: a cancelled caller whose probe then failed must not poison the retry.
     */
    @Test
    fun aCancelledCallerDoesNotBlockTheNextOne() = runBlocking {
        val calls = AtomicInteger()
        val started = CountDownLatch(1)
        val release = CountDownLatch(1)
        val coordinator = GpuDetectionCoordinator<Int>(scope()) {
            val call = calls.incrementAndGet()
            if (call == 1) {
                started.countDown()
                release.await(5, TimeUnit.SECONDS)
                throw IllegalStateException("the abandoned probe failed")
            }
            7
        }

        val abandoned = async(Dispatchers.Default) { coordinator.get() }
        assertTrue("the probe never started", started.await(5, TimeUnit.SECONDS))
        abandoned.cancel()
        // The cancelled caller has run its cleanup by the time it is complete.
        abandoned.join()
        release.countDown()

        // The abandoned task has failed by now; the next caller must probe again, not await it.
        assertEquals(7, withTimeout(5_000) { coordinator.get() })
        assertEquals("the retry must run a new probe", 2, calls.get())
        assertEquals(7, coordinator.peek())
    }
}
