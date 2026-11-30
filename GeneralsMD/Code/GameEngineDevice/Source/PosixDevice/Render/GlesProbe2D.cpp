// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The 2D cases the graphics test draws and checks.  See GlesProbe2D.h.
//
// Everything here is geometry and arithmetic over a pixel buffer, so the plan and its verdict can be
// read on a host; the device only has to draw what the plan says and hand back the pixels.

#include "GlesProbe2D.h"

#include <stdio.h>

#include <math.h>

namespace {

/// 64x64: small enough to read back every case, large enough that a bar's edge is not a rounding.
const int kTargetSize = 64;

/// A quad is a pixel rectangle in the target, top-left origin, in the target's own pixels when the
/// case is pre-transformed and in [-1,1] when it is not.
Probe2DQuad Quad(float x0, float y0, float x1, float y1, unsigned colour, int texture,
        float u0, float v0, float u1, float v1)
{
        Probe2DQuad quad = {};
        quad.X0 = x0;
        quad.Y0 = y0;
        quad.X1 = x1;
        quad.Y1 = y1;
        quad.Colour = colour;
        quad.Texture = texture;
        quad.U0 = u0;
        quad.V0 = v0;
        quad.U1 = u1;
        quad.V1 = v1;
        return quad;
}

Probe2DQuad Untextured(float x0, float y0, float x1, float y1, unsigned colour)
{
        return Quad(x0, y0, x1, y1, colour, -1, 0.0f, 0.0f, 1.0f, 1.0f);
}

Probe2DSample Sample(int x, int y, unsigned expected, unsigned tolerance, const char *what)
{
        Probe2DSample sample = {};
        sample.X = x;
        sample.Y = y;
        sample.Expected = expected;
        sample.Tolerance = tolerance;
        sample.What = what;
        return sample;
}

const unsigned kBlack = 0xFF000000u;
const unsigned kRed = 0xFFFF0000u;
const unsigned kGreen = 0xFF00FF00u;
const unsigned kBlue = 0xFF0000FFu;
const unsigned kWhite = 0xFFFFFFFFu;

/// The cases, in the order the report lists them.  The textures are made by the device from
/// Probe2D_Texture_Colour: 0 is untextured, 1 is the image, 2 is the glyph sheet.
const Probe2DCase kCases[] = {
        {
                "solid rectangle", false, { 0, 0, kTargetSize, kTargetSize }, kBlack,
                { Untextured(8.0f, 8.0f, 56.0f, 56.0f, 0xFF2050C0u) }, 1, false,
                { Sample(32, 32, 0xFF2050C0u, 2, "the rectangle's fill"),
                  Sample(2, 2, kBlack, 2, "the corner outside it") }, 2,
        },
        {
                // A bar 48 pixels wide with its fill at a third: the shape the load screen's progress
                // bar is, drawn the way winFillRect draws it.
                "filled progress bar", false, { 0, 0, kTargetSize, kTargetSize }, 0xFF101010u,
                { Untextured(8.0f, 24.0f, 56.0f, 40.0f, 0xFF202020u),
                  Untextured(9.0f, 25.0f, 25.0f, 39.0f, 0xFF30C040u) }, 2, false,
                { Sample(16, 32, 0xFF30C040u, 2, "the bar's fill at a third"),
                  Sample(45, 32, 0xFF202020u, 2, "the empty part of the bar") }, 2,
        },
        {
                "outlined rectangle", false, { 0, 0, kTargetSize, kTargetSize }, kBlack,
                { Untextured(8.0f, 8.0f, 56.0f, 10.0f, kWhite),
                  Untextured(8.0f, 54.0f, 56.0f, 56.0f, kWhite),
                  Untextured(8.0f, 10.0f, 10.0f, 54.0f, kWhite),
                  Untextured(54.0f, 10.0f, 56.0f, 54.0f, kWhite) }, 4, false,
                { Sample(32, 9, kWhite, 2, "the top edge"),
                  Sample(32, 32, kBlack, 2, "the hollow inside") }, 2,
        },
        {
                "textured image", false, { 0, 0, kTargetSize, kTargetSize }, kBlack,
                { Quad(8.0f, 8.0f, 56.0f, 56.0f, kWhite, 1, 0.0f, 0.0f, 1.0f, 1.0f) }, 1, false,
                { Sample(12, 12, kGreen, 2, "the image's green corner"),
                  Sample(16, 32, kRed, 2, "the image's left half"),
                  Sample(48, 32, kBlue, 2, "the image's right half") }, 3,
        },
        {
                // A glyph sheet: transparent but for one opaque mark.  Text is a textured quad with
                // alpha, so this is the GUI's text path with the font's atlas standing in.
                "text", false, { 0, 0, kTargetSize, kTargetSize }, kBlack,
                { Quad(8.0f, 8.0f, 56.0f, 56.0f, kWhite, 2, 0.0f, 0.0f, 1.0f, 1.0f) }, 1, true,
                { Sample(19, 19, kWhite, 2, "a glyph's stroke"),
                  Sample(44, 44, kBlack, 2, "the transparent space beside it") }, 2,
        },
        {
                // Half white over blue: the blend the GUI uses for every fading panel and tooltip.
                "alpha blending", false, { 0, 0, kTargetSize, kTargetSize }, kBlue,
                { Untextured(8.0f, 8.0f, 56.0f, 56.0f, 0x80FFFFFFu) }, 1, true,
                { Sample(32, 32, Probe2D_Blend(0x80FFFFFFu, kBlue), 4, "the blended rectangle"),
                  Sample(2, 2, kBlue, 2, "the background it did not cover") }, 2,
        },
        {
                // The quad is the whole of the view in [-1,1]; the viewport is half the target, so
                // half of the target must keep the background and the other half must be the colour.
                "viewport and scaling", true, { 0, 0, 32, 64 }, kBlack,
                { Untextured(-1.0f, 1.0f, 1.0f, -1.0f, 0xFFC05020u) }, 1, false,
                { Sample(16, 32, 0xFFC05020u, 2, "inside the viewport"),
                  Sample(48, 32, kBlack, 2, "outside the viewport") }, 2,
        },
};

const size_t kCaseCount = sizeof(kCases) / sizeof(kCases[0]);

} // namespace

unsigned Probe2D_Target_Size()
{
        return (unsigned)kTargetSize;
}

const Probe2DCase *Probe2D_Cases(unsigned &count)
{
        count = (unsigned)kCaseCount;
        return kCases;
}

unsigned Probe2D_Blend(unsigned source, unsigned destination)
{
        const unsigned sourceAlpha = (source >> 24) & 0xFF;
        const unsigned inverse = 255 - sourceAlpha;
        unsigned result = 0;
        for (unsigned shift = 0; shift < 24; shift += 8) {
                const unsigned from = (source >> shift) & 0xFF;
                const unsigned onto = (destination >> shift) & 0xFF;
                const unsigned channel = (from * sourceAlpha + onto * inverse + 127) / 255;
                result |= (channel > 255 ? 255 : channel) << shift;
        }
        return result | 0xFF000000u;
}

unsigned Probe2D_Texture_Colour(unsigned texture, int x, int y)
{
        if (x < 0 || y < 0 || x >= kTargetSize || y >= kTargetSize) {
                return 0;
        }
        if (texture == 1) {
                // The image: a green corner over a red left half and a blue right half.
                if (x < 16 && y < 16) {
                        return kGreen;
                }
                return x < kTargetSize / 2 ? kRed : kBlue;
        }
        if (texture == 2) {
                // The glyph sheet: one opaque mark on transparency, the way a font's page arrives.
                if (x >= 14 && x < 20 && y >= 14 && y < 20) {
                        return kWhite;
                }
                return 0x00000000u;
        }
        return kWhite;
}

bool Probe2D_Verify(const Probe2DCase &probeCase, const unsigned *pixels, unsigned width, unsigned height,
        std::string &failure)
{
        if (pixels == NULL || width == 0 || height == 0) {
                failure = "the read-back had no pixels";
                return false;
        }
        for (unsigned i = 0; i < probeCase.SampleCount; ++i) {
                const Probe2DSample &sample = probeCase.Samples[i];
                if (sample.X < 0 || sample.Y < 0 || (unsigned)sample.X >= width || (unsigned)sample.Y >= height) {
                        failure = std::string("a sample point is outside the target: ") + sample.What;
                        return false;
                }
                const unsigned pixel = pixels[(size_t)sample.Y * width + (size_t)sample.X];
                bool matched = true;
                for (unsigned shift = 0; shift < 24; shift += 8) {
                        const int actual = (int)((pixel >> shift) & 0xFF);
                        const int expected = (int)((sample.Expected >> shift) & 0xFF);
                        const int difference = actual > expected ? actual - expected : expected - actual;
                        if (difference > (int)sample.Tolerance) {
                                matched = false;
                        }
                }
                if (!matched) {
                        char text[192];
                        snprintf(text, sizeof(text), "%s: pixel (%d,%d) is 0x%08x, expected 0x%08x", sample.What,
                                sample.X, sample.Y, pixel, sample.Expected);
                        failure = text;
                        return false;
                }
        }
        return true;
}
