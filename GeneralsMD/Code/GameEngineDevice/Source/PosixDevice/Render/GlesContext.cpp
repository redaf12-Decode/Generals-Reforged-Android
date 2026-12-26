// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The SDL OpenGL ES context.  See GlesContext.h.

#include "GlesContext.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

#if defined(ZH_PLATFORM_ANDROID)
#include <EGL/egl.h>
extern "C" void AndroidStartupStage(const char *stage, const char *result, const char *detail);
#endif

namespace {

bool s_window_attributes_prepared = false;

/// The current EGL draw surface, not SDL's window or its cached pixel size.  Android's
/// SurfaceView can change the drawable while SDL's window still reports the display bounds.
bool current_egl_drawable(int &width, int &height)
{
#if defined(ZH_PLATFORM_ANDROID)
        const EGLDisplay display = eglGetCurrentDisplay();
        const EGLSurface surface = eglGetCurrentSurface(EGL_DRAW);
        if (display == EGL_NO_DISPLAY || surface == EGL_NO_SURFACE) {
                return false;
        }
        EGLint w = 0, h = 0;
        if (!eglQuerySurface(display, surface, EGL_WIDTH, &w)
                || !eglQuerySurface(display, surface, EGL_HEIGHT, &h) || w <= 0 || h <= 0) {
                return false;
        }
        width = (int)w;
        height = (int)h;
        return true;
#else
        (void)width;
        (void)height;
        return false;
#endif
}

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

bool set_attribute(SDL_GLAttr attribute, int value, const char *name, char *error, size_t error_size)
{
        if (SDL_GL_SetAttribute(attribute, value)) {
                return true;
        }
        if (error != NULL && error_size > 0) {
                snprintf(error, error_size, "SDL_GL_SetAttribute(%s=%d): %s", name, value, SDL_GetError());
        }
        return false;
}

bool get_attribute(SDL_GLAttr attribute, int &value, const char *name, char *error, size_t error_size)
{
        if (SDL_GL_GetAttribute(attribute, &value)) {
                return true;
        }
        if (error != NULL && error_size > 0) {
                snprintf(error, error_size, "SDL_GL_GetAttribute(%s): %s", name, SDL_GetError());
        }
        return false;
}

} // namespace

GlesContext::GlesContext() :
        Context(NULL),
        Target(NULL),
        DrawablePixelsW(0),
        DrawablePixelsH(0),
        Major(0),
        Minor(0),
        RedSize(0),
        GreenSize(0),
        BlueSize(0),
        AlphaSize(0),
        DepthSize(0),
        StencilSize(0),
        DefaultRGBA8(false),
        VsyncOn(true),
        CapsValid(false),
        ConfigValid(false)
{
        memset(&Gl, 0, sizeof(Gl));
        VendorString[0] = RendererString[0] = VersionString[0] = ShadingLanguageString[0] = '\0';
        FramebufferFormatString[0] = '\0';
        CapabilitySummaryString[0] = '\0';
        CapabilityRefusalString[0] = '\0';
        ConfigurationWarningString[0] = '\0';
}

GlesContext::~GlesContext()
{
        Destroy();
}

bool GlesContext::Set_Window_Attributes(char *error, size_t error_size)
{
        if (error != NULL && error_size > 0) {
                error[0] = '\0';
        }
        // SDL passes these attributes to EGL when the window's surface/config is made.  Setting them
        // after SDL_CreateWindow cannot change the EGLConfig, so callers must use this first.
        if (!set_attribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES,
                "SDL_GL_CONTEXT_PROFILE_MASK", error, error_size)
                || !set_attribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3, "SDL_GL_CONTEXT_MAJOR_VERSION",
                        error, error_size)
                || !set_attribute(SDL_GL_CONTEXT_MINOR_VERSION, 1, "SDL_GL_CONTEXT_MINOR_VERSION",
                        error, error_size)
                || !set_attribute(SDL_GL_RED_SIZE, 8, "SDL_GL_RED_SIZE", error, error_size)
                || !set_attribute(SDL_GL_GREEN_SIZE, 8, "SDL_GL_GREEN_SIZE", error, error_size)
                || !set_attribute(SDL_GL_BLUE_SIZE, 8, "SDL_GL_BLUE_SIZE", error, error_size)
                || !set_attribute(SDL_GL_ALPHA_SIZE, 8, "SDL_GL_ALPHA_SIZE", error, error_size)
                || !set_attribute(SDL_GL_DEPTH_SIZE, 24, "SDL_GL_DEPTH_SIZE", error, error_size)
                || !set_attribute(SDL_GL_STENCIL_SIZE, 8, "SDL_GL_STENCIL_SIZE", error, error_size)
                || !set_attribute(SDL_GL_DOUBLEBUFFER, 1, "SDL_GL_DOUBLEBUFFER", error, error_size)) {
                s_window_attributes_prepared = false;
                return false;
        }
        s_window_attributes_prepared = true;
        return true;
}

bool GlesContext::Create(SDL_Window *window, bool vsync, char *error, size_t error_size)
{
        Destroy();
        if (window == NULL) {
                if (error) snprintf(error, error_size, "no window to create the GLES context on");
                return false;
        }
        if (!s_window_attributes_prepared) {
                if (error) {
                        snprintf(error, error_size,
                                "the GLES window attributes were not set before SDL_CreateWindow; "
                                "the EGLConfig cannot be changed after the window exists");
                }
                return false;
        }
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
        // Every GL call below assumes the context is current.  MakeCurrent's return is necessary
        // but not sufficient: the window and context must be the pair SDL reports as current.
        if (!Current()) {
                if (error) {
                        snprintf(error, error_size,
                                "the new GLES context is not current after SDL_GL_MakeCurrent");
                }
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
        if (major == 0 && minor == 0) {
                // Some ES 3 drivers return 0 for the integer version; the string is the fallback.
                const char *version = reinterpret_cast<const char *>(Gl.GetString(GL_VERSION));
                int parsedMajor = 0, parsedMinor = 0;
                if (version != NULL
                        && (sscanf(version, "OpenGL ES %d.%d", &parsedMajor, &parsedMinor) == 2
                                || sscanf(version, "%d.%d", &parsedMajor, &parsedMinor) == 2)) {
                        major = parsedMajor;
                        minor = parsedMinor;
                }
        }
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

        // At context creation the engine has not set a viewport.  EGL's surface size is the actual
        // drawable and wins over SDL's cached window size; GL's default viewport is only a fallback
        // when no EGL surface can be queried.  On Android the SurfaceView can be smaller than the
        // display bounds (insets/cutout), and SDL's pixel size can lag the surface.
        GLint viewport[4] = { 0, 0, 0, 0 };
        Gl.GetIntegerv(GL_VIEWPORT, viewport);
        int eglWidth = 0, eglHeight = 0;
        const bool haveEgl = current_egl_drawable(eglWidth, eglHeight);
        if (haveEgl) {
                DrawablePixelsW = eglWidth;
                DrawablePixelsH = eglHeight;
                if (viewport[2] > 0 && viewport[3] > 0
                        && (viewport[2] != eglWidth || viewport[3] != eglHeight)) {
                        fprintf(stderr, "GlesContext: GL viewport %dx%d and EGL surface %dx%d disagree at "
                                "context creation; the EGL surface is authoritative\n", viewport[2],
                                viewport[3], eglWidth, eglHeight);
                }
        } else if (viewport[2] > 0 && viewport[3] > 0) {
                DrawablePixelsW = viewport[2];
                DrawablePixelsH = viewport[3];
        }
        if (DrawablePixelsW <= 0 || DrawablePixelsH <= 0) {
                int width = 0, height = 0;
                if (Target != NULL && SDL_GetWindowSizeInPixels(Target, &width, &height)
                        && width > 0 && height > 0) {
                        DrawablePixelsW = width;
                        DrawablePixelsH = height;
                }
        }
        if (DrawablePixelsW <= 0 || DrawablePixelsH <= 0) {
                if (error) {
                        snprintf(error, error_size,
                                "the GLES drawable has no positive size (EGL=%dx%d, GL viewport=%dx%d)",
                                eglWidth, eglHeight, viewport[2], viewport[3]);
                }
                SDL_GL_DestroyContext((SDL_GLContext)Context);
                Context = NULL;
                Target = NULL;
                return false;
        }

        // Read back the chosen EGLConfig.  These are the real values, not the request above; a
        // driver may have given RGB565 even though RGBA8888 was asked for.
        if (!get_attribute(SDL_GL_RED_SIZE, RedSize, "SDL_GL_RED_SIZE", error, error_size)
                || !get_attribute(SDL_GL_GREEN_SIZE, GreenSize, "SDL_GL_GREEN_SIZE", error, error_size)
                || !get_attribute(SDL_GL_BLUE_SIZE, BlueSize, "SDL_GL_BLUE_SIZE", error, error_size)
                || !get_attribute(SDL_GL_ALPHA_SIZE, AlphaSize, "SDL_GL_ALPHA_SIZE", error, error_size)
                || !get_attribute(SDL_GL_DEPTH_SIZE, DepthSize, "SDL_GL_DEPTH_SIZE", error, error_size)
                || !get_attribute(SDL_GL_STENCIL_SIZE, StencilSize, "SDL_GL_STENCIL_SIZE", error,
                        error_size)) {
                SDL_GL_DestroyContext((SDL_GLContext)Context);
                Context = NULL;
                Target = NULL;
                return false;
        }
        DefaultRGBA8 = RedSize == 8 && GreenSize == 8 && BlueSize == 8 && AlphaSize == 8;
        snprintf(FramebufferFormatString, sizeof(FramebufferFormatString), "r%dg%db%da%d",
                RedSize, GreenSize, BlueSize, AlphaSize);
        ConfigValid = RedSize >= 5 && GreenSize >= 6 && BlueSize >= 5;
        if (!ConfigValid) {
                snprintf(ConfigurationWarningString, sizeof(ConfigurationWarningString),
                        "the selected EGLConfig has r%dg%db%d; at least 5/6/5 colour is required",
                        RedSize, GreenSize, BlueSize);
        } else if (AlphaSize < 8 || DepthSize < 16 || StencilSize < 8) {
                snprintf(ConfigurationWarningString, sizeof(ConfigurationWarningString),
                        "the selected EGLConfig has alpha %d, depth %d and stencil %d; the renderer's "
                        "own FBO carries the depth it needs", AlphaSize, DepthSize, StencilSize);
        }
        if (!ConfigValid) {
                if (error) snprintf(error, error_size, "%s", ConfigurationWarningString);
                SDL_GL_DestroyContext((SDL_GLContext)Context);
                Context = NULL;
                Target = NULL;
                return false;
        }
        if (!DefaultRGBA8) {
                // The renderer's back-buffer FBO stays RGBA8, and Make_Default_Opaque() writes an
                // opaque alpha before present.  This fallback therefore keeps the image and its
                // placement, but the EGL default framebuffer may show 565/444 colour banding.
                fprintf(stderr, "GlesContext: requested RGBA8888 but EGL chose %s (depth %d, stencil %d); "
                        "internal RGBA8 targets are unchanged\n", FramebufferFormatString, DepthSize,
                        StencilSize);
        }

        copy_string(VendorString, sizeof(VendorString), Gl.GetString(GL_VENDOR));
        copy_string(RendererString, sizeof(RendererString), Gl.GetString(GL_RENDERER));
        copy_string(VersionString, sizeof(VersionString), Gl.GetString(GL_VERSION));
        copy_string(ShadingLanguageString, sizeof(ShadingLanguageString), Gl.GetString(GL_SHADING_LANGUAGE_VERSION));
        std::string capabilityRefusal;
        CapsValid = Gles_Capabilities_Query(Gl, Caps, capabilityRefusal);
        if (CapsValid) {
                snprintf(CapabilitySummaryString, sizeof(CapabilitySummaryString), "%s",
                        Gles_Capability_Line(Caps).c_str());
                fprintf(stderr, "GlesContext: %s\n", CapabilitySummaryString);
        } else {
                snprintf(CapabilityRefusalString, sizeof(CapabilityRefusalString), "%s",
                        capabilityRefusal.c_str());
                fprintf(stderr, "GlesContext: capability query failed: %s\n", CapabilityRefusalString);
        }
        fprintf(stderr, "GlesContext: GL_VENDOR=%s GL_RENDERER=%s GL_VERSION=%s GLSL=%s\n",
                VendorString, RendererString, VersionString, ShadingLanguageString);
        if (ConfigurationWarningString[0] != '\0') {
                fprintf(stderr, "GlesContext: %s\n", ConfigurationWarningString);
        }
#if defined(ZH_PLATFORM_ANDROID)
        {
                char detail[768];
                snprintf(detail, sizeof(detail),
                        "vendor=%s renderer=%s version=%s glsl=%s framebuffer=%s drawable=%dx%d",
                        VendorString, RendererString, VersionString, ShadingLanguageString,
                        FramebufferFormatString, DrawablePixelsW, DrawablePixelsH);
                AndroidStartupStage("GLES_CONTEXT", "ok", detail);
        }
#endif

        // SDL already made this context current; drain any error the queries left so the first draw's
        // error check is not a stale one.
        while (Gl.GetError() != GL_NO_ERROR) {
        }
        return true;
}

void GlesContext::Refresh_Drawable_Size()
{
        int width = 0, height = 0;
        if (current_egl_drawable(width, height)) {
                DrawablePixelsW = width;
                DrawablePixelsH = height;
                return;
        }
        // Desktop GLES has no Android EGL surface; SDL is the drawable there.  On Android this is
        // only a last resort and is never preferred over EGL.
        if (Target != NULL && SDL_GetWindowSizeInPixels(Target, &width, &height)
                && width > 0 && height > 0) {
                DrawablePixelsW = width;
                DrawablePixelsH = height;
        }
}

void GlesContext::Destroy()
{
        if (Context != NULL) {
                SDL_GL_DestroyContext((SDL_GLContext)Context);
                Context = NULL;
        }
        Target = NULL;
        DrawablePixelsW = DrawablePixelsH = 0;
        Major = Minor = 0;
        RedSize = GreenSize = BlueSize = AlphaSize = 0;
        DepthSize = StencilSize = 0;
        DefaultRGBA8 = false;
        VsyncOn = true;
        VendorString[0] = RendererString[0] = VersionString[0] = ShadingLanguageString[0] = '\0';
        FramebufferFormatString[0] = '\0';
        Caps = GlesCapabilities();
        CapsValid = false;
        CapabilitySummaryString[0] = '\0';
        CapabilityRefusalString[0] = '\0';
        ConfigValid = false;
        ConfigurationWarningString[0] = '\0';
}

bool GlesContext::Current() const
{
        if (Context == NULL || Target == NULL) {
                return false;
        }
        return SDL_GL_GetCurrentContext() == (SDL_GLContext)Context
                && SDL_GL_GetCurrentWindow() == Target;
}

bool GlesContext::Swap()
{
        if (Target == NULL || Context == NULL) {
                return false;
        }
        SDL_GL_SwapWindow(Target);
        return true;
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
