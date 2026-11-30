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
 * to a launcher that has nothing to show for it. [refresh] is the explicit way to ask again: it
 * always runs a new probe, waits for any probe already in flight, and discards a result that a later
 * request has superseded - see [GpuDetectionCoordinator], which owns those rules and is tested on
 * the host.
 *
 * <p>Nothing here can block the launcher: [peek] answers from the cache without suspending, and
 * [get] runs on [Dispatchers.IO]. A failure inside either probe is already an answer, not an
 * exception - [NativeVulkanProbe] returns the reason it could not ask, and [EglGpuProbe] returns
 * [GlesRenderer.UNAVAILABLE] - and [probe] is written so that even an unexpected throw becomes one.
 */
object GpuDetection {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    /** The EGL probe instance, kept so its own cache survives across screens. */
    private val egl = EglGpuProbe()

    /** Both APIs' answers, independent of which backend the player selected. */
    internal class Detected(
        val gles: GlesRenderer,
        val vulkan: VulkanDeviceInfo?,
        val outcome: VulkanProbeOutcome,
    ) {
        fun info(backend: String) = GpuInfo(backend, gles, vulkan, outcome)
    }

    private val coordinator = GpuDetectionCoordinator(
        scope = scope,
        probe = { probe() },
        onRefresh = { egl.clear() },
    )

    /** The cached answer for [backend], or null while nothing has been detected yet. */
    fun peek(backend: String): GpuInfo? = coordinator.peek()?.info(backend)

    /**
     * The answer for [backend], detecting it if this is the first call.
     *
     * @param refresh discard the cache and ask the drivers again.
     */
    suspend fun get(backend: String, refresh: Boolean = false): GpuInfo =
        coordinator.get(refresh).info(backend)

    /** Blocks; always called from [Dispatchers.IO] by the coordinator. Never throws. */
    private fun probe(): Detected {
        var outcome = VulkanProbeOutcome.probeError("the Vulkan probe did not run")
        var devices: List<VulkanDeviceInfo> = emptyList()
        try {
            val vulkan = NativeVulkanProbe.enumerate()
            outcome = vulkan.outcome
            devices = vulkan.devices
        } catch (t: Throwable) {
            // NativeVulkanProbe already turns its own failures into outcomes; this is the backstop
            // that keeps a throw from becoming a failed task no screen can retry.
            outcome = VulkanProbeOutcome.probeError(t.toString())
        }
        return Detected(egl.read(), VulkanDeviceInfo.best(devices), outcome)
    }
}
