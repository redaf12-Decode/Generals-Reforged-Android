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
import androidx.compose.ui.res.stringResource
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.components.HelpTopic
import com.ports.zerohourreforged.ui.components.SecondaryActionButton
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * The launcher's Advanced options page: device and diagnostic information.
 *
 * <p>Its own destination rather than a section of Help. The compatibility screen is not help text -
 * it runs real checks against the device and answers whether this phone can run the game - and
 * keeping it under Help made it read as documentation instead of a diagnostic. Help keeps what a
 * player reads (how to choose the folder, where the logs are); this page holds what a player opens
 * when they need to know what the device can do.
 *
 * <p>The button opens the existing [com.ports.zerohourreforged.CompatibilityActivity] through the
 * Activity's [onShowRequirements] callback, so the compatibility checks themselves are unchanged:
 * this page moves the entry point, not the implementation.
 *
 * @param onShowRequirements opens the compatibility screen.
 */
@Composable
internal fun ColumnScope.AdvancedOptionsPage(
    onShowRequirements: () -> Unit,
) {
    SectionContainer(
        title = stringResource(R.string.compat_title),
        help = HelpTopic(
            title = R.string.help_requirements_title,
            body = R.string.help_requirements_body,
        ),
    ) {
        // The paragraph and the action are one subject, but a button directly under a paragraph
        // reads as part of it; the extra gap separates the explanation from the control.
        Column(verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium)) {
            Text(
                text = stringResource(R.string.advanced_requirements_body),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            SecondaryActionButton(
                text = stringResource(R.string.advanced_requirements_action),
                onClick = onShowRequirements,
            )
        }
    }
}
