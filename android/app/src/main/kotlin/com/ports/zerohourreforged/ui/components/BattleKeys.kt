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

import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.LocalIndication
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * The battle finish's key: the reference launcher's outline action, in Compose.
 *
 * <p>The same geometry and semantics as [PrimaryActionButton] and [SecondaryActionButton] - full
 * width, the 48dp touch target, the spinner in place of the label while busy - so switching the
 * finish never moves a control or changes what a tap does. What changes is the drawing: a dark
 * translucent fill, a two-pixel edge, and for the primary action the reference's lit cyan edge with
 * its inner blue line and press wash. A disabled key is a frame-coloured line and a muted word,
 * exactly as the reference draws one.
 *
 * <p>Every colour comes from the scheme, so the key is the reference's lit cyan on the dark ground
 * and its deep cyan on the light one without a second implementation: the fill is the scheme's
 * surface, translucent so the footage still reads through, the edge is `primary` for the main action
 * and `outline` for the other, and the label is `onSurface`. The pairs are pinned by
 * `WcagContrastTest`.
 *
 * <p>No capitals and no tracking: the reference uppercases its Latin keys, and this launcher's
 * labels are localised - an uppercase transform is meaningless in Arabic and the tracking breaks
 * the joining script, so the labels stay exactly as the resources write them.
 */
@Composable
internal fun BattleActionButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    busy: Boolean = false,
    icon: ImageVector? = null,
    primary: Boolean = true,
) {
    val shape = MaterialTheme.shapes.medium
    val active = enabled && !busy
    val progressDescription = stringResource(R.string.action_in_progress)
    val colors = MaterialTheme.colorScheme
    val edge = if (primary) colors.primary else colors.outline
    val border = if (active) edge else colors.outlineVariant
    val label = if (active) colors.onSurface else colors.onSurfaceVariant

    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val scale by animateFloatAsState(
        targetValue = if (pressed && active) 0.975f else 1f,
        label = "battleKeyPress",
    )

    val wash = when {
        !active -> Color.Transparent
        pressed -> colors.primary.copy(alpha = 0.22f)
        primary -> colors.primary.copy(alpha = 0.10f)
        else -> Color.Transparent
    }

    Box(
        modifier = modifier
            .fillMaxWidth()
            .heightIn(min = MaterialTheme.spacing.touchTarget)
            .graphicsLayer {
                scaleX = scale
                scaleY = scale
                alpha = if (active) 1f else 0.72f
            }
            .clip(shape)
            .background(colors.surface.copy(alpha = KEY_FILL_ALPHA))
            .background(wash)
            .border(width = 2.dp, color = border, shape = shape)
            .clickable(
                enabled = active,
                interactionSource = interaction,
                indication = LocalIndication.current,
                role = Role.Button,
                onClick = onClick,
            )
            .padding(
                horizontal = MaterialTheme.spacing.large,
                vertical = MaterialTheme.spacing.medium,
            ),
        contentAlignment = Alignment.Center,
    ) {
        if (active && primary) {
            Box(
                modifier = Modifier
                    .matchParentSize()
                    .padding(6.dp)
                    .border(
                        width = 1.dp,
                        color = colors.primary.copy(alpha = 0.55f),
                        shape = shape,
                    ),
            )
        }
        Row(
            horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            if (busy) {
                CircularProgressIndicator(
                    modifier = Modifier
                        .size(18.dp)
                        .semantics { contentDescription = progressDescription },
                    strokeWidth = 2.dp,
                    color = label,
                )
            } else if (icon != null) {
                Icon(
                    imageVector = icon,
                    contentDescription = null,
                    modifier = Modifier.size(20.dp),
                    tint = label,
                )
            }
            Text(
                text = text,
                style = MaterialTheme.typography.labelLarge,
                color = label,
            )
        }
    }
}

/**
 * The battle finish's panel: a translucent pane inside the reference's double blue line.
 *
 * <p>Used where the other finishes draw a solid surface or a glass pane - a section card and the
 * bottom bar - so the footage reads through the launcher's own containers rather than only around
 * them. The shape is the caller's, so a card stays the card the layout already defines.
 */
@Composable
internal fun BattlePanel(
    modifier: Modifier = Modifier,
    shape: Shape = MaterialTheme.shapes.large,
    content: @Composable BoxScope.() -> Unit,
) {
    val colors = MaterialTheme.colorScheme
    Box(
        modifier = modifier
            .clip(shape)
            .background(colors.surface.copy(alpha = PANEL_FILL_ALPHA))
            .border(width = 1.5.dp, color = colors.outline, shape = shape),
    ) {
        Box(
            modifier = Modifier
                .matchParentSize()
                .padding(4.dp)
                .border(
                    width = 1.dp,
                    color = colors.outline.copy(alpha = 0.45f),
                    shape = shape,
                ),
        )
        content()
    }
}

/** How much of the scheme's surface a key keeps over the footage: enough to carry its label. */
internal const val KEY_FILL_ALPHA = 0.55f

/**
 * The same for a panel, a shade thinner so the footage reads through a card.
 *
 * <p>The reference's panel is `0x80000000` - a half-black sheet over its footage - and that is the
 * finish this number is: thin enough that the battle behind is unmistakably there, thick enough
 * that the label on it clears 4.5:1 over the brightest frame the wash can leave.
 */
internal const val PANEL_FILL_ALPHA = 0.50f
