// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// Pure rectangle rules for the GLES target geometry.
//
// D3D9 names a viewport, scissor or clear rectangle in the logical render target's top-left pixels.
// GL names a viewport and scissor in the actual drawable's bottom-left pixels.  When the logical
// target is not the drawable (a letterboxed present, a rotated surface or an FBO fallback), the
// rectangle has to be placed and scaled before the Y flip.  Keeping that arithmetic here lets the
// host tests check it without a device.

#ifndef GLES_VIEWPORT_H
#define GLES_VIEWPORT_H

#include <algorithm>
#include <stdint.h>

struct GlesRect
{
        int X;
        int Y;
        int Width;
        int Height;

        GlesRect() : X(0), Y(0), Width(0), Height(0) {}
        GlesRect(int x, int y, int width, int height) : X(x), Y(y), Width(width), Height(height) {}

        bool empty() const { return Width <= 0 || Height <= 0; }
};

/// The largest rectangle with the source aspect that fits in the destination, centred.  A
/// zero-sized source or destination gives an empty rectangle rather than a division by zero.
inline GlesRect Gles_Fit_Rect(unsigned sourceWidth, unsigned sourceHeight, unsigned destinationWidth,
        unsigned destinationHeight)
{
        if (sourceWidth == 0 || sourceHeight == 0 || destinationWidth == 0 || destinationHeight == 0) {
                return GlesRect();
        }
        const uint64_t sourceW = sourceWidth;
        const uint64_t sourceH = sourceHeight;
        const uint64_t destinationW = destinationWidth;
        const uint64_t destinationH = destinationHeight;
        uint64_t width = 0;
        uint64_t height = 0;
        if (sourceW * destinationH <= sourceH * destinationW) {
                height = destinationH;
                width = sourceW * destinationH / sourceH;
        } else {
                width = destinationW;
                height = sourceH * destinationW / sourceW;
        }
        width = std::max<uint64_t>(width, 1);
        height = std::max<uint64_t>(height, 1);
        width = std::min<uint64_t>(width, destinationW);
        height = std::min<uint64_t>(height, destinationH);
        return GlesRect((int)((destinationW - width) / 2), (int)((destinationH - height) / 2),
                (int)width, (int)height);
}

/// Scales a rectangle from a logical target into its placement in the actual GL target.  The
/// placement is top-left in both spaces; the caller flips Y once, after this mapping.
inline GlesRect Gles_Scale_Rect(const GlesRect &source, unsigned sourceWidth, unsigned sourceHeight,
        const GlesRect &placement)
{
        if (source.empty() || sourceWidth == 0 || sourceHeight == 0 || placement.empty()) {
                return GlesRect();
        }
        const uint64_t x1 = (uint64_t)(uint32_t)source.X;
        const uint64_t y1 = (uint64_t)(uint32_t)source.Y;
        const uint64_t x2 = x1 + (uint64_t)(uint32_t)source.Width;
        const uint64_t y2 = y1 + (uint64_t)(uint32_t)source.Height;
        const uint64_t destinationX1 = (uint64_t)(uint32_t)placement.X + x1 * (uint64_t)placement.Width / sourceWidth;
        const uint64_t destinationX2 = (uint64_t)(uint32_t)placement.X + x2 * (uint64_t)placement.Width / sourceWidth;
        const uint64_t destinationY1 = (uint64_t)(uint32_t)placement.Y + y1 * (uint64_t)placement.Height / sourceHeight;
        const uint64_t destinationY2 = (uint64_t)(uint32_t)placement.Y + y2 * (uint64_t)placement.Height / sourceHeight;
        const uint64_t width = destinationX2 > destinationX1 ? destinationX2 - destinationX1 : 1;
        const uint64_t height = destinationY2 > destinationY1 ? destinationY2 - destinationY1 : 1;
        return GlesRect((int)destinationX1, (int)destinationY1, (int)width, (int)height);
}

/// D3D9's top-left rectangle to GL's bottom-left rectangle in a target of this height.
inline GlesRect Gles_Flip_Rect_Y(const GlesRect &rectangle, int targetHeight)
{
        if (rectangle.empty()) {
                return GlesRect();
        }
        return GlesRect(rectangle.X, targetHeight - rectangle.Y - rectangle.Height,
                rectangle.Width, rectangle.Height);
}

#endif
