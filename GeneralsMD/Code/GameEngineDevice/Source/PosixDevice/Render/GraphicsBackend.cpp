// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The backend selection.  See GraphicsBackend.h.

#include "GraphicsBackend.h"
#ifdef ZH_RENDERER_GLES_ONLY
#include "GlesContext.h"
#endif

#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace {

#if defined(ZH_RENDERER_GLES_ONLY)
const GraphicsBackendKind kCompiled = GraphicsBackendKind::GLES;
const char kCompiledName[] = "gles";
// Readable in the packaged ELF even after stripping: the package verifier compares this literal
// with the backend named by the APK and by CMake.
extern "C" const char ZH_Compiled_Renderer[] = "zh-renderer=gles";
#else
const GraphicsBackendKind kCompiled = GraphicsBackendKind::Vulkan;
const char kCompiledName[] = "vulkan";
extern "C" const char ZH_Compiled_Renderer[] = "zh-renderer=vulkan";
#endif

// -1: not read yet; 0 Vulkan; 1 GLES.  Read once, so the whole process agrees even if the
// environment is changed later by something that should not be doing that.
int s_selected = -1;

const char *requested_value()
{
        const char *name = getenv("ZH_GRAPHICS_BACKEND");
        if (name == NULL || name[0] == '\0') {
                name = SDL_GetHint("ZH_GRAPHICS_BACKEND");
        }
        return name;
}

} // namespace

GraphicsBackendKind Graphics_Backend_From_Name(const char *name)
{
        // The build is authoritative.  Parsing a name can only answer with the renderer this
        // library contains; an old preference or an environment value cannot select the other one.
        (void)name;
        return kCompiled;
}

GraphicsBackendKind Graphics_Backend_Selected()
{
        if (s_selected < 0) {
                s_selected = kCompiled == GraphicsBackendKind::GLES ? 1 : 0;
        }
        return s_selected == 1 ? GraphicsBackendKind::GLES : GraphicsBackendKind::Vulkan;
}

const char *Graphics_Backend_Name(GraphicsBackendKind backend)
{
        return backend == GraphicsBackendKind::GLES ? "gles" : "vulkan";
}

const char *Graphics_Backend_Compiled_Name()
{
        // Referencing the marker keeps the literal in the packaged ELF for the package verifier.
        return ZH_Compiled_Renderer + sizeof("zh-renderer=") - 1;
}

const char *Graphics_Backend_Requested_Name()
{
        const char *name = requested_value();
        if (name == NULL || name[0] == '\0') {
                return "";
        }
        if (strcasecmp(name, "gles") == 0 || strcasecmp(name, "gles3") == 0
                || strcasecmp(name, "opengl") == 0 || strcasecmp(name, "opengles") == 0
                || strcasecmp(name, "opengl es") == 0 || strcasecmp(name, "es") == 0) {
                return "gles";
        }
        return "vulkan";
}

const char *Graphics_Backend_Window_Type()
{
        return kCompiled == GraphicsBackendKind::GLES ? "opengles" : "vulkan";
}

bool Graphics_Backend_Validate(char *error, size_t error_size)
{
        const char *requested = Graphics_Backend_Requested_Name();
        if (requested[0] == '\0' || strcmp(requested, kCompiledName) == 0) {
                return true;
        }
        if (error != NULL && error_size > 0) {
                snprintf(error, error_size,
                        "graphics backend mismatch: this APK contains %s but ZH_GRAPHICS_BACKEND asked for %s",
                        kCompiledName, requested);
        }
        return false;
}

void Graphics_Backend_Select(GraphicsBackendKind backend)
{
        // The compile-time backend is the only valid selection.  A caller asking for the other
        // renderer is ignored rather than allowed to create an incompatible window.
        (void)backend;
        s_selected = kCompiled == GraphicsBackendKind::GLES ? 1 : 0;
        // Keep the hint in step, so a later SDL_GetHint sees the same answer as the environment.
        SDL_SetHint("ZH_GRAPHICS_BACKEND", kCompiledName);
}

bool Graphics_Backend_Wants_OpenGL()
{
        return Graphics_Backend_Selected() == GraphicsBackendKind::GLES;
}

bool Graphics_Backend_Prepare_Window()
{
#ifdef ZH_RENDERER_GLES_ONLY
        if (Graphics_Backend_Wants_OpenGL()) {
                char error[256];
                if (!GlesContext::Set_Window_Attributes(error, sizeof(error))) {
                        SDL_SetError("%s", error);
                        return false;
                }
        }
#endif
        return true;
}
