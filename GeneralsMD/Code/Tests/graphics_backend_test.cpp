// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// Host test for the renderer capability.  Compiled without ZH_RENDERER_GLES_ONLY, so the library
// under test is the Vulkan build: a GLES request must be refused, not selected.

#include "GraphicsBackend.h"

#include <cassert>
#include <cstdlib>
#include <cstring>

extern "C" {
static char g_hint[64];
int SDL_SetHint(const char *, const char *value)
{
        std::strncpy(g_hint, value, sizeof(g_hint) - 1);
        return 1;
}
const char *SDL_GetHint(const char *)
{
        return g_hint[0] != '\0' ? g_hint : nullptr;
}
int SDL_SetError(const char *, ...)
{
        return -1;
}
}

int main()
{
        assert(std::strcmp(Graphics_Backend_Compiled_Name(), "vulkan") == 0);
        assert(Graphics_Backend_Selected() == GraphicsBackendKind::Vulkan);
        assert(Graphics_Backend_Wants_OpenGL() == false);

        setenv("ZH_GRAPHICS_BACKEND", "gles", 1);
        assert(Graphics_Backend_From_Name("gles") == GraphicsBackendKind::Vulkan);
        assert(Graphics_Backend_Selected() == GraphicsBackendKind::Vulkan);
        assert(std::strcmp(Graphics_Backend_Requested_Name(), "gles") == 0);

        char error[256] = { 0 };
        assert(!Graphics_Backend_Validate(error, sizeof(error)));
        assert(std::strstr(error, "mismatch") != nullptr);
        assert(std::strstr(error, "contains vulkan") != nullptr);

        unsetenv("ZH_GRAPHICS_BACKEND");
        assert(Graphics_Backend_Validate(error, sizeof(error)));

        Graphics_Backend_Select(GraphicsBackendKind::GLES);
        assert(Graphics_Backend_Selected() == GraphicsBackendKind::Vulkan);
        return 0;
}
