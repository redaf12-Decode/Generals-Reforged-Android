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
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.components.HelpTopic
import com.ports.zerohourreforged.ui.components.SectionContainer
import com.ports.zerohourreforged.ui.theme.AppearanceMode
import com.ports.zerohourreforged.ui.theme.ThemeStyle

/**
 * The launcher's Settings page: the preferences the launcher itself owns.
 *
 * <p>Three sections, each one question: which language the launcher speaks, how it looks, and
 * which of the touchscreen's layers are on. They were previously stacked under the game's own cards
 * on a single scrolling page, which made a preference read as a step of the installation.
 *
 * <p>OpenGL ES and Vulkan were the fourth section and have their own destination now
 * ([GraphicsPage]): they are handed to the engine before it makes its window, which makes them a
 * property of the game rather than of the launcher.
 *
 * <p>Each section carries a "?" rather than a paragraph. The appearance one has to explain that
 * wallpaper colours need Android 12 and otherwise leave the gold theme alone; the language one has
 * to say that changing it restarts the launcher and does not touch the game's own texts. Neither is
 * worth a permanent line under the control.
 *
 * @param onAppearanceChange null when the host does not persist an appearance preference, in which
 *   case the section is not drawn at all.
 * @param languageEnabled false while the launcher is busy starting the game, when recreating the
 *   Activity would interrupt it.
 */
@Composable
internal fun ColumnScope.SettingsPage(
    appearance: AppearanceMode,
    dynamicColor: Boolean,
    themeStyle: ThemeStyle = ThemeStyle.DEFAULT,
    battleBackdrop: Boolean = false,
    onAppearanceChange: ((AppearanceMode, Boolean, ThemeStyle, Boolean) -> Unit)? = null,
    language: String,
    onLanguageChange: (String) -> Unit,
    languageEnabled: Boolean,
    touchButtonsEnabled: Boolean,
    toolboxEnabled: Boolean,
    onTouchButtonsChange: (Boolean) -> Unit,
    onToolboxChange: (Boolean) -> Unit,
    onOpenTouchEditor: () -> Unit,
    onResetTouchLayout: () -> Unit,
    touchDebugEnabled: Boolean,
    touchDebugAvailable: Boolean,
    onTouchDebugChange: (Boolean) -> Unit,
) {
    SectionContainer(
        title = stringResource(R.string.language_title),
        help = HelpTopic(
            title = R.string.help_language_title,
            body = R.string.help_language_body,
        ),
    ) {
        LanguageSection(
            current = language,
            onLanguageChange = onLanguageChange,
            enabled = languageEnabled,
        )
    }

    if (onAppearanceChange != null) {
        SectionContainer(
            title = stringResource(R.string.appearance_title),
            help = HelpTopic(
                title = R.string.help_appearance_title,
                body = R.string.help_appearance_body,
            ),
        ) {
            AppearanceSection(
                appearance = appearance,
                dynamicColor = dynamicColor,
                themeStyle = themeStyle,
                battleBackdrop = battleBackdrop,
                onAppearanceChange = onAppearanceChange,
            )
        }
    }

    SectionContainer(
        title = stringResource(R.string.touch_settings_title),
        help = HelpTopic(
            title = R.string.help_touch_title,
            body = R.string.help_touch_body,
        ),
    ) {
        TouchSection(
            buttonsEnabled = touchButtonsEnabled,
            toolboxEnabled = toolboxEnabled,
            onButtonsChange = onTouchButtonsChange,
            onToolboxChange = onToolboxChange,
            onOpenEditor = onOpenTouchEditor,
            onResetLayout = onResetTouchLayout,
            debugEnabled = touchDebugEnabled,
            debugAvailable = touchDebugAvailable,
            onDebugChange = onTouchDebugChange,
        )
    }
}
