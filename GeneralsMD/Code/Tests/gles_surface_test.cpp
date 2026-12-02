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

void test_clear_region_intersection()
{
        expect_rect(Gles_Intersect_Rect(GlesRect(0, 0, 100, 100), GlesRect(20, 30, 40, 50)),
                20, 30, 40, 50, "a contained rectangle is the intersection");
        expect_rect(Gles_Intersect_Rect(GlesRect(0, 0, 50, 50), GlesRect(25, 25, 50, 50)),
                25, 25, 25, 25, "overlapping rectangles meet at their shared corner");
        expect(Gles_Intersect_Rect(GlesRect(0, 0, 10, 10), GlesRect(10, 0, 10, 10)).empty(),
                "touching edges have no pixels");
        expect(Gles_Intersect_Rect(GlesRect(0, 0, 10, 10), GlesRect(20, 20, 5, 5)).empty(),
                "disjoint rectangles have no pixels");
        expect(Gles_Intersect_Rect(GlesRect(), GlesRect(0, 0, 10, 10)).empty(),
                "an empty input stays empty");
        expect_rect(Gles_Intersect_Rect(GlesRect(-5, -5, 10, 10), GlesRect(0, 0, 10, 10)),
                0, 0, 5, 5, "negative viewport coordinates are clipped by the target");
        expect_rect(Gles_Intersect_Rect(GlesRect(0x7ffffff0, 0, 20, 20),
                GlesRect(0x7ffffff8, 0, 20, 20)), 0x7ffffff8, 0, 12, 20,
                "the intersection uses 64-bit edges and does not wrap");
}

void test_viewport_validation()
{
        expect(Gles_Viewport_Valid(0, 0, 2640, 1200), "the device's 2640x1200 viewport is valid");
        expect(!Gles_Viewport_Valid(0, 0, 0, 1200), "a zero-width viewport is rejected");
        expect(!Gles_Viewport_Valid(0, 0, 2640, 0), "a zero-height viewport is rejected");
        expect(!Gles_Viewport_Valid(0x80000000u, 0, 10, 10), "an X outside GLint is rejected");
        expect(!Gles_Viewport_Valid(0x7fffffffu, 0, 1, 10), "a right edge past GLint is rejected");
        expect(!Gles_Viewport_Valid(0, 0x7fffffffu, 10, 1), "a bottom edge past GLint is rejected");
        expect(Gles_Viewport_Valid(0x7ffffffeu, 0, 1, 1), "the last representable right edge is valid");
}

void test_outside_rectangles()
{
        GlesRect bars[4];
        Gles_Outside_Rects(GlesRect(10, 20, 40, 30), 100, 100, bars);
        expect_rect(bars[0], 0, 0, 100, 20, "the top bar spans the canvas above the placement");
        expect_rect(bars[1], 0, 50, 100, 50, "the bottom bar spans the canvas below the placement");
        expect_rect(bars[2], 0, 20, 10, 30, "the left bar covers the placement rows only");
        expect_rect(bars[3], 50, 20, 50, 30, "the right bar covers the placement rows only");

        Gles_Outside_Rects(GlesRect(0, 0, 100, 100), 100, 100, bars);
        expect(bars[0].empty() && bars[1].empty() && bars[2].empty() && bars[3].empty(),
                "a full placement has no bars");
}

} // namespace

int main()
{
        test_orientation_delta();
        test_quarter_turn_transform();
        test_clear_region_intersection();
        test_viewport_validation();
        test_outside_rectangles();
        if (g_failures != 0) {
                printf("%u of %u checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u GLES surface checks\n", g_checks);
        return 0;
}
