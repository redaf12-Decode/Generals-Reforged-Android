// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#ifndef RENDERERBACKEND_H
#define RENDERERBACKEND_H

/*
** The renderer's own identity, not a display label.  PosixRenderer_Name() is the HUD's text
** ("OpenGL ES", "Vulkan arm64", "Headless" before a device exists); a rule that changes how
** something is drawn must not depend on it.  Each backend answers this from its own translation
** unit, so the answer cannot be stale or absent when a shared W3D file asks.
*/
enum RendererBackend
{
        RENDERER_BACKEND_UNKNOWN = 0,
        RENDERER_BACKEND_GLES,
        RENDERER_BACKEND_SDL_GPU
};

#if !defined(_WIN32)
RendererBackend PosixRenderer_Backend(void);
#endif

/// The Shroud compares depth against the terrain it covers.  GLES draws the terrain through an
/// engine vertex program and the Shroud through the fixed-function path, so their clip-space depth
/// can differ by one ULP; D3D9 and the shared Vulkan path draw both through the same path and keep
/// the original EQUAL.
enum RendererShroudDepth
{
        RENDERER_SHROUD_DEPTH_EQUAL = 0,
        RENDERER_SHROUD_DEPTH_LESSEQUAL
};

inline const char *Renderer_Backend_Name(RendererBackend backend)
{
        switch (backend) {
        case RENDERER_BACKEND_GLES: return "GLES";
        case RENDERER_BACKEND_SDL_GPU: return "SDL_GPU";
        default: return "unknown";
        }
}

inline RendererShroudDepth Renderer_Shroud_Depth_For(RendererBackend backend)
{
        return backend == RENDERER_BACKEND_GLES
                ? RENDERER_SHROUD_DEPTH_LESSEQUAL
                : RENDERER_SHROUD_DEPTH_EQUAL;
}

#endif // RENDERERBACKEND_H
