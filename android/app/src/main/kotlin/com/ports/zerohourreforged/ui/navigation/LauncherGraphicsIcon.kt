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

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathFillType
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.path
import androidx.compose.ui.unit.dp

/**
 * The Graphics destination's icon: a display on its stand.
 *
 * <p>Material's `icons-core` set has no screen, and pulling in `icons-extended` for one glyph would
 * add a dependency and its whole generated library. This is the same 24-unit grid the core icons use,
 * drawn here instead: a screen frame, a neck and a base. The bar tints it like any other icon, so the
 * fill colour is a placeholder.
 */
internal val GraphicsDisplayIcon: ImageVector by lazy {
    ImageVector.Builder(
        name = "LauncherGraphicsDisplay",
        defaultWidth = 24.dp,
        defaultHeight = 24.dp,
        viewportWidth = 24f,
        viewportHeight = 24f,
    ).apply {
        // The frame is a filled rectangle with the screen cut out of it.
        path(fill = SolidColor(Color.Black), pathFillType = PathFillType.EvenOdd) {
            moveTo(2.5f, 4f)
            lineTo(21.5f, 4f)
            lineTo(21.5f, 16f)
            lineTo(2.5f, 16f)
            close()
            moveTo(4.5f, 6f)
            lineTo(19.5f, 6f)
            lineTo(19.5f, 14f)
            lineTo(4.5f, 14f)
            close()
        }
        path(fill = SolidColor(Color.Black)) {
            moveTo(11f, 16f)
            lineTo(13f, 16f)
            lineTo(13f, 18.6f)
            lineTo(11f, 18.6f)
            close()
        }
        path(fill = SolidColor(Color.Black)) {
            moveTo(7.5f, 18.6f)
            lineTo(16.5f, 18.6f)
            lineTo(16.5f, 20.4f)
            lineTo(7.5f, 20.4f)
            close()
        }
    }.build()
}
