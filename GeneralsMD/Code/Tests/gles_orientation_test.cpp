// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Host calibration test for the GLES orientation contract.
**
** The renderer has one effective rotation (Gles_Rotation_Source, answered through
** Gles_Surface_Rotation) and one convention that applies it exactly once: Gles_Map_Rect_To_Target
** for the viewport, the scissor and the clear rectangles, and Gles_Rotation_Uv for the
** presentation triangle.  This test labels the four corners of the logical frame - TOP-LEFT,
** TOP-RIGHT, BOTTOM-LEFT, BOTTOM-RIGHT - and checks, for all four quarter turns, where each label
** lands on the physical drawable, by both routes, and that the two routes agree.
**
** That agreement is the part a screenshot cannot prove: a mirrored turn, or a turn applied twice,
** puts a label in the wrong corner while still looking like "a rotation".  The table it prints is
** the pattern to draw if a visual check is ever wanted on a device; nothing here is part of the
** game.
**
** No SDL, EGL or driver is involved: the rules are pure arithmetic.
*/

#include "GlesViewport.h"

#include <stdio.h>

namespace {

unsigned g_checks = 0;
unsigned g_failures = 0;

/// Corner order used everywhere below: 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right.
const char *const kLabels[4] = { "TOP-LEFT", "TOP-RIGHT", "BOTTOM-LEFT", "BOTTOM-RIGHT" };

void expect(bool condition, const char *what)
{
        ++g_checks;
        if (!condition) {
                ++g_failures;
                printf("FAIL %s\n", what);
        }
}

/// Where a clockwise turn sends each logical corner.  This is the expected picture, written out
/// independently of the code under test.
int expected_corner(unsigned rotation, int logical)
{
        static const int identity[4] = { 0, 1, 2, 3 };
        static const int turn90[4] = { 1, 3, 0, 2 };
        static const int turn180[4] = { 3, 2, 1, 0 };
        static const int turn270[4] = { 2, 0, 3, 1 };
        switch (rotation % 360) {
        case 90:
                return turn90[logical];
        case 180:
                return turn180[logical];
        case 270:
                return turn270[logical];
        default:
                return identity[logical];
        }
}

/// The physical corner a GL rectangle sits in, classified by its centre against the drawable's
/// centre.  Corners are far enough from the middle that a one-pixel rounding cannot flip this.
int physical_corner(const GlesRect &rectangle, unsigned drawableWidth, unsigned drawableHeight)
{
        const int top = (int)drawableHeight - rectangle.Y - rectangle.Height;
        const int centreX = rectangle.X + rectangle.Width / 2;
        const int centreY = top + rectangle.Height / 2;
        const bool left = centreX * 2 < (int)drawableWidth;
        const bool upper = centreY * 2 < (int)drawableHeight;
        return (upper ? 0 : 2) + (left ? 0 : 1);
}

/// A one-pixel rectangle at a logical corner, in D3D9 top-left pixels.
GlesRect logical_corner(int corner, unsigned width, unsigned height)
{
        const int x = (corner == 1 || corner == 3) ? (int)width - 1 : 0;
        const int y = (corner >= 2) ? (int)height - 1 : 0;
        return GlesRect(x, y, 1, 1);
}

/// The source texture coordinate of a logical corner.  The offscreen frame is a framebuffer, so
/// its v axis has the logical top at v=1 (Gles_Rotate_Rect flips Y once when the frame is drawn).
void logical_uv(int corner, float &u, float &v)
{
        u = (corner == 1 || corner == 3) ? 1.0f : 0.0f;
        v = (corner >= 2) ? 0.0f : 1.0f;
}

/// The NDC position of a physical corner of the drawable, in the presentation triangle's space.
void corner_ndc(int corner, float &x, float &y)
{
        x = (corner == 1 || corner == 3) ? 1.0f : -1.0f;
        y = (corner >= 2) ? -1.0f : 1.0f;
}

bool near(float a, float b)
{
        const float difference = a - b;
        return difference <= 1e-5f && difference >= -1e-5f;
}

/// Checks one (logical, drawable, rotation) case: the four labels through the rectangle path, and
/// the same four through the presentation UVs.  Prints the calibration table for the case.
void check_case(const char *name, unsigned logicalWidth, unsigned logicalHeight,
        unsigned drawableWidth, unsigned drawableHeight, unsigned rotation)
{
        const GlesTargetGeometry geometry = Gles_Target_Geometry(logicalWidth, logicalHeight,
                drawableWidth, drawableHeight, rotation);
        expect(geometry.Known, "the geometry of a non-empty frame is known");
        if (!geometry.Known) {
                return;
        }

        printf("rotation %3u  %s  logical %ux%u -> drawable %ux%u  canvas %ux%u  placement %d,%d,%d,%d\n",
                rotation, name, logicalWidth, logicalHeight, drawableWidth, drawableHeight,
                geometry.Width, geometry.Height, geometry.Placement.X, geometry.Placement.Y,
                geometry.Placement.Width, geometry.Placement.Height);

        const GlesUvTransform uv = Gles_Rotation_Uv(rotation);

        for (int logical = 0; logical < 4; ++logical) {
                const GlesRect mapped = Gles_Map_Rect_To_Target(logical_corner(logical,
                        logicalWidth, logicalHeight), logicalWidth, logicalHeight,
                        geometry.Placement, geometry.Width, geometry.Height, rotation);
                const int landed = physical_corner(mapped, drawableWidth, drawableHeight);
                const int wanted = expected_corner(rotation, logical);

                char what[160];
                snprintf(what, sizeof(what), "%s: %s lands at %s", name, kLabels[logical],
                        kLabels[wanted]);
                expect(landed == wanted, what);

                // The same corner through the presentation triangle: the drawable corner it landed
                // in must sample the logical corner's own texel.
                float sx = 0.0f, sy = 0.0f, u = 0.0f, v = 0.0f, su = 0.0f, sv = 0.0f;
                corner_ndc(landed, sx, sy);
                logical_uv(logical, su, sv);
                u = sx * uv.Xx + sy * uv.Xy + uv.OffsetX;
                v = sx * uv.Yx + sy * uv.Yy + uv.OffsetY;
                snprintf(what, sizeof(what),
                        "%s: the presentation of %s samples its own corner (got %.3f,%.3f want %.3f,%.3f)",
                        name, kLabels[logical], u, v, su, sv);
                expect(near(u, su) && near(v, sv), what);

                printf("    %-12s -> %-12s  uv %.1f,%.1f\n", kLabels[logical], kLabels[landed], u, v);
        }

        // A full logical frame fills the rotated placement exactly: the same area, no stretch and
        // no double scale.
        const GlesRect full = Gles_Map_Rect_To_Target(
                GlesRect(0, 0, (int)logicalWidth, (int)logicalHeight), logicalWidth, logicalHeight,
                geometry.Placement, geometry.Width, geometry.Height, rotation);
        const long long placedArea = (long long)geometry.Placement.Width * geometry.Placement.Height;
        const long long mappedArea = (long long)full.Width * full.Height;
        expect(placedArea == mappedArea, "a full frame keeps the fitted area through the turn");

        // The canvas turns into the physical drawable: 90/270 swap the axes, 0/180 do not.
        const bool swapped = (rotation % 180) == 90;
        expect(geometry.Width == (swapped ? drawableHeight : drawableWidth)
                        && geometry.Height == (swapped ? drawableWidth : drawableHeight),
                "the canvas is the drawable, with its axes swapped only at 90/270");
}

void test_quarter_turns_land_the_labels()
{
        // Landscape frame on a landscape drawable: the Adreno case from the device capture, where
        // the drawable is already oriented and no renderer turn is applied.
        check_case("landscape/landscape", 800, 600, 2390, 1077, 0);
        // The same drawable with the opposite turn: landscape and reverse landscape have the same
        // aspect ratio and are not the same orientation, so the labels must move.
        check_case("landscape/landscape reversed", 800, 600, 2390, 1077, 180);
        // A portrait drawable for a landscape frame (a foldable or a large screen whose system
        // ignored the landscape lock): the frame has to be turned into it.
        check_case("landscape/portrait", 800, 600, 1200, 2640, 90);
        check_case("landscape/portrait other way", 800, 600, 1200, 2640, 270);
        // A portrait frame on a landscape drawable, and an exact-size frame.
        check_case("portrait/landscape", 600, 800, 2390, 1077, 90);
        check_case("exact", 800, 600, 800, 600, 0);
        check_case("exact portrait", 600, 800, 600, 800, 0);
}

void test_no_reflection()
{
        for (unsigned rotation = 0; rotation < 360; rotation += 90) {
                const GlesUvTransform uv = Gles_Rotation_Uv(rotation);
                const float determinant = uv.Xx * uv.Yy - uv.Xy * uv.Yx;
                char what[96];
                snprintf(what, sizeof(what), "rotation %u is a turn (determinant +0.25), not a mirror",
                        rotation);
                expect(near(determinant, 0.25f), what);
        }
        // A quarter turn must actually turn: a diagonal-only transform would be a flip.
        const GlesUvTransform ninety = Gles_Rotation_Uv(90);
        expect(near(ninety.Xy, -0.5f) && near(ninety.Yx, 0.5f),
                "90 degrees maps the axes onto each other");
        const GlesUvTransform twoSeventy = Gles_Rotation_Uv(270);
        expect(near(twoSeventy.Xy, 0.5f) && near(twoSeventy.Yx, -0.5f),
                "270 degrees maps them the other way");
        expect(near(ninety.Xy, -twoSeventy.Xy) && near(ninety.Yx, -twoSeventy.Yx),
                "90 and 270 are different turns, not the same one");
}

void test_offscreen_target_keeps_logical_orientation()
{
        // An offscreen framebuffer is the logical frame's own pixels: no surface rotation is applied
        // to it, only the D3D9 top-left -> GL bottom-left flip.  The turn belongs to the present.
        const unsigned width = 800, height = 600;
        const GlesRect full(0, 0, (int)width, (int)height);
        const GlesRect placed(0, 0, (int)width, (int)height);
        const GlesRect mapped = Gles_Map_Rect_To_Target(GlesRect(10, 20, 40, 30), width, height,
                placed, width, height, 0);
        const GlesRect flipped = Gles_Flip_Rect_Y(GlesRect(10, 20, 40, 30), (int)height);
        expect(mapped.X == flipped.X && mapped.Y == flipped.Y && mapped.Width == flipped.Width
                        && mapped.Height == flipped.Height,
                "an offscreen target maps by the Y flip alone");
        const GlesRect mappedFull = Gles_Map_Rect_To_Target(full, width, height, placed, width,
                height, 0);
        expect(mappedFull.X == 0 && mappedFull.Y == 0 && mappedFull.Width == (int)width
                        && mappedFull.Height == (int)height,
                "a full offscreen frame fills its own target");
}

void test_rotation_authority()
{
        // One authority: the surface rotation is the rotation source's answer, and the source names
        // the input that decided it.
        expect(Gles_Rotation_Source(800, 600, 2390, 1077, 90) == GLES_ROTATION_SOURCE_DRAWABLE,
                "landscape on landscape is decided by the drawable");
        expect(Gles_Surface_Rotation(800, 600, 2390, 1077, 90) == 0,
                "landscape on landscape applies no turn");
        expect(Gles_Rotation_Source(800, 600, 1200, 2640, 90) == GLES_ROTATION_SOURCE_DISPLAY,
                "landscape on portrait is decided by the display delta");
        expect(Gles_Surface_Rotation(800, 600, 1200, 2640, 90) == 90,
                "the display delta is the turn applied");
        expect(Gles_Rotation_Source(800, 600, 1200, 2640, 0) == GLES_ROTATION_SOURCE_FALLBACK,
                "no quarter-turn delta on a swapped drawable is the fallback");
        expect(Gles_Surface_Rotation(800, 600, 1200, 2640, 0) == 90,
                "the fallback turn is 90");
        expect(Gles_Rotation_Source(0, 600, 1200, 2640, 90) == GLES_ROTATION_SOURCE_UNKNOWN,
                "a zero dimension decides nothing");
        expect(Gles_Surface_Rotation(0, 600, 1200, 2640, 90) == 0,
                "a zero dimension applies no turn");

        // The names are what the device log prints; they must not drift from the enum.
        expect(Gles_Rotation_Source_Name(GLES_ROTATION_SOURCE_DRAWABLE) != NULL
                        && Gles_Rotation_Source_Name(GLES_ROTATION_SOURCE_DISPLAY) != NULL
                        && Gles_Rotation_Source_Name(GLES_ROTATION_SOURCE_FALLBACK) != NULL
                        && Gles_Rotation_Source_Name(GLES_ROTATION_SOURCE_UNKNOWN) != NULL,
                "every rotation source has a name for the log");
}

void test_letterboxed_turn()
{
        // A 4:3 frame on a 16:9 portrait drawable: the frame is pillarboxed in the canvas, and the
        // bars turn with it.  The corners still land in the drawable's corners, not in the bars.
        check_case("letterboxed 90", 800, 600, 1080, 1920, 90);
        check_case("letterboxed 270", 800, 600, 1080, 1920, 270);
}

} // namespace

int main()
{
        test_quarter_turns_land_the_labels();
        test_no_reflection();
        test_offscreen_target_keeps_logical_orientation();
        test_rotation_authority();
        test_letterboxed_turn();
        if (g_failures != 0) {
                printf("%u of %u checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u GLES orientation checks\n", g_checks);
        return 0;
}
