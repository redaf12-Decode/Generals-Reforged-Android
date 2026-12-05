/*
**      Copyright 2026 İlyas Akın
**      Additional terms under GNU GPL section 7 apply: see LICENSE.md.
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
/*
 * RAW 04: the launcher's render size as the engine reads it.
 *   - ResolutionRequest.h: "auto" versus a number, and the pair that makes one frame.
 *   - Monitors.h over a fake display table: the display's own pixels, the chosen monitor, the panel
 *     where it has fewer pixels, and the 800x600 floor only when there is no display at all.
 * Pure headers: no SDL, no window, no device, no Options.ini.
 * What it cannot see: the device actually built at that size, and a real phone's display table -
 * both are device verification (docs/gles/repair/RAW-04-RESOLUTION.md).
 */
#include "test_harness.h"

#include "Common/Monitors.h"
#include "Common/ResolutionRequest.h"

#include <string.h>

namespace {

MonitorEntry monitor_entry(const char *device, int width, int height, bool primary)
{
        MonitorEntry entry;
        memset(&entry, 0, sizeof(entry));
        strncpy(entry.device, device, sizeof(entry.device) - 1);
        entry.number = device[strlen(device) - 1] - '0';
        entry.rect.left = 0;
        entry.rect.top = 0;
        entry.rect.right = width;
        entry.rect.bottom = height;
        entry.primary = primary;
        return entry;
}

/* Two monitors in pixels, as the SDL layer answers on a phone held in landscape: the panel, and a
   second one for the by-name case. */
int fake_monitors(MonitorEntry *entries, int capacity)
{
        if (capacity < 1)
                return 0;
        entries[0] = monitor_entry("\\\\.\\DISPLAY1", 2640, 1200, true);
        if (capacity < 2)
                return 1;
        entries[1] = monitor_entry("\\\\.\\DISPLAY2", 1920, 1080, false);
        return 2;
}

int fake_modes(const char *, DisplayModeEntry *entries, int capacity)
{
        if (capacity < 1)
                return 0;
        entries[0].width = 2640;
        entries[0].height = 1200;
        return 1;
}

bool no_panel(const char *, int *width, int *height)
{
        *width = 0;
        *height = 0;
        return false;
}

/* The desktop of a Mac in "More Space": drawn at 3420x2224 on a 2560x1664 panel. */
int scaled_monitors(MonitorEntry *entries, int capacity)
{
        if (capacity < 1)
                return 0;
        entries[0] = monitor_entry("\\\\.\\DISPLAY1", 3420, 2224, true);
        return 1;
}

/* A desktop of another shape than its panel: 16:10 drawn on a 16:9 panel. */
int other_shape_monitors(MonitorEntry *entries, int capacity)
{
        if (capacity < 1)
                return 0;
        entries[0] = monitor_entry("\\\\.\\DISPLAY1", 1920, 1200, true);
        return 1;
}

bool scaled_panel(const char *, int *width, int *height)
{
        /* A Mac in "More Space": the desktop is 3420x2224 on a 2560x1664 panel. */
        *width = 2560;
        *height = 1664;
        return true;
}

bool other_shape_panel(const char *, int *width, int *height)
{
        *width = 1920;
        *height = 1080;
        return true;
}

int empty_monitors(MonitorEntry *, int)
{
        return 0;
}

const PlatformDisplays phone_displays = { fake_monitors, fake_modes, no_panel };
const PlatformDisplays scaled_displays = { scaled_monitors, fake_modes, scaled_panel };
const PlatformDisplays other_shape_displays = { other_shape_monitors, fake_modes, other_shape_panel };
const PlatformDisplays silent_displays = { empty_monitors, fake_modes, no_panel };

} // namespace

TEST(resolution_axis_reads_auto_in_any_case)
{
        CHECK_EQ(readResolutionAxis("auto").kind, RESOLUTION_AXIS_AUTO);
        CHECK_EQ(readResolutionAxis("AUTO").kind, RESOLUTION_AXIS_AUTO);
        CHECK_EQ(readResolutionAxis("Auto").kind, RESOLUTION_AXIS_AUTO);
}

TEST(resolution_axis_reads_a_whole_positive_number_only)
{
        const ResolutionAxis sized = readResolutionAxis("1280");
        CHECK_EQ(sized.kind, RESOLUTION_AXIS_SIZE);
        CHECK_EQ(sized.size, 1280);

        CHECK_EQ(readResolutionAxis("1280x720").kind, RESOLUTION_AXIS_NONE);
        CHECK_EQ(readResolutionAxis("0").kind, RESOLUTION_AXIS_NONE);
        CHECK_EQ(readResolutionAxis("-5").kind, RESOLUTION_AXIS_NONE);
        CHECK_EQ(readResolutionAxis("1280 ").kind, RESOLUTION_AXIS_NONE);
        CHECK_EQ(readResolutionAxis("").kind, RESOLUTION_AXIS_NONE);
        CHECK_EQ(readResolutionAxis(NULL).kind, RESOLUTION_AXIS_NONE);
}

TEST(resolution_axes_pair_into_one_frame)
{
        const ResolutionAxis automatic = readResolutionAxis("auto");
        const ResolutionAxis wide = readResolutionAxis("1280");
        const ResolutionAxis tall = readResolutionAxis("720");

        CHECK_EQ(combineResolutionAxes(automatic, automatic).kind, RESOLUTION_REQUEST_AUTO);

        const ResolutionRequest manual = combineResolutionAxes(wide, tall);
        CHECK_EQ(manual.kind, RESOLUTION_REQUEST_MANUAL);
        CHECK_EQ(manual.width, 1280);
        CHECK_EQ(manual.height, 720);

        /* One shape for one frame: "auto" on either axis is the display's size on both. */
        CHECK_EQ(combineResolutionAxes(automatic, tall).kind, RESOLUTION_REQUEST_AUTO);
        CHECK_EQ(combineResolutionAxes(wide, automatic).kind, RESOLUTION_REQUEST_AUTO);

        CHECK_EQ(combineResolutionAxes(readResolutionAxis(""), readResolutionAxis(""))
                .kind, RESOLUTION_REQUEST_NONE);

        const ResolutionRequest half = combineResolutionAxes(wide, readResolutionAxis(""));
        CHECK_EQ(half.kind, RESOLUTION_REQUEST_INCOMPLETE);
        CHECK_EQ(half.width, 1280);
        CHECK_EQ(half.height, 0);
}

TEST(automatic_is_the_display_own_size_not_a_preset)
{
        ThePlatformDisplays = &phone_displays;
        int width = 0, height = 0;
        CHECK(displayResolution("", &width, &height));
        CHECK_EQ(width, 2640);
        CHECK_EQ(height, 1200);
        /* Not the 800x600 GameData default, and not rounded to one of the launcher's presets. */
        CHECK(width != 800 || height != 600);
        ThePlatformDisplays = NULL;
}

TEST(automatic_names_the_primary_or_the_chosen_monitor)
{
        ThePlatformDisplays = &phone_displays;
        int width = 0, height = 0;

        CHECK(displayResolution("", &width, &height));
        CHECK_EQ(width, 2640);

        CHECK(displayResolution("\\\\.\\DISPLAY2", &width, &height));
        CHECK_EQ(width, 1920);
        CHECK_EQ(height, 1080);

        /* A name no monitor answers to any more is the primary, as on the desktop. */
        CHECK(displayResolution("\\\\.\\DISPLAY9", &width, &height));
        CHECK_EQ(width, 2640);
        ThePlatformDisplays = NULL;
}

TEST(automatic_keeps_what_it_had_when_the_platform_names_no_display)
{
        ThePlatformDisplays = NULL;
        int width = 1280, height = 720;
        CHECK(!displayResolution("", &width, &height));
        CHECK_EQ(width, 1280);
        CHECK_EQ(height, 720);

        /* A table that answers, but with no monitors, is the same answer. */
        ThePlatformDisplays = &silent_displays;
        CHECK(!displayResolution("", &width, &height));
        CHECK_EQ(width, 1280);
        CHECK_EQ(height, 720);
        ThePlatformDisplays = NULL;
}

TEST(automatic_uses_the_panel_when_it_has_fewer_pixels)
{
        int width = 0, height = 0;

        /* Same shape: the panel's own pixels, one to one. */
        ThePlatformDisplays = &scaled_displays;
        CHECK(displayResolution("", &width, &height));
        CHECK_EQ(width, 2560);
        CHECK_EQ(height, 1664);

        /* Another shape: the monitor's, scaled down to fit inside the panel. */
        ThePlatformDisplays = &other_shape_displays;
        CHECK(displayResolution("", &width, &height));
        CHECK_EQ(width, 1728);
        CHECK_EQ(height, 1080);
        ThePlatformDisplays = NULL;
}

TEST(first_run_still_floors_at_the_800x600_monitor_without_a_display)
{
        ThePlatformDisplays = NULL;
        int width = 0, height = 0;
        firstRunResolution("", &width, &height);
        CHECK_EQ(width, MIN_DISPLAY_MODE_WIDTH);
        CHECK_EQ(height, MIN_DISPLAY_MODE_HEIGHT);
}
