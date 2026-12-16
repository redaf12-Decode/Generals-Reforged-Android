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

package com.ports.zerohourreforged.ui.navigation

import androidx.annotation.StringRes
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Info
import androidx.compose.material.icons.filled.Settings
import androidx.compose.ui.graphics.vector.ImageVector
import com.ports.zerohourreforged.R

/**
 * The six destinations of the launcher's bottom bar.
 *
 * <p>An enum rather than six booleans or six hand-built bar items, because the bar, the screen
 * switch and the saved selection all have to agree on the same set: a member added here appears in
 * the bar and gets a page, and there is no seventh place to forget. Declaration order is the bar's
 * order, with Home first - the screen the player opens the application for.
 *
 * <p>Icons come from Material's `icons-core` set (Home, Settings, Info, Build), which Compose
 * already ships, so the bar adds no dependency and no new artwork. They are the same shapes the
 * reference launcher draws with its own vectors: a house, a gear, a circled information mark, and a
 * wrench for the advanced options. Graphics and Online have their own glyphs
 * ([GraphicsDisplayIcon], [LauncherOnlineIcon]) because the core set has no screen and no globe.
 *
 * @property labelRes the short label drawn under the icon.
 * @property icon the icon drawn above it.
 */
internal enum class LauncherDestination(
    @StringRes val labelRes: Int,
    val icon: ImageVector,
) {
    /** The game launcher: play, the game folder, and the installation's state. */
    HOME(R.string.nav_home, Icons.Filled.Home),

    /** The site's servers, the account's home on zerohour.gg, and the phone's own network. */
    ONLINE(R.string.nav_online, LauncherOnlineIcon),

    /** The renderer: the compiled backend, the render size, and that backend's test. */
    GRAPHICS(R.string.nav_graphics, GraphicsDisplayIcon),

    /** The application's preferences: language, appearance and the touch layers. */
    SETTINGS(R.string.nav_settings, Icons.Filled.Settings),

    /** Diagnostics and device information: the system requirements screen. */
    ADVANCED_OPTIONS(R.string.nav_advanced, Icons.Filled.Build),

    /** About the application, how to use it, and the error logs. */
    HELP(R.string.nav_help, Icons.Filled.Info),
}
