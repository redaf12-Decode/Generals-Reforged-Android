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

package com.ports.zerohourreforged.ui.screens.compatibility

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.AndroidRequirements
import com.ports.zerohourreforged.CompatibilityEvaluator
import com.ports.zerohourreforged.DeviceCapabilities
import com.ports.zerohourreforged.GlesRenderer
import com.ports.zerohourreforged.GpuDetection
import com.ports.zerohourreforged.GpuInfo
import com.ports.zerohourreforged.GraphicsBackendValue
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.VulkanDeviceInfo
import com.ports.zerohourreforged.VulkanProbeOutcome
import com.ports.zerohourreforged.ui.components.ApplicationTopBar
import com.ports.zerohourreforged.ui.components.CheckRow
import com.ports.zerohourreforged.ui.components.CompatibilityCheckList
import com.ports.zerohourreforged.ui.components.CompatibilitySummaryCard
import com.ports.zerohourreforged.ui.components.InformationRow
import com.ports.zerohourreforged.ui.components.PresentationScaffold
import com.ports.zerohourreforged.ui.components.SecondaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.ui.theme.ZeroHourTheme
import com.ports.zerohourreforged.ui.theme.spacing

/** Matches the launcher: a reading column, so a tablet does not stretch a paragraph. */
private val CONTENT_MAX_WIDTH = 640.dp

/**
 * The System Requirements & Device Compatibility screen.
 *
 * <p>Three sections, in the order the question is asked: what this device is, what its graphics
 * driver says it can do, and whether the renderer the player selected will run. Each fact appears
 * once - the GPU is named in Graphics and nowhere else - so the screen reads as a report rather
 * than as a list of requirements to compare by hand.
 *
 * <p>The GPU name is the one fact the platform API cannot give, so it is read from the driver by
 * [GpuDetection] while this screen is open: the rows render immediately, the GPU fills in when the
 * probe answers, and "Detect again" is the only thing that repeats the probe. Nothing blocks the
 * frame, and a driver that never answers leaves a sentence saying so rather than an empty row.
 *
 * <p>The verdict and the checks are [CompatibilityEvaluator]'s, computed from the same [GpuInfo], so
 * this screen and the evaluator cannot disagree about what was verified.
 *
 * @param backend the graphics backend the player selected, which decides the graphics requirement.
 * @param onNavigateBack when non-null, the top bar shows a back arrow that calls this.
 */
@Composable
fun CompatibilityScreen(
    device: DeviceCapabilities,
    backend: String,
    modifier: Modifier = Modifier,
    onNavigateBack: (() -> Unit)? = null,
) {
    var gpu by remember(backend) { mutableStateOf(GpuDetection.peek(backend)) }
    var refreshToken by remember(backend) { mutableIntStateOf(0) }

    LaunchedEffect(backend, refreshToken) {
        gpu = GpuDetection.get(backend, refresh = refreshToken > 0)
    }

    CompatibilityContent(
        device = device,
        backend = backend,
        gpu = gpu,
        onRefresh = { refreshToken++ },
        modifier = modifier,
        onNavigateBack = onNavigateBack,
    )
}

/**
 * The screen without detection: everything it draws is an argument.
 *
 * <p>Split out so the layout can be composed in a host test with a GPU that was never detected - the
 * case a device without a driver report produces - and so a preview needs no driver.
 *
 * @param gpu the detected GPU, or null while detection is still running.
 */
@Composable
internal fun CompatibilityContent(
    device: DeviceCapabilities,
    backend: String,
    gpu: GpuInfo?,
    onRefresh: () -> Unit,
    modifier: Modifier = Modifier,
    onNavigateBack: (() -> Unit)? = null,
) {
    val resources = LocalContext.current.resources
    val report = remember(device, backend, gpu, resources.configuration.locales) {
        CompatibilityEvaluator.evaluate(device, resources, backend, gpu)
    }

    PresentationScaffold(
        contentMaxWidth = CONTENT_MAX_WIDTH,
        modifier = modifier,
        topBar = {
            ApplicationTopBar(
                title = stringResource(R.string.compat_title),
                onNavigateBack = onNavigateBack,
            )
        },
    ) {
        CompatibilitySummaryCard(
            tone = CompatibilityPresentation.resultTone(report.result),
            headline = verdictText(report.result),
            summary = stringResource(R.string.compat_result_summary),
        )

        SectionContainer(title = stringResource(R.string.compat_group_device)) {
            DeviceGroup(device)
        }

        SectionContainer(title = stringResource(R.string.compat_group_graphics)) {
            GraphicsGroup(gpu = gpu, onRefresh = onRefresh)
        }

        SectionContainer(title = stringResource(R.string.compat_group_checks)) {
            CompatibilityCheckList(rows = report.checks.map { it.toRow() })
        }

        Text(
            text = stringResource(R.string.compat_performance_note),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}

/**
 * One evaluator check as a row, using the evaluator's own strings.
 *
 * <p>Neither the name nor the detail is rewritten here: both come from
 * [CompatibilityEvaluator.Check], which is the only place that knows why a check came out as it did.
 * This only chooses the word for its state.
 */
@Composable
private fun CompatibilityEvaluator.Check.toRow(): CheckRow = CheckRow(
    tone = CompatibilityPresentation.checkTone(this),
    stateLabel = CompatibilityPresentation.checkEvidence(this).label(),
    title = name,
    detail = detail,
)

@Composable
private fun verdictText(result: CompatibilityEvaluator.Result): String = stringResource(
    when (result) {
        CompatibilityEvaluator.Result.COMPATIBLE -> R.string.compat_result_compatible
        CompatibilityEvaluator.Result.PARTIALLY_COMPATIBLE -> R.string.compat_result_partial
        CompatibilityEvaluator.Result.UNSUPPORTED -> R.string.compat_result_unsupported
        CompatibilityEvaluator.Result.UNABLE_TO_VERIFY -> R.string.compat_result_unable
    },
)

/**
 * What the platform reported about this device: four facts, each shown as the platform gave it.
 *
 * <p>A field the platform left empty reads "Not reported", never a guessed value: the difference
 * between "this app cannot know" and "this device did not say" is the subject of this screen.
 */
@Composable
private fun DeviceGroup(device: DeviceCapabilities) {
    Column(verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small)) {
        InformationRow(
            label = stringResource(R.string.compat_label_model),
            value = CompatibilityPresentation.orNull(device.model)
                ?: stringResource(R.string.compat_value_not_reported),
        )
        InformationRow(
            label = stringResource(R.string.compat_label_android_version),
            value = CompatibilityPresentation.orNull(device.androidRelease)
                ?: stringResource(R.string.compat_value_not_reported),
        )
        InformationRow(
            label = stringResource(R.string.compat_label_cpu_arch),
            value = device.supportedAbis?.takeIf { it.isNotEmpty() }?.let {
                CompatibilityPresentation.join(it)
            } ?: stringResource(R.string.compat_value_not_reported),
            stacked = true,
        )
        InformationRow(
            label = stringResource(R.string.compat_label_total_ram),
            value = if (CompatibilityPresentation.ramEvidence(device) ==
                CompatibilityPresentation.Evidence.VERIFIED
            ) {
                stringResource(
                    R.string.compat_value_gb,
                    CompatibilityPresentation.gb(device.totalRamBytes),
                )
            } else {
                stringResource(R.string.compat_value_not_reported)
            },
        )
    }
}

/**
 * The graphics driver's own account of the GPU: its name, who made it, and both APIs' versions.
 *
 * <p>The name is drawn larger than the rows below it because it is the answer to the question a
 * player brings to this screen - what GPU does this phone have - and because a driver name such as
 * "Adreno (TM) 740" is the only unambiguous identification Android offers. The line under it says
 * which API reported it, so a Vulkan name is never mistaken for a GLES one.
 *
 * <p>Nothing here is inferred from the phone's model. When the driver did not answer, the row says
 * so, and [onRefresh] is the way to ask again.
 */
@Composable
private fun GraphicsGroup(gpu: GpuInfo?, onRefresh: () -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small)) {
        Column(
            modifier = Modifier.fillMaxWidth(),
            verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.hairline),
        ) {
            Text(
                text = stringResource(R.string.compat_label_gpu),
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Text(
                text = gpuName(gpu),
                style = MaterialTheme.typography.titleLarge,
                fontWeight = FontWeight.SemiBold,
                color = MaterialTheme.colorScheme.onSurface,
            )
            gpuSource(gpu)?.let { source ->
                Text(
                    text = source,
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        InformationRow(
            label = stringResource(R.string.compat_label_gpu_vendor),
            value = gpu?.vendor() ?: stringResource(R.string.compat_value_not_reported),
        )
        InformationRow(
            label = stringResource(R.string.compat_label_gles),
            value = glesSummary(gpu),
        )
        InformationRow(
            label = stringResource(R.string.compat_label_vulkan),
            value = vulkanSummary(gpu),
            stacked = true,
        )
        InformationRow(
            label = stringResource(R.string.compat_label_vulkan_driver),
            value = gpu?.vulkanDriverVersion()
                ?: stringResource(R.string.compat_value_not_reported),
        )

        SecondaryActionButton(
            text = stringResource(R.string.compat_gpu_refresh),
            onClick = onRefresh,
        )
    }
}

@Composable
private fun gpuName(gpu: GpuInfo?): String {
    val name = gpu?.name()
    return when {
        gpu == null -> stringResource(R.string.compat_gpu_detecting)
        name != null -> name
        // "Not named" and "could not ask" are different statements, and only the first is about
        // the device: a probe that could not be loaded leaves this app without an answer.
        gpu.vulkanOutcome.couldNotVerify() -> stringResource(R.string.compat_gpu_unverified)
        else -> stringResource(R.string.compat_gpu_unavailable)
    }
}

@Composable
private fun gpuSource(gpu: GpuInfo?): String? = when (gpu?.source()) {
    GpuInfo.Source.VULKAN -> stringResource(R.string.compat_gpu_source_vulkan)
    GpuInfo.Source.OPENGL_ES -> stringResource(R.string.compat_gpu_source_gles)
    else -> null
}

@Composable
private fun glesSummary(gpu: GpuInfo?): String {
    val version = gpu?.glesVersion() ?: 0
    return if (version > 0) {
        stringResource(
            R.string.compat_value_gles_version,
            AndroidRequirements.formatGlesVersion(version),
        )
    } else {
        stringResource(R.string.compat_value_not_reported)
    }
}

/**
 * What Vulkan reports, with software rendering called out and every failure named as a failure.
 *
 * <p>A CPU implementation is named as one: "Vulkan 1.1" on SwiftShader would otherwise read as a
 * pass on a device that has no GPU driver at all, which is the misreading this screen exists to
 * prevent.
 *
 * <p>When there is no device the row says which of the two situations it is: the loader answered
 * that there is none, or the probe could not answer. Only the first is "not available"; the second
 * is "could not be checked", and the check list below names the reason.
 */
@Composable
private fun vulkanSummary(gpu: GpuInfo?): String {
    // Still detecting: nothing has been asked yet, which is not the same as "no Vulkan".
    if (gpu == null) {
        return stringResource(R.string.compat_value_not_reported)
    }
    val device: VulkanDeviceInfo = gpu.vulkan ?: return stringResource(
        when (gpu.vulkanOutcome.status) {
            VulkanProbeOutcome.Status.NO_DEVICE -> R.string.compat_value_vulkan_absent
            VulkanProbeOutcome.Status.LIBRARY_UNAVAILABLE ->
                R.string.compat_value_vulkan_probe_missing
            VulkanProbeOutcome.Status.INSTANCE_CREATE_FAILED ->
                R.string.compat_value_vulkan_instance_failed
            VulkanProbeOutcome.Status.ENUMERATION_FAILED ->
                R.string.compat_value_vulkan_enumeration_failed
            else -> R.string.compat_value_vulkan_unverified
        },
    )
    val version = if (device.apiVersion > 0) {
        AndroidRequirements.formatVulkanVersion(device.apiVersion)
    } else {
        null
    }
    return when {
        device.isSoftware() && version != null ->
            stringResource(R.string.compat_value_vulkan_software_version, version)
        device.isSoftware() -> stringResource(R.string.compat_value_vulkan_software)
        version != null -> stringResource(R.string.compat_value_vulkan_version, version)
        else -> stringResource(R.string.compat_value_not_reported)
    }
}

/** A device that reports everything, the case the layout is tuned for. */
private fun reportingDevice(): DeviceCapabilities = DeviceCapabilities().apply {
    model = "Pixel 8"
    androidRelease = "15"
    sdkInt = 35
    supportedAbis = arrayOf("arm64-v8a")
    totalRamBytes = 8L * 1024 * 1024 * 1024
    vulkanSupported = DeviceCapabilities.FieldState.PRESENT
    vulkanHardwareVersion = AndroidRequirements.packVulkanVersion(1, 3, 0)
    vulkanHardwareLevel = 1
}

/** The GPU a phone with a working driver reports, for the previews. */
private fun detectedGpu(backend: String): GpuInfo = GpuInfo(
    backend,
    GlesRenderer(
        "Adreno (TM) 740",
        "Qualcomm",
        "OpenGL ES 3.2 V@061.0 (GIT@b2c8d5f, I4f5b2c1e6b, 1701234567) (Date:01/01/24)",
        GlesRenderer.parseGlesVersion("OpenGL ES 3.2"),
    ),
    VulkanDeviceInfo(
        "Adreno (TM) 740",
        0x5143,
        0x07040001,
        VulkanDeviceInfo.DeviceType.INTEGRATED_GPU,
        AndroidRequirements.packVulkanVersion(1, 3, 0),
        0x00080100,
        "Qualcomm Proprietary",
        "Adreno 740",
        arrayOf("VK_KHR_swapchain", "VK_KHR_maintenance1"),
        emptyArray(),
        emptyArray(),
    ),
    true,
)

@Preview(name = "Compatible", showBackground = true)
@Composable
private fun CompatibilityScreenPreview() {
    ZeroHourTheme {
        CompatibilityContent(
            device = reportingDevice(),
            backend = GraphicsBackendValue.VULKAN,
            gpu = detectedGpu(GraphicsBackendValue.VULKAN),
            onRefresh = {},
        )
    }
}

/** The worst realistic case: a platform that answered nothing. */
@Preview(name = "Unable to verify", showBackground = true)
@Composable
private fun CompatibilityScreenUnverifiablePreview() {
    ZeroHourTheme {
        CompatibilityContent(
            device = DeviceCapabilities(),
            backend = GraphicsBackendValue.VULKAN,
            gpu = GpuInfo.UNAVAILABLE,
            onRefresh = {},
        )
    }
}

/** A 32-bit device on an old release: a hard failure. */
@Preview(name = "Unsupported", showBackground = true)
@Composable
private fun CompatibilityScreenUnsupportedPreview() {
    val device = reportingDevice().apply {
        supportedAbis = arrayOf("armeabi-v7a", "armeabi")
        sdkInt = 29
        androidRelease = "10"
    }
    ZeroHourTheme {
        CompatibilityContent(
            device = device,
            backend = GraphicsBackendValue.VULKAN,
            gpu = detectedGpu(GraphicsBackendValue.VULKAN),
            onRefresh = {},
        )
    }
}
