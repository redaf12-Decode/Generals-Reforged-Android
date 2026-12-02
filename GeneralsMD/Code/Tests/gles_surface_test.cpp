// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Host tests for the GLES surface geometry rules.
**
** The display orientation and the viewport/scissor transform are pure arithmetic: no SDL window,
** no EGL surface and no driver are involved.  These tests pin the four quarter turns, the
** distinction between a display's natural and current orientation, and the top-left -> bottom-left
** rotation used by both the viewport and the scissor.
*/

#include "GlesViewport.h"

#include <stdio.h>

namespace {

unsigned g_checks = 0;
unsigned g_failures = 0;

void expect(bool condition, const char *what)
{
        ++g_checks;
        if (!condition) {
                ++g_failures;
                printf("FAIL %s\n", what);
        }
}

void expect_rect(const GlesRect &actual, int x, int y, int width, int height, const char *what)
{
        ++g_checks;
        if (actual.X != x || actual.Y != y || actual.Width != width || actual.Height != height) {
                ++g_failures;
                printf("FAIL %s: got (%d,%d,%d,%d), expected (%d,%d,%d,%d)\n", what, actual.X,
                        actual.Y, actual.Width, actual.Height, x, y, width, height);
        }
}

void test_orientation_delta()
{
        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_PORTRAIT, GLES_SURFACE_PORTRAIT) == 0,
                "portrait to portrait is 0");
        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_PORTRAIT, GLES_SURFACE_LANDSCAPE) == 90,
                "portrait to landscape is 90");
        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_PORTRAIT,
                GLES_SURFACE_PORTRAIT_FLIPPED) == 180, "portrait to portrait-flipped is 180");
        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_PORTRAIT,
                GLES_SURFACE_LANDSCAPE_FLIPPED) == 270, "portrait to landscape-flipped is 270");

        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_LANDSCAPE,
                GLES_SURFACE_LANDSCAPE) == 0, "landscape-native landscape is 0");
        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_LANDSCAPE,
                GLES_SURFACE_PORTRAIT_FLIPPED) == 90, "landscape-native portrait-flipped is 90");
        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_LANDSCAPE,
                GLES_SURFACE_LANDSCAPE_FLIPPED) == 180, "landscape-native landscape-flipped is 180");
        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_LANDSCAPE,
                GLES_SURFACE_PORTRAIT) == 270, "landscape-native portrait is 270");

        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_UNKNOWN,
                GLES_SURFACE_PORTRAIT) == -1, "an unknown natural orientation is not guessed");
        expect(Gles_Rotation_From_Orientation_Degrees(GLES_SURFACE_PORTRAIT,
                GLES_SURFACE_UNKNOWN) == -1, "an unknown current orientation is not guessed");
        expect(Gles_Rotation_From_Orientation_Degrees(45, 90) == -1, "a non-quarter turn is rejected");
}

void test_quarter_turn_transform()
{
        const GlesRect logical(10, 20, 40, 30);
        const int canvasWidth = 200;
        const int canvasHeight = 100;

        expect_rect(Gles_Rotate_Rect(logical, 0, canvasWidth, canvasHeight), 10, 50, 40, 30,
                "0 degrees flips Y once");
        expect_rect(Gles_Rotate_Rect(logical, 90, canvasWidth, canvasHeight), 50, 150, 30, 40,
                "90 degrees swaps width/height and maps into the swapped drawable");
        expect_rect(Gles_Rotate_Rect(logical, 180, canvasWidth, canvasHeight), 150, 20, 40, 30,
                "180 degrees maps both axes");
        expect_rect(Gles_Rotate_Rect(logical, 270, canvasWidth, canvasHeight), 20, 10, 30, 40,
                "270 degrees swaps the other way");

        expect_rect(Gles_Rotate_Rect(GlesRect(0, 0, canvasWidth, canvasHeight), 90, canvasWidth,
                canvasHeight), 0, 0, canvasHeight, canvasWidth, "a full 90-degree frame fills the swapped drawable");
        expect(Gles_Rotate_Rect(GlesRect(0, 0, 0, 0), 90, canvasWidth, canvasHeight).empty(),
                "an empty rectangle stays empty");
}

} // namespace

int main()
{
        test_orientation_delta();
        test_quarter_turn_transform();
        if (g_failures != 0) {
                printf("%u of %u checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u GLES surface checks\n", g_checks);
        return 0;
}
