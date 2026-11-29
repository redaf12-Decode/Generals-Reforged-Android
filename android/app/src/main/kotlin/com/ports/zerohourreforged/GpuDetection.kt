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
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/**
 * The launcher's one GPU identification, run once and shared.
 *
 * <p>Detection costs a driver initialisation - an EGL context for the OpenGL ES name, a Vulkan
 * instance for the physical-device name - so it happens off the UI thread, at most once per process,
 * and never twice at the same time. A screen that opens while a detection is running waits for that
 * one instead of starting a second.
 *
 * <p>The result is cached whether it succeeded or not. A device that refuses both queries will
 * refuse them again a second later, and re-asking on every screen entry would only add driver work
 * to a launcher that has nothing to show for it. [refresh] is the explicit way to ask again, and it
 * is the only path that repeats the probe.
 *
 * <p>Nothing here can block the launcher: [peek] answers from the cache without suspending, and
 * [get] runs on [Dispatchers.IO]. A failure inside either probe is already an "unavailable" answer,
 * not an exception - see [EglGpuProbe] and [NativeVulkanProbe].
 */
object GpuDetection {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val lock = Mutex()

    /** The EGL probe instance, kept so its own cache survives across screens. */
    private val egl = EglGpuProbe()

    @Volatile
    private var detected: Detected? = null

    @Volatile
    private var inFlight: Deferred<Detected>? = null

    /** Both APIs' answers, independent of which backend the player selected. */
    private class Detected(
        val gles: GlesRenderer,
        val vulkan: VulkanDeviceInfo?,
        val vulkanProbed: Boolean,
    ) {
        fun info(backend: String) = GpuInfo(backend, gles, vulkan, vulkanProbed)
    }

    /** The cached answer for [backend], or null while nothing has been detected yet. */
    fun peek(backend: String): GpuInfo? = detected?.info(backend)

    /**
     * The answer for [backend], detecting it if this is the first call.
     *
     * @param refresh discard the cache and ask the drivers again.
     */
    suspend fun get(context: Context, backend: String, refresh: Boolean = false): GpuInfo {
        val job = lock.withLock {
            if (refresh) {
                detected = null
                egl.clear()
            }
            detected?.let { return it.info(backend) }
            inFlight ?: scope.async {
                val result = probe()
                detected = result
                result
            }.also { inFlight = it }
        }
        val result = job.await()
        lock.withLock { if (inFlight === job) inFlight = null }
        return result.info(backend)
    }

    /** Blocks; always called from [Dispatchers.IO]. */
    private fun probe(): Detected {
        val vulkan = NativeVulkanProbe.enumerate()
        return Detected(egl.read(), vulkan.best(), vulkan.probed)
    }
}
