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

import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import com.ports.zerohourreforged.BuildConfig
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.components.InformationRow
import com.ports.zerohourreforged.ui.components.SecondaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer

/**
 * The launcher's Help page: what this application is, how to use it, and where to go when it fails.
 *
 * <p>Help is what a player reads, not what a player configures. It holds the version and the build
 * the installed APK came from, the short instructions for choosing the game folder, and the error
 * log viewer - the three things a working installation never needs and a broken one always does.
 * The device requirements left this page for [AdvancedOptionsPage]: a compatibility check is a
 * diagnostic, not an explanation, and mixing the two made the page read as a manual.
 *
 * <p>The version and the build's commit are drawn from [BuildConfig] rather than from a hard-coded
 * string: they are the first two things a bug report needs, and they describe the APK that is
 * actually installed.
 *
 * @param logsAvailable whether any log file exists; the viewer's button is disabled when none does.
 * @param onShowLogs opens the log viewer.
 */
@Composable
internal fun ColumnScope.HelpPage(
    logsAvailable: Boolean,
    onShowLogs: () -> Unit,
) {
    // The subtitle is already under the application's name in the header above; repeating it here
    // would be the same sentence twice on one screen.
    SectionContainer(title = stringResource(R.string.help_about_title)) {
        InformationRow(
            label = stringResource(R.string.help_about_version),
            value = BuildConfig.VERSION_NAME,
        )
        InformationRow(
            label = stringResource(R.string.help_about_build),
            value = BuildConfig.SOURCE_COMMIT,
            stacked = true,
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
        Text(
            text = stringResource(R.string.help_logs_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        SecondaryActionButton(
            text = stringResource(R.string.setup_view_logs),
            onClick = onShowLogs,
            enabled = logsAvailable,
        )
    }
}
