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
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.path
import androidx.compose.ui.unit.dp

/**
 * The Online destination's icon: a globe.
 *
 * <p>Material's `icons-core` set has no globe, and `icons-extended` would add a whole generated
 * library for one glyph, so it is drawn here on the same 24-unit grid the core icons use.  It is a
 * stroked drawing rather than a filled one - a ring, a meridian and an equator - because a filled
 * globe at 24 units reads as a dot.  The bar tints the whole vector, so the colour is a placeholder.
 */
internal val LauncherOnlineIcon: ImageVector by lazy {
    ImageVector.Builder(
        name = "LauncherOnline",
        defaultWidth = 24.dp,
        defaultHeight = 24.dp,
        viewportWidth = 24f,
        viewportHeight = 24f,
    ).apply {
        path(
            fill = null,
            stroke = SolidColor(Color.Black),
            strokeLineWidth = 1.7f,
            strokeLineCap = StrokeCap.Round,
        ) {
            // The outer ring, as two half arcs so neither arc has to claim more than half a circle.
            moveTo(12f, 3f)
            arcTo(9f, 9f, 0f, false, true, 12f, 21f)
            arcTo(9f, 9f, 0f, false, true, 12f, 3f)
            close()
            // The meridian: the same poles, a narrower ellipse.
            moveTo(12f, 3f)
            arcTo(4.2f, 9f, 0f, false, true, 12f, 21f)
            arcTo(4.2f, 9f, 0f, false, true, 12f, 3f)
            close()
            // The equator.
            moveTo(3f, 12f)
            lineTo(21f, 12f)
        }
    }.build()
}
