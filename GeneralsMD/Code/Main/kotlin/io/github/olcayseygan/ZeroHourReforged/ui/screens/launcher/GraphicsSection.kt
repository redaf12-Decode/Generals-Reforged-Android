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

package io.github.olcayseygan.ZeroHourReforged.ui.screens.launcher

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.selection.selectable
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import io.github.olcayseygan.ZeroHourReforged.R
import io.github.olcayseygan.ZeroHourReforged.ui.theme.spacing

/** The backend values the launcher persists and passes to the engine. */
internal const val GRAPHICS_BACKEND_VULKAN = "vulkan"
internal const val GRAPHICS_BACKEND_GLES = "gles"

/**
 * The Graphics section: which backend the game renders with, and the two independent tests.
 *
 * <p>The choice is a pair of exclusive rows, not a switch, because neither backend is "on": both
 * are always built into the game and exactly one is used per launch. The tests are buttons that do
 * not touch the saved choice: running the GLES test while Vulkan is selected must not switch the
 * game to GLES, so each test forces its own backend inside the probe process only.
 *
 * <p>The result of a test is the probe's own report - the first line is the verdict and the rest is
 * what the backend said about itself - so a pass shows the real renderer strings, not a tick.
 *
 * @param backend the saved choice, [GRAPHICS_BACKEND_VULKAN] or [GRAPHICS_BACKEND_GLES].
 * @param results the last report of each backend, keyed by backend value; absent means not tested.
 * @param testing the backend whose test is running, or null.
 */
@Composable
internal fun GraphicsSection(
    backend: String,
    results: Map<String, String>,
    testing: String?,
    onBackendChange: (String) -> Unit,
    onTest: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
    ) {
        Text(
            text = stringResource(R.string.graphics_backend_body),
            style = MaterialTheme.typography.bodyMedium,
        )
        BackendChoice(
            label = stringResource(R.string.graphics_backend_vulkan),
            selected = backend == GRAPHICS_BACKEND_VULKAN,
            onSelect = { onBackendChange(GRAPHICS_BACKEND_VULKAN) },
        )
        BackendChoice(
            label = stringResource(R.string.graphics_backend_gles),
            selected = backend == GRAPHICS_BACKEND_GLES,
            onSelect = { onBackendChange(GRAPHICS_BACKEND_GLES) },
        )

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            OutlinedButton(
                onClick = { onTest(GRAPHICS_BACKEND_VULKAN) },
                enabled = testing == null,
                modifier = Modifier.weight(1f),
            ) {
                Text(stringResource(R.string.graphics_test_vulkan))
            }
            OutlinedButton(
                onClick = { onTest(GRAPHICS_BACKEND_GLES) },
                enabled = testing == null,
                modifier = Modifier.weight(1f),
            ) {
                Text(stringResource(R.string.graphics_test_gles))
            }
        }

        GraphicsResult(
            title = stringResource(R.string.graphics_backend_vulkan),
            report = results[GRAPHICS_BACKEND_VULKAN],
            testing = testing == GRAPHICS_BACKEND_VULKAN,
        )
        GraphicsResult(
            title = stringResource(R.string.graphics_backend_gles),
            report = results[GRAPHICS_BACKEND_GLES],
            testing = testing == GRAPHICS_BACKEND_GLES,
        )
    }
}

@Composable
private fun BackendChoice(label: String, selected: Boolean, onSelect: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .selectable(selected = selected, role = Role.RadioButton, onClick = onSelect)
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
}

/**
 * One backend's result: the verdict in the first line of the report, then the report's details.
 *
 * <p>Not tested, testing, passed, failed and unsupported are five different answers and are drawn
 * as five different words; a failure also keeps the stage and error the probe wrote, so the player
 * can report something specific.
 */
@Composable
private fun GraphicsResult(title: String, report: String?, testing: Boolean) {
    val text = report ?: ""
    val verdict: String
    val body: String
    when {
        testing -> {
            verdict = stringResource(R.string.graphics_test_testing)
            body = ""
        }
        text.isBlank() -> {
            verdict = stringResource(R.string.graphics_test_not_tested)
            body = ""
        }
        text.startsWith("PASS") -> {
            verdict = stringResource(R.string.graphics_test_passed)
            body = text.substringAfter('\n', "").trim()
        }
        text.startsWith("UNSUPPORTED") -> {
            verdict = stringResource(R.string.graphics_test_unsupported)
            body = text.substringAfter('\n', "").trim()
        }
        else -> {
            verdict = stringResource(R.string.graphics_test_failed)
            body = text.substringAfter('\n', "").trim()
        }
    }
    Column(modifier = Modifier.fillMaxWidth()) {
        Text(
            text = "$title: $verdict",
            style = MaterialTheme.typography.titleSmall,
        )
        if (body.isNotEmpty()) {
            Text(
                text = body,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = MaterialTheme.spacing.small),
            )
        }
    }
}
