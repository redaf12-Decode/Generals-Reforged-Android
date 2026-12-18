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

package com.ports.zerohourreforged.ui.screens.launcher

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.selection.selectable
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.spacing

/** The backend values the launcher persists and passes to the engine. */
internal const val GRAPHICS_BACKEND_VULKAN = "vulkan"
internal const val GRAPHICS_BACKEND_GLES = "gles"

/**
 * The renderer this APK was built with.
 *
 * <p>The renderer is a build capability, not a launcher preference. A Vulkan APK carries no GLES
 * device and a GLES APK carries no Vulkan device, so the page shows only the compiled backend. It
 * never offers a renderer the native library cannot start. The test that exercises it lives in its
 * own section below the render resolution.
 *
 * @param backend the compiled renderer, [GRAPHICS_BACKEND_VULKAN] or [GRAPHICS_BACKEND_GLES].
 */
@Composable
internal fun GraphicsSection(
    backend: String,
    onBackendChange: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
    ) {
        val label = stringResource(
            if (backend == GRAPHICS_BACKEND_GLES) R.string.graphics_backend_gles
            else R.string.graphics_backend_vulkan)
        Text(
            text = stringResource(R.string.graphics_backend_capability, label),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .selectable(selected = true, role = Role.RadioButton, onClick = { onBackendChange(backend) })
                .padding(vertical = MaterialTheme.spacing.small),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            RadioButton(selected = true, onClick = null)
            Text(
                text = label,
                style = MaterialTheme.typography.bodyLarge,
                modifier = Modifier.padding(start = MaterialTheme.spacing.medium),
            )
        }
        Text(
            text = stringResource(R.string.graphics_restart_note),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}

/**
 * The compiled renderer's test: what it does, its last verdict and report, and the action.
 *
 * <p>Below the render resolution so the size a player came to change is not pushed down by
 * diagnostics.
 *
 * @param backend the compiled renderer whose test this is.
 * @param results the compiled backend's stored probe report, keyed by backend.
 * @param testing the backend whose test is running, or null.
 * @param onTest called with the backend whose test button was pressed.
 */
@Composable
internal fun GraphicsTestsSection(
    backend: String,
    results: Map<String, String>,
    testing: String?,
    onTest: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    val report = results[backend]
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
    ) {
        Text(
            text = stringResource(R.string.graphics_tests_body),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = verdictText(backend, report, testing),
                    style = MaterialTheme.typography.bodyMedium,
                    color = verdictColour(backend, report, testing),
                )
                val detail = graphicsTestDetail(report)
                if (detail != null && testing != backend) {
                    Text(
                        text = detail,
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
            TextButton(onClick = { onTest(backend) }, enabled = testing == null) {
                Text(
                    text = stringResource(
                        if (backend == GRAPHICS_BACKEND_GLES) R.string.graphics_test_action_gles
                        else R.string.graphics_test_action_vulkan),
                )
            }
        }
    }
}

/** "Not tested yet", "Testing…", "Passed", "Failed" or "Not supported on this device". */
@Composable
private fun verdictText(backend: String, report: String?, testing: String?): String {
    if (testing == backend) {
        return stringResource(R.string.graphics_test_testing)
    }
    return when (graphicsTestVerdict(report)) {
        GraphicsTestVerdict.NOT_TESTED -> stringResource(R.string.graphics_test_not_tested)
        GraphicsTestVerdict.TESTING -> stringResource(R.string.graphics_test_testing)
        GraphicsTestVerdict.PASSED -> stringResource(R.string.graphics_test_passed)
        GraphicsTestVerdict.FAILED -> stringResource(R.string.graphics_test_failed)
        GraphicsTestVerdict.UNSUPPORTED -> stringResource(R.string.graphics_test_unsupported)
    }
}

/** A failure is the error colour, a pass the accent, and everything else the quiet text colour. */
@Composable
private fun verdictColour(backend: String, report: String?, testing: String?): androidx.compose.ui.graphics.Color {
    if (testing == backend) {
        return MaterialTheme.colorScheme.onSurfaceVariant
    }
    return when (graphicsTestVerdict(report)) {
        GraphicsTestVerdict.PASSED -> MaterialTheme.colorScheme.primary
        GraphicsTestVerdict.FAILED, GraphicsTestVerdict.UNSUPPORTED -> MaterialTheme.colorScheme.error
        GraphicsTestVerdict.NOT_TESTED, GraphicsTestVerdict.TESTING -> MaterialTheme.colorScheme.onSurfaceVariant
    }
}
