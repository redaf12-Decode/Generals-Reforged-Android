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
import com.ports.zerohourreforged.DisplayResolution
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * The render size: one exclusive row per offered size, plus Automatic.
 *
 * <p>The rows come from [DisplayResolution.modes], which is the same table the launcher's
 * preferences and the native flags are built from, so the screen cannot offer a size the engine
 * will not accept. Automatic is drawn first because it is the default and the answer most devices
 * want; the rest run smallest to largest, which is the order the ladder is defined in.
 *
 * @param current the stored size: [DisplayResolution.AUTO] or a mode's key.
 * @param onResolutionChange called with the newly chosen value; the host persists it.
 */
@Composable
internal fun ResolutionSection(
    current: String,
    onResolutionChange: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.tight),
    ) {
        Text(
            text = stringResource(R.string.graphics_resolution_body),
            style = MaterialTheme.typography.bodyMedium,
            modifier = Modifier.padding(bottom = MaterialTheme.spacing.small),
        )
        ResolutionChoice(
            label = stringResource(R.string.graphics_resolution_auto),
            selected = DisplayResolution.isAuto(current),
            onSelect = { onResolutionChange(DisplayResolution.AUTO) },
        )
        DisplayResolution.modes().forEach { mode ->
            ResolutionChoice(
                label = stringResource(resolutionLabel(mode.id)),
                selected = DisplayResolution.normalise(current) == mode.key(),
                onSelect = { onResolutionChange(mode.key()) },
            )
        }
    }
}

/** The label for one offered size, by the mode's own id. */
@StringRes
internal fun resolutionLabel(id: String): Int = when (id) {
    "vga" -> R.string.graphics_resolution_vga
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

@Composable
private fun ResolutionChoice(label: String, selected: Boolean, onSelect: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .selectable(selected = selected, role = Role.RadioButton, onClick = onSelect)
            .padding(vertical = MaterialTheme.spacing.tight),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RadioButton(selected = selected, onClick = null)
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium,
            modifier = Modifier.padding(start = MaterialTheme.spacing.medium),
        )
    }
}
