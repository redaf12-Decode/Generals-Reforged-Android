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

@file:JvmName("CompatibilityUi")

package com.ports.zerohourreforged.ui

import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import com.ports.zerohourreforged.DeviceCapabilities
import com.ports.zerohourreforged.ui.screens.compatibility.CompatibilityScreen
import com.ports.zerohourreforged.ui.theme.AppearanceStore
import com.ports.zerohourreforged.ui.theme.ZeroHourTheme
import com.ports.zerohourreforged.ui.theme.enableEdgeToEdgeWindow

/**
 * Installs the compatibility screen on [activity].
 *
 * <p>The caller passes what the platform reports and which renderer the player selected; the screen
 * identifies the GPU itself, off the UI thread, and evaluates the verdict from both. Keeping the
 * probe inside the screen is what lets the first frame appear before any driver is asked anything.
 *
 * <p>The appearance is read from [AppearanceStore] rather than passed in, so this screen matches the
 * launcher the player came from even though it is a separate Activity with no shared state.
 *
 * @param onNavigateBack called by the top bar's back arrow. Null leaves the arrow off, which is
 *   correct only if this screen is ever shown as the task root. Typed as [Runnable] rather than
 *   `() -> Unit` so a Java caller can pass a method reference: a Kotlin `Unit`-returning function
 *   type is not assignable from a Java `void` lambda.
 */
@JvmOverloads
fun installCompatibilityContent(
    activity: ComponentActivity,
    device: DeviceCapabilities,
    backend: String,
    onNavigateBack: Runnable? = null,
) {
    // Before setContent, for the same reason as the launcher: this re-lays out the window, so doing
    // it after the first frame would make the drawn content jump. The game Activity never calls
    // this - SDL owns its surface geometry.
    activity.enableEdgeToEdgeWindow()
    activity.setContent {
        ZeroHourTheme(
            appearance = AppearanceStore.mode(activity),
            dynamicColor = AppearanceStore.dynamicColor(activity),
            themeStyle = AppearanceStore.themeStyle(activity),
            battleBackdrop = AppearanceStore.battleBackdrop(activity),
        ) {
            val back: (() -> Unit)? = onNavigateBack?.let { runnable -> { runnable.run() } }
            CompatibilityScreen(
                device = device,
                backend = backend,
                onNavigateBack = back,
            )
        }
    }
}
