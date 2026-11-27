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

import androidx.annotation.StringRes
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import io.github.olcayseygan.ZeroHourReforged.R
import io.github.olcayseygan.ZeroHourReforged.ui.theme.spacing

/**
 * One explanation a screen can offer: a short title for the popup and the paragraph behind it.
 *
 * <p>Both are string resources so the explanation lives with every other user-visible word and is
 * translated with them. The pair is what a [HelpHint] opens; a section that has nothing worth
 * explaining simply passes none and gets no affordance, which is what keeps help icons off obvious
 * controls.
 */
internal data class HelpTopic(
    @StringRes val title: Int,
    @StringRes val body: Int,
)

/**
 * A compact "?" affordance that opens [topic] in a dialog.
 *
 * <p>The explanation is deliberately not drawn in the menu: a paragraph under every control is what
 * made the launcher read as a manual, so the explanation sits behind a single tap and the layout
 * stays a list of short labels. The circle is 22dp, the tappable box around it is the theme's 48dp
 * touch target, and the popup is a Material dialog - dismissed by its own button or by a tap
 * anywhere outside it, which is what a player expects from a tooltip-sized thing.
 *
 * <p>Only sections whose control is genuinely ambiguous get one: the game folder, the game-data
 * checks, the wallpaper-colour preference, the language choice. Play, Home, Back and Close do not -
 * an explanation there would be noise.
 */
@Composable
internal fun HelpHint(topic: HelpTopic, modifier: Modifier = Modifier) {
    var open by rememberSaveable { mutableStateOf(false) }
    val description = stringResource(R.string.help_open)

    Box(
        modifier = modifier
            .size(MaterialTheme.spacing.touchTarget)
            .clickable(role = Role.Button, onClick = { open = true }),
        contentAlignment = Alignment.Center,
    ) {
        Box(
            modifier = Modifier
                .size(HINT_SIZE)
                .border(
                    width = 1.dp,
                    color = MaterialTheme.colorScheme.outline,
                    shape = CircleShape,
                ),
            contentAlignment = Alignment.Center,
        ) {
            Text(
                text = "?",
                // The glyph is the affordance; a screen reader gets the word instead of
                // "question mark, button".
                modifier = Modifier.semantics { contentDescription = description },
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.primary,
            )
        }
    }

    if (open) {
        AlertDialog(
            onDismissRequest = { open = false },
            title = {
                Text(
                    text = stringResource(topic.title),
                    style = MaterialTheme.typography.titleMedium,
                    color = MaterialTheme.colorScheme.onSurface,
                )
            },
            text = {
                Text(
                    text = stringResource(topic.body),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            },
            confirmButton = {
                TextButton(onClick = { open = false }) {
                    Text(text = stringResource(R.string.help_close))
                }
            },
            containerColor = MaterialTheme.colorScheme.surfaceContainerHigh,
        )
    }
}

/** The visible circle; the touch target around it is the theme's `touchTarget`. */
private val HINT_SIZE = 22.dp
