// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GLES entry points, loaded through SDL.  See GlesApi.h.

#include "GlesApi.h"
#include "GlesApiRequirements.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

namespace {

GlesApi s_api;
bool s_loaded = false;

template <class T>
bool load_one(T &slot, const char *name)
{
        slot = reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
        return slot != NULL;
}

} // namespace

bool GlesApi_Load(GlesApi &api, char *error, size_t error_size)
{
        memset(&api, 0, sizeof(api));
        // The renderer cannot run without the required list; each is used on the normal path.  The
        // optional list is loaded but a NULL slot is a supported state (for example, base-vertex
        // draws have a CPU fallback in GlesDevice9).
        #define GLES_LOAD_REQUIRED(field, name) load_one(api.field, name);
        #define GLES_LOAD_OPTIONAL(field, name) load_one(api.field, name);

        GLES_API_REQUIRED_FUNCTIONS(GLES_LOAD_REQUIRED)
        GLES_API_OPTIONAL_FUNCTIONS(GLES_LOAD_OPTIONAL)

        #undef GLES_LOAD_REQUIRED
        #undef GLES_LOAD_OPTIONAL

        const char *missing = GlesApi_First_Missing(api);
        if (missing != NULL) {
                if (error != NULL && error_size > 0) {
                        snprintf(error, error_size, "the GLES driver does not export %s", missing);
                }
                memset(&api, 0, sizeof(api));
                return false;
        }

        api.HasAnisotropy = NULL;
        s_api = api;
        s_loaded = true;
        return true;
}

GlesApi &Gles_Api()
{
        return s_api;
}
