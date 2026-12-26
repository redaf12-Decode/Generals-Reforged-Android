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
        expect_rect(Gles_Rotate_Rect(GlesRect(0, 0, canvasWidth, canvasHeight), 270, canvasWidth,
                canvasHeight), 0, 0, canvasHeight, canvasWidth, "a full 270-degree frame fills the swapped drawable");
        expect(Gles_Rotate_Rect(GlesRect(0, 0, 0, 0), 90, canvasWidth, canvasHeight).empty(),
                "an empty rectangle stays empty");
}

void test_effective_surface_rotation()
{
        // The reported Adreno case: the panel is portrait-native but Android has already made the
        // SurfaceView landscape.  Applying the display's 270-degree natural-to-current delta again
        // is the double rotation that produced a 1200x2640 target for a 2390x1077 drawable.
        expect(Gles_Surface_Rotation(2640, 1200, 2390, 1077, 270) == 0,
                "landscape logical on landscape drawable needs no display-delta turn");
        expect(Gles_Surface_Rotation(2640, 1200, 2390, 1077, 90) == 0,
                "landscape/landscape is zero at either display direction");
        expect(Gles_Surface_Rotation(1200, 2640, 1077, 2390, 270) == 0,
                "portrait logical on portrait drawable needs no display-delta turn");
        expect(Gles_Surface_Rotation(2640, 1200, 1077, 2390, 270) == 270,
                "landscape logical on portrait drawable uses the 270 direction");
        expect(Gles_Surface_Rotation(2640, 1200, 1077, 2390, 90) == 90,
                "landscape logical on portrait drawable uses the 90 direction");
        expect(Gles_Surface_Rotation(1200, 2640, 2390, 1077, 90) == 90,
                "portrait logical on landscape drawable uses the 90 direction");
        expect(Gles_Surface_Rotation(1200, 2640, 2390, 1077, 270) == 270,
                "portrait logical on landscape drawable uses the 270 direction");
        expect(Gles_Surface_Rotation(2640, 1200, 1077, 2390, 0) == 90,
                "an unknown direction on differing orientations falls back to 90");
        expect(Gles_Surface_Rotation(0, 1200, 1077, 2390, 270) == 0,
                "a zero logical size cannot produce a rotation");
}

void test_target_geometry_and_mapping()
{
        // 16:10 logical frame on a landscape drawable: the frame fills the drawable, as Vulkan does.
        const GlesTargetGeometry landscape = Gles_Target_Geometry(2640, 1200, 2390, 1077, 0);
        expect(landscape.Width == 2390 && landscape.Height == 1077,
                "landscape drawable canvas is the physical drawable");
        expect_rect(landscape.Placement, 0, 0, 2390, 1077,
                "a 2640x1200 frame fills a 2390x1077 drawable");
        expect_rect(Gles_Map_Rect_To_Target(GlesRect(0, 0, 2640, 1200), 2640, 1200,
                landscape.Placement, landscape.Width, landscape.Height, 0), 0, 0, 2390, 1077,
                "the full logical viewport maps to the full GL viewport once");

        // A genuinely portrait drawable of the same panel: the canvas swaps to 2390x1077, then
        // the same fit is rotated into the 1077x2390 physical drawable.
        const GlesTargetGeometry portrait = Gles_Target_Geometry(2640, 1200, 1077, 2390, 270);
        expect(portrait.Width == 2390 && portrait.Height == 1077,
                "a 270-degree drawable has a swapped canvas");
        expect_rect(portrait.Placement, 0, 0, 2390, 1077,
                "the logical frame fills the swapped canvas before rotation");
        expect_rect(Gles_Map_Rect_To_Target(GlesRect(0, 0, 2640, 1200), 2640, 1200,
                portrait.Placement, portrait.Width, portrait.Height, 270), 0, 0, 1077, 2390,
                "the 270-degree full frame maps into the physical drawable");

        // A portrait logical frame on a landscape drawable.
        const GlesTargetGeometry portraitLogical = Gles_Target_Geometry(1200, 2640, 2390, 1077, 90);
        expect(portraitLogical.Width == 1077 && portraitLogical.Height == 2390,
                "a 90-degree landscape drawable has a portrait canvas");
        expect_rect(portraitLogical.Placement, 0, 0, 1077, 2390,
                "the portrait frame fills the portrait canvas");
        expect_rect(Gles_Map_Rect_To_Target(GlesRect(0, 0, 1200, 2640), 1200, 2640,
                portraitLogical.Placement, portraitLogical.Width, portraitLogical.Height, 90),
                0, 0, 2390, 1077, "the 90-degree full frame maps into the landscape drawable");

        // Different aspect ratios: 4:3 on 16:9 has side bars, 16:9 on 4:3 has top/bottom bars.
        const GlesTargetGeometry fourByThree = Gles_Target_Geometry(1024, 768, 1920, 1080, 0);
        expect_rect(fourByThree.Placement, 0, 0, 1920, 1080,
                "4:3 fills 16:9, matching Vulkan's full present");
        const GlesTargetGeometry sixteenByNine = Gles_Target_Geometry(1920, 1080, 1024, 768, 0);
        expect_rect(sixteenByNine.Placement, 0, 0, 1024, 768,
                "16:9 fills 4:3, matching Vulkan's full present");

        // Surface recreation and pause/resume are represented by a new geometry record; no value
        // from the old record may be reused.
        const GlesTargetGeometry recreated = Gles_Target_Geometry(2640, 1200, 2390, 1077, 0);
        expect(recreated.Width == 2390 && recreated.Height == 1077,
                "a recreated landscape surface recomputes its canvas");
        const GlesTargetGeometry paused = Gles_Target_Geometry(2640, 1200, 1077, 2390, 270);
        expect(paused.Width == 2390 && paused.Height == 1077,
                "a resumed rotated surface recomputes its canvas");
}

void expect_uv(const GlesUvTransform &transform, float x, float y, float expectedX,
        float expectedY, const char *what)
{
        ++g_checks;
        const float actualX = x * transform.Xx + y * transform.Xy + transform.OffsetX;
        const float actualY = x * transform.Yx + y * transform.Yy + transform.OffsetY;
        const float dx = actualX - expectedX;
        const float dy = actualY - expectedY;
        if (dx > 1e-6f || dx < -1e-6f || dy > 1e-6f || dy < -1e-6f) {
                fprintf(stderr, "FAIL %s: got (%f,%f), expected (%f,%f)\n", what, actualX,
                        actualY, expectedX, expectedY);
                ++g_failures;
        }
}

void test_presentation_uv()
{
        // The presentation triangle samples the offscreen frame, whose v=1 is the logical top: the
        // frame is drawn with the D3D9 top-left -> GL bottom-left flip, so texture v=0 is the
        // logical bottom.  Each row below is the clockwise turn the rectangle transform applies,
        // seen from the sampling side.  A negated off-diagonal term would make the image its
        // mirror while every corner still landed on a corner.
        const GlesUvTransform upright = Gles_Rotation_Uv(0);
        expect_uv(upright, -1.0f, -1.0f, 0.0f, 0.0f,
                "0 degrees: screen bottom-left samples the source bottom-left");
        expect_uv(upright, 1.0f, 1.0f, 1.0f, 1.0f,
                "0 degrees: screen top-right samples the source top-right");

        const GlesUvTransform ninety = Gles_Rotation_Uv(90);
        expect_uv(ninety, -1.0f, 1.0f, 0.0f, 0.0f,
                "90 degrees: screen top-left samples the source bottom-left");
        expect_uv(ninety, 1.0f, 1.0f, 0.0f, 1.0f,
                "90 degrees: screen top-right samples the source top-left");
        expect_uv(ninety, -1.0f, -1.0f, 1.0f, 0.0f,
                "90 degrees: screen bottom-left samples the source bottom-right");
        expect_uv(ninety, 1.0f, -1.0f, 1.0f, 1.0f,
                "90 degrees: screen bottom-right samples the source top-right");

        const GlesUvTransform oneEighty = Gles_Rotation_Uv(180);
        expect_uv(oneEighty, -1.0f, 1.0f, 1.0f, 0.0f,
                "180 degrees: screen top-left samples the source bottom-right");
        expect_uv(oneEighty, 1.0f, -1.0f, 0.0f, 1.0f,
                "180 degrees: screen bottom-right samples the source top-left");

        const GlesUvTransform twoSeventy = Gles_Rotation_Uv(270);
        expect_uv(twoSeventy, -1.0f, 1.0f, 1.0f, 1.0f,
                "270 degrees: screen top-left samples the source top-right");
        expect_uv(twoSeventy, 1.0f, 1.0f, 1.0f, 0.0f,
                "270 degrees: screen top-right samples the source bottom-right");
        expect_uv(twoSeventy, -1.0f, -1.0f, 0.0f, 1.0f,
                "270 degrees: screen bottom-left samples the source top-left");
        expect_uv(twoSeventy, 1.0f, -1.0f, 0.0f, 0.0f,
                "270 degrees: screen bottom-right samples the source bottom-left");
}

void expect_near(float actual, float expected, const char *what)
{
        ++g_checks;
        const float difference = actual - expected;
        if (difference > 1e-5f || difference < -1e-5f) {
                ++g_failures;
                printf("FAIL %s: got %f, expected %f\n", what, actual, expected);
        }
}

void test_present_rectangles()
{
        // Source/destination clipping is shared by the present paths and the rectangle arithmetic.
        expect_rect(Gles_Clamp_Rect(GlesRect(-5, -5, 20, 20), 100, 100), 0, 0, 15, 15,
                "a source with a negative origin is clipped to the canvas");
        expect_rect(Gles_Clamp_Rect(GlesRect(90, 90, 20, 20), 100, 100), 90, 90, 10, 10,
                "a source overhanging the right/bottom edge is clipped");
        expect(Gles_Clamp_Rect(GlesRect(100, 0, 10, 10), 100, 100).empty(),
                "a source entirely outside the canvas is empty");
        expect_rect(Gles_Clamp_Rect(GlesRect(0, 0, 10, 10), 0, 100), 0, 0, 0, 0,
                "a zero-sized canvas has no present source");

        // A full source is exactly the existing rotation rule; a crop keeps the turn and samples
        // only the crop's own corners.
        const GlesUvTransform full = Gles_Rotation_Uv(0);
        const GlesUvTransform fullRect = Gles_Rotation_Uv_Rect(0, GlesRect(0, 0, 100, 100), 100, 100);
        expect_near(fullRect.Xx, full.Xx, "a full source keeps the rotation Xx");
        expect_near(fullRect.Xy, full.Xy, "a full source keeps the rotation Xy");
        expect_near(fullRect.Yx, full.Yx, "a full source keeps the rotation Yx");
        expect_near(fullRect.Yy, full.Yy, "a full source keeps the rotation Yy");
        expect_near(fullRect.OffsetX, full.OffsetX, "a full source keeps the rotation offset X");
        expect_near(fullRect.OffsetY, full.OffsetY, "a full source keeps the rotation offset Y");

        const GlesUvTransform topLeft = Gles_Rotation_Uv_Rect(0, GlesRect(0, 0, 50, 50), 100, 100);
        expect_near(-1.0f * topLeft.Xx + -1.0f * topLeft.Xy + topLeft.OffsetX, 0.0f,
                "a top-left crop's bottom-left samples its own bottom-left u");
        expect_near(-1.0f * topLeft.Yx + -1.0f * topLeft.Yy + topLeft.OffsetY, 0.5f,
                "a top-left crop's bottom-left samples its own bottom-left v");
        expect_near(1.0f * topLeft.Xx + 1.0f * topLeft.Xy + topLeft.OffsetX, 0.5f,
                "a top-left crop's top-right samples its own top-right u");
        expect_near(1.0f * topLeft.Yx + 1.0f * topLeft.Yy + topLeft.OffsetY, 1.0f,
                "a top-left crop's top-right samples its own top-right v");

        // A null destination places the frame on the rotated canvas: the frame's own shape with black
        // bars beside it, or the whole canvas when the player asked for the picture to fill the screen
        // (SdlPresentScale.h).  An explicit one is in physical drawable pixels and only gets the Y flip.
        expect_rect(Gles_Present_Destination(GlesRect(0, 0, 800, 600), 800, 600, 2390, 1077, 0, NULL),
                477, 0, 1436, 1077, "a 4:3 frame on a 20:9 drawable keeps 4:3 with bars beside it");
        expect_rect(Gles_Present_Destination(GlesRect(0, 0, 800, 600), 800, 600, 2390, 1077, 0, NULL, false),
                0, 0, 2390, 1077, "a stretched present fills the whole drawable");
        expect_rect(Gles_Present_Destination(GlesRect(0, 0, 400, 400), 800, 600, 2390, 1077, 0, NULL),
                477, 0, 1436, 1077, "the source fills the fitted frame, not its own aspect");
        const GlesRect explicitDestination(100, 50, 200, 150);
        expect_rect(Gles_Present_Destination(GlesRect(0, 0, 800, 600), 800, 600, 2390, 1077, 0,
                &explicitDestination), 100, 877, 200, 150,
                "an explicit destination is flipped once from top-left to GL bottom-left");
        const GlesRect outsideDestination(-10, -10, 20, 20);
        expect_rect(Gles_Present_Destination(GlesRect(0, 0, 800, 600), 800, 600, 2390, 1077, 0,
                &outsideDestination), 0, 1067, 10, 10,
                "an explicit destination is clipped to the drawable before the flip");
        expect(Gles_Present_Destination(GlesRect(), 800, 600, 2390, 1077, 0, NULL).empty(),
                "an empty source has no destination");

        // The rotated destination must agree with the rectangle transform used by the viewport,
        // scissor and clear paths - both when the frame fills the canvas and when it keeps its shape.
        const GlesTargetGeometry geometry = Gles_Target_Geometry(800, 600, 1077, 2390, 90);
        const GlesRect rotated = Gles_Present_Destination(GlesRect(0, 0, 800, 600), 800, 600,
                1077, 2390, 90, NULL, false);
        const GlesRect mapped = Gles_Map_Rect_To_Target(GlesRect(0, 0, 800, 600), 800, 600,
                geometry.Placement, geometry.Width, geometry.Height, 90);
        expect_rect(rotated, mapped.X, mapped.Y, mapped.Width, mapped.Height,
                "the stretched rotated present agrees with the shared rectangle transform");
        expect_rect(Gles_Present_Destination(GlesRect(0, 0, 800, 600), 800, 600, 1077, 2390, 90, NULL),
                0, 477, 1077, 1436, "the 90-degree present keeps the frame's shape inside the drawable");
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
        test_effective_surface_rotation();
        test_target_geometry_and_mapping();
        test_presentation_uv();
        test_present_rectangles();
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
