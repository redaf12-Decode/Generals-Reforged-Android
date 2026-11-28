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

import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import io.github.olcayseygan.ZeroHourReforged.R
import io.github.olcayseygan.ZeroHourReforged.ui.components.HelpTopic
import io.github.olcayseygan.ZeroHourReforged.ui.components.SectionContainer
import io.github.olcayseygan.ZeroHourReforged.ui.theme.AppearanceMode

/**
 * The launcher's Settings page: the three groups of preferences the launcher itself owns.
 *
 * <p>Three sections, each one question: which language the launcher speaks, how it looks, and
 * which of the touchscreen's layers are on. Both
 * were previously stacked under the game's own cards on a single scrolling page, which made a
 * preference read as a step of the installation.
 *
 * <p>Each section carries a "?" rather than a paragraph. The appearance one has to explain that
 * wallpaper colours need Android 12 and otherwise leave the gold theme alone; the language one has
 * to say that changing it restarts the launcher and does not touch the game's own texts. Neither is
 * worth a permanent line under the control.
 *
 * @param onAppearanceChange null when the host does not persist an appearance preference, in which
 *   case the section is not drawn at all.
 * @param languageEnabled false while the game data is being copied, when recreating the Activity
 *   would interrupt it.
 * @param graphicsResults the per-backend probe reports, and `graphicsTesting`/`onTestGraphics` the
 *   running test and its trigger. The Graphics section no longer draws the tests, so these three
 *   are carried through unchanged rather than removed: the launcher still collects the reports and
 *   `SetupActivity.onTestGraphics` still starts `GraphicsProbeActivity`, so showing them again is a
 *   change to `GraphicsSection` alone.
 */
@Composable
internal fun ColumnScope.SettingsPage(
    appearance: AppearanceMode,
    dynamicColor: Boolean,
    onAppearanceChange: ((AppearanceMode, Boolean) -> Unit)?,
    language: String,
    onLanguageChange: (String) -> Unit,
    languageEnabled: Boolean,
    graphicsBackend: String,
    graphicsResults: Map<String, String>,
    graphicsTesting: String?,
    onGraphicsBackendChange: (String) -> Unit,
    onTestGraphics: (String) -> Unit,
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

    SectionContainer(
        title = stringResource(R.string.graphics_title),
        help = HelpTopic(
            title = R.string.help_graphics_title,
            body = R.string.help_graphics_body,
        ),
    ) {
        GraphicsSection(
            backend = graphicsBackend,
            onBackendChange = onGraphicsBackendChange,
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
