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

import android.os.Build
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.selection.selectable
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.SegmentedButton
import androidx.compose.material3.SegmentedButtonDefaults
import androidx.compose.material3.SingleChoiceSegmentedButtonRow
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.semantics.Role
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.AppearanceMode
import com.ports.zerohourreforged.ui.theme.ThemeStyle
import com.ports.zerohourreforged.ui.theme.LayoutRules
import com.ports.zerohourreforged.ui.theme.spacing

/**
 * The appearance controls: light, dark or follow the device, whether to use wallpaper colours, and
 * which finish the launcher's controls draw in.
 *
 * <p>The mode is a [SingleChoiceSegmentedButtonRow]: three mutually exclusive choices with the
 * current one visibly selected, which is exactly what a segmented button expresses. The dynamic
 * colour option is a [Switch] on a toggleable row, because it is a single on/off preference. The
 * battle footage is a second [Switch], not a style: it is the ground all three styles sit on, so the
 * player can have the footage with the blue-line keys, the glass or the plain surface. The style is
 * a segmented row - the reference launcher's keys, the glass, or the solid surface - and the solid
 * surface is the default.
 *
 * <p>The dynamic-colour row is disabled below Android 12 and says why, rather than disappearing:
 * a control that vanishes between devices is more confusing than one that explains it needs a newer
 * version.
 *
 * @param themeStyle the finish the launcher's controls currently draw in.
 * @param battleBackdrop whether the battle footage plays behind the launcher.
 * @param onAppearanceChange called with the new mode, dynamic-colour flag, style and backdrop flag
 *   together, so the store writes one consistent set.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun AppearanceSection(
    appearance: AppearanceMode,
    dynamicColor: Boolean,
    themeStyle: ThemeStyle = ThemeStyle.DEFAULT,
    battleBackdrop: Boolean = false,
    onAppearanceChange: (AppearanceMode, Boolean, ThemeStyle, Boolean) -> Unit,
    modifier: Modifier = Modifier,
) {
    val modes = listOf(
        AppearanceMode.SYSTEM to stringResource(R.string.appearance_system),
        AppearanceMode.LIGHT to stringResource(R.string.appearance_light),
        AppearanceMode.DARK to stringResource(R.string.appearance_dark),
    )
    val styles = listOf(
        ThemeStyle.BATTLE_FOOTAGE to stringResource(R.string.appearance_style_battle_footage),
        ThemeStyle.LIQUID_GLASS to stringResource(R.string.appearance_style_liquid_glass),
        ThemeStyle.STANDARD to stringResource(R.string.appearance_style_standard),
    )
    val dynamicAvailable = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S

    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
    ) {
        BoxWithConstraints(modifier = Modifier.fillMaxWidth()) {
            // A segmented button has a fixed 40dp height and an equal share of the row. At the
            // default font scale a phone fits three wrapped labels; at 1.3x and above it does not,
            // because two lines no longer fit 40dp - which is what the old always-segmented layout
            // clipped. The rule decides from the width the row really has and the player's font
            // scale; when the labels would not fit, the same three choices are drawn as a stacked
            // list, which wraps and grows instead.
            val stacked = LayoutRules.stackSegmentControls(
                contentWidthDp = maxWidth.value,
                fontScale = LocalDensity.current.fontScale,
            )
            if (stacked) {
                Column(verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.tight)) {
                    modes.forEach { (mode, label) ->
                        AppearanceChoiceRow(
                            label = label,
                            selected = appearance == mode,
                            onClick = { onAppearanceChange(mode, dynamicColor, themeStyle, battleBackdrop) },
                        )
                    }
                }
            } else {
                SingleChoiceSegmentedButtonRow(modifier = Modifier.fillMaxWidth()) {
                    modes.forEachIndexed { index, (mode, label) ->
                        SegmentedButton(
                            selected = appearance == mode,
                            onClick = { onAppearanceChange(mode, dynamicColor, themeStyle, battleBackdrop) },
                            shape = SegmentedButtonDefaults.itemShape(
                                index = index,
                                count = modes.size,
                            ),
                        ) {
                            Text(
                                text = label,
                                style = MaterialTheme.typography.labelMedium,
                                textAlign = TextAlign.Center,
                                maxLines = 2,
                            )
                        }
                    }
                }
            }
        }

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = MaterialTheme.spacing.touchTarget)
                .toggleable(
                    value = dynamicColor && dynamicAvailable,
                    enabled = dynamicAvailable,
                    role = Role.Switch,
                    onValueChange = { onAppearanceChange(appearance, it, themeStyle, battleBackdrop) },
                ),
            horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = stringResource(R.string.appearance_dynamic_color),
                    style = MaterialTheme.typography.bodyLarge,
                    color = MaterialTheme.colorScheme.onSurface,
                )
                if (!dynamicAvailable) {
                    Text(
                        text = stringResource(R.string.appearance_dynamic_color_unavailable),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
            Switch(
                checked = dynamicColor && dynamicAvailable,
                onCheckedChange = null,
                enabled = dynamicAvailable,
            )
        }

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = MaterialTheme.spacing.touchTarget)
                .toggleable(
                    value = battleBackdrop,
                    role = Role.Switch,
                    onValueChange = { onAppearanceChange(appearance, dynamicColor, themeStyle, it) },
                ),
            horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = stringResource(R.string.appearance_battle_footage),
                    style = MaterialTheme.typography.bodyLarge,
                    color = MaterialTheme.colorScheme.onSurface,
                )
                Text(
                    text = stringResource(R.string.appearance_battle_footage_description),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            Switch(
                checked = battleBackdrop,
                onCheckedChange = null,
            )
        }

        Text(
            text = stringResource(R.string.appearance_style_title),
            style = MaterialTheme.typography.bodyLarge,
            color = MaterialTheme.colorScheme.onSurface,
        )
        BoxWithConstraints(modifier = Modifier.fillMaxWidth()) {
            val stacked = LayoutRules.stackSegmentControls(
                contentWidthDp = maxWidth.value,
                fontScale = LocalDensity.current.fontScale,
            )
            if (stacked) {
                Column(verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.tight)) {
                    styles.forEach { (style, label) ->
                        AppearanceChoiceRow(
                            label = label,
                            selected = themeStyle == style,
                            onClick = { onAppearanceChange(appearance, dynamicColor, style, battleBackdrop) },
                        )
                    }
                }
            } else {
                SingleChoiceSegmentedButtonRow(modifier = Modifier.fillMaxWidth()) {
                    styles.forEachIndexed { index, (style, label) ->
                        SegmentedButton(
                            selected = themeStyle == style,
                            onClick = { onAppearanceChange(appearance, dynamicColor, style, battleBackdrop) },
                            shape = SegmentedButtonDefaults.itemShape(
                                index = index,
                                count = styles.size,
                            ),
                        ) {
                            Text(
                                text = label,
                                style = MaterialTheme.typography.labelMedium,
                                textAlign = TextAlign.Center,
                                maxLines = 2,
                            )
                        }
                    }
                }
            }
        }
    }
}

/**
 * One appearance choice in the stacked layout: a full-width selectable row.
 *
 * <p>Used instead of a segmented button when the row is too narrow to hold the labels. A
 * [RadioButton] rather than a [Switch], because the three choices are mutually exclusive and a
 * switch reads as on/off; the whole row is the touch target, at [Spacing.touchTarget], so the
 * control is reachable without hitting the 20dp glyph.
 */
@Composable
private fun AppearanceChoiceRow(
    label: String,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
) {
    Row(
        modifier = modifier
            .fillMaxWidth()
            .heightIn(min = MaterialTheme.spacing.touchTarget)
            .selectable(
                selected = selected,
                role = Role.RadioButton,
                onClick = onClick,
            ),
        horizontalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.medium),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RadioButton(selected = selected, onClick = null)
        Text(
            text = label,
            style = MaterialTheme.typography.bodyLarge,
            color = MaterialTheme.colorScheme.onSurface,
        )
    }
}
