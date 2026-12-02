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
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.spacing

/** The backend values the launcher persists and passes to the engine. */
internal const val GRAPHICS_BACKEND_VULKAN = "vulkan"
internal const val GRAPHICS_BACKEND_GLES = "gles"

/**
 * The renderer this APK was built with, and that renderer's test.
 *
 * <p>The renderer is a build capability, not a launcher preference. A Vulkan APK carries no GLES
 * device and a GLES APK carries no Vulkan device, so the page shows only the compiled backend. It
 * never offers a renderer the native library cannot start. The test under it runs the same backend
 * for real: verdict, probe report and action.
 *
 * @param backend the compiled renderer, [GRAPHICS_BACKEND_VULKAN] or [GRAPHICS_BACKEND_GLES].
 * @param results the compiled backend's stored probe report, keyed by backend.
 * @param testing the backend whose test is running, or null.
 * @param onTest called with the backend whose test button was pressed.
 */
@Composable
internal fun GraphicsSection(
    backend: String,
    onBackendChange: (String) -> Unit,
    results: Map<String, String>,
    testing: String?,
    onTest: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
    ) {
        val gles = backend == GRAPHICS_BACKEND_GLES
        val label = stringResource(
            if (gles) R.string.graphics_backend_gles else R.string.graphics_backend_vulkan)
        Text(
            text = stringResource(R.string.graphics_backend_capability, label),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        BackendChoice(
            backend = backend,
            selected = true,
            onSelect = onBackendChange,
            label = label,
            testLabel = stringResource(
                if (gles) R.string.graphics_test_action_gles
                else R.string.graphics_test_action_vulkan),
            report = results[backend],
            testing = testing,
            onTest = onTest,
        )
        // The one compiled backend is the control; the notes below it are reference. The divider
        // and the smaller heading say which is which without adding another card.
        HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
        Text(
            text = stringResource(R.string.graphics_tests_title),
            style = MaterialTheme.typography.titleSmall,
            color = MaterialTheme.colorScheme.primary,
        )
        Text(
            text = stringResource(R.string.graphics_tests_body),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Text(
            text = stringResource(R.string.graphics_restart_note),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}

/** One backend: the radio row that selects it, then its test's verdict, report and action. */
@Composable
private fun BackendChoice(
    backend: String,
    selected: Boolean,
    onSelect: (String) -> Unit,
    label: String,
    testLabel: String,
    report: String?,
    testing: String?,
    onTest: (String) -> Unit,
) {
    Column(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .selectable(selected = selected, role = Role.RadioButton, onClick = { onSelect(backend) })
                .padding(vertical = MaterialTheme.spacing.small),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            RadioButton(selected = selected, onClick = null)
            Text(
                text = label,
                style = MaterialTheme.typography.bodyLarge,
                modifier = Modifier.padding(start = MaterialTheme.spacing.medium),
            )
        }
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(start = RADIO_COLUMN_WIDTH),
            verticalAlignment = Alignment.Top,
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
                Text(text = testLabel)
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

/** The radio button's own width plus the gap after it, so the status sits under the label. */
private val RADIO_COLUMN_WIDTH = 60.dp
