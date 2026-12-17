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

package com.ports.zerohourreforged.ui.components

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import com.ports.zerohourreforged.ui.theme.LocalBattleBackdrop
import com.ports.zerohourreforged.ui.theme.LocalThemeStyle
import com.ports.zerohourreforged.ui.theme.ThemeStyle
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * A section of a screen: a heading and the content it introduces, grouped so every screen is
 * divided the same way.
 *
 * <p>The container is a filled surface at `surfaceContainerLow` with a [MaterialTheme.shapes.large]
 * corner, so it separates from the background by tone rather than by a shadow - the only separation
 * that survives a dark scheme, where shadows are invisible. The palette defines the whole surface
 * ramp for the same reason: a card nested inside a section steps again, by tone.
 *
 * <p>The heading is inside the container rather than above it, so a long section that scrolls is
 * still identifiable when its heading scrolls off.
 *
 * <p>A section may carry a [help] topic. The explanation is then reachable from a small "?" beside
 * the heading and drawn in a dialog, so the container itself stays labels and controls - which is
 * what keeps a menu a menu instead of a page of instructions.
 *
 * @param help the explanation this section's controls need, or null for a section whose control
 *   needs none.
 */
@Composable
internal fun SectionContainer(
    title: String,
    modifier: Modifier = Modifier,
    help: HelpTopic? = null,
    content: @Composable ColumnScope.() -> Unit,
) {
    val body: @Composable () -> Unit = {
        Column(
            modifier = Modifier.padding(MaterialTheme.spacing.large),
            verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small),
        ) {
            SectionHeading(title = title, help = help)
            content()
        }
    }
    if (LocalThemeStyle.current == ThemeStyle.LIQUID_GLASS) {
        GlassSurface(modifier = modifier.fillMaxWidth(), shape = MaterialTheme.shapes.large) {
            body()
        }
    } else if (LocalThemeStyle.current == ThemeStyle.BATTLE_FOOTAGE) {
        BattlePanel(modifier = modifier.fillMaxWidth(), shape = MaterialTheme.shapes.large) {
            body()
        }
    } else {
        Surface(
            modifier = modifier.fillMaxWidth(),
            shape = MaterialTheme.shapes.large,
            // Over the footage even the plain finish is a pane rather than a slab: the reference
            // shows the battle through every screen, and an opaque card would be the one thing that
            // did not.
            color = if (LocalBattleBackdrop.current) {
                MaterialTheme.colorScheme.surfaceContainerLow.copy(alpha = SURFACE_ALPHA_OVER_FOOTAGE)
            } else {
                MaterialTheme.colorScheme.surfaceContainerLow
            },
        ) {
            body()
        }
    }
}

/**
 * How much of a plain card's fill survives over the battle footage.
 *
 * <p>The same idea as [PANEL_FILL_ALPHA] and the same proof: `WcagContrastTest` composes the label
 * against this fill over the washed frame, so the number is the thinnest the palette's text allows
 * rather than a taste.
 */
internal const val SURFACE_ALPHA_OVER_FOOTAGE = 0.62f

/**
 * A section heading: the title of the group below it, and its "?" when the section has one.
 *
 * <p>Gold (the primary colour) and `titleMedium`, with a heading semantic so a screen reader can
 * jump between sections. Not a larger type size than the body: at 200% font scale a heading two
 * steps larger than the body overflows a narrow phone, and weight plus colour already separate it.
 */
@Composable
internal fun SectionHeading(
    title: String,
    modifier: Modifier = Modifier,
    help: HelpTopic? = null,
) {
    Row(
        modifier = modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.tight),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = title,
            modifier = Modifier
                .weight(1f)
                .semantics { heading() },
            style = MaterialTheme.typography.titleMedium,
            color = MaterialTheme.colorScheme.primary,
        )
        if (help != null) {
            HelpHint(topic = help)
        }
    }
}
