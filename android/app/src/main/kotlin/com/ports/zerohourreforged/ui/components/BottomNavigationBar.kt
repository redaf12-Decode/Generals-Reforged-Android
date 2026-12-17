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

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.RectangleShape
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import com.ports.zerohourreforged.ui.navigation.LauncherDestination
import com.ports.zerohourreforged.ui.theme.LocalBattleBackdrop
import com.ports.zerohourreforged.ui.theme.LocalThemeStyle
import com.ports.zerohourreforged.ui.theme.ThemeStyle
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * The launcher's persistent bottom bar: Home, Online, Graphics, Settings, Advanced options, Help.
 *
 * <p>Every destination side by side, the selected one carrying the gold accent, in the same surface
 * tone as the cards above it so the bar belongs to the screen rather than floating over it, with a
 * hairline above it to separate the two. The bar pads itself by [WindowInsets.navigationBars], so
 * with gesture navigation or a three-button bar the items stay above the system control instead of
 * under it, and the scrolling content is padded by the bar's full height - nothing is ever drawn
 * behind either.
 *
 * <p>The items share the width equally ([androidx.compose.foundation.layout.RowScope.weight]), so
 * adding a destination narrows every item instead of pushing the last one off the edge. The pill
 * behind the icon is narrower than a sixth of a small phone, and each label is allowed two lines, so
 * a long translated label wraps inside its own item instead of clipping or overlapping its
 * neighbour.
 *
 * <p><b>Direction.</b> The bar is pinned to [LayoutDirection.Ltr] in every locale, exactly as the
 * reference launcher does, while the labels keep the locale's own text direction so Arabic shapes
 * and reads right to left inside each item. Android would otherwise mirror the row in an RTL locale
 * and put Home at the far right, which reads as a shuffled list rather than a fixed rail of
 * destinations; the rest of the launcher is built on start/end so the content still mirrors.
 *
 * <p><b>Motion.</b> Each item animates only when it becomes selected or stops being selected: the
 * icon springs up a little and settles back (a short two-phase scale, not a loop), the gold pill
 * behind it grows in, and the icon and label cross-fade to the accent colour. Nothing is animated
 * on load, nothing repeats, and a tap switches the page immediately - the animations decorate the
 * switch instead of gating it.
 *
 * @param selected the destination whose page is on screen.
 * @param onSelect called with the destination whose item was tapped. Tapping the selected item
 *   still calls it, so a page can be used as a "return to top" gesture; the host decides.
 */
@Composable
internal fun LauncherBottomBar(
    selected: LauncherDestination,
    onSelect: (LauncherDestination) -> Unit,
    modifier: Modifier = Modifier,
) {
    val bar: @Composable () -> Unit = {
        CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Ltr) {
            Column {
                // A hairline rather than a shadow: the two tones are already close, and the line is
                // the only separation that survives the dark scheme.
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .windowInsetsPadding(WindowInsets.navigationBars)
                        .padding(
                            horizontal = MaterialTheme.spacing.small,
                            vertical = MaterialTheme.spacing.tight,
                        )
                        .selectableGroup(),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    LauncherDestination.entries.forEach { destination ->
                        NavigationBarItem(
                            destination = destination,
                            selected = destination == selected,
                            onClick = { onSelect(destination) },
                            modifier = Modifier.weight(1f),
                        )
                    }
                }
            }
        }
    }
    if (LocalThemeStyle.current == ThemeStyle.LIQUID_GLASS) {
        GlassSurface(modifier = modifier.fillMaxWidth(), shape = RectangleShape) {
            bar()
        }
    } else if (LocalThemeStyle.current == ThemeStyle.BATTLE_FOOTAGE) {
        BattlePanel(modifier = modifier.fillMaxWidth(), shape = RectangleShape) {
            bar()
        }
    } else {
        Surface(
            modifier = modifier.fillMaxWidth(),
            color = if (LocalBattleBackdrop.current) {
                MaterialTheme.colorScheme.surfaceContainerLow.copy(alpha = SURFACE_ALPHA_OVER_FOOTAGE)
            } else {
                MaterialTheme.colorScheme.surfaceContainerLow
            },
        ) {
            bar()
        }
    }
}

/**
 * One destination: the animated pill, the icon and the label.
 *
 * <p>The whole item is one selectable node with [Role.Tab], so a screen reader announces the label
 * and whether the tab is selected, and the touch target is its whole share of the bar rather than
 * the 21dp glyph.
 */
@Composable
private fun NavigationBarItem(
    destination: LauncherDestination,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val colors = MaterialTheme.colorScheme
    val contentColor by animateColorAsState(
        targetValue = if (selected) colors.primary else colors.onSurfaceVariant,
        animationSpec = tween(durationMillis = COLOUR_MILLIS),
        label = "navItemColour",
    )
    val indicator by animateFloatAsState(
        targetValue = if (selected) 1f else 0f,
        animationSpec = tween(durationMillis = INDICATOR_MILLIS, easing = FastOutSlowInEasing),
        label = "navItemIndicator",
    )
    val lift by animateDpAsState(
        targetValue = if (selected) SELECTED_LIFT else 0.dp,
        animationSpec = spring(dampingRatio = 0.6f, stiffness = Spring.StiffnessMediumLow),
        label = "navItemLift",
    )

    // The activation itself: up quickly, then back to rest on a spring, so the item reads as having
    // been pressed without bouncing. Re-running only when `selected` changes keeps an ordinary
    // recomposition from replaying it.
    val iconScale = remember { Animatable(1f) }
    LaunchedEffect(selected) {
        if (!selected) {
            iconScale.snapTo(1f)
            return@LaunchedEffect
        }
        iconScale.animateTo(
            targetValue = PRESSED_SCALE,
            animationSpec = tween(durationMillis = PRESS_MILLIS, easing = FastOutSlowInEasing),
        )
        iconScale.animateTo(
            targetValue = 1f,
            animationSpec = spring(dampingRatio = 0.55f, stiffness = 700f),
        )
    }

    Column(
        modifier = modifier
            .heightIn(min = ITEM_MIN_HEIGHT)
            .clip(MaterialTheme.shapes.large)
            .selectable(
                selected = selected,
                role = Role.Tab,
                onClick = onClick,
            )
            .padding(vertical = MaterialTheme.spacing.small),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) {
        Box(
            modifier = Modifier
                .width(INDICATOR_WIDTH)
                .height(INDICATOR_HEIGHT),
            contentAlignment = Alignment.Center,
        ) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .graphicsLayer {
                        alpha = indicator
                        scaleX = INDICATOR_MIN_SCALE + (1f - INDICATOR_MIN_SCALE) * indicator
                        scaleY = INDICATOR_MIN_SCALE + (1f - INDICATOR_MIN_SCALE) * indicator
                    }
                    .background(colors.primaryContainer, CircleShape),
            )
            Icon(
                imageVector = destination.icon,
                // The label below names the destination; a description here would be read twice.
                contentDescription = null,
                tint = contentColor,
                modifier = Modifier
                    .size(ICON_SIZE)
                    .offset(y = lift)
                    .graphicsLayer {
                        scaleX = iconScale.value
                        scaleY = iconScale.value
                    },
            )
        }
        Text(
            text = stringResource(destination.labelRes),
            modifier = Modifier.padding(top = MaterialTheme.spacing.hairline),
            style = MaterialTheme.typography.labelMedium,
            color = contentColor,
            // Wrapping rather than clipping: the Arabic labels are longer than the English ones and
            // a 200% font scale has to fit the same fifth of the bar.
            maxLines = 2,
            textAlign = TextAlign.Center,
        )
    }
}

/** The icon's size at rest, matching the reference bar's 22dp items. */
private val ICON_SIZE = 21.dp

/**
 * The gold pill behind the selected icon: wide enough to read as a pill, narrow enough that five
 * of them fit a 320dp phone without touching.
 */
private val INDICATOR_WIDTH = 52.dp
private val INDICATOR_HEIGHT = 30.dp

/** How small the pill starts before it grows under the icon. */
private const val INDICATOR_MIN_SCALE = 0.55f

/** How far the selected icon rises; the pill does most of the highlighting. */
private val SELECTED_LIFT: Dp = (-1).dp

/** The height an item keeps even with a one-line label, so the bar never collapses. */
private val ITEM_MIN_HEIGHT = 56.dp

/** The peak of the press: a small pop, not a jump. */
private const val PRESSED_SCALE = 1.16f

private const val PRESS_MILLIS = 110
private const val COLOUR_MILLIS = 200
private const val INDICATOR_MILLIS = 220
