// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The SDL-owned OpenGL ES context the GLES backend renders through.
**
** SDL creates the window and, on Android, the EGL display and surface behind it; this class asks SDL
** for an ES 3.1 context on that window and keeps it current.  No second EGL display or surface is
** made for the same SDL window.  If SDL loses the context (the Android surface went away), the
** device's context-loss check reports it and the engine resets, which re-creates the context through
** SDL again.
**
** GLES 3.1 is the floor: the generated shaders use explicit varying locations (`layout(location)`),
** which GLSL ES 3.00 does not allow, and the engine's texture-stage and lighting programs rely on
** them for the vertex and fragment halves to link by semantic rather than by declaration order.
*/

#pragma once

#ifndef GLESCONTEXT_H
#define GLESCONTEXT_H

#include "GlesApi.h"

struct SDL_Window;

class GlesContext
{
public:
        GlesContext();
        ~GlesContext();

        /// Configures the SDL GL attributes (ES 3.1, depth 24, stencil 8) before SDL_CreateWindow.
        /// SdlGameEngine calls this when the GLES backend is selected; it is static because it must
        /// happen before the window exists.
        static void Set_Window_Attributes();

        /// Creates the context for `window`, makes it current and loads the GLES entry points.
        /// False, with the reason in `error`, on a driver below ES 3.1 or a missing entry point.
        bool Create(SDL_Window *window, bool vsync, char *error, size_t error_size);

        /// Destroys the context, if any.  Idempotent.
        void Destroy();

        bool Valid() const { return Context != NULL; }
        SDL_Window *Window() const { return Target; }

        /// True while SDL still has this context current (the Android surface did not go away).
        bool Current() const;

        void Swap();
        void Set_VSync(bool vsync);

        /// The version and identity strings the graphics probe reports, cached at creation.
        const char *Vendor() const { return VendorString; }
        const char *Renderer() const { return RendererString; }
        const char *Version() const { return VersionString; }
        const char *ShadingLanguage() const { return ShadingLanguageString; }
        int MajorVersion() const { return Major; }
        int MinorVersion() const { return Minor; }

        GlesApi &Api() { return Gl; }

private:
        void *Context;                  // SDL_GLContext
        SDL_Window *Target;
        GlesApi Gl;
        char VendorString[256];
        char RendererString[256];
        char VersionString[256];
        char ShadingLanguageString[256];
        int Major;
        int Minor;
        bool VsyncOn;
};

#endif // GLESCONTEXT_H
