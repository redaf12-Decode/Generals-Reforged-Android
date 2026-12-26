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

import androidx.annotation.StringRes
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExposedDropdownMenuBox
import androidx.compose.material3.ExposedDropdownMenuDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.MenuAnchorType
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import com.ports.zerohourreforged.DisplayScaling
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * How the picture fills the screen: black bars beside it, or stretched over all of it.
 *
 * <p>A dropdown for the same reason the render size is one - one field names the current choice in
 * a line - and the entries come from [DisplayScaling], which is the table the launcher's preference
 * and the engine's {@code FullscreenScaling} line are both built from.
 *
 * <p>The selection is not held here: [current] is the stored value, so reopening the page shows the
 * saved choice, and [onScalingChange] is the only way it changes.
 *
 * @param current the stored choice: [DisplayScaling.BARS] or [DisplayScaling.STRETCH].
 * @param onScalingChange called with the newly chosen value; the host persists it.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun ScalingSection(
    current: String,
    onScalingChange: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    val selected = DisplayScaling.normalise(current)
    var expanded by rememberSaveable { mutableStateOf(false) }

    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small),
    ) {
        Text(
            text = stringResource(R.string.graphics_scaling_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        ExposedDropdownMenuBox(
            expanded = expanded,
            onExpandedChange = { expanded = it },
            modifier = Modifier.fillMaxWidth(),
        ) {
            OutlinedTextField(
                value = stringResource(scalingOptionLabel(selected)),
                onValueChange = {},
                readOnly = true,
                singleLine = false,
                label = { Text(stringResource(R.string.graphics_scaling_field)) },
                trailingIcon = { ExposedDropdownMenuDefaults.TrailingIcon(expanded = expanded) },
                colors = ExposedDropdownMenuDefaults.outlinedTextFieldColors(),
                shape = MaterialTheme.shapes.medium,
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = MaterialTheme.spacing.touchTarget)
                    // The whole field opens the menu, not only the trailing arrow.
                    .menuAnchor(MenuAnchorType.PrimaryNotEditable),
            )
            ExposedDropdownMenu(
                expanded = expanded,
                onDismissRequest = { expanded = false },
                modifier = Modifier.exposedDropdownSize(),
            ) {
                scalingOptions().forEach { option ->
                    DropdownMenuItem(
                        text = {
                            Text(
                                text = stringResource(option.labelRes),
                                style = MaterialTheme.typography.bodyMedium,
                            )
                        },
                        onClick = {
                            expanded = false
                            if (option.key != selected) {
                                onScalingChange(option.key)
                            }
                        },
                        contentPadding = ExposedDropdownMenuDefaults.ItemContentPadding,
                    )
                }
            }
        }
    }
}

/** One entry of the dropdown: the value that is stored and the label that is drawn. */
internal data class ScalingOption(
    val key: String,
    @StringRes val labelRes: Int,
)

/**
 * Every entry of the dropdown, in draw order: the default first.  Plain Kotlin so the host tests can
 * assert the list the screen builds without composing it.
 */
internal fun scalingOptions(): List<ScalingOption> = listOf(
    ScalingOption(DisplayScaling.BARS, R.string.graphics_scaling_bars),
    ScalingOption(DisplayScaling.STRETCH, R.string.graphics_scaling_stretch),
)

/** The label of the entry a stored value selects; the default for an unknown value. */
@StringRes
internal fun scalingOptionLabel(value: String): Int =
    scalingOptions()
        .firstOrNull { it.key == DisplayScaling.normalise(value) }
        ?.labelRes
        ?: R.string.graphics_scaling_bars
