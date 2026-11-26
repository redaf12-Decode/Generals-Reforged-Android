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

import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.heightIn
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import io.github.olcayseygan.ZeroHourReforged.R
import io.github.olcayseygan.ZeroHourReforged.ui.components.DeterminateProgress
import io.github.olcayseygan.ZeroHourReforged.ui.components.HelpTopic
import io.github.olcayseygan.ZeroHourReforged.ui.components.IndeterminateProgress
import io.github.olcayseygan.ZeroHourReforged.ui.components.InstallationCard
import io.github.olcayseygan.ZeroHourReforged.ui.components.PrimaryActionButton
import io.github.olcayseygan.ZeroHourReforged.ui.components.SectionContainer
import io.github.olcayseygan.ZeroHourReforged.ui.components.StatusCard
import io.github.olcayseygan.ZeroHourReforged.ui.components.StatusTone

/**
 * The launcher's Home page: start the game, then the folder it starts from.
 *
 * <p>Order is the whole point of this page. The launch action is the first thing drawn, in the brand
 * gold, with the play glyph beside its label; the game folder - where it was picked from, the path
 * the engine reads, and the buttons that change it - sits directly beneath it; the verdict line and
 * the per-archive checks follow. Everything that is not needed to start the game (requirements, logs,
 * language, appearance) now lives in the other two destinations.
 *
 * <p>The launch button is disabled until the backend says the copy validates
 * ([LauncherUiState.canLaunch]) and while a copy runs. It is never hidden and never reordered: the
 * player should always see the action the application exists for, and read from the card underneath
 * why it is not available yet.
 *
 * @param onLaunchGame starts the engine with the folder already validated; the Activity owns the
 *   launch, this only asks for it.
 * @param onSelectFolder opens the system folder picker.
 * @param onSelectGeneralsFolder opens the picker for a base-game installation that is not beside
 *   Zero Hour; only offered while [LauncherUiState.canPickGenerals].
 * @param onClearFolder asks to forget the remembered folder; only offered while
 *   [LauncherUiState.canClear].
 */
@Composable
internal fun ColumnScope.HomePage(
    state: LauncherUiState,
    onSelectFolder: () -> Unit,
    onSelectGeneralsFolder: () -> Unit,
    onLaunchGame: () -> Unit,
    onClearFolder: () -> Unit,
) {
    SectionContainer(title = stringResource(R.string.home_play_title)) {
        PrimaryActionButton(
            text = stringResource(R.string.setup_launch),
            onClick = onLaunchGame,
            // Taller than the standard action: this is the one control the page exists for, and it
            // has to read as such next to the folder buttons below it.
            modifier = Modifier.heightIn(min = PLAY_BUTTON_HEIGHT),
            enabled = state.canLaunch && !state.staging,
            icon = Icons.Filled.PlayArrow,
        )
        // The copy is what keeps the launch unavailable, so its progress belongs beside the action
        // rather than at the bottom of the page. A total the copy has not reported yet is drawn as
        // indeterminate rather than as a bar stuck at 0%.
        if (state.staging) {
            if (state.hasProgressTotal) {
                DeterminateProgress(
                    progress = state.progressFraction,
                    label = state.progressBytes,
                )
            } else {
                IndeterminateProgress()
            }
        }
    }

    InstallationCard(
        folderName = state.folderName,
        enginePath = state.enginePath,
        onSelectFolder = onSelectFolder,
        onSelectGeneralsFolder = if (state.canPickGenerals) onSelectGeneralsFolder else null,
        onClearFolder = if (state.canClear) onClearFolder else null,
        enabled = !state.staging,
    )

    StatusCard(
        tone = state.tone,
        title = state.headline,
        detail = state.detail.takeIf { it.isNotEmpty() },
    )

    if (state.zeroHourLabel != null || state.generalsLabel != null || state.artLabel != null) {
        SectionContainer(
            title = stringResource(R.string.setup_data_group),
            help = HelpTopic(
                title = R.string.help_game_data_title,
                body = R.string.help_game_data_body,
            ),
        ) {
            state.zeroHourLabel?.let {
                StatusCard(
                    tone = if (state.zeroHourOk) StatusTone.SUCCESS else StatusTone.WARNING,
                    title = it,
                    detail = state.zeroHourDetail.takeIf { detail -> detail.isNotEmpty() },
                )
            }
            state.generalsLabel?.let {
                StatusCard(
                    tone = if (state.generalsOk) StatusTone.SUCCESS else StatusTone.WARNING,
                    title = it,
                    detail = state.generalsDetail.takeIf { detail -> detail.isNotEmpty() },
                )
            }
            state.artLabel?.let {
                StatusCard(
                    tone = if (state.artOk) StatusTone.SUCCESS else StatusTone.NEUTRAL,
                    title = it,
                    detail = state.artDetail.takeIf { detail -> detail.isNotEmpty() },
                )
            }
        }
    }
}

/** The launch action is taller than a normal button so it dominates the page it opens. */
private val PLAY_BUTTON_HEIGHT = 56.dp
