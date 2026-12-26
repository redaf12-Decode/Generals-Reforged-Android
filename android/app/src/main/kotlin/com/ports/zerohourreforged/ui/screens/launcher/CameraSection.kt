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

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import com.ports.zerohourreforged.CameraLimits
import com.ports.zerohourreforged.R
import com.ports.zerohourreforged.ui.theme.spacing
import kotlin.math.roundToInt

/**
 * How far the player's own zoom may reach: one slider for zooming out, one for zooming in.
 *
 * <p>The engine's wheel and pinch had one fixed range per map - out to 2.9 times the map's camera
 * height, in to 1.25 times `MinCameraHeight` - and on a phone that range decides whether a player
 * sees a base or one squad. The two rows scale those limits with the engine's `-cameraZoomOut` and
 * `-cameraZoomIn`; the engine divides by the zoom-in row, so a larger number there means closer.
 *
 * <p>The values are percentages of the game's own reach, 100% being exactly what the game did before
 * these rows existed, and the host persists each one and hands it to the engine at the next start.
 * The ladders come from [CameraLimits], which the engine's own parser agrees with, so the screen
 * cannot offer a value the game will refuse.
 *
 * @param zoomOut the stored zoom-out percentage, [CameraLimits.DEFAULT] for the game's own.
 * @param onZoomOutChange called with the new percentage; the host persists it.
 * @param zoomIn the stored zoom-in percentage, [CameraLimits.DEFAULT] for the game's own.
 * @param onZoomInChange called with the new percentage; the host persists it.
 */
@Composable
internal fun CameraSection(
    zoomOut: Int,
    onZoomOutChange: (Int) -> Unit,
    zoomIn: Int,
    onZoomInChange: (Int) -> Unit,
    modifier: Modifier = Modifier,
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(MaterialTheme.spacing.small),
    ) {
        Text(
            text = stringResource(R.string.graphics_camera_body),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        CameraLimitRow(
            label = stringResource(R.string.graphics_camera_zoom_out_label),
            percent = zoomOut,
            min = CameraLimits.ZOOM_OUT_MIN,
            max = CameraLimits.ZOOM_OUT_MAX,
            onChange = onZoomOutChange,
        )
        CameraLimitRow(
            label = stringResource(R.string.graphics_camera_zoom_in_label),
            percent = zoomIn,
            min = CameraLimits.ZOOM_IN_MIN,
            max = CameraLimits.ZOOM_IN_MAX,
            onChange = onZoomInChange,
        )
    }
}

/** One row: its name, the percentage it stands at, and the slider that moves it in whole steps. */
@Composable
private fun CameraLimitRow(
    label: String,
    percent: Int,
    min: Int,
    max: Int,
    onChange: (Int) -> Unit,
) {
    Column(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = label,
                style = MaterialTheme.typography.bodyLarge,
                color = MaterialTheme.colorScheme.onSurface,
            )
            Text(
                text = stringResource(R.string.graphics_camera_percent, percent),
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.primary,
            )
        }
        Slider(
            value = percent.toFloat(),
            onValueChange = { onChange(it.roundToInt()) },
            valueRange = min.toFloat()..max.toFloat(),
            // Material counts the stops between the two ends, the ladder counts its intervals.
            steps = CameraLimits.steps(min, max) - 1,
        )
    }
}
