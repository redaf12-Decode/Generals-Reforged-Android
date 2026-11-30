// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The 2D cases the graphics test draws: a solid rectangle, a filled progress bar, an outlined
// rectangle, a textured image, text, alpha blending, and a viewport that scales what is drawn.
//
// They are the shapes the interface is made of - winFillRect, winOpenRect, an image, a glyph, a
// fading panel - and they are checked by reading the pixels back, so "the loading screen is visible"
// can be answered by the device rather than assumed.  None of them needs terrain, a model or a
// lighting shader: a 2D draw that depends on those is a bug, and this test says so by drawing
// nothing else.
//
// The plan and the verdict are pure (see GlesProbe2D.cpp); the device only draws what the plan says
// and hands back the pixels, so the expectations can be checked on a host as well as on a phone.

#ifndef GLESPROBE2D_H
#define GLESPROBE2D_H

#include <string>

/// One quad: a rectangle in the target, top-left origin.  In the target's pixels when the case is
/// pre-transformed, in [-1,1] when it is not.
struct Probe2DQuad
{
        float X0, Y0, X1, Y1;
        unsigned Colour;   // 0xAARRGGBB
        int Texture;       // -1 untextured, 1 the image, 2 the glyph sheet
        float U0, V0, U1, V1;
};

/// One pixel the case promises, with the tolerance a driver's rounding is allowed.
struct Probe2DSample
{
        int X, Y;
        unsigned Expected;
        unsigned Tolerance;
        const char *What;
};

/// A case: a background, a viewport, one blend mode, the quads to draw and the pixels to check.
struct Probe2DCase
{
        const char *Name;
        /// The quads are in [-1,1] and go through the viewport, as the 3D path does, instead of being
        /// pre-transformed screen pixels.
        bool PreTransformedInverse;
        int Viewport[4];   // x, y, width, height in the target
        unsigned Background;
        Probe2DQuad Quads[4];
        unsigned QuadCount;
        bool AlphaBlend;
        Probe2DSample Samples[3];
        unsigned SampleCount;
};

/// The cases, in the order the report lists them.  The pointer stays valid for the process.
const Probe2DCase *Probe2D_Cases(unsigned &count);

/// The square target the cases are drawn into.
unsigned Probe2D_Target_Size();

/// The colour a source over a destination comes to with straight alpha, as the blend state does it.
unsigned Probe2D_Blend(unsigned source, unsigned destination);

/// The texel of a case's texture, for the device to fill the texture with and the plan to expect.
/// 0xAARRGGBB; alpha 0 is transparent.
unsigned Probe2D_Texture_Colour(unsigned texture, int x, int y);

/// Checks the samples of one case against a read-back of the target, 0xAARRGGBB per pixel, rows
/// from the top.  False with the first sample that did not match, named.
bool Probe2D_Verify(const Probe2DCase &probeCase, const unsigned *pixels, unsigned width, unsigned height,
        std::string &failure);

#endif // GLESPROBE2D_H
