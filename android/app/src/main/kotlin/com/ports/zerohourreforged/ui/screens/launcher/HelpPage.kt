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
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.res.stringResource
import com.ports.zerohourreforged.BuildConfig
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.components.ConfirmDialog
import com.ports.zerohourreforged.ui.components.InformationRow
import com.ports.zerohourreforged.ui.components.PrimaryActionButton
import com.ports.zerohourreforged.ui.components.SecondaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * The launcher's Help page: what this application is, how to use it, and how to send a report.
 *
 * <p>Help is what a player reads, not what a player configures. It holds the version of the
 * installed APK, the short instructions for choosing the game folder, and one action that packages
 * the logs and the build/device summary into a ZIP and hands it to the system share sheet. The
 * technical report is not drawn on a screen: a normal player never needs the build commit or the
 * ABI, and a support report needs all of it next to the logs.
 *
 * <p>The version is drawn from [BuildConfig] rather than from a hard-coded string: it describes the
 * APK that is actually installed.
 *
 * @param logsAvailable whether any log file exists; the share action is enabled when it does. The
 *   ZIP always carries the build/device summary, so a report is useful even with few logs.
 * @param onShareDiagnostics builds the ZIP and opens the share sheet.
 * @param onClearDiagnostics deletes the logs after the player confirms.
 */
@Composable
internal fun ColumnScope.HelpPage(
    logsAvailable: Boolean,
    onShareDiagnostics: () -> Unit,
    onClearDiagnostics: () -> Unit,
) {
    var confirmingClear by remember { mutableStateOf(false) }

    if (confirmingClear) {
        ConfirmDialog(
            title = stringResource(R.string.logs_clear_title),
            message = stringResource(R.string.logs_clear_message),
            confirmText = stringResource(R.string.logs_clear_action),
            dismissText = stringResource(R.string.setup_cancel),
            onConfirm = {
                confirmingClear = false
                onClearDiagnostics()
            },
            onDismiss = { confirmingClear = false },
        )
    }

    SectionContainer(title = stringResource(R.string.help_about_title)) {
        InformationRow(
            label = stringResource(R.string.help_about_version),
            value = BuildConfig.VERSION_NAME,
        )
    }

    SectionContainer(title = stringResource(R.string.help_usage_title)) {
        Text(
            text = stringResource(R.string.help_usage_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }

    SectionContainer(title = stringResource(R.string.help_support_title)) {
        Column(verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium)) {
            Text(
                text = stringResource(R.string.help_logs_body),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            PrimaryActionButton(
                text = stringResource(R.string.setup_share_diagnostics),
                onClick = onShareDiagnostics,
                enabled = logsAvailable,
            )
            SecondaryActionButton(
                text = stringResource(R.string.setup_clear_logs),
                onClick = { confirmingClear = true },
            )
        }
    }
}
