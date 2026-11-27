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
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import io.github.olcayseygan.ZeroHourReforged.BuildConfig
import io.github.olcayseygan.ZeroHourReforged.R
import io.github.olcayseygan.ZeroHourReforged.ui.components.HelpTopic
import io.github.olcayseygan.ZeroHourReforged.ui.components.InformationRow
import io.github.olcayseygan.ZeroHourReforged.ui.components.SecondaryActionButton
import io.github.olcayseygan.ZeroHourReforged.ui.components.SectionContainer
import io.github.olcayseygan.ZeroHourReforged.ui.theme.spacing

/**
 * The launcher's Help page: what this application is, how it is used, and where to go when it fails.
 *
 * <p>The two support screens - system requirements and the log viewer - live here rather than beside
 * the launch button. They are things a player opens when something is wrong, not things they need
 * while starting a game, and on Home they made the primary action compete with two buttons nobody
 * presses on a working installation.
 *
 * <p>The version and the build's commit are drawn from [BuildConfig] rather than from a hard-coded
 * string: they are the first two things a bug report needs, and they describe the APK that is
 * actually installed.
 *
 * @param logsAvailable whether any log file exists; the viewer's button is disabled when none does.
 * @param onShowRequirements opens the compatibility screen.
 * @param onShowLogs opens the log viewer.
 */
@Composable
internal fun ColumnScope.HelpPage(
    logsAvailable: Boolean,
    onShowRequirements: () -> Unit,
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
            style = MaterialTheme.typography.bodyLarge,
            color = MaterialTheme.colorScheme.onSurface,
        )
    }

    SectionContainer(
        title = stringResource(R.string.help_support_title),
        help = HelpTopic(
            title = R.string.logs_title,
            body = R.string.help_logs_body,
        ),
    ) {
        ColumnSpacedActions {
            SecondaryActionButton(
                text = stringResource(R.string.compat_button),
                onClick = onShowRequirements,
            )
            SecondaryActionButton(
                text = stringResource(R.string.setup_view_logs),
                onClick = onShowLogs,
                enabled = logsAvailable,
            )
        }
    }
}

/**
 * The two support actions, one gap apart.
 *
 * <p>A local column rather than relying on the section's own spacing: the section spaces a heading
 * from its content by 8dp, which is right for text and too tight for two full-width buttons.
 */
@Composable
private fun ColumnSpacedActions(content: @Composable ColumnScope.() -> Unit) {
    Column(
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
        content = content,
    )
}
