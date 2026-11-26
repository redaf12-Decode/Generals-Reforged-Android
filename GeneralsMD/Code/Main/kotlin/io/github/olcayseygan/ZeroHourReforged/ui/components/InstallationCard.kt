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

package io.github.olcayseygan.ZeroHourReforged.ui.components

import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import io.github.olcayseygan.ZeroHourReforged.R

/**
 * The game folder: what was picked, where the engine reads from, and the actions that change it.
 *
 * <p>One card rather than an information card and a separate button group, because the three are
 * one subject: the folder the player chose, the path it became, and the ways to replace or forget
 * it. The card sits directly under the launch action, which is where a player who cannot start the
 * game looks first.
 *
 * <p>Both values are the backend's, passed straight through - the folder name is the display name
 * the SAF provider returned, the path is [io.github.olcayseygan.ZeroHourReforged.GameFolderStore]'s
 * engine root. Nothing is summarised or rounded: a player diagnosing a wrong folder needs the name
 * they chose, and a player reporting a bug needs the path the game really uses.
 *
 * <p>When [folderName] is null nothing has been picked, so the card says so in words rather than
 * showing empty rows. The data path is only shown when it exists, because before the first copy
 * there is no staged path to name - and inventing a placeholder would suggest the game already has
 * somewhere to read from.
 *
 * <p>What the folder has to contain is explained behind the heading's "?" instead of under the
 * buttons: the card stays a handful of short rows, and the paragraph is one tap away when needed.
 *
 * @param folderName the picked folder's display name, or null/blank when none is remembered.
 * @param enginePath the real path the engine reads, or null before a copy has validated.
 * @param onSelectFolder opens the system folder picker.
 * @param onClearFolder asks to forget the remembered folder; null when there is nothing to forget.
 * @param onSelectGeneralsFolder opens the picker for a separate base-game installation; null when
 *   that would not change the verdict.
 * @param enabled false while the data is being copied, when none of the three would be safe.
 */
@Composable
internal fun InstallationCard(
    folderName: String?,
    enginePath: String?,
    onSelectFolder: () -> Unit,
    modifier: Modifier = Modifier,
    onClearFolder: (() -> Unit)? = null,
    onSelectGeneralsFolder: (() -> Unit)? = null,
    enabled: Boolean = true,
) {
    SectionContainer(
        title = stringResource(R.string.setup_install_title),
        modifier = modifier,
        help = HelpTopic(
            title = R.string.help_game_folder_title,
            body = R.string.setup_explanation,
        ),
    ) {
        if (folderName.isNullOrBlank()) {
            Text(
                text = stringResource(R.string.setup_value_no_folder),
                style = MaterialTheme.typography.bodyLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        } else {
            InformationRow(
                label = stringResource(R.string.setup_label_folder),
                value = folderName,
            )
            if (enginePath != null) {
                InformationRow(
                    label = stringResource(R.string.setup_label_data_path),
                    value = enginePath,
                    stacked = true,
                )
            }
        }

        HorizontalDivider(color = MaterialTheme.colorScheme.outline)

        SecondaryActionButton(
            text = stringResource(R.string.setup_select_folder),
            onClick = onSelectFolder,
            enabled = enabled,
        )
        if (onSelectGeneralsFolder != null) {
            SecondaryActionButton(
                text = stringResource(R.string.setup_select_generals_folder),
                onClick = onSelectGeneralsFolder,
                enabled = enabled,
            )
        }
        if (onClearFolder != null) {
            SecondaryActionButton(
                text = stringResource(R.string.setup_clear_folder),
                onClick = onClearFolder,
                enabled = enabled,
            )
        }
    }
}
