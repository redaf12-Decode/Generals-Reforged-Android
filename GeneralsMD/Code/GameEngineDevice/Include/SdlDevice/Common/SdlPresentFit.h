// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The rectangle a frame takes on the surface it is presented to.
//
// On a phone the window is always the panel, while the render size is whatever the launcher's
// resolution drops down names, so a 4:3 frame on a 20:9 panel has to be placed on it: at the
// frame's own shape with black bars beside it (the default), or stretched over the whole surface,
// which is the launcher's second choice for a player who would rather fill the screen.  Both
// renderers place the frame by this one rule, so one resolution and one choice give one picture
// whichever backend is chosen.  Pure, so the host tests can check it.

#ifndef SDL_PRESENT_FIT_H
#define SDL_PRESENT_FIT_H

#include <algorithm>
#include <stdint.h>

struct SdlPresentRect
{
        unsigned int X;
        unsigned int Y;
        unsigned int Width;
        unsigned int Height;

        SdlPresentRect() : X(0), Y(0), Width(0), Height(0) {}
        SdlPresentRect(unsigned int x, unsigned int y, unsigned int width, unsigned int height)
                : X(x), Y(y), Width(width), Height(height) {}

        bool empty() const { return Width == 0 || Height == 0; }
};

/// Where the frame goes on the surface: the largest rectangle with the frame's aspect that fits in
/// it, centred, or the whole surface when the player asked for the picture to fill it.  The integer
/// rule is Gles_Fit_Rect's to the pixel, so a fallback and this present cannot differ by a bar.
/// A zero-sized frame or surface gives an empty rectangle rather than a divide by zero.
inline SdlPresentRect Sdl_Present_Fit_Rect(unsigned int frameWidth, unsigned int frameHeight,
        unsigned int targetWidth, unsigned int targetHeight, bool keepAspect)
{
        if (frameWidth == 0 || frameHeight == 0 || targetWidth == 0 || targetHeight == 0) {
                return SdlPresentRect();
        }
        if (!keepAspect) {
                return SdlPresentRect(0, 0, targetWidth, targetHeight);
        }
        const uint64_t frameW = frameWidth;
        const uint64_t frameH = frameHeight;
        const uint64_t targetW = targetWidth;
        const uint64_t targetH = targetHeight;
        uint64_t width = 0;
        uint64_t height = 0;
        if (frameW * targetH <= frameH * targetW) {
                height = targetH;
                width = frameW * targetH / frameH;
        } else {
                width = targetW;
                height = frameH * targetW / frameW;
        }
        width = std::max<uint64_t>(width, 1);
        height = std::max<uint64_t>(height, 1);
        width = std::min<uint64_t>(width, targetW);
        height = std::min<uint64_t>(height, targetH);
        return SdlPresentRect((unsigned int)((targetW - width) / 2),
                (unsigned int)((targetH - height) / 2), (unsigned int)width, (unsigned int)height);
}

/// A window point in the frame's pixels: the inverse of the placement above, in floats so a finger
/// keeps its sub-pixel motion.  Keeping the aspect, a point in the bars beside the picture is the
/// picture's own edge, so a tap on the glass outside the menu is the menu's border and not a point
/// off its left side; stretched, the whole window is the picture and the mapping is a plain scale.
inline void Sdl_Present_Window_To_Frame(float windowX, float windowY, int windowWidth, int windowHeight,
        int frameWidth, int frameHeight, bool keepAspect, float &frameX, float &frameY)
{
        frameX = windowX;
        frameY = windowY;
        const SdlPresentRect fit = Sdl_Present_Fit_Rect(frameWidth > 0 ? (unsigned int)frameWidth : 0u,
                frameHeight > 0 ? (unsigned int)frameHeight : 0u, windowWidth > 0 ? (unsigned int)windowWidth : 0u,
                windowHeight > 0 ? (unsigned int)windowHeight : 0u, keepAspect);

        if (!fit.empty()) {
                frameX = (windowX - (float)fit.X) * frameWidth / (float)fit.Width;
                frameY = (windowY - (float)fit.Y) * frameHeight / (float)fit.Height;
        } else {
                if (windowWidth > 0 && frameWidth > 0) {
                        frameX = windowX * frameWidth / windowWidth;
                }
                if (windowHeight > 0 && frameHeight > 0) {
                        frameY = windowY * frameHeight / windowHeight;
                }
        }
        if (frameWidth > 0) {
                frameX = std::max(0.0f, std::min(frameX, (float)(frameWidth - 1)));
        }
        if (frameHeight > 0) {
                frameY = std::max(0.0f, std::min(frameY, (float)(frameHeight - 1)));
        }
}

#endif // SDL_PRESENT_FIT_H
