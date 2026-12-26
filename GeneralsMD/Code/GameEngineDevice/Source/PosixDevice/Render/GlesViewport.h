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

/// The overlap of two top-left rectangles.  An empty result means the intersection has no pixels.
inline GlesRect Gles_Intersect_Rect(const GlesRect &first, const GlesRect &second)
{
        if (first.empty() || second.empty()) {
                return GlesRect();
        }
        const int64_t left = std::max<int64_t>(first.X, second.X);
        const int64_t top = std::max<int64_t>(first.Y, second.Y);
        const int64_t right = std::min<int64_t>((int64_t)first.X + first.Width,
                (int64_t)second.X + second.Width);
        const int64_t bottom = std::min<int64_t>((int64_t)first.Y + first.Height,
                (int64_t)second.Y + second.Height);
        if (right <= left || bottom <= top) {
                return GlesRect();
        }
        return GlesRect((int)left, (int)top, (int)(right - left), (int)(bottom - top));
}

/// A D3D9 viewport must have pixels and its right/bottom edges must fit in GLint.  Zero-sized
/// viewports are rejected by D3D9 and must not be turned into a driver call or a state change.
inline bool Gles_Viewport_Valid(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
        const uint64_t limit = 0x7fffffffu;
        if (width == 0 || height == 0 || x > limit || y > limit || width > limit || height > limit) {
                return false;
        }
        return (uint64_t)x + width <= limit && (uint64_t)y + height <= limit;
}

/// The four rectangles outside `inside` in a `width` x `height` canvas: top, bottom, left, right.
/// A rectangle can be empty; callers skip those.  Used for the default-framebuffer bars that D3D9's
/// viewport-confined Clear cannot touch.
inline void Gles_Outside_Rects(const GlesRect &inside, int width, int height, GlesRect rects[4])
{
        const int right = inside.X + inside.Width;
        const int bottom = inside.Y + inside.Height;
        rects[0] = GlesRect(0, 0, width, inside.Y);
        rects[1] = GlesRect(0, bottom, width, height - bottom);
        rects[2] = GlesRect(0, inside.Y, inside.X, inside.Height);
        rects[3] = GlesRect(right, inside.Y, width - right, inside.Height);
}

/// Clips a top-left rectangle to a canvas.  Negative origins and overhanging edges are clipped;
/// a rectangle with no remaining pixels is empty.  Used for present source/destination rectangles.
inline GlesRect Gles_Clamp_Rect(const GlesRect &rectangle, int width, int height)
{
        if (rectangle.empty() || width <= 0 || height <= 0) {
                return GlesRect();
        }
        const int64_t left = std::max<int64_t>(0, rectangle.X);
        const int64_t top = std::max<int64_t>(0, rectangle.Y);
        const int64_t right = std::min<int64_t>(width, (int64_t)rectangle.X + rectangle.Width);
        const int64_t bottom = std::min<int64_t>(height, (int64_t)rectangle.Y + rectangle.Height);
        if (right <= left || bottom <= top) {
                return GlesRect();
        }
        return GlesRect((int)left, (int)top, (int)(right - left), (int)(bottom - top));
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

/// SDL3's four display orientations expressed as the clockwise rotation from portrait.  A window
/// on a landscape-native device can still be at 180 degrees, and a portrait-native device with a
/// landscape window is at 90 or 270; width/height alone cannot distinguish those cases.
enum GlesSurfaceOrientation
{
        GLES_SURFACE_UNKNOWN = -1,
        GLES_SURFACE_PORTRAIT = 0,
        GLES_SURFACE_LANDSCAPE = 90,
        GLES_SURFACE_PORTRAIT_FLIPPED = 180,
        GLES_SURFACE_LANDSCAPE_FLIPPED = 270
};

/// Clockwise rotation from the display's natural orientation to its current orientation.
/// Returns -1 when either orientation is unknown or is not a quarter turn.
inline int Gles_Rotation_From_Orientation_Degrees(int naturalDegrees, int currentDegrees)
{
        if (naturalDegrees < 0 || currentDegrees < 0
                || naturalDegrees % 90 != 0 || currentDegrees % 90 != 0) {
                return -1;
        }
        int rotation = (currentDegrees % 360) - (naturalDegrees % 360);
        rotation %= 360;
        if (rotation < 0) {
                rotation += 360;
        }
        return rotation;
}

/// D3D9 top-left rectangle -> a GLES bottom-left viewport/scissor rectangle in the logical surface
/// canvas.  `targetWidth`/`targetHeight` are the unrotated canvas dimensions, so a 90/270 surface
/// has its physical width and height swapped by the caller.  The rotation is applied here, once.
inline GlesRect Gles_Rotate_Rect(const GlesRect &rectangle, unsigned rotation, int targetWidth,
        int targetHeight)
{
        if (rectangle.empty() || targetWidth <= 0 || targetHeight <= 0) {
                return GlesRect();
        }
        const int glX = rectangle.X;
        const int glY = targetHeight - rectangle.Y - rectangle.Height;
        switch (rotation % 360) {
        case 90:
                return GlesRect(glY, targetWidth - glX - rectangle.Width, rectangle.Height,
                        rectangle.Width);
        case 180:
                return GlesRect(targetWidth - glX - rectangle.Width,
                        targetHeight - glY - rectangle.Height, rectangle.Width, rectangle.Height);
        case 270:
                return GlesRect(targetHeight - glY - rectangle.Height, glX, rectangle.Height,
                        rectangle.Width);
        default:
                return GlesRect(glX, glY, rectangle.Width, rectangle.Height);
        }
}

/// Which input decided the effective rotation.  The device log prints this so a capture names the
/// source of the number instead of leaving a bare 0 or 90 to be guessed at.
enum GlesRotationSource
{
        GLES_ROTATION_SOURCE_UNKNOWN = 0,   // a dimension was zero
        GLES_ROTATION_SOURCE_DRAWABLE,      // the drawable already has the logical orientation
        GLES_ROTATION_SOURCE_DISPLAY,       // swapped drawable; the display delta chose the turn
        GLES_ROTATION_SOURCE_FALLBACK       // swapped drawable, no quarter-turn delta: 90 assumed
};

/// The rotation the renderer must apply to a logical frame for it to appear upright in the
/// drawable.  Android/SDL already orient a SurfaceView to the current display orientation: a
/// landscape logical frame on a landscape drawable needs no extra turn even when the panel's
/// natural orientation is portrait, and a landscape drawable is landscape at 0 or 180 degrees
/// alike - the SurfaceView has already been turned for both.  The display's natural-to-current
/// delta is only used to pick the direction when the drawable orientation genuinely differs from
/// the logical orientation.
///
/// This is the one authority for the effective rotation: Gles_Surface_Rotation answers from
/// Gles_Rotation_Source, and everything else (viewport, scissor, clear, present, UVs) takes the
/// answer from here rather than deciding again.
inline GlesRotationSource Gles_Rotation_Source(unsigned logicalWidth, unsigned logicalHeight,
        unsigned drawableWidth, unsigned drawableHeight, int displayRotation)
{
        if (logicalWidth == 0 || logicalHeight == 0 || drawableWidth == 0 || drawableHeight == 0) {
                return GLES_ROTATION_SOURCE_UNKNOWN;
        }
        const bool logicalLandscape = logicalWidth >= logicalHeight;
        const bool drawableLandscape = drawableWidth >= drawableHeight;
        if (logicalLandscape == drawableLandscape) {
                return GLES_ROTATION_SOURCE_DRAWABLE;
        }
        int rotation = displayRotation % 360;
        if (rotation < 0) {
                rotation += 360;
        }
        return (rotation == 90 || rotation == 270) ? GLES_ROTATION_SOURCE_DISPLAY
                : GLES_ROTATION_SOURCE_FALLBACK;
}

/// A stable name for the log and the tests.
inline const char *Gles_Rotation_Source_Name(GlesRotationSource source)
{
        switch (source) {
        case GLES_ROTATION_SOURCE_DRAWABLE: return "drawable_matches_logical";
        case GLES_ROTATION_SOURCE_DISPLAY: return "display_delta";
        case GLES_ROTATION_SOURCE_FALLBACK: return "swapped_drawable_fallback";
        default: return "unknown";
        }
}

inline unsigned Gles_Surface_Rotation(unsigned logicalWidth, unsigned logicalHeight,
        unsigned drawableWidth, unsigned drawableHeight, int displayRotation)
{
        switch (Gles_Rotation_Source(logicalWidth, logicalHeight, drawableWidth, drawableHeight,
                displayRotation)) {
        case GLES_ROTATION_SOURCE_DISPLAY: {
                int rotation = displayRotation % 360;
                if (rotation < 0) {
                        rotation += 360;
                }
                return (unsigned)rotation;
        }
        case GLES_ROTATION_SOURCE_FALLBACK:
                return 90u;
        default:
                return 0u;
        }
}

/// The drawable's canvas in the orientation the logical frame is drawn into.  A 90/270 turn swaps
/// the physical drawable's axes; a 0/180 turn does not.
inline void Gles_Rotated_Canvas(unsigned drawableWidth, unsigned drawableHeight, unsigned rotation,
        unsigned &width, unsigned &height)
{
        if (rotation % 180 == 90) {
                width = drawableHeight;
                height = drawableWidth;
        } else {
                width = drawableWidth;
                height = drawableHeight;
        }
}

/// The active target's geometry.  Width/Height are the GL target's pixel size; Placement is the
/// logical frame inside that target, in target top-left coordinates.  It fills the target, which is
/// the direct path's own scale-down; a frame smaller than the surface is composed offscreen and
/// placed by Gles_Present_Destination, on the same rule as the SDL_GPU present (SdlPresentFit.h).
struct GlesTargetGeometry
{
        unsigned Width;
        unsigned Height;
        GlesRect Placement;
        bool Known;

        GlesTargetGeometry() : Width(0), Height(0), Placement(), Known(false) {}
};

inline GlesTargetGeometry Gles_Target_Geometry(unsigned logicalWidth, unsigned logicalHeight,
        unsigned drawableWidth, unsigned drawableHeight, unsigned rotation)
{
        GlesTargetGeometry geometry;
        Gles_Rotated_Canvas(drawableWidth, drawableHeight, rotation, geometry.Width, geometry.Height);
        if (logicalWidth == 0 || logicalHeight == 0 || geometry.Width == 0 || geometry.Height == 0) {
                return geometry;
        }
        geometry.Placement = GlesRect(0, 0, (int)geometry.Width, (int)geometry.Height);
        geometry.Known = !geometry.Placement.empty();
        return geometry;
}

/// True when the default framebuffer can hold the frame directly: the drawable is at least as large
/// as the logical frame in both dimensions, and there is no rotation.  A smaller drawable is the
/// direct path (the viewport scales the frame into it); a larger one uses an offscreen target.
inline bool Gles_Direct_Frame_Usable(unsigned logicalWidth, unsigned logicalHeight,
        unsigned drawableWidth, unsigned drawableHeight, unsigned rotation)
{
        if (rotation != 0 || logicalWidth == 0 || logicalHeight == 0
                || drawableWidth == 0 || drawableHeight == 0) {
                return false;
        }
        return drawableWidth <= logicalWidth && drawableHeight <= logicalHeight;
}

/// A 2x2 UV transform plus an offset for a full-screen presentation triangle.  A diagonal scale
/// cannot express a 90/270-degree turn; the off-diagonal terms are required.
struct GlesUvTransform
{
        float Xx;
        float Xy;
        float Yx;
        float Yy;
        float OffsetX;
        float OffsetY;
};

/// The UV a presentation triangle's position samples, for a clockwise turn of the image.
///
/// The triangle's position is NDC (x right, y up).  The source is the offscreen frame's colour
/// texture, and its v axis runs the way every framebuffer's does: the engine draws the logical
/// top-left at the GL top-left (Gles_Rotate_Rect flips Y once), so v=1 is the logical top and
/// v=0 the logical bottom.  The screen point (x,y) must sample the source point that the turn
/// brings there:
///
///   rotation 0:   u =  0.5x + 0.5     v =  0.5y + 0.5
///   rotation 90:  u = -0.5y + 0.5     v =  0.5x + 0.5
///   rotation 180: u = -0.5x + 0.5     v = -0.5y + 0.5
///   rotation 270: u =  0.5y + 0.5     v = -0.5x + 0.5
///
/// Each row has determinant +0.25: every row is a rotation and never a reflection.  Negating one
/// term of the second row or of the fourth turns the presented image into its mirror, which looks
/// like a rotation on a symmetric test picture and is wrong on the game.
inline GlesUvTransform Gles_Rotation_Uv(unsigned rotation)
{
        GlesUvTransform transform = { 0.5f, 0.0f, 0.0f, 0.5f, 0.5f, 0.5f };
        switch (rotation % 360) {
        case 90:
                transform.Xx = 0.0f;
                transform.Xy = -0.5f;
                transform.Yx = 0.5f;
                transform.Yy = 0.0f;
                break;
        case 180:
                transform.Xx = -0.5f;
                transform.Xy = 0.0f;
                transform.Yx = 0.0f;
                transform.Yy = -0.5f;
                break;
        case 270:
                transform.Xx = 0.0f;
                transform.Xy = 0.5f;
                transform.Yx = -0.5f;
                transform.Yy = 0.0f;
                break;
        default:
                break;
        }
        return transform;
}

/// The same turn, restricted to a top-left source rectangle in a source texture of `sourceWidth` x
/// `sourceHeight`.  A full-source rectangle returns exactly Gles_Rotation_Uv(); a sub-rectangle
/// composes the turn with the rectangle's normalized bounds, so a present of a crop keeps the same
/// orientation instead of sampling the whole texture.  The v bounds are inverted because the source
/// framebuffer's v=1 is its logical top, as in Gles_Rotation_Uv().
inline GlesUvTransform Gles_Rotation_Uv_Rect(unsigned rotation, const GlesRect &source,
        unsigned sourceWidth, unsigned sourceHeight)
{
        GlesUvTransform transform = Gles_Rotation_Uv(rotation);
        if (source.empty() || sourceWidth == 0 || sourceHeight == 0) {
                return transform;
        }
        const float u0 = (float)source.X / (float)sourceWidth;
        const float u1 = (float)(source.X + source.Width) / (float)sourceWidth;
        const float v0 = 1.0f - (float)(source.Y + source.Height) / (float)sourceHeight;
        const float v1 = 1.0f - (float)source.Y / (float)sourceHeight;
        const float uScale = u1 - u0;
        const float vScale = v1 - v0;
        transform.Xx *= uScale;
        transform.Xy *= uScale;
        transform.OffsetX = u0 + transform.OffsetX * uScale;
        transform.Yx *= vScale;
        transform.Yy *= vScale;
        transform.OffsetY = v0 + transform.OffsetY * vScale;
        return transform;
}

/// The physical GL destination of a present.  With an explicit D3D9 destination rectangle the
/// rectangle is physical drawable pixels and only the Y flip applies.  Without one, the frame is
/// placed on the rotated canvas - its own shape with bars, or the whole canvas when the player
/// asked for the picture to fill the screen - and that placement is turned into the physical
/// drawable.  An empty result means the caller has no pixels to present.
inline GlesRect Gles_Present_Destination(const GlesRect &source, unsigned logicalWidth,
        unsigned logicalHeight, unsigned drawableWidth, unsigned drawableHeight, unsigned rotation,
        const GlesRect *destination, bool keepAspect = true)
{
        if (source.empty() || logicalWidth == 0 || logicalHeight == 0
                || drawableWidth == 0 || drawableHeight == 0) {
                return GlesRect();
        }
        if (destination != NULL) {
                const GlesRect clipped = Gles_Clamp_Rect(*destination, (int)drawableWidth,
                        (int)drawableHeight);
                return clipped.empty() ? GlesRect() : Gles_Flip_Rect_Y(clipped, (int)drawableHeight);
        }
        const GlesTargetGeometry geometry = Gles_Target_Geometry(logicalWidth, logicalHeight,
                drawableWidth, drawableHeight, rotation);
        if (!geometry.Known) {
                return GlesRect();
        }
        // The frame keeps its own shape on the canvas with black bars round it, unless the player
        // asked for it to fill the surface (SdlPresentScale.h).
        const GlesRect fitted = keepAspect
                ? Gles_Fit_Rect(logicalWidth, logicalHeight, geometry.Width, geometry.Height)
                : GlesRect(0, 0, (int)geometry.Width, (int)geometry.Height);
        return Gles_Rotate_Rect(fitted, rotation, (int)geometry.Width, (int)geometry.Height);
}

/// Maps one D3D9 top-left rectangle from the logical target to the GL target: scale into the
/// fitted placement, then apply the Y flip and the surface rotation exactly once.  Viewport,
/// scissor and clear must use this same function so they cannot disagree.
inline GlesRect Gles_Map_Rect_To_Target(const GlesRect &rectangle, unsigned logicalWidth,
        unsigned logicalHeight, const GlesRect &placement, unsigned targetWidth,
        unsigned targetHeight, unsigned rotation)
{
        const GlesRect scaled = Gles_Scale_Rect(rectangle, logicalWidth, logicalHeight, placement);
        return Gles_Rotate_Rect(scaled, rotation, (int)targetWidth, (int)targetHeight);
}

#endif
