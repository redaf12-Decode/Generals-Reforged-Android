// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "Platform/RendererBackend.h"

#include <cstdio>
#include <cstring>

static int failures = 0;
static int checks = 0;

static void expect(bool ok, const char *what)
{
        ++checks;
        if (!ok) {
                std::fprintf(stderr, "FAIL %s\n", what);
                ++failures;
        }
}

int main()
{
        expect(Renderer_Shroud_Depth_For(RENDERER_BACKEND_GLES) == RENDERER_SHROUD_DEPTH_LESSEQUAL,
                "GLES relaxes the shroud depth test to LEQUAL");
        expect(Renderer_Shroud_Depth_For(RENDERER_BACKEND_SDL_GPU) == RENDERER_SHROUD_DEPTH_EQUAL,
                "the shared Vulkan path keeps EQUAL");
        expect(Renderer_Shroud_Depth_For(RENDERER_BACKEND_UNKNOWN) == RENDERER_SHROUD_DEPTH_EQUAL,
                "an unknown backend keeps the original EQUAL");
        expect(std::strcmp(Renderer_Backend_Name(RENDERER_BACKEND_GLES), "GLES") == 0,
                "GLES names itself by its backend, not its HUD label");
        expect(std::strcmp(Renderer_Backend_Name(RENDERER_BACKEND_SDL_GPU), "SDL_GPU") == 0,
                "the SDL_GPU backend names itself");
        expect(std::strcmp(Renderer_Backend_Name(RENDERER_BACKEND_UNKNOWN), "unknown") == 0,
                "an unknown backend has a stable name");

        if (failures != 0) {
                std::fprintf(stderr, "FAIL %d of %d backend checks failed\n", failures, checks);
                return 1;
        }
        std::printf("OK %d renderer backend checks passed\n", checks);
        return 0;
}
