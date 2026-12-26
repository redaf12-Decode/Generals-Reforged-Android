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

/**
 * The launcher's Graphics page: the renderer, the size it draws at, and the renderer's test.
 *
 * <p>Its own destination rather than a section of Settings, because none of it is a launcher
 * preference: the backend and the render size are passed to the engine before it creates its
 * window, and both apply to the next time the game starts. Settings holds what the launcher itself
 * draws - language, appearance, the touch layers - and this page holds what the game draws with.
 *
 * <p>Five sections: the renderers this build contains, the render size, how the picture fills the
 * screen, the camera's zoom range, then each renderer's test. The test sits last so the setting a
 * player came to change is not pushed down by diagnostics.
 *
 * @param backends the renderers this APK contains, in the build's order; the first is the default.
 * @param backend the renderer the next launch uses, one of [backends].
 * @param resolution the saved render size, [com.ports.zerohourreforged.DisplayResolution.AUTO] or a
 *   mode's key.
 * @param scaling how the picture fills the screen, [com.ports.zerohourreforged.DisplayScaling.BARS]
 *   or [com.ports.zerohourreforged.DisplayScaling.STRETCH].
 * @param cameraZoomOut how far the wheel and the pinch may zoom out, as a percentage of the game's
 *   own range.
 * @param cameraZoomIn how close they may zoom in, as a percentage of the game's own closest zoom.
 * @param results each backend's stored test report, and [testing] the backend whose test runs now.
 */
@Composable
internal fun ColumnScope.GraphicsPage(
    backends: List<String>,
    backend: String,
    onBackendChange: (String) -> Unit,
    resolution: String,
    onResolutionChange: (String) -> Unit,
    scaling: String,
    onScalingChange: (String) -> Unit,
    cameraZoomOut: Int,
    onCameraZoomOutChange: (Int) -> Unit,
    cameraZoomIn: Int,
    onCameraZoomInChange: (Int) -> Unit,
    results: Map<String, String>,
    testing: String?,
    onTestGraphics: (String) -> Unit,
) {
    SectionContainer(
        title = stringResource(R.string.graphics_title),
        help = HelpTopic(
            title = R.string.help_graphics_title,
            body = R.string.help_graphics_body,
        ),
    ) {
        GraphicsSection(
            backends = backends,
            backend = backend,
            onBackendChange = onBackendChange,
        )
    }

    SectionContainer(
        title = stringResource(R.string.graphics_resolution_title),
        help = HelpTopic(
            title = R.string.help_graphics_resolution_title,
            body = R.string.help_graphics_resolution_body,
        ),
    ) {
        ResolutionSection(
            current = resolution,
            onResolutionChange = onResolutionChange,
        )
    }

    SectionContainer(
        title = stringResource(R.string.graphics_scaling_title),
        help = HelpTopic(
            title = R.string.help_graphics_scaling_title,
            body = R.string.help_graphics_scaling_body,
        ),
    ) {
        ScalingSection(
            current = scaling,
            onScalingChange = onScalingChange,
        )
    }

    SectionContainer(
        title = stringResource(R.string.graphics_camera_title),
        help = HelpTopic(
            title = R.string.help_graphics_camera_title,
            body = R.string.help_graphics_camera_body,
        ),
    ) {
        CameraSection(
            zoomOut = cameraZoomOut,
            onZoomOutChange = onCameraZoomOutChange,
            zoomIn = cameraZoomIn,
            onZoomInChange = onCameraZoomInChange,
        )
    }

    SectionContainer(title = stringResource(R.string.graphics_tests_title)) {
        GraphicsTestsSection(
            backends = backends,
            results = results,
            testing = testing,
            onTest = onTestGraphics,
        )
    }
}
