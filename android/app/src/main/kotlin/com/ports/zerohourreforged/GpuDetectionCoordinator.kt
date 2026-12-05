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
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.async
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/**
 * Runs a probe at most once per generation, and never twice at the same time.
 *
 * <p>Three rules, and each exists because breaking it produces a wrong answer rather than a slow one:
 *
 * <ul>
 *   <li><b>One probe at a time.</b> Two drivers initialised at once is undefined behaviour, and the
 *       Android Vulkan loader is not obliged to survive it, so a second request waits for the first
 *       to finish instead of racing it ([probeLock]).</li>
 *   <li><b>Callers share an in-flight probe.</b> A screen that opens while a probe is running awaits
 *       that one rather than starting another.</li>
 *   <li><b>A newer request wins.</b> Every request carries the generation it was started for, and a
 *       result is only published when its generation is still the current one, so a slow probe can
 *       never replace the answer of a "Detect again" that was pressed after it.</li>
 * </ul>
 *
 * <p>An explicit [get] with {@code refresh} always runs a new probe - it never returns the cached
 * answer - and it still waits for a probe already in flight, which is why pressing "Detect again"
 * twice does not start two drivers.  A probe that throws is not cached and leaves nothing behind, so
 * the next call retries instead of awaiting a task that has already failed.
 *
 * <p>Deliberately free of Android and Vulkan types: the ordering rules above are what is tested on
 * the host, with a probe that is a lambda.
 */
internal class GpuDetectionCoordinator<T : Any>(
    private val scope: CoroutineScope,
    private val onRefresh: () -> Unit = {},
    private val probe: suspend () -> T,
) {

    /** Guards [cached], [inFlight] and [generation]; never held across a suspension that probes. */
    private val stateLock = Mutex()

    /** Serialises the probes themselves, so only one driver is ever driven at a time. */
    private val probeLock = Mutex()

    @Volatile
    private var cached: T? = null

    @Volatile
    private var inFlight: Deferred<T>? = null

    @Volatile
    private var generation = 0

    /** The cached answer, or null when nothing has completed yet. Never suspends. */
    fun peek(): T? = cached

    /**
     * The answer, probing if there is none.
     *
     * @param refresh run a new probe even when an answer is cached, and discard any answer that
     *        belongs to an older request.
     */
    suspend fun get(refresh: Boolean = false): T {
        val job: Deferred<T>
        stateLock.withLock {
            if (refresh) {
                generation++
                onRefresh()
            } else {
                cached?.let { return it }
            }
            val running = inFlight
            if (running != null && !refresh) {
                job = running
            } else {
                val requested = generation
                job = scope.async { runProbe(requested) }
                inFlight = job
            }
        }
        try {
            return job.await()
        } finally {
            // A caller that was cancelled, or whose probe failed, must not leave a dead task behind
            // for the next caller to await; the next one probes again instead.  NonCancellable
            // because this is a cancelled coroutine's last chance to clear it.
            withContext(NonCancellable) {
                stateLock.withLock { if (inFlight === job) inFlight = null }
            }
        }
    }

    private suspend fun runProbe(requestedGeneration: Int): T = probeLock.withLock {
        val result = probe()
        stateLock.withLock {
            if (requestedGeneration == generation) {
                cached = result
            }
        }
        result
    }
}
