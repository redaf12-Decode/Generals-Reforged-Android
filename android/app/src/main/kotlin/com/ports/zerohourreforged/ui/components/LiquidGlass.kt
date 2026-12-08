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
import androidx.compose.foundation.layout.matchParentSize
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
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * A translucent pane with a bright rim and a soft sheen: the liquid-glass replacement for a filled
 * surface.
 *
 * <p>Deliberately not a true backdrop blur. A real refraction needs the content behind the pane,
 * which on Android means a `RenderEffect` over a captured backdrop - API 31 and up, and a separate
 * capture per frame - so this draws the glass from the theme's own surface and background instead.
 * The result is the same read at arm's length: the pane is see-through enough to belong to the
 * background, the top rim catches the light, and the bottom edge picks up the accent.
 *
 * <p>The fill keeps 60-78% alpha rather than a low one so the text drawn on it still clears its
 * contrast against the surface, which is what the palette pins; the sheen is drawn under the
 * content, so it never lightens a label.
 */
@Composable
internal fun GlassSurface(
    modifier: Modifier = Modifier,
    shape: Shape = MaterialTheme.shapes.large,
    content: @Composable BoxScope.() -> Unit,
) {
    val scheme = MaterialTheme.colorScheme
    val dark = scheme.surface.luminance() < 0.5f
    val fillTop = scheme.surface.copy(alpha = if (dark) 0.64f else 0.78f)
    val fillBottom = scheme.surface.copy(alpha = if (dark) 0.40f else 0.54f)
    val rimTop = Color.White.copy(alpha = if (dark) 0.30f else 0.55f)
    val rimBottom = scheme.outlineVariant.copy(alpha = 0.40f)
    val glow = scheme.primary.copy(alpha = if (dark) 0.28f else 0.18f)

    Box(
        modifier = modifier
            .shadow(10.dp, shape, clip = false, ambientColor = glow, spotColor = glow)
            .clip(shape)
            .background(
                Brush.linearGradient(
                    colors = listOf(fillTop, fillBottom),
                    start = Offset(0f, 0f),
                    end = Offset(0f, Float.POSITIVE_INFINITY),
                ),
            )
            .border(
                width = 1.dp,
                brush = Brush.linearGradient(
                    colors = listOf(rimTop, rimBottom),
                    start = Offset(0f, 0f),
                    end = Offset(0f, Float.POSITIVE_INFINITY),
                ),
                shape = shape,
            ),
    ) {
        // The specular band sits above the glass but below the caller's content.
        Box(
            modifier = Modifier
                .matchParentSize()
                .background(
                    Brush.linearGradient(
                        colors = listOf(
                            Color.White.copy(alpha = 0.10f),
                            Color.Transparent,
                            Color.White.copy(alpha = 0.04f),
                        ),
                        start = Offset(0f, 0f),
                        end = Offset(1f, 1f),
                    ),
                ),
        )
        content()
    }
}

/**
 * The liquid-glass action button: a glass pane with the same geometry and semantics as
 * [PrimaryActionButton] and [SecondaryActionButton].
 *
 * <p>[primary] keeps the brand accent as a warm wash and a stronger shadow rather than as an opaque
 * fill, so the button still reads as the one action the page exists for without losing the glass.
 * The label is [androidx.compose.material3.ColorScheme.onSurface] in both variants, because the
 * pane is translucent over the theme's own background and that pair is the one the palette
 * guarantees; the accent moves to the icon, the rim and the glow.
 *
 * <p>While [busy] the label is replaced by a spinner but kept in the semantics, exactly as the
 * Material button does, so a screen reader still names the action while it runs.
 */
@Composable
internal fun GlassActionButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    busy: Boolean = false,
    icon: ImageVector? = null,
    primary: Boolean = true,
) {
    val scheme = MaterialTheme.colorScheme
    val dark = scheme.surface.luminance() < 0.5f
    val shape = MaterialTheme.shapes.medium
    val tint = if (primary) scheme.primary else scheme.secondary
    val active = enabled && !busy
    val progressDescription = stringResource(R.string.action_in_progress)

    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val scale by animateFloatAsState(
        targetValue = if (pressed && active) 0.975f else 1f,
        label = "glassButtonPress",
    )

    val fillTop = scheme.surface.copy(alpha = if (dark) 0.70f else 0.80f)
    val fillBottom = scheme.surface.copy(alpha = if (dark) 0.46f else 0.58f)
    val wash = tint.copy(alpha = if (primary) 0.22f else 0.12f)
    val rimTop = Color.White.copy(alpha = if (dark) 0.34f else 0.62f)
    val rimBottom = tint.copy(alpha = if (dark) 0.44f else 0.32f)
    val glow = tint.copy(alpha = if (primary) 0.42f else 0.24f)

    Box(
        modifier = modifier
            .fillMaxWidth()
            .heightIn(min = MaterialTheme.spacing.touchTarget)
            .graphicsLayer {
                scaleX = scale
                scaleY = scale
                alpha = if (active) 1f else 0.45f
            }
            .shadow(if (primary) 10.dp else 4.dp, shape, clip = false, ambientColor = glow, spotColor = glow)
            .clip(shape)
            .background(
                Brush.linearGradient(
                    colors = listOf(fillTop, fillBottom, wash),
                    start = Offset(0f, 0f),
                    end = Offset(0f, Float.POSITIVE_INFINITY),
                ),
            )
            .border(
                width = 1.dp,
                brush = Brush.linearGradient(
                    colors = listOf(rimTop, rimBottom, rimTop),
                    start = Offset(0f, 0f),
                    end = Offset(1f, 1f),
                ),
                shape = shape,
            )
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
        Box(
            modifier = Modifier
                .matchParentSize()
                .background(
                    Brush.linearGradient(
                        colors = listOf(
                            Color.White.copy(alpha = 0.14f),
                            Color.Transparent,
                            Color.White.copy(alpha = 0.05f),
                        ),
                        start = Offset(0f, 0f),
                        end = Offset(1f, 1f),
                    ),
                ),
        )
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
                    color = scheme.onSurface,
                )
            } else if (icon != null) {
                Icon(
                    imageVector = icon,
                    contentDescription = null,
                    modifier = Modifier.size(20.dp),
                    tint = if (primary) tint else scheme.onSurface,
                )
            }
            Text(
                text = text,
                style = MaterialTheme.typography.labelLarge,
                color = scheme.onSurface,
            )
        }
    }
}
