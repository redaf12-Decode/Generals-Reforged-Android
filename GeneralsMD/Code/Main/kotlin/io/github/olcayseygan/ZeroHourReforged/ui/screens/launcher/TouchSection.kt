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
import androidx.compose.foundation.selection.toggleable
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import io.github.olcayseygan.ZeroHourReforged.R
import io.github.olcayseygan.ZeroHourReforged.ui.theme.spacing

/**
 * The touch controls' two switches and the two actions that belong with them.
 *
 * <p>The switches are separate on purpose: the shortcut buttons and the floating toolbox are two
 * independent layers, and turning the toolbox off must not take the buttons with it. Both are
 * single on/off preferences, so each is a [Switch] on a toggleable row with its own explanation,
 * which is the same shape the appearance section uses.
 *
 * <p>The editor is a button rather than a third switch because it is not a preference: it opens the
 * full-screen page where the layout is built. Reset is a button too, and it asks for confirmation
 * at the screen level, so an accidental tap on this row cannot throw a layout away.
 *
 * @param debugEnabled the diagnostics overlay's current state, read from the marker file in the
 *   game folder rather than from a preference, so the switch cannot disagree with the engine.
 * @param debugAvailable false when no game folder is remembered, in which case the marker cannot be
 *   written and the row says so instead of pretending to work.
 * @param onResetLayout opens the confirmation; the reset itself happens after it is accepted.
 */
@Composable
internal fun TouchSection(
    buttonsEnabled: Boolean,
    toolboxEnabled: Boolean,
    onButtonsChange: (Boolean) -> Unit,
    onToolboxChange: (Boolean) -> Unit,
    onOpenEditor: () -> Unit,
    onResetLayout: () -> Unit,
    debugEnabled: Boolean,
    debugAvailable: Boolean,
    onDebugChange: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
    ) {
        TouchToggle(
            title = stringResource(R.string.touch_layer_switch_title),
            body = stringResource(R.string.touch_layer_switch_body),
            checked = buttonsEnabled,
            onCheckedChange = onButtonsChange,
        )
        TouchToggle(
            title = stringResource(R.string.touch_toolbox_switch_title),
            body = stringResource(R.string.touch_toolbox_switch_body),
            checked = toolboxEnabled,
            onCheckedChange = onToolboxChange,
        )
        TouchToggle(
            title = stringResource(R.string.touch_debug_switch_title),
            body = if (debugAvailable) {
                stringResource(R.string.touch_debug_switch_body)
            } else {
                stringResource(R.string.touch_debug_no_folder)
            },
            checked = debugEnabled,
            enabled = debugAvailable,
            onCheckedChange = onDebugChange,
        )

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            OutlinedButton(onClick = onOpenEditor, modifier = Modifier.weight(1f)) {
                Text(stringResource(R.string.touch_open_editor))
            }
            OutlinedButton(onClick = onResetLayout, modifier = Modifier.weight(1f)) {
                Text(stringResource(R.string.touch_reset_layout))
            }
        }
    }
}

/** One labelled switch: the whole row toggles it, so the target is the row and not the thumb. */
@Composable
private fun TouchToggle(
    title: String,
    body: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    enabled: Boolean = true,
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .toggleable(
                value = checked,
                enabled = enabled,
                role = Role.Switch,
                onValueChange = onCheckedChange,
            )
            .padding(vertical = MaterialTheme.spacing.small),
        horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(text = title, style = MaterialTheme.typography.bodyLarge)
            Text(
                text = body,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        Switch(checked = checked, onCheckedChange = null, enabled = enabled)
    }
}
