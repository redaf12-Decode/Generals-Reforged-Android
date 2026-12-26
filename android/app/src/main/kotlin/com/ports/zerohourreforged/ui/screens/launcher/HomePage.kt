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
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.selection.toggleable
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.Checkbox
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.components.DeterminateProgress
import com.ports.zerohourreforged.ui.components.IndeterminateProgress
import com.ports.zerohourreforged.ui.components.InstallationCard
import com.ports.zerohourreforged.ui.components.PrimaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.ui.components.StatusCard
import com.ports.zerohourreforged.ui.components.StatusTone
import com.ports.zerohourreforged.ui.theme.spacing
import com.ports.zerohourreforged.update.UpdateManifest

/**
 * The launcher's Home page: start the game, then the folder it starts from.
 *
 * <p>Order is the whole point of this page. The launch action is the first thing drawn, in the brand
 * gold, with the play glyph beside its label; the game folder - where it was picked from, the path
 * the engine reads, and the buttons that change it - sits directly beneath it, followed by one
 * verdict line. The per-archive breakdown the verdict is drawn from is deliberately not on this page:
 * the backend still checks every archive and still refuses to launch on a missing file, but the
 * player only needs to know where they stand and what to do about it. Everything else that is not
 * needed to start the game (requirements, logs, language, appearance) lives in the other two
 * destinations.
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
 * @param update the published release, or null when this APK is the newest one.  It is drawn under
 *   the play action: a newer build is news, not a gate, and the page keeps its order.
 * @param onUpdateDownload opens the published release's download address.
 * @param quickStart whether the game is started with {@code -quickstart} (no shell map or window
 *   animation).
 * @param skipIntro whether the game is started with {@code -nologo} (straight to the menu, no logo
 *   or opening video).
 * @param onQuickStartChange the Quick start checkbox was flipped; the host persists it.
 * @param onSkipIntroChange the Skip intro videos checkbox was flipped; the host persists it.
 */
@Composable
internal fun ColumnScope.HomePage(
    state: LauncherUiState,
    onSelectFolder: () -> Unit,
    onSelectGeneralsFolder: () -> Unit,
    onLaunchGame: () -> Unit,
    onClearFolder: () -> Unit,
    update: UpdateManifest? = null,
    onUpdateDownload: (String) -> Unit = {},
    quickStart: Boolean = false,
    skipIntro: Boolean = false,
    onQuickStartChange: (Boolean) -> Unit = {},
    onSkipIntroChange: (Boolean) -> Unit = {},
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

    // Directly under the play action: what the next start will add to the engine's command line.
    SectionContainer(title = stringResource(R.string.home_launch_options_title)) {
        LaunchOptionCheckbox(
            title = stringResource(R.string.home_quick_start_label),
            body = stringResource(R.string.home_quick_start_body),
            checked = quickStart,
            onCheckedChange = onQuickStartChange,
        )
        LaunchOptionCheckbox(
            title = stringResource(R.string.home_skip_intro_label),
            body = stringResource(R.string.home_skip_intro_body),
            checked = skipIntro,
            onCheckedChange = onSkipIntroChange,
        )
    }

    if (update != null) {
        UpdateBanner(manifest = update, onDownload = onUpdateDownload)
    }

    // Before the folder card: a test build's limitation is not something the player can fix by
    // picking another folder, and it must be read before the Play button is pressed.
    if (state.testBuild) {
        StatusCard(
            tone = StatusTone.WARNING,
            title = stringResource(R.string.test_build_title),
            detail = stringResource(R.string.test_build_detail),
        )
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
}

/**
 * One launch switch: a checkbox, its name, and the engine switch it adds.
 *
 * <p>The whole row toggles it, so the tap target is the row rather than the box, and the checkbox is
 * drawn without its own click handler so the row stays the single control.
 */
@Composable
private fun LaunchOptionCheckbox(
    title: String,
    body: String,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .toggleable(value = checked, role = Role.Checkbox, onValueChange = onCheckedChange)
            .padding(vertical = MaterialTheme.spacing.small),
        horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Checkbox(checked = checked, onCheckedChange = null)
        Column(modifier = Modifier.weight(1f)) {
            Text(text = title, style = MaterialTheme.typography.bodyLarge)
            Text(
                text = body,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
    }
}

/** The launch action is taller than a normal button so it dominates the page it opens. */
private val PLAY_BUTTON_HEIGHT = 56.dp
