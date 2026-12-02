// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The graphics backend the process renders with, chosen once per launch before any SDL window or
** device exists.
**
** Two backends are built into the one game library:
**
**   Vulkan  the existing SDL3 GPU path (PosixDirect3D9 -> PosixDevice9 -> SdlGpuFrame -> SDL_GPU).
**   GLES    a separate OpenGL ES 3.1 path (GlesDirect3D9 -> GlesDevice9 -> SDL GL/EGL -> GLSL ES).
**
** The selection reaches the native process as the environment variable ZH_GRAPHICS_BACKEND ("vulkan"
** or "gles"), set by the Android launcher from its saved preference before the game activity starts.
** The value is read once, in SdlGameEngine before SDL_CreateWindow, so the window is made with
** SDL_WINDOW_OPENGL only for GLES, and once more in Direct3DCreate9 to pick the adapter.  It never
** changes during a session: switching backends is a next-launch change.
**
** Vulkan is the default so an existing installation keeps the behaviour it had.
*/

#pragma once

#ifndef GRAPHICSBACKEND_H
#define GRAPHICSBACKEND_H

enum class GraphicsBackendKind
{
        Vulkan,
        GLES
};

/// The backend this process was launched with.  Reads ZH_GRAPHICS_BACKEND once and caches it.
GraphicsBackendKind Graphics_Backend_Selected();

/// "vulkan" or "gles": the value the launcher persists and passes.
const char *Graphics_Backend_Name(GraphicsBackendKind backend);

/// Parses "vulkan"/"gles" (case-insensitive, "opengl"/"opengl es" also accepted); Vulkan otherwise.
GraphicsBackendKind Graphics_Backend_From_Name(const char *name);

/// Forces the backend for this process (the graphics probe and the tests).  Call before any window.
void Graphics_Backend_Select(GraphicsBackendKind backend);

/// True when the selected backend renders through an SDL OpenGL ES context, so the window must be
/// created with SDL_WINDOW_OPENGL and the GL attributes set before SDL_CreateWindow.
bool Graphics_Backend_Wants_OpenGL();

/// Configures SDL's GL attributes for the selected backend.  A no-op returning true for Vulkan; for
/// GLES it asks SDL for an OpenGL ES 3.1 RGBA8888 context, which must happen before
/// SDL_CreateWindow.  False means an attribute could not be set; the caller must not create a
/// window whose EGLConfig cannot match the request.
bool Graphics_Backend_Prepare_Window();

#endif // GRAPHICSBACKEND_H
