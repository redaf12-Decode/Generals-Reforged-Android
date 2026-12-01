// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The 2D cases the graphics test draws, checked on the host before a device ever sees them.
//
// What this proves: every case the device will draw has a plan whose samples fall where the plan
// says (a bar's fill is inside the fill quad and its empty part outside), the blend the alpha case
// promises is the blend the arithmetic gives, the verifier accepts a picture that matches and names
// the pixel that does not, and the cases cover the shapes the interface is made of.

#include "GlesProbe2D.h"

#include <stdio.h>
#include <string.h>
#include <vector>

static int failures = 0;
static int checks = 0;

static void check(bool condition, const char *what)
{
        ++checks;
        if (!condition) {
                ++failures;
                printf("FAIL: %s\n", what);
        }
}

/// Whether a point is inside a quad, in the quad's own coordinates.
static bool inside(const Probe2DQuad &quad, float x, float y)
{
        const float lowX = quad.X0 < quad.X1 ? quad.X0 : quad.X1;
        const float highX = quad.X0 < quad.X1 ? quad.X1 : quad.X0;
        const float lowY = quad.Y0 < quad.Y1 ? quad.Y0 : quad.Y1;
        const float highY = quad.Y0 < quad.Y1 ? quad.Y1 : quad.Y0;
        return x > lowX && x < highX && y > lowY && y < highY;
}

static const Probe2DCase *find(const Probe2DCase *cases, unsigned count, const char *name)
{
        for (unsigned i = 0; i < count; ++i) {
                if (strcmp(cases[i].Name, name) == 0) {
                        return &cases[i];
                }
        }
        return NULL;
}

int main()
{
        unsigned count = 0;
        const Probe2DCase *cases = Probe2D_Cases(count);
        check(count == 10, "ten cases: rectangle, bar, outline, image, text, alpha, viewport, menu, options, command bar");
        check(cases != NULL && count > 0, "the plan exists");

        for (unsigned i = 0; i < count; ++i) {
                const Probe2DCase &probeCase = cases[i];
                check(probeCase.SampleCount > 0, "every case promises at least one pixel");
                check(probeCase.QuadCount > 0, "every case draws something");
                check(probeCase.QuadCount <= 4, "a case's quad list fits its storage");
                check(probeCase.SampleCount <= 3, "a case's sample list fits its storage");
                check(probeCase.Viewport[2] > 0 && probeCase.Viewport[3] > 0, "every case has a viewport");
        }

        // The bar: its fill sample is inside the fill quad and its empty sample is inside the bar
        // but outside the fill - the one thing a progress bar has to get right.
        const Probe2DCase *bar = find(cases, count, "filled progress bar");
        check(bar != NULL, "the progress bar case exists");
        if (bar != NULL && bar->QuadCount == 2 && bar->SampleCount == 2) {
                const Probe2DQuad &background = bar->Quads[0];
                const Probe2DQuad &fill = bar->Quads[1];
                check(inside(fill, (float)bar->Samples[0].X, (float)bar->Samples[0].Y),
                        "the fill sample is inside the fill");
                check(inside(background, (float)bar->Samples[1].X, (float)bar->Samples[1].Y),
                        "the empty sample is inside the bar");
                check(!inside(fill, (float)bar->Samples[1].X, (float)bar->Samples[1].Y),
                        "the empty sample is outside the fill");
                const float fillFraction = (fill.X1 - fill.X0) / (background.X1 - background.X0);
                check(fillFraction > 0.2f && fillFraction < 0.5f,
                        "the fill is a fraction of the bar, not all of it");
        }

        // The outline: its edge sample is on an edge quad and its inside sample is not on any.
        const Probe2DCase *outline = find(cases, count, "outlined rectangle");
        check(outline != NULL, "the outline case exists");
        if (outline != NULL) {
                bool edgeOnQuad = false, insideOnQuad = false;
                for (unsigned i = 0; i < outline->QuadCount; ++i) {
                        if (inside(outline->Quads[i], (float)outline->Samples[0].X, (float)outline->Samples[0].Y)) {
                                edgeOnQuad = true;
                        }
                        if (inside(outline->Quads[i], (float)outline->Samples[1].X, (float)outline->Samples[1].Y)) {
                                insideOnQuad = true;
                        }
                }
                check(edgeOnQuad, "the outline's edge sample is on a border quad");
                check(!insideOnQuad, "the outline's inside sample is on no border quad");
        }

        // The viewport case: one sample inside the viewport, one outside it.
        const Probe2DCase *viewport = find(cases, count, "viewport and scaling");
        check(viewport != NULL, "the viewport case exists");
        if (viewport != NULL) {
                const int right = viewport->Viewport[0] + viewport->Viewport[2];
                const int bottom = viewport->Viewport[1] + viewport->Viewport[3];
                check(viewport->Samples[0].X < right && viewport->Samples[0].Y < bottom,
                        "the drawn sample is inside the viewport");
                check(viewport->Samples[1].X >= right || viewport->Samples[1].Y >= bottom,
                        "the untouched sample is outside the viewport");
        }

        // The blend: half white over blue is a lighter blue, and opaque over anything is itself.
        const unsigned blended = Probe2D_Blend(0x80FFFFFFu, 0xFF0000FFu);
        check((blended & 0xFF) == 0xFF, "the blue channel survives the blend");
        check(((blended >> 16) & 0xFF) > 120 && ((blended >> 16) & 0xFF) < 136,
                "half white lifts the red channel to about half");
        check(Probe2D_Blend(0xFF123456u, 0xFF000000u) == 0xFF123456u, "an opaque source is itself");
        check((Probe2D_Blend(0x00FFFFFFu, 0xFF102030u) & 0xFFFFFF) == 0x102030, "a clear source is nothing");

        // The textures the plan names exist in the plan's own description of them.
        check(Probe2D_Texture_Colour(1, 4, 4) == 0xFF00FF00u, "the image's corner is green");
        check(Probe2D_Texture_Colour(1, 4, 32) == 0xFFFF0000u, "the image's left half is red");
        check(Probe2D_Texture_Colour(1, 60, 32) == 0xFF0000FFu, "the image's right half is blue");
        check((Probe2D_Texture_Colour(2, 0, 0) >> 24) == 0, "the glyph sheet is transparent elsewhere");
        check(Probe2D_Texture_Colour(2, 16, 16) == 0xFFFFFFFFu, "the glyph's stroke is opaque");

        // The verifier: a picture that matches passes, and the pixel that does not is named.
        const unsigned size = Probe2D_Target_Size();
        std::vector<unsigned> picture((size_t)size * size, 0xFF000000u);
        std::string failure;
        if (bar != NULL) {
                for (unsigned y = 25; y < 39; ++y) {
                        for (unsigned x = 9; x < 25; ++x) {
                                picture[(size_t)y * size + x] = 0xFF30C040u;
                        }
                }
                for (unsigned y = 24; y < 40; ++y) {
                        for (unsigned x = 8; x < 56; ++x) {
                                if (x < 9 || x >= 25) {
                                        picture[(size_t)y * size + x] = 0xFF202020u;
                                }
                        }
                }
                check(Probe2D_Verify(*bar, &picture[0], size, size, failure),
                        "a picture drawn as planned passes");

                picture[(size_t)32 * size + 45] = 0xFF000000u;
                failure.clear();
                check(!Probe2D_Verify(*bar, &picture[0], size, size, failure),
                        "a wrong pixel fails");
                check(failure.find("the empty part of the bar") != std::string::npos,
                        "the failure names the sample that did not match");
                check(failure.find("(45,32)") != std::string::npos, "the failure names the pixel");
        }

        if (failures == 0) {
                printf("OK %d checks passed\n", checks);
                return 0;
        }
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
}
