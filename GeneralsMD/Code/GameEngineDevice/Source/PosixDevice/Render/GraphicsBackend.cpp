// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The backend selection.  See GraphicsBackend.h.

#include "GraphicsBackend.h"
#ifdef ZH_RENDERER_GLES_ONLY
#include "GlesContext.h"
#endif

#include <SDL3/SDL.h>

#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace {

// -1: not read yet; 0 Vulkan; 1 GLES.  Read once, so the whole process agrees even if the
// environment is changed later by something that should not be doing that.
int s_selected = -1;

GraphicsBackendKind resolve()
{
        const char *name = getenv("ZH_GRAPHICS_BACKEND");
        if (name == NULL || name[0] == '\0') {
                // A hint is how the probe and a developer pass it when an environment is awkward;
                // the environment is authoritative because it is what the launcher sets.
                name = SDL_GetHint("ZH_GRAPHICS_BACKEND");
        }
        return Graphics_Backend_From_Name(name);
}

} // namespace

GraphicsBackendKind Graphics_Backend_From_Name(const char *name)
{
#ifdef ZH_RENDERER_GLES_ONLY
        // A GLES-only build has no Vulkan device to select; an old preference or an environment
        // variable cannot make it ask for one.
        (void)name;
        return GraphicsBackendKind::GLES;
#else
        if (name != NULL) {
                if (strcasecmp(name, "gles") == 0 || strcasecmp(name, "gles3") == 0
                        || strcasecmp(name, "opengl") == 0 || strcasecmp(name, "opengles") == 0
                        || strcasecmp(name, "opengl es") == 0 || strcasecmp(name, "es") == 0) {
                        return GraphicsBackendKind::GLES;
                }
        }
        return GraphicsBackendKind::Vulkan;
#endif
}

GraphicsBackendKind Graphics_Backend_Selected()
{
        if (s_selected < 0) {
                s_selected = resolve() == GraphicsBackendKind::GLES ? 1 : 0;
        }
        return s_selected == 1 ? GraphicsBackendKind::GLES : GraphicsBackendKind::Vulkan;
}

const char *Graphics_Backend_Name(GraphicsBackendKind backend)
{
        return backend == GraphicsBackendKind::GLES ? "gles" : "vulkan";
}

void Graphics_Backend_Select(GraphicsBackendKind backend)
{
#ifdef ZH_RENDERER_GLES_ONLY
        backend = GraphicsBackendKind::GLES;
#endif
        s_selected = backend == GraphicsBackendKind::GLES ? 1 : 0;
        // Keep the hint in step, so a later SDL_GetHint sees the same answer as the environment.
        SDL_SetHint("ZH_GRAPHICS_BACKEND", Graphics_Backend_Name(backend));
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
