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
#include "GlesCapabilities.h"

struct SDL_Window;

class GlesContext
{
public:
        GlesContext();
        ~GlesContext();

        /// Configures the SDL GL attributes (ES 3.1, RGBA8888, depth 24, stencil 8) after SDL's
        /// video subsystem exists and before SDL_CreateWindow.  The backend's window preparation
        /// calls this when the GLES backend is selected; it is static because it must happen before
        /// the window exists.  Returns false with the failed attribute in `error`; SDL ignores a
        /// late change, so a caller must not silently continue.
        static bool Set_Window_Attributes(char *error, size_t error_size);

        /// Creates the context for `window`, makes it current and loads the GLES entry points.
        /// False, with the reason in `error`, on a driver below ES 3.1, a missing entry point, or
        /// an unreadable framebuffer configuration.
        bool Create(SDL_Window *window, bool vsync, char *error, size_t error_size);

        /// Destroys the context, if any.  Idempotent.
        void Destroy();

        bool Valid() const { return Context != NULL; }
        SDL_Window *Window() const { return Target; }

        /// True while SDL still has this context current (the Android surface did not go away).
        bool Current() const;

        /// Swaps the window and says whether a picture was handed over: false when the surface or the
        /// context went away under it, which is a lost frame and not a paced one.
        bool Swap();
        void Set_VSync(bool vsync);

        /// The version and identity strings the graphics probe reports, cached at creation.
        const char *Vendor() const { return VendorString; }
        const char *Renderer() const { return RendererString; }
        const char *Version() const { return VersionString; }
        const char *ShadingLanguage() const { return ShadingLanguageString; }
        int MajorVersion() const { return Major; }
        int MinorVersion() const { return Minor; }

        /// The actual EGL drawable in pixels, queried from the current draw surface (EGL_WIDTH /
        /// EGL_HEIGHT) and cross-checked against GL_VIEWPORT at context creation.  This is not
        /// SDL_GetWindowSize's point size and not necessarily SDL_GetWindowSizeInPixels on Android.
        int DrawableWidth() const { return DrawablePixelsW; }
        int DrawableHeight() const { return DrawablePixelsH; }

        /// Re-reads the current EGL draw surface.  Called at frame boundaries so a surface resize
        /// without a context loss cannot leave the geometry at the previous surface's size.
        void Refresh_Drawable_Size();

        /// The default framebuffer's actual EGL config, queried with SDL_GL_GetAttribute after
        /// the context is current.  These are not the requested values.
        int RedBits() const { return RedSize; }
        int GreenBits() const { return GreenSize; }
        int BlueBits() const { return BlueSize; }
        int AlphaBits() const { return AlphaSize; }
        int DepthBits() const { return DepthSize; }
        int StencilBits() const { return StencilSize; }
        bool DefaultFramebufferRGBA8() const { return DefaultRGBA8; }
        const char *FramebufferFormat() const { return FramebufferFormatString; }

        /// The values read from the current context after creation.  `CapabilitiesValid` is false
        /// when the query could not read the identity strings; `CapabilityRefusal` says why.
        const GlesCapabilities &Capabilities() const { return Caps; }
        bool CapabilitiesValid() const { return CapsValid; }
        const char *CapabilitySummary() const { return CapabilitySummaryString; }
        const char *CapabilityRefusal() const { return CapabilityRefusalString; }

        /// The selected EGLConfig was checked for the colour floor; a warning records a non-fatal
        /// depth/stencil/alpha shortfall (the renderer's own FBO carries the depth it needs).
        bool ConfigurationValid() const { return ConfigValid; }
        const char *ConfigurationWarning() const { return ConfigurationWarningString; }

        GlesApi &Api() { return Gl; }

private:
        void *Context;                  // SDL_GLContext
        SDL_Window *Target;
        GlesApi Gl;
        char VendorString[256];
        char RendererString[256];
        char VersionString[256];
        char ShadingLanguageString[256];
        char FramebufferFormatString[64];
        int DrawablePixelsW;
        int DrawablePixelsH;
        int Major;
        int Minor;
        int RedSize;
        int GreenSize;
        int BlueSize;
        int AlphaSize;
        int DepthSize;
        int StencilSize;
        bool DefaultRGBA8;
        bool VsyncOn;
        GlesCapabilities Caps;
        bool CapsValid;
        char CapabilitySummaryString[512];
        char CapabilityRefusalString[256];
        bool ConfigValid;
        char ConfigurationWarningString[256];
};

#endif // GLESCONTEXT_H
