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
 * The Graphics section: which backend the game renders with.
 *
 * <p>The choice is a pair of exclusive rows, not a switch, because neither backend is "on": both
 * are always built into the game and exactly one is used per launch.
 *
 * <p>The section deliberately offers no per-backend test. The tests themselves are kept and still
 * work end to end - the launcher holds their reports, `SetupActivity.onTestGraphics` starts
 * `GraphicsProbeActivity`, and the native probe runs the chosen device - they are simply not drawn
 * here. Nothing that reaches a device was removed: the compatibility screen's native checks and
 * the probe's own report are what a failing device is diagnosed with.
 *
 * @param backend the saved choice, [GRAPHICS_BACKEND_VULKAN] or [GRAPHICS_BACKEND_GLES].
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
