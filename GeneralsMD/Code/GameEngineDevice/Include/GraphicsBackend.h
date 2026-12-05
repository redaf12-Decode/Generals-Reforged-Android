// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The graphics backend the process renders with.  This is a build capability, not a runtime
** preference: an APK is linked with exactly one renderer and that renderer is the only one it can
** start.
**
**   Vulkan  the existing SDL3 GPU path (PosixDirect3D9 -> PosixDevice9 -> SdlGpuFrame -> SDL_GPU).
**   GLES    a separate OpenGL ES 3.1 path (GlesDirect3D9 -> GlesDevice9 -> SDL GL/EGL -> GLSL ES).
**
** The launcher sets ZH_GRAPHICS_BACKEND before the game activity starts.  It is read once, before
** SDL_CreateWindow, so the window is made with SDL_WINDOW_OPENGL only for GLES.  It is also read in
** Direct3DCreate9.  In both places the compiled backend wins: an environment value or an old saved
** preference can never select the renderer this library does not contain.  A request for the other
** backend is a mismatch, not a fallback.
*/

#pragma once

#ifndef GRAPHICSBACKEND_H
#define GRAPHICSBACKEND_H

#include <stddef.h>

enum class GraphicsBackendKind
{
        Vulkan,
        GLES
};

/// The backend this library was compiled with.  Cached once; no environment value can change it.
GraphicsBackendKind Graphics_Backend_Selected();

/// "vulkan" or "gles": the value the launcher persists and passes.
const char *Graphics_Backend_Name(GraphicsBackendKind backend);

/// Returns the compiled backend.  The argument is kept for callers that name a probe; a name can
/// never select the renderer this library does not contain.
GraphicsBackendKind Graphics_Backend_From_Name(const char *name);

/// Keeps the selected backend equal to the compiled one (the graphics probe and the tests).
/// A value the library was not compiled with is ignored; there is no runtime switch.
void Graphics_Backend_Select(GraphicsBackendKind backend);

/// The renderer compiled into this library: "vulkan" or "gles".
const char *Graphics_Backend_Compiled_Name();

/// The renderer requested by the environment/hint, normalised; empty when none was requested.
const char *Graphics_Backend_Requested_Name();

/// "vulkan" or "opengles": the SDL window type this backend requires.
const char *Graphics_Backend_Window_Type();

/// False when a requested backend differs from the compiled one.  The caller must not create a
/// window in that case; [error] receives the specific explanation.
bool Graphics_Backend_Validate(char *error, size_t error_size);

/// True when the compiled backend renders through an SDL OpenGL ES context, so the window must be
/// created with SDL_WINDOW_OPENGL and the GL attributes set before SDL_CreateWindow.
bool Graphics_Backend_Wants_OpenGL();

/// Configures SDL's GL attributes for the compiled backend.  A no-op returning true for Vulkan; for
/// GLES it asks SDL for an OpenGL ES 3.1 RGBA8888 context, which must happen before
/// SDL_CreateWindow.  False means an attribute could not be set; the caller must not create a
/// window whose EGLConfig cannot match the request.
bool Graphics_Backend_Prepare_Window();

#endif // GRAPHICSBACKEND_H
