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

package com.ports.zerohourreforged;

import android.content.Context;
import android.os.Bundle;

import androidx.activity.ComponentActivity;

import com.ports.zerohourreforged.ui.CompatibilityUi;

/**
 * The System Requirements &amp; Device Compatibility screen, opened from Advanced options.
 *
 * <p>It shows three groups:
 *
 * <ul>
 *   <li><b>Device</b> - what {@link DeviceCapabilitiesReader} could read: model, Android version,
 *       CPU architecture and memory.</li>
 *   <li><b>Graphics</b> - the GPU, named by its own driver.  The name, vendor, both APIs' versions
 *       and the Vulkan driver version come from {@link GpuDetection}, which reads the OpenGL ES
 *       {@code GL_RENDERER} string and enumerates the Vulkan physical devices; the platform API
 *       itself exposes none of this.</li>
 *   <li><b>Compatibility</b> - the result of {@link CompatibilityEvaluator}, which now decides the
 *       Vulkan requirement from that same physical device: its extensions and features are read
 *       from the driver rather than assumed.</li>
 * </ul>
 *
 * <p>All the logic is in those pure classes, unit-tested on the host. This Activity reads the
 * device and hands the screen the values; the GPU probe runs off the UI thread inside the screen,
 * so the first frame is never held up by a driver.
 */
public class CompatibilityActivity extends ComponentActivity {

    @Override
    protected void attachBaseContext(Context newBase) {
        super.attachBaseContext(AppLanguage.wrap(newBase));
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        DeviceCapabilities device = DeviceCapabilitiesReader.read(this);
        // The back arrow dispatches through the same callback the system back gesture uses, so the
        // two cannot diverge - and neither calls the deprecated Activity.onBackPressed().
        CompatibilityUi.installCompatibilityContent(
                this, device, GraphicsSettings.backend(this),
                () -> getOnBackPressedDispatcher().onBackPressed());
    }
}
