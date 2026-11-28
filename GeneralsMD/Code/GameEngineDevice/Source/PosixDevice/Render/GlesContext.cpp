// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The SDL OpenGL ES context.  See GlesContext.h.

#include "GlesContext.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

namespace {

void copy_string(char *into, size_t size, const GLubyte *from)
{
        if (into == NULL || size == 0) {
                return;
        }
        if (from == NULL) {
                into[0] = '\0';
                return;
        }
        snprintf(into, size, "%s", reinterpret_cast<const char *>(from));
}

} // namespace

GlesContext::GlesContext() :
        Context(NULL),
        Target(NULL),
        Major(0),
        Minor(0),
        VsyncOn(true)
{
        memset(&Gl, 0, sizeof(Gl));
        VendorString[0] = RendererString[0] = VersionString[0] = ShadingLanguageString[0] = '\0';
}

GlesContext::~GlesContext()
{
        Destroy();
}

void GlesContext::Set_Window_Attributes()
{
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
        // The generated programs need at least four attributes plus the texture sets; ES 3.1
        // guarantees 16, so nothing is requested here that a conformant driver might refuse.
}

bool GlesContext::Create(SDL_Window *window, bool vsync, char *error, size_t error_size)
{
        Destroy();
        if (window == NULL) {
                if (error) snprintf(error, error_size, "no window to create the GLES context on");
                return false;
        }
        // The attributes are set again here so a caller that reached this without Set_Window_Attributes
        // (the probe creates its own window) still gets an ES context rather than a desktop GL one.
        Set_Window_Attributes();
        Target = window;
        Context = SDL_GL_CreateContext(window);
        if (Context == NULL) {
                if (error) snprintf(error, error_size, "SDL_GL_CreateContext: %s", SDL_GetError());
                Target = NULL;
                return false;
        }
        if (!SDL_GL_MakeCurrent(window, reinterpret_cast<SDL_GLContext>(Context))) {
                if (error) snprintf(error, error_size, "SDL_GL_MakeCurrent: %s", SDL_GetError());
                SDL_GL_DestroyContext((SDL_GLContext)Context);
                Context = NULL;
                Target = NULL;
                return false;
        }
        VsyncOn = vsync;
        SDL_GL_SetSwapInterval(vsync ? 1 : 0);

        if (!GlesApi_Load(Gl, error, error_size)) {
                SDL_GL_DestroyContext((SDL_GLContext)Context);
                Context = NULL;
                Target = NULL;
                return false;
        }

        GLint major = 0, minor = 0;
        Gl.GetIntegerv(GL_MAJOR_VERSION, &major);
        Gl.GetIntegerv(GL_MINOR_VERSION, &minor);
        Major = major;
        Minor = minor;
        if (major < 3 || (major == 3 && minor < 1)) {
                if (error) {
                        snprintf(error, error_size, "OpenGL ES %d.%d is below the required 3.1", major, minor);
                }
                SDL_GL_DestroyContext((SDL_GLContext)Context);
                Context = NULL;
                Target = NULL;
                return false;
        }

        copy_string(VendorString, sizeof(VendorString), Gl.GetString(GL_VENDOR));
        copy_string(RendererString, sizeof(RendererString), Gl.GetString(GL_RENDERER));
        copy_string(VersionString, sizeof(VersionString), Gl.GetString(GL_VERSION));
        copy_string(ShadingLanguageString, sizeof(ShadingLanguageString), Gl.GetString(GL_SHADING_LANGUAGE_VERSION));

        // SDL already made this context current; drain any error the queries left so the first draw's
        // error check is not a stale one.
        while (Gl.GetError() != GL_NO_ERROR) {
        }
        return true;
}

void GlesContext::Destroy()
{
        if (Context != NULL) {
                SDL_GL_DestroyContext((SDL_GLContext)Context);
                Context = NULL;
        }
        Target = NULL;
}

bool GlesContext::Current() const
{
        if (Context == NULL || Target == NULL) {
                return false;
        }
        return SDL_GL_GetCurrentContext() == (SDL_GLContext)Context
                && SDL_GL_GetCurrentWindow() == Target;
}

void GlesContext::Swap()
{
        if (Target != NULL && Context != NULL) {
                SDL_GL_SwapWindow(Target);
        }
}

void GlesContext::Set_VSync(bool vsync)
{
        if (VsyncOn == vsync) {
                return;
        }
        VsyncOn = vsync;
        if (Context != NULL) {
                SDL_GL_SetSwapInterval(vsync ? 1 : 0);
        }
}
