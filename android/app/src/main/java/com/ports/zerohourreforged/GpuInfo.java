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

package com.ports.zerohourreforged;

/**
 * The GPU this device reports, from both graphics APIs, and which of them is allowed to name it.
 *
 * <p>Two sources, deliberately kept apart: the OpenGL ES driver's {@code GL_RENDERER} string, and the
 * Vulkan loader's {@code VkPhysicalDeviceProperties}.  They describe the same silicon, so the screen
 * shows one name - the one belonging to the backend the player selected - and keeps the other only
 * as a fallback for when that backend could not answer.
 *
 * <p>Nothing here is inferred from {@code Build.MODEL}, a manufacturer or a SoC family.  A value that
 * was not reported stays null, and {@link #state} says whether anything was detected at all, so the
 * screen can say "unavailable" instead of inventing a name.
 */
public final class GpuInfo {

    /** Whether any GPU could be identified at all. */
    public enum State {
        /** At least one API answered with a renderer or device name. */
        DETECTED,
        /** Neither API answered: the device did not expose a name this app can read. */
        UNAVAILABLE
    }

    /** Which API named the GPU in {@link #name()}. */
    public enum Source {
        VULKAN,
        OPENGL_ES,
        NONE
    }

    /** {@link GpuInfo} for a device that answered nothing. */
    public static final GpuInfo UNAVAILABLE =
            new GpuInfo(GraphicsBackendValue.VULKAN, GlesRenderer.UNAVAILABLE, null, false);

    /** The backend the player has selected, so the name shown matches the renderer that will run. */
    public final String backend;
    /** What the OpenGL ES driver said; {@link GlesRenderer#UNAVAILABLE} when it could not be asked. */
    public final GlesRenderer gles;
    /** The Vulkan physical device, or null when none was enumerated. */
    public final VulkanDeviceInfo vulkan;
    /**
     * Whether the Vulkan probe actually ran.  False means the probe could not be loaded or threw -
     * a different statement from "the device has no Vulkan", which is {@code vulkan == null} with
     * this true.
     */
    public final boolean vulkanProbed;
    /**
     * Why the probe ended as it did, including the failures {@link #vulkanProbed} cannot express:
     * a missing library, a refused instance and a failed enumeration all leave no device, and none
     * of them says anything about the device.
     */
    public final VulkanProbeOutcome vulkanOutcome;

    public GpuInfo(String backend, GlesRenderer gles, VulkanDeviceInfo vulkan, boolean vulkanProbed) {
        this(backend, gles, vulkan, vulkanProbed
                ? (vulkan != null ? VulkanProbeOutcome.devicesFound() : VulkanProbeOutcome.noDevice())
                : VulkanProbeOutcome.notRun());
    }

    public GpuInfo(String backend, GlesRenderer gles, VulkanDeviceInfo vulkan,
            VulkanProbeOutcome vulkanOutcome) {
        this.backend = GraphicsBackendValue.normalise(backend);
        this.gles = gles == null ? GlesRenderer.UNAVAILABLE : gles;
        this.vulkan = vulkan;
        this.vulkanOutcome = vulkanOutcome == null ? VulkanProbeOutcome.notRun() : vulkanOutcome;
        this.vulkanProbed = this.vulkanOutcome.ran();
    }

    public State state() {
        return name() == null ? State.UNAVAILABLE : State.DETECTED;
    }

    /**
     * The API whose answer names the GPU: the selected backend's when it spoke, the other one when
     * it did not, and none when neither did.
     *
     * <p>One decision, shared by {@link #name()} and {@link #source()}, so the caption under the
     * name can never disagree with the name. It follows the selection rather than the API's
     * prestige: a player on GLES is told what their GLES driver calls the GPU even when the Vulkan
     * driver reports the same string.
     */
    private Source namingSource() {
        final boolean vulkanFirst = GraphicsBackendValue.isVulkan(backend);
        final boolean vulkanNamed = vulkan != null && vulkan.deviceName != null;
        final boolean glesNamed = gles.renderer != null;
        if (vulkanFirst) {
            if (vulkanNamed) {
                return Source.VULKAN;
            }
            return glesNamed ? Source.OPENGL_ES : Source.NONE;
        }
        if (glesNamed) {
            return Source.OPENGL_ES;
        }
        return vulkanNamed ? Source.VULKAN : Source.NONE;
    }

    /** The GPU's name, from the API {@link #namingSource()} chose; null when neither named one. */
    public String name() {
        switch (namingSource()) {
            case VULKAN:
                return vulkan == null ? null : vulkan.deviceName;
            case OPENGL_ES:
                return gles.renderer;
            default:
                return null;
        }
    }

    /** Which API {@link #name()} came from. */
    public Source source() {
        return namingSource();
    }

    /**
     * The manufacturer, when a source actually named one: the Vulkan {@code vendorID}'s vendor, or
     * the GLES {@code GL_VENDOR} string.  Never derived from the GPU name.
     */
    public String vendor() {
        if (source() == Source.VULKAN && vulkan != null) {
            String vendor = vulkan.vendorName();
            return vendor != null ? vendor : gles.vendor;
        }
        if (gles.vendor != null) {
            return gles.vendor;
        }
        return vulkan == null ? null : vulkan.vendorName();
    }

    /** Whether the GPU behind the selected backend is a CPU implementation rather than hardware. */
    public boolean isSoftware() {
        return source() == Source.VULKAN && vulkan != null && vulkan.isSoftware();
    }

    /**
     * The OpenGL ES version, preferring the driver's own {@code GL_VERSION} over the version the
     * package manager claims: the driver is the one that has to run the shaders.
     */
    public int glesVersion() {
        return gles.glesVersion != 0 ? gles.glesVersion : 0;
    }

    /** The Vulkan API version the physical device reports, or 0. */
    public int vulkanApiVersion() {
        return vulkan == null ? 0 : vulkan.apiVersion;
    }

    /** The Vulkan driver version in readable form, or null. */
    public String vulkanDriverVersion() {
        return vulkan == null ? null : vulkan.formattedDriverVersion();
    }
}
