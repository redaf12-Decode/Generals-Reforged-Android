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
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.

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
import com.ports.zerohourreforged.DisplayResolution
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * The render size: one dropdown holding Automatic and every offered size.
 *
 * <p>A dropdown rather than the radio list this used to be. The ladder has eighteen entries, and
 * eighteen exclusive rows pushed the backend selection off a phone screen and made the page read as
 * a settings dump; a closed field names the current size in one line and the full ladder is one tap
 * away. The field and the menu are Material's exposed dropdown, so the control behaves like the
 * rest of Android: a tap opens it, a tap on an entry chooses it, and Back closes it.
 *
 * <p>The entries come from [DisplayResolution.modes], which is the same table the launcher's
 * preferences and the native flags are built from, so the screen cannot offer a size the engine
 * will not accept. Automatic is drawn first because it is the default and the answer most devices
 * want; the rest run smallest to largest, which is the order the ladder is defined in.
 *
 * <p>The selection is not held here: [current] is the stored value, so reopening the page - or the
 * Activity being recreated - shows the saved size, and [onResolutionChange] is the only way the
 * choice changes.
 *
 * @param current the stored size: [DisplayResolution.AUTO] or a mode's key.
 * @param onResolutionChange called with the newly chosen value; the host persists it.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun ResolutionSection(
    current: String,
    onResolutionChange: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    val selected = DisplayResolution.normalise(current)
    var expanded by rememberSaveable { mutableStateOf(false) }

    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small),
    ) {
        Text(
            text = stringResource(R.string.graphics_resolution_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        ExposedDropdownMenuBox(
            expanded = expanded,
            onExpandedChange = { expanded = it },
            modifier = Modifier.fillMaxWidth(),
        ) {
            OutlinedTextField(
                value = stringResource(resolutionOptionLabel(selected)),
                onValueChange = {},
                readOnly = true,
                singleLine = false,
                label = { Text(stringResource(R.string.graphics_resolution_field)) },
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
                resolutionOptions().forEach { option ->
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
                                onResolutionChange(option.key)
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
internal data class ResolutionOption(
    val key: String,
    @StringRes val labelRes: Int,
)

/**
 * Every entry of the dropdown, in draw order: Automatic, then each mode smallest to largest.
 *
 * <p>Plain Kotlin so the host tests can assert the list the screen builds without composing it.
 */
internal fun resolutionOptions(): List<ResolutionOption> =
    buildList {
        add(ResolutionOption(DisplayResolution.AUTO, R.string.graphics_resolution_auto))
        DisplayResolution.modes().forEach { mode ->
            add(ResolutionOption(mode.key(), resolutionLabel(mode.id)))
        }
    }

/** The label of the entry a stored value selects; Automatic for an unknown value. */
@StringRes
internal fun resolutionOptionLabel(value: String): Int =
    resolutionOptions()
        .firstOrNull { it.key == DisplayResolution.normalise(value) }
        ?.labelRes
        ?: R.string.graphics_resolution_auto

/** The label for one offered size, by the mode's own id. */
@StringRes
internal fun resolutionLabel(id: String): Int = when (id) {
    "svga" -> R.string.graphics_resolution_svga
    "xga" -> R.string.graphics_resolution_xga
    "xga_plus" -> R.string.graphics_resolution_xga_plus
    "hd" -> R.string.graphics_resolution_hd
    "wxga" -> R.string.graphics_resolution_wxga
    "sxga_minus" -> R.string.graphics_resolution_sxga_minus
    "sxga" -> R.string.graphics_resolution_sxga
    "fwxga" -> R.string.graphics_resolution_fwxga
    "wxga_plus" -> R.string.graphics_resolution_wxga_plus
    "hd_plus" -> R.string.graphics_resolution_hd_plus
    "uxga" -> R.string.graphics_resolution_uxga
    "wsxga_plus" -> R.string.graphics_resolution_wsxga_plus
    "fhd" -> R.string.graphics_resolution_fhd
    "wuxga" -> R.string.graphics_resolution_wuxga
    "qhd" -> R.string.graphics_resolution_qhd
    "uhd" -> R.string.graphics_resolution_uhd
    else -> throw IllegalArgumentException("no label for the render size '$id'")
}
