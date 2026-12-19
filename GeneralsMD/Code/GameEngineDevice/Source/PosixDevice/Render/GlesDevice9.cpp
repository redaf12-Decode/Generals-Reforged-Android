// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GLES device.  See GlesDevice9.h.

#include "GlesDevice9.h"

#include "GlesIndexedDraw.h"
#include "GlesPrimitiveOrder.h"
#include "GlesDiagnostics.h"
#include "GlesDevicePolicy.h"
#include "Platform/RenderFowDiagnostics.h"
#include "GlesPixelBlockPolicy.h"
#include "GlesTexture.h"
#include "PosixD3D9Caps.h"

#include "PosixImageOps.h"
#include "PosixResources9.h"
#include "SdlConstants.h"
#include "SdlDevice/Common/SdlSurfaceEvents.h"
#include "engineshader.h"

#include <SDL3/SDL.h>

#ifndef GL_SCISSOR_BOX
#define GL_SCISSOR_BOX 0x0C10
#endif

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <climits>
#if defined(ZH_PLATFORM_ANDROID)
#include <android/log.h>
/// The milestone lines go where the rest of the renderer's logs go: logcat under the launcher's
/// tag, and stderr for a desktop harness.  Nothing here is per-frame beyond the counters.
extern "C" void AndroidRunStage(const char *state, const char *detail);
#define GLES_RUN_STAGE(state, detail) AndroidRunStage(state, detail)
static void Gles_Log(const char *format, ...)
{
        char text[1024];
        va_list arguments;
        va_start(arguments, format);
        vsnprintf(text, sizeof(text), format, arguments);
        va_end(arguments);
        __android_log_print(ANDROID_LOG_INFO, "GeneralsAndroid", "%s", text);
        fprintf(stderr, "%s", text);
}
#else
#define GLES_RUN_STAGE(state, detail) ((void)(state), (void)(detail))
static void Gles_Log(const char *format, ...)
{
        va_list arguments;
        va_start(arguments, format);
        vfprintf(stderr, format, arguments);
        va_end(arguments);
}
#endif

namespace {

/// Presents between unconditional re-reads of the surface: about two seconds at 60 Hz.  The SDL
/// event watcher is the fast path; this bounds how long a change it never reported can go unseen.
const unsigned long long SURFACE_SAFETY_FRAMES = 120;

unsigned vertex_count(D3DPRIMITIVETYPE type, unsigned primitives)
{
        bool valid = false;
        const unsigned count = GlesPrimitiveOrder::Vertex_Count(type, primitives, valid);
        return valid ? count : 0;
}

double now_seconds()
{
        static const double frequency = (double)SDL_GetPerformanceFrequency();
        return (double)SDL_GetPerformanceCounter() / frequency;
}

const char *gl_error_name(GLenum error)
{
        switch (error) {
        case GL_INVALID_ENUM: return "GL_INVALID_ENUM";
        case GL_INVALID_VALUE: return "GL_INVALID_VALUE";
        case GL_INVALID_OPERATION: return "GL_INVALID_OPERATION";
        case GL_OUT_OF_MEMORY: return "GL_OUT_OF_MEMORY";
        default: return "GL error";
        }
}

int display_orientation_degrees(SDL_DisplayOrientation orientation)
{
        switch (orientation) {
        case SDL_ORIENTATION_PORTRAIT: return GLES_SURFACE_PORTRAIT;
        case SDL_ORIENTATION_LANDSCAPE: return GLES_SURFACE_LANDSCAPE;
        case SDL_ORIENTATION_PORTRAIT_FLIPPED: return GLES_SURFACE_PORTRAIT_FLIPPED;
        case SDL_ORIENTATION_LANDSCAPE_FLIPPED: return GLES_SURFACE_LANDSCAPE_FLIPPED;
        default: return GLES_SURFACE_UNKNOWN;
        }
}

GLuint compile_present_shader(GlesApi &api, GLenum type, const char *source, std::string &refusal)
{
        GLuint shader = api.CreateShader(type);
        if (shader == 0) {
                refusal = "glCreateShader failed";
                return 0;
        }
        api.ShaderSource(shader, 1, &source, NULL);
        api.CompileShader(shader);
        GLint compiled = 0;
        api.GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled == 0) {
                char log[512] = {};
                api.GetShaderInfoLog(shader, sizeof(log), NULL, log);
                refusal = std::string("present shader compile: ") + log;
                api.DeleteShader(shader);
                return 0;
        }
        return shader;
}

const char *PRESENT_VERTEX =
        "#version 310 es\n"
        "precision highp float;\n"
        "uniform vec2 uUvX;\n"
        "uniform vec2 uUvY;\n"
        "uniform vec2 uUvOffset;\n"
        "out vec2 vUv;\n"
        "void main()\n"
        "{\n"
        "       vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0,\n"
        "                     (gl_VertexID == 2) ? 3.0 : -1.0);\n"
        "       vUv = vec2(dot(p, uUvX), dot(p, uUvY)) + uUvOffset;\n"
        "       gl_Position = vec4(p, 0.0, 1.0);\n"
        "}\n";

const char *PRESENT_PIXEL =
        "#version 310 es\n"
        "precision highp float;\n"
        "uniform sampler2D uSource;\n"
        "in vec2 vUv;\n"
        "out vec4 oColor;\n"
        "void main()\n"
        "{\n"
        "       oColor = texture(uSource, vUv);\n"
        "}\n";

} // namespace

void GlesDevice9::Clear_Stage_Resolutions()
{
        memset(StageResolutions, 0, sizeof(StageResolutions));
}

GlesDevice9::GlesDevice9(PosixDirect3D9 *adapter, RenderWindow window, const D3DPRESENT_PARAMETERS &parameters) :
        PosixDevice9(adapter, window, parameters),
        State(Gl.Api()),
        Shaders(NULL),
        Resources(NULL),
        VertexUniformBuffer(0),
        PixelUniformBuffer(0),
        ConstantRing(false),
        ConstantRingCapacity(0),
        ConstantRingAlignment(256),
        ConstantRingHead(),
        ConstantRingOffset(),
        ConstantRingSize(),
        ConstantRingWraps(0),
        VertexRing(),
        IndexRing(),
        UniformRing(),
        ConstantRingFromStream(),
        ConstantRingStreamAdvance(),
        StreamRingTried(false),
        StreamRingEnabled(false),
        FrameVertexMs(0.0),
        FrameIndexMs(0.0),
        FrameCallMs(0.0),
        SessionVertexMs(0.0),
        SessionIndexMs(0.0),
        SessionCallMs(0.0),
        FrameRingDraws(0),
        FlatElidedDraws(0),
        InvalidateDefaultDepth(getenv("ZH_GLES_INVALIDATE") == NULL || getenv("ZH_GLES_INVALIDATE")[0] != '0'),
        FrameReady(false),
        FrameWidth(parameters.BackBufferWidth),
        FrameHeight(parameters.BackBufferHeight),
        TargetWidth(parameters.BackBufferWidth),
        TargetHeight(parameters.BackBufferHeight),
        TargetPlacement(0, 0, (int)parameters.BackBufferWidth, (int)parameters.BackBufferHeight),
        TargetPlacementKnown(parameters.BackBufferWidth != 0 && parameters.BackBufferHeight != 0),
        WindowWidth(0),
        WindowHeight(0),
        SdlDrawableWidth(0),
        SdlDrawableHeight(0),
        DrawableWidth(0),
        DrawableHeight(0),
        DisplayRotation(0),
        NaturalOrientationDegrees(-1),
        CurrentOrientationDegrees(-1),
        SurfaceRotation(0),
        SurfaceRotationKnown(false),
        RotationUnknownReported(false),
        SurfaceRotationApplies(false),
        SurfaceGeneration(0),
        CacheRedBits(0),
        CacheGreenBits(0),
        CacheBlueBits(0),
        CacheAlphaBits(0),
        BitsGeneration(0),
        BitsValid(false),
        SurfaceCache(),
        FrameInProgress(false),
        EglQueries(0),
        SurfaceInvalidationsLogged(0),
        LastSurfaceSafetyFrame(0),
        CpuMillisecondsTotal(0.0),
        SwapMillisecondsTotal(0.0),
        ViewportApplied(false),
        PresentSourceRect(),
        PresentDestinationRect(),
        ReportedSurfaceTuple(),
        ReportedFrameTargetKey(),
        PresentProgram(0),
        PresentSampler(-1),
        PresentUvX(-1),
        PresentUvY(-1),
        PresentUvOffset(-1),
        PresentProgramTried(false),
        PresentProgramRefusal(),
        BackTarget(0),
        BackTargetDepth(0),
        BackTargetDepthKey(),
        BackTargetColour(0),
        BackTargetWidth(0),
        BackTargetHeight(0),
        BackTargetGeneration(0),
        BackTargetHasStencil(false),
        FrameBackTarget(0),
        FrameBackTargetKnown(false),
        FrameDepthKey(),
        BackTargetRebuilds(0),
        VertexUploadedValid(false),
        PixelUploadedValid(false),
        VertexReferenced(false),
        PixelReferenced(false),
        UpReferenced(false),
        SamplerProgram(0),
        LastStateChanges(0),
        LastStateSuppressed(0),
        LastTextureBinds(0),
        LastUnitSwitches(0),
        LastProgramSwitches(0),
        LastTargetSwitches(0),
        LastTextureBytes(0),
        LastBufferBytes(0),
        LastProgramsBuilt(0),
        LastProgramLookups(0),
        LastProgramHits(0),
        LastProgramMisses(0),
        LastProgramMapHits(0),
        LastProgramLookupMs(0.0),
        LastProgramGenerateMs(0.0),
        LastProgramTranslateMs(0.0),
        LastProgramCompileMs(0.0),
        LastProgramLinkMs(0.0),
        FrameCpuStart(0.0),
        LastSwapEnd(0.0),
        PacedSwapEnd(0.0),
        PacedMilliseconds(0.0),
        PacedPresents(0),
        PacedNotes(0),
        LastPaceMs(0.0),
        SessionDrawMs(0.0),
        SessionTextureMs(0.0),
        SessionProgramMs(0.0),
        SessionConstantMs(0.0),
        SessionLogicMs(0.0),
        FrameDrawMs(0.0),
        FrameProgramMs(0.0),
        FrameConstantMs(0.0),
        FrameTextureMs(0.0),
        FrameWorstDrawMs(0.0),
        FrameWorstDrawFvf(0),
        FrameWorstDrawPrims(0),
        FrameWorstDrawVerts(0),
        FrameDraws(0),
        LastTexturesUploaded(0),
        SlowFrames(0),
        SlowFrameReports(0),
        UpVertexBuffer(0),
        UpVertexCapacity(0),
        WhiteTexture(0),
        FlatIndexBuffer(0),
        RewrittenIndexBuffer(0),
        IndexScanStorage(NULL),
        IndexScanLifetime(0),
        IndexScanVersion(0),
        IndexScanLength(0),
        IndexScanIndexSize(0),
        IndexScanStartIndex(0),
        IndexScanIndexCount(0),
        IndexScanBaseVertex(0),
        IndexScanCached(false),
        IndexScanValid(false),
        IndexScanMinVertex(0),
        IndexScanMaxVertex(0),
        IndexScanInvalidIndex(0),
        IndexScanInvalidFinalVertex(0),
        ReversedPrimitiveOrder(false),
        Draws(0),

        TerrainDraws(0),
        ModelDraws(0),
        WaterDraws(0),
        ShadowDraws(0),
        UiDraws(0),


        ReadbackCount(0),
        ReadbackBytesTotal(0),
        ReadbackMillisecondsTotal(0.0),
        ReadbackMaxMilliseconds(0.0),
        LossReported(false),
        ContextSerial(0),
        FrameSampleArmed(false),
        Resets(0),
        DiagnosticsEnabled(Gles_Diagnostics_Enabled()),
        DiagnosticInterval(Gles_Diagnostic_Interval()),
        DrawableMissingReported(false),
        SessionStart(now_seconds())
{
        Clear_Stage_Resolutions();
}

//-------------------------------------------------------------------------------------------------
// Surface dimensions and rotation (RAW 7.1).
//
// The logical back buffer (FrameWidth/FrameHeight) and the Android surface's drawable pixels
// are two different resources.  The surface can be rotated independently of the back buffer, and
// the rotation must be applied exactly once - in the viewport, the scissor and the present blit -
// never per-primitive and never twice.
//-------------------------------------------------------------------------------------------------

bool GlesDevice9::Update_Surface_Dimensions()
{
        if (Window == NULL) {
                return false;
        }
        SDL_Window *window = reinterpret_cast<SDL_Window *>(Window);
        int windowWidth = 0, windowHeight = 0;
        if (SDL_GetWindowSize(window, &windowWidth, &windowHeight)
                && windowWidth > 0 && windowHeight > 0) {
                WindowWidth = (unsigned)windowWidth;
                WindowHeight = (unsigned)windowHeight;
        }
        int sdlWidth = 0, sdlHeight = 0;
        if (SDL_GetWindowSizeInPixels(window, &sdlWidth, &sdlHeight)
                && sdlWidth > 0 && sdlHeight > 0) {
                SdlDrawableWidth = (unsigned)sdlWidth;
                SdlDrawableHeight = (unsigned)sdlHeight;
        }

        // The actual EGL draw surface is authoritative.  SDL's pixel size can be the display
        // bounds while Android's SurfaceView is smaller (insets/cutout) or can lag a recreation.
        int actualWidth = 0, actualHeight = 0;
        if (Gl.Current()) {
                ++EglQueries;
                Gl.Refresh_Drawable_Size();
                actualWidth = Gl.DrawableWidth();
                actualHeight = Gl.DrawableHeight();
        }
        if (actualWidth <= 0 || actualHeight <= 0) {
                actualWidth = sdlWidth;
                actualHeight = sdlHeight;
        }
        if (actualWidth <= 0 || actualHeight <= 0) {
                return false;
        }

        // The display containing this window, not the primary display.  This is a diagnostic and
        // the tie-breaker for 90 versus 270; it is not applied when the drawable already has the
        // logical orientation, because Android/SDL have already oriented the SurfaceView.
        int displayRotation = -1;
        int naturalOrientation = -1;
        int currentOrientation = -1;
        const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
        if (display != 0) {
                // SDL_GetNaturalDisplayOrientation is the panel's own orientation (from the
                // activity's Configuration); SDL_GetCurrentDisplayOrientation follows
                // Display.getRotation.  Both are logged with their source.
                naturalOrientation = display_orientation_degrees(SDL_GetNaturalDisplayOrientation(display));
                currentOrientation = display_orientation_degrees(SDL_GetCurrentDisplayOrientation(display));
                displayRotation = Gles_Rotation_From_Orientation_Degrees(naturalOrientation, currentOrientation);
        }
        NaturalOrientationDegrees = naturalOrientation;
        CurrentOrientationDegrees = currentOrientation;
        DisplayRotation = displayRotation >= 0 ? (unsigned)displayRotation : 0;
        SurfaceRotationKnown = displayRotation >= 0;
        if (!SurfaceRotationKnown && !RotationUnknownReported) {
                RotationUnknownReported = true;
                fprintf(stderr, "GlesDevice9: the window's display orientation is unknown; the "
                        "drawable/logical orientation decides the transform\n");
        }

        const unsigned effectiveRotation = Gles_Surface_Rotation(Parameters.BackBufferWidth,
                Parameters.BackBufferHeight, (unsigned)actualWidth, (unsigned)actualHeight,
                displayRotation);
        // The rotation is one number with one authority (Gles_Rotation_Source); the basis says
        // which input decided it, so a capture never has to guess why a turn was applied or not.
        const GlesRotationSource rotationSource = Gles_Rotation_Source(Parameters.BackBufferWidth,
                Parameters.BackBufferHeight, (unsigned)actualWidth, (unsigned)actualHeight,
                displayRotation);

        const bool changed = DrawableWidth != (unsigned)actualWidth
                || DrawableHeight != (unsigned)actualHeight
                || SurfaceRotation != effectiveRotation;
        if (changed) {
                DrawableWidth = (unsigned)actualWidth;
                DrawableHeight = (unsigned)actualHeight;
                SurfaceRotation = effectiveRotation;
                ++SurfaceGeneration;
                ViewportApplied = false;
                ReportedFrameTarget.clear();
                ReportedFrameTargetKey.clear();
                // Keep the target that holds the frame already drawn; the next Bind_Target
                // releases it through BackTargetGeneration and makes one for the new surface.
        }

        // A mismatch is a real observation, not a reason to size the GL target from SDL.  Print it
        // once per changed tuple so the device log names both values.
        char tuple[256];
        snprintf(tuple, sizeof(tuple), "%ux%u|%ux%u|%ux%u|%u|%u|%d|%d|%u", WindowWidth, WindowHeight,
                SdlDrawableWidth, SdlDrawableHeight, DrawableWidth, DrawableHeight, DisplayRotation,
                SurfaceRotation, NaturalOrientationDegrees, CurrentOrientationDegrees,
                SurfaceGeneration);
        if (ReportedSurfaceTuple != tuple) {
                ReportedSurfaceTuple = tuple;
                // Every value names where it came from: window_points is SDL_GetWindowSize,
                // sdl_drawable is SDL_GetWindowSizeInPixels, egl_drawable is eglQuerySurface,
                // display_natural/display_current are SDL_GetNaturalDisplayOrientation and
                // SDL_GetCurrentDisplayOrientation, logical is the D3D9 back buffer.
                fprintf(stderr, "GlesDevice9: surface logical=%ux%u window_points=%ux%u sdl_drawable=%ux%u "
                        "egl_drawable=%ux%u display_natural=%d display_current=%d display_rotation=%u "
                        "surface_rotation=%u rotation_source=%s surface_generation=%u\n",
                        Parameters.BackBufferWidth, Parameters.BackBufferHeight, WindowWidth,
                        WindowHeight, SdlDrawableWidth, SdlDrawableHeight, DrawableWidth, DrawableHeight,
                        NaturalOrientationDegrees, CurrentOrientationDegrees, DisplayRotation,
                        SurfaceRotation, Gles_Rotation_Source_Name(rotationSource), SurfaceGeneration);
                if (SdlDrawableWidth != 0 && SdlDrawableHeight != 0
                        && (SdlDrawableWidth != DrawableWidth || SdlDrawableHeight != DrawableHeight)) {
                        fprintf(stderr, "GlesDevice9: SDL pixel size %ux%u disagrees with the EGL "
                                "drawable %ux%u; the EGL drawable is authoritative\n",
                                SdlDrawableWidth, SdlDrawableHeight, DrawableWidth, DrawableHeight);
                }
        }

        // The next viewport/scissor call picks up a changed rotation.  If the default framebuffer is
        // the current target, refresh its placement too, so a resize/orientation change during play
        // does not wait for a reset.  Render targets keep their logical geometry.
        if (FrameReady && SurfaceRotationApplies) {
                Set_Target_Geometry(true);
        }
        return true;
}

bool GlesDevice9::Ensure_Surface_Dimensions()
{
        // The platform bumps this counter from its SDL event watcher, which Android can run on the
        // activity's thread.  Consuming it here keeps the check thread-safe and every log line on
        // the game thread.  A missed event is not fatal: the counter is only an early warning, and
        // the frame boundary reads the dimensions anyway when a reset or a context loss says so.
        const unsigned events = SdlSurfaceEvents.exchange(0, std::memory_order_relaxed);
        if (events != 0) {
                Invalidate_Surface_Dimensions("an SDL surface event");
        }
        // The floor under the event watcher: a surface that changed without an event (a driver
        // resizing the buffer, a watcher that never ran) would otherwise stay stale for the rest of
        // the session.  Two eglQuerySurface calls every SURFACE_SAFETY_FRAMES presents bound that.
        const unsigned long long frame = Current_Frame();
        if (frame - LastSurfaceSafetyFrame >= SURFACE_SAFETY_FRAMES) {
                LastSurfaceSafetyFrame = frame;
                SurfaceCache.Mark_Stale();
        }
        if (!SurfaceCache.Needs_Refresh()) {
                return true;
        }
        if (!Update_Surface_Dimensions()) {
                return false;
        }
        SurfaceCache.Refreshed();
        return true;
}

void GlesDevice9::Invalidate_Surface_Dimensions(const char *reason)
{
        const bool wasCurrent = SurfaceCache.Current_Dimensions();
        SurfaceCache.Invalidate();
        if (!wasCurrent) {
                return;
        }
        // A resize can arrive as several SDL events.  The cache counts the valid -> stale
        // transition once; the log names the first few transitions and then one in sixty-four,
        // so a phone log stays readable without losing the count.
        ++SurfaceInvalidationsLogged;
        if (SurfaceInvalidationsLogged <= 8 || (SurfaceInvalidationsLogged % 64) == 0) {
                Gles_Log("GlesDevice9: surface dimensions invalidated by %s (generation %u)\n",
                        reason, SurfaceGeneration);
        }
}

GlesRect GlesDevice9::Target_Rect_To_GL(const GlesRect &rectangle) const
{
        return Gles_Rotate_Rect(rectangle, SurfaceRotationApplies ? SurfaceRotation : 0,
                (int)TargetWidth, (int)TargetHeight);
}

void GlesDevice9::Drawable_Rotated(unsigned &w, unsigned &h) const
{
        Gles_Rotated_Canvas(DrawableWidth, DrawableHeight, SurfaceRotation, w, h);
}

void GlesDevice9::Set_Target_Geometry(bool default_framebuffer)
{
        if (FrameWidth == 0 || FrameHeight == 0) {
                TargetWidth = TargetHeight = 0;
                TargetPlacement = GlesRect();
                TargetPlacementKnown = false;
                ViewportApplied = false;
                return;
        }
        // A default-framebuffer present is the drawable and follows the effective surface rotation
        // even when no draw called Bind_Target this frame; an offscreen FBO is already logical
        // pixels.
        SurfaceRotationApplies = default_framebuffer;
        if (default_framebuffer) {
                const GlesTargetGeometry geometry = Gles_Target_Geometry(FrameWidth, FrameHeight,
                        DrawableWidth, DrawableHeight, SurfaceRotation);
                TargetWidth = geometry.Width != 0 ? geometry.Width : FrameWidth;
                TargetHeight = geometry.Height != 0 ? geometry.Height : FrameHeight;
                TargetPlacement = geometry.Placement;
        } else {
                // A framebuffer made for the logical target (the back-buffer FBO or a custom render
                // target) is exactly the target's size; there is no letterbox inside it.
                TargetWidth = FrameWidth;
                TargetHeight = FrameHeight;
                TargetPlacement = GlesRect(0, 0, (int)FrameWidth, (int)FrameHeight);
        }
        TargetPlacementKnown = TargetWidth != 0 && TargetHeight != 0 && !TargetPlacement.empty();
        ViewportApplied = false;
}

GlesRect GlesDevice9::Map_Target_Rect(const GlesRect &rectangle) const
{
        if (!TargetPlacementKnown) {
                return rectangle;
        }
        return Gles_Scale_Rect(rectangle, FrameWidth, FrameHeight, TargetPlacement);
}

GlesDevice9::~GlesDevice9()
{
        if (DiagnosticsEnabled) {
                Report_Diagnostics("shutdown");
        }
        unsigned built = 0, refused = 0, unique = 0, entries = 0, capacity = 0, probes = 0, growths = 0;
        unsigned lookups = 0, hits = 0;
        if (Shaders != NULL) {
                built = Shaders->Programs_Built();
                refused = Shaders->Programs_Refused();
                unique = Shaders->Unique_Programs();
                entries = Shaders->Cache_Entries();
                capacity = Shaders->Cache_Capacity();
                probes = Shaders->Cache_Probes();
                growths = Shaders->Cache_Growths();
                lookups = Shaders->Memo_Lookups();
                hits = Shaders->Memo_Hits();
        }
        // Taken before the registry dies: the summary below is written after it, and a line that
        // read these afterwards would always say zero.
        unsigned depthLive = 0, depthCreated = 0, depthReused = 0, unsynchronizedWrites = 0;
        if (Resources != NULL) {
                unsynchronizedWrites = Resources->Unsynchronized_Buffer_Writes();
                depthLive = Resources->Depth_Resource_Count();
                depthCreated = Resources->Depth_Created_Count();
                depthReused = Resources->Depth_Reused_Count();
                Resources->Release_All();
                delete Resources;
                Resources = NULL;
        }
        if (Shaders != NULL) {
                Shaders->Release_All();
                delete Shaders;
                Shaders = NULL;
        }
        Release_Back_Target();
        if (Gl.Valid()) {
                GlesApi &api = Gl.Api();
                // The sampler objects are the state cache's, and they die with the context.
                State.Release_Samplers();
                Release_Stream_Ring(VertexRing, true);
                Release_Stream_Ring(IndexRing, true);
                Release_Stream_Ring(UniformRing, true);
                if (UpVertexBuffer != 0) api.DeleteBuffers(1, &UpVertexBuffer);
                if (WhiteTexture != 0) api.DeleteTextures(1, &WhiteTexture);
                if (FlatIndexBuffer != 0) api.DeleteBuffers(1, &FlatIndexBuffer);
                if (RewrittenIndexBuffer != 0) api.DeleteBuffers(1, &RewrittenIndexBuffer);
                if (VertexUniformBuffer != 0) api.DeleteBuffers(1, &VertexUniformBuffer);
                if (PixelUniformBuffer != 0) api.DeleteBuffers(1, &PixelUniformBuffer);
                if (PresentProgram != 0) api.DeleteProgram(PresentProgram);
        }
        Gl.Destroy();
        if (Draws != 0 || !Refusals.empty()) {
                // The session's totals, one line per kind.  Every number is a counter the device kept
                // where the work happened; nothing here is inferred.  The two times are wall-clock
                // spans measured around the frame and around the swap - CPU observation, never GPU
                // time - and no frame rate is derived from them: the session includes the cold start,
                // loading and every stall, so presents over its length is not a frame rate.  A
                // windowed rate is the profiler's (ZH_GLES_PROFILE), and it says which window it is.
                fprintf(stderr, "GlesDevice9: GLES session draws=requested:%llu/submitted:%llu/refused:%llu"
                        " presents=%u swaps=%llu\n",
                        Milestones.Requests_Count(), Milestones.Submitted_Count(), Milestones.Refused_Count(),
                        PresentCount, Milestones.Swaps_Count());
                // The draw-category split the 892-draw capture lacked.  Terrain, models, water,
                // the sun capture and the interface are counted at the one place every draw passes.
                fprintf(stderr, "GlesDevice9: GLES session draw categories terrain=%llu model=%llu"
                        " water=%llu shadow=%llu ui=%llu\n",
                        TerrainDraws, ModelDraws, WaterDraws, ShadowDraws, UiDraws);
                // What the program cache cost over the run: the lookups it answered from the table,
                // the probes a collision cost, and the slots it needed for the programs that exist.
                fprintf(stderr, "GlesDevice9: GLES session programs built=%u refused=%u, cache %u/%u lookups"
                        " answered, %u entries in %u slots, %u probes, %u rehashes, %u distinct\n",
                        built, refused, hits, lookups, entries, capacity, probes, growths, unique);
                // How often the surface was actually read: a per-frame cost, not a per-draw one.
                fprintf(stderr, "GlesDevice9: GLES session surface refreshes=%u egl_queries=%u"
                        " invalidations=%u generations=%u; framebuffer binds=%u, back targets rebuilt=%u,"
                        " resets=%u\n",
                        SurfaceCache.Refresh_Count(), EglQueries, SurfaceCache.Invalidation_Count(),
                        SurfaceGeneration, State.Target_Switches(), BackTargetRebuilds, Resets);
                // Depth storage: one renderbuffer per depth surface *and target size*, because GL
                // cannot attach a larger one.  A created count that keeps growing over a session
                // means targets are being rebuilt, not that the sizes are wrong.
                fprintf(stderr, "GlesDevice9: GLES session depth renderbuffers live=%u created=%u reused=%u\n",
                        depthLive, depthCreated, depthReused);
                // Streaming: NOOVERWRITE appends written through an unsynchronized map, and how often
                // the constant ring wrapped (each wrap is one orphaned store, not one per draw).
                fprintf(stderr, "GlesDevice9: GLES session streaming unsynchronized_buffer_writes=%u "
                        "constant_ring=%d constant_ring_wraps=%u\n", unsynchronizedWrites,
                        ConstantRing ? 1 : 0, ConstantRingWraps);
                fprintf(stderr, "GlesDevice9: GLES session cpu=%.1f ms before the swap, swap=%.1f ms over %u"
                        " presents (CPU-observed spans, not GPU time; no FPS derived)\n",
                        CpuMillisecondsTotal, SwapMillisecondsTotal, PresentCount);
                // Of that cpu span, how much was the GLES draw path itself and how much the engine
                // between draws; plus the frames past 100 ms swap-to-swap and the time before render.
                fprintf(stderr, "GlesDevice9: GLES session split gles_draw=%.1f ms (textures=%.1f program=%.1f "
                        "state_constants=%.1f) engine_render=%.1f ms logic=%.1f ms slow_frames=%u\n",
                        SessionDrawMs, SessionTextureMs, SessionProgramMs, SessionConstantMs,
                        CpuMillisecondsTotal - SessionDrawMs, SessionLogicMs, SlowFrames);
                fprintf(stderr, "GlesDevice9: GLES session pacing presents_waited=%u waited=%.1f ms\n",
                        PacedPresents, PacedMilliseconds);
                fprintf(stderr, "GlesDevice9: GLES session draw_path vertex=%.1f ms index=%.1f ms call=%.1f ms\n",
                        SessionVertexMs, SessionIndexMs, SessionCallMs);
                fprintf(stderr, "GlesDevice9: GLES session stream_ring enabled=%d vertex_bytes=%llu writes=%llu "
                        "index_bytes=%llu writes=%llu constant_bytes=%llu writes=%llu fence_waits=%llu "
                        "wait=%.1f ms too_large=%llu\n", StreamRingEnabled ? 1 : 0,
                        VertexRing.Bytes, VertexRing.Writes, IndexRing.Bytes, IndexRing.Writes,
                        UniformRing.Bytes, UniformRing.Writes,
                        VertexRing.Waits + IndexRing.Waits + UniformRing.Waits,
                        VertexRing.WaitMs + IndexRing.WaitMs + UniformRing.WaitMs,
                        VertexRing.TooLarge + IndexRing.TooLarge + UniformRing.TooLarge);
                // The blocking readback: GetRenderTargetData and the default-target read call
                // glReadPixels, which stalls the GPU.  The count and the CPU span are what the
                // frame-time spikes can be checked against; this is not GPU time.
                fprintf(stderr, "GlesDevice9: GLES session readbacks=%llu bytes=%llu cpu=%.1f ms max=%.1f ms"
                        " (blocking glReadPixels; CPU-observed)\n",
                        ReadbackCount, ReadbackBytesTotal, ReadbackMillisecondsTotal, ReadbackMaxMilliseconds);
                // The totals above answer "how much", never "was it the loop or the loading": a
                // session that spent its time in one map load and one that ran slowly throughout
                // produce the same average.  The last frames' own times separate them.
                char frameTimes[256];
                Profiler.Write_Frame_Times(frameTimes, sizeof(frameTimes));
                fprintf(stderr, "GlesDevice9: GLES session frame times: %s\n", frameTimes);
                for (std::map<std::string, unsigned>::const_iterator it = Refusals.begin(); it != Refusals.end(); ++it) {
                        fprintf(stderr, "GlesDevice9:   refused %u: %s\n", it->second, it->first.c_str());
                }
        }
}

RenderResult GlesDevice9::Gles_Create_Frame()
{
        if (FrameReady) {
                return D3D_OK;
        }
        if (Window == NULL) {
                fprintf(stderr, "GlesDevice9: the GLES backend needs a window; there is none\n");
                return D3DERR_NOTAVAILABLE;
        }
        char error[512];
        const bool vsync = Parameters.PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE;
        if (!Gl.Create(reinterpret_cast<SDL_Window *>(Window), vsync, error, sizeof(error))) {
                fprintf(stderr, "GlesDevice9: %s\n", error);
                return D3DERR_NOTAVAILABLE;
        }
        GlesCapabilityPolicyResult policy;
        if (!Gles_Device_Capabilities_Usable(Gl.Capabilities(), Gl.CapabilitiesValid(), policy)) {
                const std::string refusal = Gles_Device_Capability_Refusal(Gl.CapabilityRefusal());
                fprintf(stderr, "GlesDevice9: %s\n", refusal.c_str());
                GLES_RUN_STAGE("GLES_DEVICE", refusal.c_str());
                Gl.Destroy();
                return D3DERR_NOTAVAILABLE;
        }
        // A new context knows nothing: the cache is told so before anything is bound through it.
        State.Reset();
        Shaders = new GlesShaders(Gl.Api());
        // The profiler decides whether the per-draw clock reads are worth taking, and hears about each
        // program build as it happens, so the one expensive variant is named rather than averaged.
        Shaders->Set_Profiling(Profiler.Enabled());
        Shaders->Set_Build_Reporter(&GlesDevice9::Build_Reported, this);
        Resources = new GlesResources(Gl.Api(), State);
        Apply_Context_Capabilities();
        Make_Constant_Buffers();
        FrameWidth = Parameters.BackBufferWidth;
        FrameHeight = Parameters.BackBufferHeight;
        // The initial read of SDL and EGL: nothing is cached yet, so this is the one query the
        // device is guaranteed to make before its first draw.
        Invalidate_Surface_Dimensions("device creation");
        Ensure_Surface_Dimensions();
        Set_Target_Geometry(true);
        FrameReady = true;
        fprintf(stderr, "GlesDevice9: OpenGL ES %d.%d, %s / %s (%s)\n", Gl.MajorVersion(), Gl.MinorVersion(),
                Gl.Vendor(), Gl.Renderer(), Gl.Version());
        if (Gl.CapabilitiesValid()) {
                fprintf(stderr, "GlesDevice9: %s\n", Gles_Capability_Line(Gl.Capabilities()).c_str());
        } else {
                fprintf(stderr, "GlesDevice9: capability query failed: %s\n", Gl.CapabilityRefusal());
        }
        Report_Frame_Target();

        return D3D_OK;
}

void GlesDevice9::Apply_Context_Capabilities()
{
        if (Resources == NULL) {
                return;
        }
        GlesCapabilityPolicyResult policy;
        if (Gles_Device_Capabilities_Usable(Gl.Capabilities(), Gl.CapabilitiesValid(), policy)) {
                const GlesCapabilities &caps = Gl.Capabilities();
                Resources->Set_Capabilities(caps.S3TC, policy.AnisotropicFiltering,
                        (GLint)policy.MaxAnisotropy, caps.BorderClamp, policy.MaxTextureExtent,
                        policy.MaxRenderbufferExtent);
        }
        State.Set_Anisotropic_Supported(Resources->Anisotropic_Textures());
        State.Set_Border_Clamp_Supported(Resources->Border_Clamp_Textures());
}

RenderResult GlesDevice9::GetDeviceCaps(D3DCAPS9 *caps)
{
        RenderResult result = PosixDevice9::GetDeviceCaps(caps);
        if (result != D3D_OK || caps == NULL) {
                return result;
        }
        const unsigned baseStages = caps->MaxTextureBlendStages;
        const unsigned baseTextures = caps->MaxSimultaneousTextures;
        GlesCapabilityPolicyResult policy;
        if (!Gles_Device_Capabilities_Usable(Gl.Capabilities(), Gl.CapabilitiesValid(), policy)) {
                // The base caps carry 8192 and anisotropy 16.  On a failed query those are guesses,
                // not device facts, so no caller may see them.
                *caps = D3DCAPS9();
                return D3DERR_NOTAVAILABLE;
        }
        caps->MaxTextureWidth = policy.MaxTextureExtent;
        caps->MaxTextureHeight = policy.MaxTextureExtent;
        caps->MaxTextureRepeat = policy.MaxTextureExtent;
        // The GLES stage binder samples 2D textures only; the CPU cube/volume containers cannot be
        // attached to a stage, so the device must not claim them.
        caps->TextureCaps &= ~D3DPTEXTURECAPS_CUBEMAP;
        caps->CubeTextureFilterCaps = 0;
        caps->MaxVolumeExtent = 0;
        caps->MaxAnisotropy = policy.MaxAnisotropy;
        if (!policy.AnisotropicFiltering) {
                caps->TextureFilterCaps &= ~(D3DPTFILTERCAPS_MINFANISOTROPIC
                        | D3DPTFILTERCAPS_MAGFANISOTROPIC);
        }
        // BORDER is translatable only with the queried extension (Gles_Translate_AddressMode
        // refuses it otherwise); advertise it from the same answer that gates the sampler.
        caps->TextureAddressCaps = D3DPTADDRESS_WRAP | D3DPTADDRESS_MIRROR | D3DPTADDRESS_CLAMP
                | (Gl.Capabilities().BorderClamp ? D3DPTADDRESS_BORDER : 0);
        caps->MaxTextureBlendStages = baseStages < policy.MaxTextureStages
                ? baseStages : policy.MaxTextureStages;
        caps->MaxSimultaneousTextures = baseTextures < policy.MaxSimultaneousTextures
                ? baseTextures : policy.MaxSimultaneousTextures;
        return result;
}

RenderResult GlesDevice9::CreateTexture(unsigned int width, unsigned int height, unsigned int levels,
        RenderUInt32 usage, D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9 **texture, void **shared)
{
        if (texture != NULL) {
                GlesCapabilityPolicyResult policy;
                if (!Gles_Device_Capabilities_Usable(Gl.Capabilities(), Gl.CapabilitiesValid(), policy)) {
                        return D3DERR_NOTAVAILABLE;
                }
                if (width > policy.MaxTextureExtent || height > policy.MaxTextureExtent) {
                        return D3DERR_INVALIDCALL;
                }
        }
        return PosixDevice9::CreateTexture(width, height, levels, usage, format, pool, texture, shared);
}

RenderResult GlesDevice9::CreateRenderTarget(unsigned int width, unsigned int height, D3DFORMAT format,
        D3DMULTISAMPLE_TYPE multisample, RenderUInt32 quality, int lockable, IDirect3DSurface9 **surface,
        void **shared)
{
        if (surface != NULL) {
                GlesCapabilityPolicyResult policy;
                if (!Gles_Device_Capabilities_Usable(Gl.Capabilities(), Gl.CapabilitiesValid(), policy)) {
                        return D3DERR_NOTAVAILABLE;
                }
                if (width > policy.MaxTextureExtent || height > policy.MaxTextureExtent
                        || width > policy.MaxRenderbufferExtent || height > policy.MaxRenderbufferExtent) {
                        return D3DERR_INVALIDCALL;
                }
        }
        return PosixDevice9::CreateRenderTarget(width, height, format, multisample, quality, lockable, surface,
                shared);
}

RenderResult GlesDevice9::CreateDepthStencilSurface(unsigned int width, unsigned int height, D3DFORMAT format,
        D3DMULTISAMPLE_TYPE multisample, RenderUInt32 quality, int discard, IDirect3DSurface9 **surface,
        void **shared)
{
        if (surface != NULL) {
                GlesCapabilityPolicyResult policy;
                if (!Gles_Device_Capabilities_Usable(Gl.Capabilities(), Gl.CapabilitiesValid(), policy)) {
                        return D3DERR_NOTAVAILABLE;
                }
                if (width > policy.MaxRenderbufferExtent || height > policy.MaxRenderbufferExtent) {
                        return D3DERR_INVALIDCALL;
                }
        }
        return PosixDevice9::CreateDepthStencilSurface(width, height, format, multisample, quality, discard,
                surface, shared);
}

void GlesDevice9::Build_Reported(void *user, const char *key, double generate_ms, double translate_ms,
        double compile_ms, double link_ms)
{
        GlesDevice9 *device = static_cast<GlesDevice9 *>(user);
        if (device != NULL) {
                device->Profiler.Note_Program_Build(key, generate_ms, translate_ms, compile_ms, link_ms);
        }
}

// Always on, bounded: a frame whose swap-to-swap wall time passes the threshold is described in
// one line that splits its time between the engine before rendering ("logic": previous swap to the
// frame's first device work), the render span outside the GLES draw path ("engine_render": W3D's
// own CPU work between draws, locks, CPU-side vertex/shadow builds), and the GLES draw path itself
// with its program, state/constant and texture shares.  This is what tells a GLES cost from an
// engine cost on the device, without ZH_GLES_PROFILE.
// The presentation cap: the logic ticks at 30 Hz (LOGICFRAMES_PER_SECOND) and smooth motion draws
// the units between its last two ticks, so a picture every 1/60 s already shows every unit move at
// 60 Hz.  Without a cap, vsync on a 90/120/144 Hz panel lets the renderer draw two pictures per
// 60 Hz step: twice the GPU and CPU render work and heat for no more motion than 60 Hz carries.
// The wait ends a little before the 60 Hz step so the swap still meets the vblank it is aimed at.
// ZH_GLES_FPS_CAP sets the rate (0 turns the cap off).  Returns the milliseconds waited.
double GlesDevice9::Pace_Present()
{
        static const int cap = []() {
                const char *value = getenv("ZH_GLES_FPS_CAP");
                if (value == NULL || *value == 0) {
                        return 60;
                }
                const long parsed = strtol(value, NULL, 10);
                return parsed <= 0 ? 0 : (int)std::min(parsed, 1000L);
        }();
        if (cap <= 0 || PacedSwapEnd <= 0.0) {
                return 0.0;
        }
        if (PacedNotes == 0) {
                ++PacedNotes;
                Gles_Log("GlesDevice9: present paced to %d Hz (logic %d Hz, units blended between ticks); "
                        "ZH_GLES_FPS_CAP=0 turns it off\n", cap, 30);
        }
        const double period = 1.0 / (double)cap;
        // 1.5 ms early: the swap's own vsync wait lands the picture on the step's vblank.
        const double deadline = PacedSwapEnd + period - 0.0015;
        const double start = now_seconds();
        if (start >= deadline) {
                return 0.0;
        }
        SDL_DelayPrecise((Uint64)((deadline - start) * 1e9));
        const double waited = (now_seconds() - start) * 1000.0;
        PacedMilliseconds += waited;
        ++PacedPresents;
        return waited;
}

void GlesDevice9::Report_Slow_Frame(double cpu_ms, double swap_ms, double swap_end)
{
        const double wall = LastSwapEnd > 0.0 ? (swap_end - LastSwapEnd) * 1000.0 : 0.0;
        const double logic = wall - cpu_ms - swap_ms - LastPaceMs;
        const unsigned uploaded = Resources != NULL ? Resources->Textures_Uploaded() : 0;
        const unsigned textureUploads = uploaded - LastTexturesUploaded;
        LastTexturesUploaded = uploaded;
        const double kThreshold = 100.0;
        if (PresentCount > 2 && wall >= kThreshold) {
                ++SlowFrames;
                if (SlowFrameReports < 120) {
                        ++SlowFrameReports;
                        const GlesFrameStats &work = FrameWork;
                        Gles_Log("[GLES-SLOW-FRAME] frame=%u wall=%.1f logic=%.1f render=%.1f swap=%.1f "
                                "gles_draw=%.1f (program=%.1f state_constants=%.1f textures=%.1f vertex=%.1f "
                                "index=%.1f call=%.1f other=%.1f) ring_draws=%u flat_elided=%u "
                                "engine_render=%.1f draws=%u worst_draw=%.2fms type=0x%x prims=%u verts=%u "
                                "tex_uploads=%u tex_bytes=%u buf_uploads=%u buf_bytes=%u uniform_uploads=%u "
                                "shader_builds=%u shader_ms=%.1f target_switches=%u\n",
                                PresentCount, wall, logic, cpu_ms, swap_ms, FrameDrawMs, FrameProgramMs,
                                FrameConstantMs, FrameTextureMs, FrameVertexMs, FrameIndexMs, FrameCallMs,
                                FrameDrawMs - FrameProgramMs - FrameConstantMs - FrameTextureMs
                                        - FrameVertexMs - FrameIndexMs - FrameCallMs, FrameRingDraws, FlatElidedDraws,
                                cpu_ms - FrameDrawMs, FrameDraws, FrameWorstDrawMs, FrameWorstDrawFvf,
                                FrameWorstDrawPrims, FrameWorstDrawVerts, textureUploads, work.TextureBytes,
                                work.BufferUploads, work.BufferBytes, work.UniformUploads, work.ShaderCompiles,
                                work.ShaderCompilationMs + work.ShaderLinkingMs, work.TargetSwitches);
                }
        }
        SessionDrawMs += FrameDrawMs;
        SessionTextureMs += FrameTextureMs;
        SessionProgramMs += FrameProgramMs;
        SessionConstantMs += FrameConstantMs;
        SessionVertexMs += FrameVertexMs;
        SessionIndexMs += FrameIndexMs;
        SessionCallMs += FrameCallMs;
        if (LastSwapEnd > 0.0 && logic > 0.0) {
                SessionLogicMs += logic;
        }
        LastSwapEnd = swap_end;
        FrameDrawMs = FrameProgramMs = FrameConstantMs = FrameTextureMs = FrameWorstDrawMs = 0.0;
        FrameWorstDrawFvf = FrameWorstDrawPrims = FrameWorstDrawVerts = FrameDraws = 0;
        FrameVertexMs = FrameIndexMs = FrameCallMs = 0.0;
        FrameRingDraws = 0;
        FlatElidedDraws = 0;
}

void GlesDevice9::Collect_Counters()
{
        GlesFrameStats &work = FrameWork;
        work.StateIssued = State.State_Changes() - LastStateChanges;
        work.StateSuppressed = State.Suppressed_Calls() - LastStateSuppressed;
        work.TextureBinds = State.Texture_Binds() - LastTextureBinds;
        work.ProgramSwitches = State.Program_Switches() - LastProgramSwitches;
        work.TargetSwitches = State.Target_Switches() - LastTargetSwitches;
        LastStateChanges = State.State_Changes();
        LastStateSuppressed = State.Suppressed_Calls();
        LastTextureBinds = State.Texture_Binds();
        LastUnitSwitches = State.Unit_Switches();
        LastProgramSwitches = State.Program_Switches();
        LastTargetSwitches = State.Target_Switches();
        if (Resources != NULL) {
                work.TextureBytes = Resources->Texture_Bytes_Uploaded() - LastTextureBytes;
                work.BufferBytes += Resources->Buffer_Bytes_Uploaded() - LastBufferBytes;
                LastTextureBytes = Resources->Texture_Bytes_Uploaded();
                LastBufferBytes = Resources->Buffer_Bytes_Uploaded();
        }
        if (Shaders != NULL) {
                work.ShaderCompiles = Shaders->Programs_Built() - LastProgramsBuilt;
                LastProgramsBuilt = Shaders->Programs_Built();
                // The program cache's own numbers: how often a draw was answered without a text key,
                // and where the frames that did have to build a program spent their time.
                work.ShaderLookups = Shaders->Memo_Lookups() - LastProgramLookups;
                work.ShaderHits = Shaders->Memo_Hits() - LastProgramHits;
                work.ShaderMisses = Shaders->Memo_Misses() - LastProgramMisses;
                work.ShaderMapHits = Shaders->Map_Hits() - LastProgramMapHits;
                work.ShaderPrograms = Shaders->Unique_Programs();
                work.ShaderRefused = Shaders->Programs_Refused();
                work.ShaderLookupMs = Shaders->Milliseconds_Looking_Up() - LastProgramLookupMs;
                work.ShaderGenerationMs = Shaders->Milliseconds_Generating() - LastProgramGenerateMs;
                work.ShaderTranslationMs = Shaders->Milliseconds_Translating() - LastProgramTranslateMs;
                work.ShaderCompilationMs = Shaders->Milliseconds_Compiling() - LastProgramCompileMs;
                work.ShaderLinkingMs = Shaders->Milliseconds_Linking() - LastProgramLinkMs;
                LastProgramLookups = Shaders->Memo_Lookups();
                LastProgramHits = Shaders->Memo_Hits();
                LastProgramMisses = Shaders->Memo_Misses();
                LastProgramMapHits = Shaders->Map_Hits();
                LastProgramLookupMs = Shaders->Milliseconds_Looking_Up();
                LastProgramGenerateMs = Shaders->Milliseconds_Generating();
                LastProgramTranslateMs = Shaders->Milliseconds_Translating();
                LastProgramCompileMs = Shaders->Milliseconds_Compiling();
                LastProgramLinkMs = Shaders->Milliseconds_Linking();
        }
        Profiler.Frame() = work;
}

bool GlesDevice9::Make_Constant_Buffers()
{
        GlesApi &api = Gl.Api();
        auto release = [&]() {
                State.BindUniformBlock(0, 0);
                State.BindUniformBlock(1, 0);
                if (VertexUniformBuffer != 0) {
                        api.DeleteBuffers(1, &VertexUniformBuffer);
                        State.ForgetBuffer(VertexUniformBuffer);
                        VertexUniformBuffer = 0;
                }
                if (PixelUniformBuffer != 0) {
                        api.DeleteBuffers(1, &PixelUniformBuffer);
                        State.ForgetBuffer(PixelUniformBuffer);
                        PixelUniformBuffer = 0;
                }
        };
        // A retry after a failed creation must not adopt a name from the failed attempt.
        release();
        ConstantMemo.Invalidate();
        VertexUploadedValid = false;
        PixelUploadedValid = false;
        VertexReferenced = false;
        PixelReferenced = false;
        VertexUploaded.clear();
        PixelUploaded.clear();

        GlesResources::Drain_Gpu_Errors(api, "constant buffer creation");
        api.GenBuffers(1, &VertexUniformBuffer);
        if (VertexUniformBuffer == 0) {
                if (GlesResources::Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesDevice9: the driver did not create the vertex constant buffer\n");
                }
                release();
                return false;
        }
        // The ring needs glMapBufferRange/glUnmapBuffer/glBindBufferRange (ES 3.0 core; loaded as
        // optional) and a sane offset alignment.  Without them each slot keeps one block-sized store.
        ConstantRing = api.MapBufferRange != NULL && api.UnmapBuffer != NULL && api.BindBufferRange != NULL;
        ConstantRingAlignment = 256;
        if (ConstantRing) {
                GLint alignment = 0;
                api.GetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
                if (alignment > 0 && alignment <= 4096) {
                        ConstantRingAlignment = alignment;
                }
        }
        // 1 MiB per slot holds ~250 engine-constant blocks (4 KiB) or ~1000 fixed-function blocks per
        // wrap; a wrap orphans the store, which the driver keeps alive for queued draws.
        ConstantRingCapacity = ConstantRing ? (GLsizeiptr)(1u << 20) : 0;
        for (unsigned slot = 0; slot < 2; ++slot) {
                ConstantRingHead[slot] = 0;
                ConstantRingOffset[slot] = 0;
                ConstantRingSize[slot] = 0;
        }
        State.BindBuffer(GL_UNIFORM_BUFFER, VertexUniformBuffer);
        api.BufferData(GL_UNIFORM_BUFFER, ConstantRing ? ConstantRingCapacity
                : (GLsizeiptr)sizeof(SdlVertexConstants), NULL, GL_DYNAMIC_DRAW);
        std::string refusal;
        if (GlesResources::Upload_Error(api, "vertex constant buffer allocation", refusal)) {
                if (GlesResources::Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesDevice9: %s\n", refusal.c_str());
                }
                release();
                return false;
        }

        api.GenBuffers(1, &PixelUniformBuffer);
        if (PixelUniformBuffer == 0) {
                if (GlesResources::Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesDevice9: the driver did not create the pixel constant buffer\n");
                }
                release();
                return false;
        }
        State.BindBuffer(GL_UNIFORM_BUFFER, PixelUniformBuffer);
        api.BufferData(GL_UNIFORM_BUFFER, ConstantRing ? ConstantRingCapacity
                : (GLsizeiptr)sizeof(SdlPixelConstants), NULL, GL_DYNAMIC_DRAW);
        if (GlesResources::Upload_Error(api, "pixel constant buffer allocation", refusal)) {
                if (GlesResources::Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesDevice9: %s\n", refusal.c_str());
                }
                release();
                return false;
        }

        State.BindUniformBlock(0, VertexUniformBuffer);
        State.BindUniformBlock(1, PixelUniformBuffer);
        return true;
}

bool GlesDevice9::Make_Stream_Ring(GlesStreamRing &ring, GLenum target, size_t segmentBytes)
{
        GlesApi &api = Gl.Api();
        const size_t total = segmentBytes * GlesStreamRing::SEGMENTS;
        GlesResources::Drain_Gpu_Errors(api, "stream ring creation");
        GLuint buffer = 0;
        api.GenBuffers(1, &buffer);
        if (buffer == 0) {
                return false;
        }
        State.BindBuffer(target, buffer);
        const GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT;
        api.BufferStorageEXT(target, (GLsizeiptr)total, NULL, flags);
        void *mapped = NULL;
        if (api.GetError() == GL_NO_ERROR) {
                mapped = api.MapBufferRange(target, 0, (GLsizeiptr)total, flags);
        }
        if (mapped == NULL || api.GetError() != GL_NO_ERROR) {
                if (mapped != NULL) api.UnmapBuffer(target);
                api.DeleteBuffers(1, &buffer);
                State.ForgetBuffer(buffer);
                GlesResources::Drain_Gpu_Errors(api, "stream ring creation failure");
                return false;
        }
        ring = GlesStreamRing();
        ring.Target = target;
        ring.Buffer = buffer;
        ring.Mapped = (unsigned char *)mapped;
        ring.SegmentBytes = segmentBytes;
        return true;
}

void GlesDevice9::Release_Stream_Ring(GlesStreamRing &ring, bool contextAlive)
{
        if (contextAlive && Gl.Valid() && ring.Buffer != 0) {
                GlesApi &api = Gl.Api();
                for (unsigned i = 0; i < GlesStreamRing::SEGMENTS; ++i) {
                        if (ring.Fences[i] != NULL && api.DeleteSync != NULL) api.DeleteSync(ring.Fences[i]);
                }
                if (ring.Mapped != NULL) {
                        State.BindBuffer(ring.Target, ring.Buffer);
                        api.UnmapBuffer(ring.Target);
                }
                const GLuint buffer = ring.Buffer;
                api.DeleteBuffers(1, &buffer);
                State.ForgetBuffer(buffer);
        }
        // Keep the session counters for the summary; only the GL objects go.
        ring.Buffer = 0;
        ring.Mapped = NULL;
        ring.Head = 0;
        ring.Segment = 0;
        for (unsigned i = 0; i < GlesStreamRing::SEGMENTS; ++i) ring.Fences[i] = NULL;
}

bool GlesDevice9::Make_Stream_Rings()
{
        if (StreamRingTried) {
                return StreamRingEnabled;
        }
        StreamRingTried = true;
        StreamRingEnabled = false;
        if (!Gl.Valid()) {
                StreamRingTried = false;
                return false;
        }
        const char *env = getenv("ZH_GLES_STREAM_RING");
        if (env != NULL && env[0] == '0') {
                fprintf(stderr, "GlesDevice9: stream ring off (ZH_GLES_STREAM_RING=0)\n");
                return false;
        }
        GlesApi &api = Gl.Api();
        const char *extensions = api.GetString != NULL ? (const char *)api.GetString(GL_EXTENSIONS) : NULL;
        const bool storage = extensions != NULL
                && Gles_Extensions_Contain(extensions, "GL_EXT_buffer_storage");
        if (!storage || api.BufferStorageEXT == NULL || api.MapBufferRange == NULL || api.UnmapBuffer == NULL
                        || api.FenceSync == NULL || api.ClientWaitSync == NULL || api.DeleteSync == NULL) {
                fprintf(stderr, "GlesDevice9: stream ring off (GL_EXT_buffer_storage=%d fences=%d)\n",
                        storage ? 1 : 0, api.FenceSync != NULL ? 1 : 0);
                return false;
        }
        const bool made = Make_Stream_Ring(VertexRing, GL_ARRAY_BUFFER, (size_t)8 << 20)
                && Make_Stream_Ring(IndexRing, GL_ELEMENT_ARRAY_BUFFER, (size_t)2 << 20)
                && Make_Stream_Ring(UniformRing, GL_UNIFORM_BUFFER, (size_t)1 << 20);
        if (!made) {
                Release_Stream_Ring(VertexRing, true);
                Release_Stream_Ring(IndexRing, true);
                Release_Stream_Ring(UniformRing, true);
                fprintf(stderr, "GlesDevice9: stream ring off (the persistent store could not be made)\n");
                return false;
        }
        StreamRingEnabled = true;
        fprintf(stderr, "GlesDevice9: stream ring on: persistent coherent stores vertex=3x8 MB index=3x2 MB "
                "constants=3x1 MB (dynamic VB/IB, DrawPrimitiveUP and constant blocks write without map calls)\n");
        return true;
}

void GlesDevice9::Advance_Stream_Ring(GlesStreamRing &ring)
{
        if (!ring.Valid()) {
                return;
        }
        GlesApi &api = Gl.Api();
        if (ring.Fences[ring.Segment] != NULL) {
                api.DeleteSync(ring.Fences[ring.Segment]);
        }
        ring.Fences[ring.Segment] = api.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        ring.Segment = (ring.Segment + 1) % GlesStreamRing::SEGMENTS;
        ring.Head = 0;
        ++ring.Advances;
        GLsync fence = ring.Fences[ring.Segment];
        if (fence == NULL) {
                return;
        }
        GLenum result = api.ClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
        if (result == GL_TIMEOUT_EXPIRED) {
                ++ring.Waits;
                const double start = now_seconds();
                // The GPU is still reading this part (a frame SEGMENTS-1 behind): wait for it, in
                // bounded steps so a lost context cannot hang the game.
                for (int i = 0; i < 20 && result == GL_TIMEOUT_EXPIRED; ++i) {
                        result = api.ClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 100000000ull);
                }
                ring.WaitMs += (now_seconds() - start) * 1000.0;
        }
        api.DeleteSync(fence);
        ring.Fences[ring.Segment] = NULL;
}

bool GlesDevice9::Stream_Write(GlesStreamRing &ring, const void *source, size_t bytes, size_t align,
        size_t &offset)
{
        if (!ring.Valid() || source == NULL || bytes == 0) {
                return false;
        }
        if (bytes > ring.SegmentBytes) {
                ++ring.TooLarge;
                return false;
        }
        if (align == 0) align = 1;
        size_t head = ((ring.Head + align - 1) / align) * align;
        if (head + bytes > ring.SegmentBytes) {
                Advance_Stream_Ring(ring);
                head = 0;
        }
        offset = (size_t)ring.Segment * ring.SegmentBytes + head;
        memcpy(ring.Mapped + offset, source, bytes);
        ring.Head = head + bytes;
        ring.Bytes += bytes;
        ++ring.Writes;
        return true;
}

bool GlesDevice9::Stream_Constants(GLuint slot, const void *data, GLsizeiptr glBytes,
        std::vector<unsigned char> &uploaded, bool &valid, bool &referenced)
{
        const size_t bytes = (size_t)glBytes;
        if (Make_Stream_Rings() && UniformRing.Valid()) {
                const GLintptr streamAlign = ConstantRingAlignment > 0 ? ConstantRingAlignment : 256;
                if (valid && ConstantRingFromStream[slot] && uploaded.size() == bytes
                        && ConstantRingSize[slot] == glBytes
                        && ConstantRingStreamAdvance[slot] == UniformRing.Advances
                        && memcmp(&uploaded[0], data, bytes) == 0) {
                        // Unchanged, and its bytes are still in the current segment.
                        State.BindUniformRange(slot, UniformRing.Buffer, ConstantRingOffset[slot], glBytes);
                        return true;
                }
                size_t streamOffset = 0;
                if (Stream_Write(UniformRing, data, bytes, (size_t)streamAlign, streamOffset)) {
                        ConstantRingFromStream[slot] = true;
                        ConstantRingStreamAdvance[slot] = UniformRing.Advances;
                        ConstantRingOffset[slot] = (GLintptr)streamOffset;
                        ConstantRingSize[slot] = glBytes;
                        State.BindUniformRange(slot, UniformRing.Buffer, (GLintptr)streamOffset, glBytes);
                        uploaded.assign((const unsigned char *)data, (const unsigned char *)data + bytes);
                        valid = true;
                        referenced = false;
                        ++FrameWork.UniformUploads;
                        FrameWork.UniformBytes += (unsigned)bytes;
                        return true;
                }
        }
        return false;
}

bool GlesDevice9::Upload_Constants_Ring(GLuint buffer, GLuint slot, const void *data, GLsizeiptr glBytes,
        std::vector<unsigned char> &uploaded, bool &valid, bool &referenced, std::string &refusal)
{
        const size_t bytes = (size_t)glBytes;
        if (Stream_Constants(slot, data, glBytes, uploaded, valid, referenced)) {
                return true;
        }
        if (ConstantRingFromStream[slot]) {
                // The last block went to the stream ring; this store's ring state is not it.
                ConstantRingFromStream[slot] = false;
                valid = false;
        }
        if (valid && uploaded.size() == bytes && ConstantRingSize[slot] == glBytes
                && memcmp(&uploaded[0], data, bytes) == 0) {
                // Unchanged since the last draw: the range it was written to is still intact (a ring
                // region is only reused after an orphaning wrap), so only the binding is checked.
                State.BindUniformRange(slot, buffer, ConstantRingOffset[slot], glBytes);
                return true;
        }
        GlesApi &api = Gl.Api();
        const GLintptr align = ConstantRingAlignment > 0 ? ConstantRingAlignment : 256;
        GLintptr offset = ((ConstantRingHead[slot] + align - 1) / align) * align;
        State.BindBuffer(GL_UNIFORM_BUFFER, buffer);
        GlesResources::Drain_Gpu_Errors(api, "constant upload");
        if (!valid || offset + glBytes > ConstantRingCapacity) {
                // Wrap (or first use after a failure): a fresh store for the ring.  Queued draws keep
                // the old one; nothing waits.
                api.BufferData(GL_UNIFORM_BUFFER, ConstantRingCapacity, NULL, GL_DYNAMIC_DRAW);
                offset = 0;
                ++ConstantRingWraps;
        }
        if (!GlesResources::Map_Write(api, GL_UNIFORM_BUFFER, offset, glBytes, data)) {
                // No queued draw reads this region yet, so a plain partial write is still correct.
                api.BufferSubData(GL_UNIFORM_BUFFER, offset, glBytes, data);
        }
        if (GlesResources::Upload_Error(api, "constant upload", refusal)) {
                if (GlesResources::Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesDevice9: constant ring upload failed: buffer=%u slot=%u bytes=%zu "
                                "offset=%ld: %s\n", buffer, slot, bytes, (long)offset, refusal.c_str());
                }
                valid = false;
                return false;
        }
        ConstantRingHead[slot] = offset + glBytes;
        ConstantRingOffset[slot] = offset;
        ConstantRingSize[slot] = glBytes;
        State.BindUniformRange(slot, buffer, offset, glBytes);
        uploaded.assign((const unsigned char *)data, (const unsigned char *)data + bytes);
        valid = true;
        referenced = false;
        ++FrameWork.UniformUploads;
        FrameWork.UniformBytes += (unsigned)bytes;
        return true;
}

bool GlesDevice9::Upload_Constants(GLuint buffer, GLuint slot, const void *data, size_t bytes,
        std::vector<unsigned char> &uploaded, bool &valid, bool &referenced, std::string &refusal)
{
        if (bytes == 0) {
                return true;
        }
        if (data == NULL) {
                refusal = "a constant upload with no CPU data";
                return false;
        }
        if (buffer == 0) {
                refusal = "a constant upload with no buffer object";
                return false;
        }
        GLsizeiptr glBytes = 0;
        if (!GlesResources::Size_To_GLsizeiptr(bytes, glBytes, refusal)) {
                return false;
        }
        if (ConstantRing && slot < 2 && (GLsizeiptr)bytes <= ConstantRingCapacity) {
                return Upload_Constants_Ring(buffer, slot, data, glBytes, uploaded, valid, referenced, refusal);
        }
        State.BindUniformBlock(slot, buffer);
        if (valid && uploaded.size() == bytes && memcmp(&uploaded[0], data, bytes) == 0) {
                // Not one byte changed since the last draw with this block: nothing to send.
                return true;
        }
        GlesApi &api = Gl.Api();
        State.BindBuffer(GL_UNIFORM_BUFFER, buffer);
        GlesResources::Drain_Gpu_Errors(api, "constant upload");
        const bool whole = !valid || uploaded.size() != bytes || referenced;
        // glBufferSubData into a store a pending draw may still read is undefined, so a block that
        // has been drawn from takes the old glBufferData (a fresh store), and one that has not takes
        // the cheaper partial write.
        if (whole) {
                api.BufferData(GL_UNIFORM_BUFFER, glBytes, data, GL_DYNAMIC_DRAW);
        } else {
                api.BufferSubData(GL_UNIFORM_BUFFER, 0, glBytes, data);
        }
        if (GlesResources::Upload_Error(api, "constant upload", refusal)) {
                // The old shadow is not the GPU's contents any more.  The next call re-specifies the
                // whole store instead of writing only the changed bytes into an unknown buffer.
                if (GlesResources::Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesDevice9: constant upload failed: buffer=%u slot=%u bytes=%zu "
                                "valid=%d referenced=%d: %s\n", buffer, slot, bytes, valid ? 1 : 0,
                                referenced ? 1 : 0, refusal.c_str());
                }
                valid = false;
                return false;
        }
        if (whole) {
                uploaded.assign((const unsigned char *)data, (const unsigned char *)data + bytes);
        } else {
                memcpy(&uploaded[0], data, bytes);
        }
        valid = true;
        referenced = false;
        ++FrameWork.UniformUploads;
        FrameWork.UniformBytes += (unsigned)bytes;
        return true;
}

GLuint GlesDevice9::Resolve_Vertex_Buffer(PosixVertexBuffer9 *buffer)
{
        const GLenum usage = (buffer->usage() & D3DUSAGE_DYNAMIC) != 0 ? GL_STREAM_DRAW : GL_STATIC_DRAW;
        return Resources->Buffer(buffer->storage(), GL_ARRAY_BUFFER,
                Gles_Owner(dynamic_cast<const void *>(buffer), buffer->lifetime()), usage);
}

bool GlesDevice9::Scan_Indexed_Draw(PosixIndexBuffer9 *indices, unsigned indexSize, unsigned indexCount,
        unsigned startIndex, int baseVertex, std::vector<unsigned> *rewritten,
        unsigned &minVertex, unsigned &maxVertex, std::string &refusal)
{
        if (indices == NULL) {
                refusal = "an indexed draw with no index buffer";
                return false;
        }
        PosixBufferStorage &storage = indices->storage();
        const void *storageKey = &storage;
        const unsigned length = storage.length();
        const unsigned long long lifetime = indices->lifetime();

        const bool cacheHit = rewritten == NULL && IndexScanCached
                && IndexScanStorage == storageKey && IndexScanLifetime == lifetime
                && IndexScanVersion == storage.version() && IndexScanLength == length
                && IndexScanIndexSize == indexSize && IndexScanStartIndex == startIndex
                && IndexScanIndexCount == indexCount && IndexScanBaseVertex == baseVertex;
        if (cacheHit) {
                if (!IndexScanValid) {
                        refusal = IndexScanRefusal;
                        return false;
                }
                minVertex = IndexScanMinVertex;
                maxVertex = IndexScanMaxVertex;
                return true;
        }

        GlesIndexedDraw::IndexScan scan;
        if (!GlesIndexedDraw::Scan_Indices(storage.bytes(), length, indexSize, startIndex, indexCount,
                        baseVertex, scan, refusal, rewritten)) {
                IndexScanStorage = storageKey;
                IndexScanLifetime = lifetime;
                IndexScanVersion = storage.version();
                IndexScanLength = length;
                IndexScanIndexSize = indexSize;
                IndexScanStartIndex = startIndex;
                IndexScanIndexCount = indexCount;
                IndexScanBaseVertex = baseVertex;
                IndexScanCached = true;
                IndexScanValid = false;
                IndexScanInvalidIndex = scan.InvalidIndex;
                IndexScanInvalidFinalVertex = scan.InvalidFinalVertex;
                IndexScanRefusal = refusal;
                return false;
        }

        IndexScanStorage = storageKey;
        IndexScanLifetime = lifetime;
        IndexScanVersion = storage.version();
        IndexScanLength = length;
        IndexScanIndexSize = indexSize;
        IndexScanStartIndex = startIndex;
        IndexScanIndexCount = indexCount;
        IndexScanBaseVertex = baseVertex;
        IndexScanCached = true;
        IndexScanValid = true;
        IndexScanMinVertex = scan.MinVertex;
        IndexScanMaxVertex = scan.MaxVertex;
        IndexScanInvalidIndex = 0;
        IndexScanInvalidFinalVertex = 0;
        IndexScanRefusal.clear();
        minVertex = scan.MinVertex;
        maxVertex = scan.MaxVertex;
        return true;
}

bool GlesDevice9::Flat_Shading_Unobservable() const
{
        // Nothing the colour varyings feed reaches the target: every channel is masked and no alpha
        // test can discard on the interpolated alpha.  Depth and stencil do not depend on shading.
        const RenderUInt32 colourWrite = RenderStates[D3DRS_COLORWRITEENABLE] & 0xFu;
        if (colourWrite == 0 && RenderStates[D3DRS_ALPHATESTENABLE] == 0) {
                return true;
        }
        // Or the varyings are the same at every vertex: no per-vertex diffuse or specular, and no
        // lighting to make one, so D3D9's constant default colours are what both modes interpolate.
        if ((FVF & (D3DFVF_DIFFUSE | D3DFVF_SPECULAR)) == 0 && RenderStates[D3DRS_LIGHTING] == 0) {
                return true;
        }
        return false;
}

bool GlesDevice9::Upload_Index_List(GLuint &buffer, const std::vector<unsigned> &indices, const char *operation,
        GLsizei &count, std::string &refusal, size_t *ringOffset)
{
        count = 0;
        if (ringOffset != NULL) {
                *ringOffset = 0;
        }
        if (indices.empty()) {
                refusal = "an empty transient index list";
                return false;
        }
        size_t bytes = 0;
        GLsizeiptr uploadBytes = 0;
        GLsizei uploadCount = 0;
        if (!GlesResources::Size_Multiply(indices.size(), sizeof(unsigned), bytes, refusal)
                || !GlesResources::Size_To_GLsizeiptr(bytes, uploadBytes, refusal)
                || !GlesResources::Size_To_GLsizei(indices.size(), uploadCount, refusal)) {
                return false;
        }
        // A rewritten list is read by exactly one draw: the stream ring takes it with a memcpy, where
        // a glBufferData per draw is a fresh driver store (and, on Adreno, a copy) every time.
        size_t streamed = 0;
        if (ringOffset != NULL && Make_Stream_Rings()
                && Stream_Write(IndexRing, &indices[0], bytes, 4, streamed)) {
                State.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, IndexRing.Buffer);
                *ringOffset = streamed;
                count = uploadCount;
                ++FrameWork.BufferUploads;
                FrameWork.BufferBytes += (unsigned)bytes;
                return true;
        }
        GlesApi &api = Gl.Api();
        if (buffer == 0) {
                GlesResources::Drain_Gpu_Errors(api, operation);
                api.GenBuffers(1, &buffer);
                if (buffer == 0) {
                        refusal = "a transient index buffer the driver did not make";
                        return false;
                }
        }
        State.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
        GlesResources::Drain_Gpu_Errors(api, operation);
        api.BufferData(GL_ELEMENT_ARRAY_BUFFER, uploadBytes, &indices[0], GL_STREAM_DRAW);
        if (GlesResources::Upload_Error(api, operation, refusal)) {
                const GLuint failed = buffer;
                if (GlesResources::Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesDevice9: %s failed: buffer=%u indices=%zu bytes=%zu: %s\n",
                                operation != NULL ? operation : "transient index upload", failed,
                                indices.size(), bytes, refusal.c_str());
                }
                if (failed != 0) {
                        api.DeleteBuffers(1, &failed);
                        State.ForgetBuffer(failed);
                }
                buffer = 0;
                return false;
        }
        count = uploadCount;
        return true;
}

bool GlesDevice9::Ensure_Context(std::string &refusal)
{
        if (Gl.Current()) {
                return true;
        }
        char error[512];
        const bool vsync = Parameters.PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE;
        if (!Gl.Create(reinterpret_cast<SDL_Window *>(Window), vsync, error, sizeof(error))) {
                refusal = std::string("the GLES context was lost and could not be re-made: ") + error;
                fprintf(stderr, "GlesDevice9: %s\n", refusal.c_str());
                FrameReady = false;
                return false;
        }
        LossReported = false;
        fprintf(stderr, "GlesDevice9: GLES context re-created, %s / %s (%s), all GL objects released\n",
                Gl.Vendor(), Gl.Renderer(), Gl.Version());
        Report_Context_Ready("re-created");
        // A new context has no objects; the caches hold names from the old one, sampler names included.
        State.Reset();
        SurfaceRotationApplies = false;
        if (Shaders != NULL) Shaders->Release_All();
        if (Resources != NULL) {
                Resources->Release_All();
                Resources->Refresh_Extensions();
                Apply_Context_Capabilities();
        }
        SamplerProgram = 0;
        // The old context's stores and fences are gone with it; the rings are made again on the
        // next draw.
        Release_Stream_Ring(VertexRing, false);
        Release_Stream_Ring(IndexRing, false);
        Release_Stream_Ring(UniformRing, false);
        StreamRingTried = StreamRingEnabled = false;
        ConstantRingFromStream[0] = ConstantRingFromStream[1] = false;
        VertexReferenced = PixelReferenced = false;
        UpReferenced = false;
        UpVertexBuffer = 0;
        UpVertexCapacity = 0;
        WhiteTexture = 0;
        VertexUniformBuffer = PixelUniformBuffer = 0;
        FlatIndexBuffer = 0;
        RewrittenIndexBuffer = 0;
        IndexScanStorage = NULL;
        IndexScanLifetime = 0;
        IndexScanVersion = 0;
        IndexScanLength = 0;
        IndexScanIndexSize = 0;
        IndexScanStartIndex = 0;
        IndexScanIndexCount = 0;
        IndexScanBaseVertex = 0;
        IndexScanCached = false;
        IndexScanValid = false;
        IndexScanMinVertex = 0;
        IndexScanMaxVertex = 0;
        IndexScanInvalidIndex = 0;
        IndexScanInvalidFinalVertex = 0;
        IndexScanRefusal.clear();
        ReversedPrimitiveOrder = false;
        // Likewise the back-buffer target: its names died with the old context and must not be
        // deleted in this one.
        BackTarget = BackTargetDepth = BackTargetColour = 0;
        BackTargetWidth = BackTargetHeight = 0;
        BackTargetGeneration = 0;
        BackTargetHasStencil = false;
        FrameBackTarget = 0;
        FrameBackTargetKnown = false;
        TargetPlacementKnown = false;
        ViewportApplied = false;
        PresentProgram = 0;
        PresentSampler = -1;
        PresentUvX = PresentUvY = PresentUvOffset = -1;
        PresentProgramTried = false;
        PresentProgramRefusal.clear();
        ReportedFrameTarget.clear();
        ReportedFrameTargetKey.clear();
        DrawableMissingReported = false;
        // The old context's drawable is gone with it; the new one must be read, not assumed.
        Invalidate_Surface_Dimensions("a re-created context");
        Ensure_Surface_Dimensions();
        Set_Target_Geometry(true);
        Make_Constant_Buffers();
        FrameReady = true;
        return true;
}

bool GlesDevice9::Default_Depth_Usable(IDirect3DSurface9 *depth, bool &needsStencil) const
{
        needsStencil = false;
        if (depth == NULL) {
                return true;
        }
        D3DSURFACE_DESC description;
        memset(&description, 0, sizeof(description));
        if (depth->GetDesc(&description) != D3D_OK) {
                return false;
        }
        // The default framebuffer's depth storage has the EGL drawable's geometry.  A D3D depth
        // surface of another size, or a rotated target, cannot be that storage: the back-buffer
        // FBO must own both colour and depth at the logical size.
        if (SurfaceRotation != 0 || DrawableWidth != Parameters.BackBufferWidth
                || DrawableHeight != Parameters.BackBufferHeight) {
                return false;
        }
        unsigned requiredDepth = 0;
        if (!Gles_Depth_Format_Bits(description.Format, requiredDepth, needsStencil)) {
                // The FBO path knows exactly which depth formats it can store.  Do not let an
                // unknown surface ride on whatever depth the EGL config happened to provide.
                return false;
        }
        // A D16 depth surface is not the EGL default's 24-bit storage, and a D24 surface is not a
        // 16-bit one: the direct path is only the same depth format, never merely "at least" it.
        if ((unsigned)Gl.DepthBits() != requiredDepth) {
                return false;
        }
        if (needsStencil && Gl.StencilBits() < 8) {
                return false;
        }
        return true;
}

GLuint GlesDevice9::Back_Target(std::string *refusal, IDirect3DSurface9 *depth, bool force_offscreen)
{
        if (refusal != NULL) {
                refusal->clear();
        }
        const unsigned backWidth = Parameters.BackBufferWidth;
        const unsigned backHeight = Parameters.BackBufferHeight;
        if (!FrameReady || Window == NULL || backWidth == 0 || backHeight == 0) {
                return 0;
        }
        const D3DFORMAT backFormat = Parameters.BackBufferFormat == D3DFMT_UNKNOWN
                ? D3DFMT_X8R8G8B8 : Parameters.BackBufferFormat;
        Gles_Texture_Storage colourStorage;
        std::string storageRefusal;
        std::string &backStorageRefusal = refusal != NULL ? *refusal : storageRefusal;
        if (!Gles_Target_Storage_Of(backFormat, colourStorage, backStorageRefusal)) {
                return 0;
        }
        // The direct path is only the D3D9 back buffer when the logical format is 8888 and the EGL
        // default really has RGBA8.  A 565 logical back buffer must keep its own storage, even when
        // the default happens to be RGBA8; otherwise the game's 565 target silently gains channels.
        const bool backIsRGBA8 = backFormat == D3DFMT_A8R8G8B8 || backFormat == D3DFMT_X8R8G8B8;
        // RAW 7.1: use the surface dimensions captured at frame start, not a fresh SDL query.
        // Compare in the unrotated canvas space; at 90/270 the physical drawable is swapped.
        unsigned drawableWidth = 0, drawableHeight = 0;
        Drawable_Rotated(drawableWidth, drawableHeight);
        const unsigned physicalWidth = DrawableWidth;
        const unsigned physicalHeight = DrawableHeight;
        // A frame at the surface's own size, or one the surface can hold, is the direct path: no
        // target, no copy.  It is direct only when the EGL default framebuffer really is RGBA8888; a
        // 565/444 default would otherwise become the engine's back buffer, which is exactly the
        // format change this backend must not make.  A custom depth surface cannot use the default
        // framebuffer at all.
        //
        // A drawable smaller than the frame is direct too: the viewport, scissor and clear already
        // scale the logical frame into the target placement (Gles_Target_Geometry fills it), so
        // drawing straight into the drawable costs the drawable's pixels instead of a 30 % larger
        // FBO plus a full-screen blit.  A drawable *larger* than the frame keeps the offscreen
        // target: it would otherwise rasterize every drawable pixel for a frame the engine asked
        // to draw smaller, which is the one case the copy is cheaper.
        if (drawableWidth <= 0 || drawableHeight <= 0) {
                if (!DrawableMissingReported) {
                        DrawableMissingReported = true;
                        fprintf(stderr, "GlesDevice9: no drawable yet (%ux%u); refusing to build a %ux%u "
                                "target on an undefined surface\n", drawableWidth, drawableHeight,
                                backWidth, backHeight);
                }
                if (refusal != NULL) {
                        *refusal = "the EGL drawable has no positive size";
                }
                return 0;
        }
        bool defaultNeedsStencil = false;
        const bool defaultDepthUsable = Default_Depth_Usable(depth, defaultNeedsStencil);
        // A rotated surface always uses the offscreen target.  A viewport rectangle can move and
        // resize NDC content, but it cannot rotate it; the earlier "rotated viewport" direct path
        // therefore rendered an unrotated image into a swapped rectangle.  The FBO holds the
        // logical frame and Present composes it with the UV rotation.
        //
        // The rotation test comes first because the comparison below is in canvas space, and a
        // 90/270 turn makes the canvas the logical size even when the physical drawable is
        // swapped: a portrait drawable of this landscape frame (a foldable whose system ignored
        // the landscape lock, an Android 12L+ large screen) would otherwise take the direct path
        // and present the frame unrotated, which is the wrong-orientation picture.
        if (SurfaceRotation != 0) {
                fprintf(stderr, "GlesDevice9: rotated surface uses the offscreen target; presentation "
                        "will rotate the FBO\n");
        } else if (!force_offscreen && backIsRGBA8 && drawableWidth == backWidth
                && drawableHeight == backHeight && Gl.DefaultFramebufferRGBA8() && defaultDepthUsable) {
                Release_Back_Target();
                return 0;
        }
        // The key names the surface, its lifetime and this target's size: the same depth surface used
        // at two sizes is two renderbuffers, because GL requires the attachment to match the target.
        Gles_Depth_Key depthKey = depth != NULL
                ? Gles_Depth_Key_Of(depth, backWidth, backHeight) : Gles_Depth_Key();
        const bool depthAlive = depth == NULL || (Resources != NULL && Resources->Depth_Resource_Alive(depthKey));
        if (BackTarget != 0 && BackTargetWidth == backWidth && BackTargetHeight == backHeight
                && BackTargetGeneration == SurfaceGeneration && BackTargetDepthKey == depthKey
                && depthAlive) {
                return BackTarget;
        }
        if (BackTarget != 0) {
                ++BackTargetRebuilds;
        }
        Release_Back_Target();
        GlesApi &api = Gl.Api();
        if (Resources != NULL) {
                std::string sizeRefusal;
                if (!Resources->Target_Size_Allowed(backWidth, backHeight, sizeRefusal)) {
                        if (refusal != NULL) *refusal = sizeRefusal;
                        return 0;
                }
        }
        api.GenTextures(1, &BackTargetColour);
        if (BackTargetColour == 0) {
                if (refusal != NULL) *refusal = "the driver did not allocate the back-buffer colour texture";
                return 0;
        }
        State.BindTexture2D(0, BackTargetColour);
        GlesResources::Drain_Gpu_Errors(api, "back-buffer colour allocation");
        api.TexImage2D(GL_TEXTURE_2D, 0, (GLint)colourStorage.Internal, (GLsizei)backWidth,
                (GLsizei)backHeight, 0, colourStorage.External, colourStorage.Type, NULL);
        if (colourStorage.Swizzle) {
                api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, colourStorage.Swizzle_Channels[0]);
                api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, colourStorage.Swizzle_Channels[1]);
                api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, colourStorage.Swizzle_Channels[2]);
                api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, colourStorage.Swizzle_Channels[3]);
        }
        if (GlesResources::Upload_Errors_Checked() && api.GetError != NULL) {
                const GLenum error = api.GetError();
                if (error != GL_NO_ERROR) {
                        if (refusal != NULL) {
                                char why[160];
                                snprintf(why, sizeof(why), "the back-buffer colour allocation failed "
                                        "(GL error 0x%04x)", (unsigned)error);
                                *refusal = why;
                        }
                        Release_Back_Target();
                        return 0;
                }
        }
        api.GenFramebuffers(1, &BackTarget);
        if (BackTarget == 0) {
                if (refusal != NULL) *refusal = "the driver did not allocate the back-buffer framebuffer";
                Release_Back_Target();
                return 0;
        }
        bool depthCreated = false;
        if (depth != NULL) {
                Gles_Owner depthOwner;
                std::string localRefusal;
                std::string &depthRefusal = refusal != NULL ? *refusal : localRefusal;
                if (Resources == NULL) {
                        if (refusal != NULL) *refusal = "no GLES resource registry for the back-buffer depth";
                        Release_Back_Target();
                        return 0;
                }
                BackTargetDepth = Resources->Depth_Renderbuffer(depth, backWidth, backHeight, depthRefusal,
                        &depthCreated, depthKey, depthOwner, BackTargetHasStencil);
                if (BackTargetDepth == 0) {
                        if (refusal != NULL && refusal->empty()) {
                                *refusal = "the back-buffer depth surface could not be attached";
                        }
                        Release_Back_Target();
                        return 0;
                }
                BackTargetDepthKey = depthKey;
                fprintf(stderr, "GlesDevice9: back-buffer depth surface %p lifetime=%llu attaches "
                        "renderbuffer %u%s\n", depthOwner.Identity, (unsigned long long)depthOwner.Lifetime,
                        BackTargetDepth, BackTargetHasStencil ? " with-stencil" : " depth-only");
        } else {
                BackTargetDepth = 0;
                BackTargetDepthKey = Gles_Depth_Key();
                BackTargetHasStencil = false;
        }
        State.BindFramebuffer(BackTarget);
        api.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, BackTargetColour, 0);
        if (BackTargetDepth != 0) {
                api.FramebufferRenderbuffer(GL_FRAMEBUFFER, BackTargetHasStencil ? GL_DEPTH_STENCIL_ATTACHMENT
                        : GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, BackTargetDepth);
        }
        const GLenum status = api.CheckFramebufferStatus(GL_FRAMEBUFFER);
        bool depthNeedsClear = false;
        if (status == GL_FRAMEBUFFER_COMPLETE && Resources != NULL) {
                depthNeedsClear = Resources->Take_Depth_Clear_Key(depthKey);
        }
        if (status == GL_FRAMEBUFFER_COMPLETE && (depthCreated || depthNeedsClear)) {
                Clear_Fresh_Target_Depth();
        }
        State.BindFramebuffer(0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
                char why[128];
                snprintf(why, sizeof(why), "the %ux%u back-buffer framebuffer is incomplete (0x%x)",
                        backWidth, backHeight, status);
                fprintf(stderr, "GlesDevice9: %s\n", why);
                if (refusal != NULL) *refusal = why;
                Release_Back_Target();
                return 0;
        }
        BackTargetWidth = backWidth;
        BackTargetHeight = backHeight;
        BackTargetGeneration = SurfaceGeneration;
        fprintf(stderr, "GlesDevice9: drawing %ux%u into a framebuffer, scaled to the %ux%u physical surface "
                "(unrotated canvas %ux%u), depth=%u%s\n", backWidth, backHeight, physicalWidth, physicalHeight,
                drawableWidth, drawableHeight, BackTargetDepth,
                BackTargetDepth != 0 ? (BackTargetHasStencil ? " with-stencil" : " depth-only") : " colour-only");
        return BackTarget;
}

void GlesDevice9::Release_Back_Target()
{
        if (Gl.Valid()) {
                GlesApi &api = Gl.Api();
                // The depth name is shared with every color target using the same D3D9 depth surface.
                // Drop this target's reference; the registry deletes the renderbuffer only when the
                // last target releases it.
                if (Resources != NULL && BackTargetDepthKey.Valid()) {
                        Resources->Release_Depth(BackTargetDepthKey);
                }
                if (BackTarget != 0) {
                        State.ForgetFramebuffer(BackTarget);
                        api.DeleteFramebuffers(1, &BackTarget);
                }
                if (BackTargetColour != 0) {
                        State.ForgetTexture(BackTargetColour);
                        api.DeleteTextures(1, &BackTargetColour);
                }
        }
        BackTarget = BackTargetDepth = BackTargetColour = 0;
        BackTargetDepthKey = Gles_Depth_Key();
        BackTargetWidth = BackTargetHeight = 0;
        BackTargetGeneration = 0;
        BackTargetHasStencil = false;
        // Present must not keep a target name that no longer exists.  Bind_Target records the new
        // one; this only makes the gap between release and the next bind safe.
        FrameBackTarget = 0;
        FrameBackTargetKnown = false;
        FrameDepthKey = Gles_Depth_Key();
}

bool GlesDevice9::Bind_Target(std::string &refusal)
{
        IDirect3DSurface9 *colour = RenderTargets[0];
        if (colour == NULL) {
                refusal = "no render target is bound";
                return false;
        }
        if (colour == BackBuffer) {
                FrameWidth = Parameters.BackBufferWidth;
                FrameHeight = Parameters.BackBufferHeight;
                // The back buffer's placement is the drawable's.  A surface event that arrived
                // mid-frame drops the cache, and this bind is the first place that can notice it.
                Ensure_Surface_Dimensions();
                // D3D9's current depth is DepthStencil, not necessarily the auto DepthSurface.  A
                // custom depth surface cannot be attached to the EGL default framebuffer, so it
                // forces the offscreen back-buffer target.  It is never silently replaced by the
                // back-buffer depth.
                IDirect3DSurface9 *depth = DepthStencil;
                const bool customDepth = depth != NULL && depth != DepthSurface;
                std::string backRefusal;
                const GLuint target = Back_Target(&backRefusal, depth, customDepth);
                if (target == 0 && !backRefusal.empty()) {
                        refusal = backRefusal;
                        return false;
                }
                FrameBackTarget = target;
                FrameBackTargetKnown = true;
                FrameDepthKey = target != 0 ? BackTargetDepthKey : Gles_Depth_Key();
                SurfaceRotationApplies = target == 0;
                State.BindFramebuffer(target);
                Set_Target_Geometry(target == 0);
                return true;
        }
        PosixSurface9 *surface = static_cast<PosixSurface9 *>(colour);
        const unsigned width = surface->image().width();
        const unsigned height = surface->image().height();
        if (width == 0 || height == 0) {
                refusal = "a render target with no pixels";
                return false;
        }
        bool depthCreated = false;
        // The registry keys the depth by the D3D9 surface object.  Passing DepthStencil (custom or
        // auto) is enough for every color target using that surface to share one renderbuffer.
        const GLuint framebuffer = Resources->Framebuffer(colour, DepthStencil, width, height, refusal,
                &depthCreated);
        if (framebuffer == 0) {
                return false;
        }
        State.BindFramebuffer(framebuffer);
        FrameWidth = width;
        FrameHeight = height;
        // The same key Framebuffer() gave the registry: the surface, its lifetime and this target's size.
        FrameDepthKey = DepthStencil != NULL ? Gles_Depth_Key_Of(DepthStencil, width, height) : Gles_Depth_Key();
        // A render target is logical D3D9 pixels; the surface rotation is presentation-only.
        SurfaceRotationApplies = false;
        Set_Target_Geometry(false);
        const bool depthNeedsClear = Resources->Take_Depth_Clear(colour);
        if (depthCreated || depthNeedsClear) {
                Clear_Fresh_Target_Depth();
        }
        return true;
}

void GlesDevice9::Clear_Fresh_Target_Depth()
{
        // A newly created depth resource has no defined contents yet.  An undefined depth buffer
        // reads as "everything is nearer", so every triangle fails the depth test and the render
        // target comes back black.  Clear it with the masks and scissor that make a D3D9 clear
        // complete, then restore the draw state.  Shared depth is cleared only while its one-shot
        // NeedsClear flag is set, so a resource already written by another target is preserved.
        const RenderUInt32 colourWrite = RenderStates[D3DRS_COLORWRITEENABLE];
        const bool depthWrite = RenderStates[D3DRS_ZWRITEENABLE] != 0;
        const RenderUInt32 stencilWrite = RenderStates[D3DRS_STENCILWRITEMASK] & 0xFF;
        State.ColorMask(false, false, false, false);
        State.DepthMask(true);
        State.StencilWriteMask(0xFF);
        State.ScissorTest(false);
        GlesApi &api = Gl.Api();
        api.ClearDepthf(1.0f);
        api.ClearStencil(0);
        api.Clear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        State.ColorMask((colourWrite & 0x1) != 0, (colourWrite & 0x2) != 0,
                (colourWrite & 0x4) != 0, (colourWrite & 0x8) != 0);
        State.DepthMask(depthWrite);
        State.StencilWriteMask(stencilWrite);
        Apply_Scissor_State();
}

void GlesDevice9::Make_Default_Opaque()
{
        GlesApi &api = Gl.Api();
        // The config's alpha width is read once, when the context is made; asking GL for it here was a
        // per-frame query for a value that cannot change while the context lives.
        if (Gl.AlphaBits() <= 0) {
                return;
        }
        // D3D9 presents colour only.  An RGBA default framebuffer otherwise hands the compositor the
        // frame's alpha, which can make the whole window translucent or composite it over black.
        const RenderUInt32 colourWrite = RenderStates[D3DRS_COLORWRITEENABLE];
        State.ColorMask(false, false, false, true);
        State.ScissorTest(false);
        api.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        api.Clear(GL_COLOR_BUFFER_BIT);
        State.ColorMask((colourWrite & 0x1) != 0, (colourWrite & 0x2) != 0,
                (colourWrite & 0x4) != 0, (colourWrite & 0x8) != 0);
        Apply_Scissor_State();
}

void GlesDevice9::Refresh_Buffer_Bits()
{
        if (BitsValid && BitsGeneration == SurfaceGeneration) {
                return;
        }
        GlesApi &api = Gl.Api();
        api.GetIntegerv(GL_RED_BITS, &CacheRedBits);
        api.GetIntegerv(GL_GREEN_BITS, &CacheGreenBits);
        api.GetIntegerv(GL_BLUE_BITS, &CacheBlueBits);
        api.GetIntegerv(GL_ALPHA_BITS, &CacheAlphaBits);
        BitsGeneration = SurfaceGeneration;
        BitsValid = true;
}

void GlesDevice9::Clear_Default_Colour()
{
        // A scaled present writes only the letterboxed source rectangle, so the bars around it
        // would otherwise retain the previous frame.  Clear the whole default framebuffer once,
        // with the masks and scissor temporarily opened as the D3D9 clear path does.
        const RenderUInt32 colourWrite = RenderStates[D3DRS_COLORWRITEENABLE];
        State.BindFramebuffer(0);
        State.ColorMask(true, true, true, true);
        State.ScissorTest(false);
        GlesApi &api = Gl.Api();
        api.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        api.Clear(GL_COLOR_BUFFER_BIT);
        State.ColorMask((colourWrite & 0x1) != 0, (colourWrite & 0x2) != 0,
                (colourWrite & 0x4) != 0, (colourWrite & 0x8) != 0);
        Apply_Scissor_State();
}

void GlesDevice9::Clear_Default_Bars()
{
        if (!TargetPlacementKnown || TargetWidth <= 0 || TargetHeight <= 0) {
                return;
        }
        const GlesRect placement = TargetPlacement;
        const int placementRight = placement.X + placement.Width;
        const int placementBottom = placement.Y + placement.Height;
        if (placement.X <= 0 && placement.Y <= 0 && placementRight >= TargetWidth
                && placementBottom >= TargetHeight) {
                return;
        }
        const RenderUInt32 colourWrite = RenderStates[D3DRS_COLORWRITEENABLE];
        GlesApi &api = Gl.Api();
        State.BindFramebuffer(0);
        State.ColorMask(true, true, true, true);
        State.ScissorTest(true);
        api.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        GlesRect bars[4];
        Gles_Outside_Rects(placement, (int)TargetWidth, (int)TargetHeight, bars);
        for (unsigned i = 0; i < 4; ++i) {
                if (bars[i].empty()) {
                        continue;
                }
                const GlesRect gl = Target_Rect_To_GL(bars[i]);
                if (!gl.empty()) {
                        State.Scissor(gl.X, gl.Y, gl.Width, gl.Height);
                        api.Clear(GL_COLOR_BUFFER_BIT);
                }
        }
        State.ColorMask((colourWrite & 0x1) != 0, (colourWrite & 0x2) != 0,
                (colourWrite & 0x4) != 0, (colourWrite & 0x8) != 0);
        Apply_Scissor_State();
}

void GlesDevice9::Report_Frame_Target()
{
        if (!Gl.Current() || Window == NULL) {
                return;
        }
        // The line reports what GL holds for the frame's target, but every value in it follows from
        // state the device already keeps: the viewport and the scissor rectangle are applied from the
        // fields below, and the channel widths belong to the config, fixed for the context's life.
        // So the decision to look is made from cached state, and a frame that changed nothing pays one
        // comparison instead of the seven glGetIntegerv round trips this used to issue every frame.
        const char *keyTargetKind = !FrameBackTargetKnown ? "unbound"
                : (FrameBackTarget != 0 ? "backbuffer_fbo" : "default");
        char targetKey[512];
        snprintf(targetKey, sizeof(targetKey),
                "%u|%u|%ux%u|%ux%u|%ux%u|%u|%u|%u|%u|%s|%u|%s|%ux%u|%d,%d,%d,%d|%d,%d,%d,%d|"
                "%d,%d,%d,%d|%u|%d,%d,%d,%d|%d,%d,%d,%d|%p",
                Parameters.BackBufferWidth, Parameters.BackBufferHeight, WindowWidth, WindowHeight,
                SdlDrawableWidth, SdlDrawableHeight, DrawableWidth, DrawableHeight, DisplayRotation,
                SurfaceRotation, SurfaceRotationApplies ? 1u : 0u, SurfaceGeneration, keyTargetKind,
                FrameBackTarget, Gl.FramebufferFormat(), TargetWidth, TargetHeight, TargetPlacement.X,
                TargetPlacement.Y, TargetPlacement.Width, TargetPlacement.Height, (int)Viewport.X,
                (int)Viewport.Y, (int)Viewport.Width, (int)Viewport.Height, (int)ScissorRect.x1,
                (int)ScissorRect.y1, (int)ScissorRect.x2, (int)ScissorRect.y2,
                (unsigned)RenderStates[D3DRS_SCISSORTESTENABLE], PresentSourceRect.X, PresentSourceRect.Y,
                PresentSourceRect.Width, PresentSourceRect.Height, PresentDestinationRect.X,
                PresentDestinationRect.Y, PresentDestinationRect.Width, PresentDestinationRect.Height,
                (const void *)DepthStencil);
        if (ReportedFrameTargetKey == targetKey) {
                return;
        }
        ReportedFrameTargetKey = targetKey;
        GlesApi &api = Gl.Api();
        GLint glViewport[4] = { 0, 0, 0, 0 };
        GLint glScissor[4] = { 0, 0, 0, 0 };
        GLint redBits = 0, greenBits = 0, blueBits = 0, alphaBits = 0;
        GLint scissorEnabled = 0;
        api.GetIntegerv(GL_VIEWPORT, glViewport);
        api.GetIntegerv(GL_SCISSOR_BOX, glScissor);
        api.GetIntegerv(GL_SCISSOR_TEST, &scissorEnabled);
        api.GetIntegerv(GL_RED_BITS, &redBits);
        api.GetIntegerv(GL_GREEN_BITS, &greenBits);
        api.GetIntegerv(GL_BLUE_BITS, &blueBits);
        api.GetIntegerv(GL_ALPHA_BITS, &alphaBits);
        D3DSURFACE_DESC depthDescription = {};
        unsigned depthWidth = 0, depthHeight = 0, depthFormat = 0;
        if (DepthStencil != NULL && DepthStencil->GetDesc(&depthDescription) == D3D_OK) {
                depthWidth = depthDescription.Width;
                depthHeight = depthDescription.Height;
                depthFormat = (unsigned)depthDescription.Format;
        }
        const char *targetKind = keyTargetKind;
        // The depth storage GL actually holds for the frame's target, from the registry that made it:
        // the target's size, which is not the D3D9 surface's size when the surface is larger (D3D9
        // allows that, GL does not).  "default" is the EGL framebuffer's own depth; "none" is a
        // target with no depth attachment at all.
        char depthStorage[32];
        unsigned depthStorageWidth = 0, depthStorageHeight = 0;
        if (FrameBackTargetKnown && FrameBackTarget == 0) {
                snprintf(depthStorage, sizeof(depthStorage), "default");
        } else if (Resources != NULL && FrameDepthKey.Valid()
                && Resources->Depth_Storage_Size(FrameDepthKey, depthStorageWidth, depthStorageHeight)) {
                snprintf(depthStorage, sizeof(depthStorage), "%ux%u", depthStorageWidth, depthStorageHeight);
        } else {
                snprintf(depthStorage, sizeof(depthStorage), "none");
        }
        const unsigned rotationApplies = SurfaceRotationApplies ? 1u : 0u;
        const unsigned defaultRgba8 = Gl.DefaultFramebufferRGBA8() ? 1u : 0u;
        // These are deliberately different names for different spaces.  window_points is SDL's
        // window space; sdl_drawable is SDL's cached pixel value; egl_drawable is the actual draw
        // surface; logical is the D3D9 back buffer; target is the actual FBO/default framebuffer.
        // One value per name, one format per value: logical is the D3D9 back buffer, window_points is
        // SDL's window, sdl_drawable is SDL_GetWindowSizeInPixels, egl_drawable is the queried draw
        // surface, target/target_id/target_pixels is the FBO actually drawn into (0 and "default" for
        // the EGL framebuffer), depth_surface is the D3D9 surface and depth_renderbuffer the storage
        // GL holds for it, and default_bits are the EGL config's channel widths.
        fprintf(stderr,
                "GlesDevice9: backend=OpenGL ES frame_target logical=%ux%u window_points=%ux%u "
                "sdl_drawable=%ux%u egl_drawable=%ux%u display_rotation=%u surface_rotation=%u "
                "rotation_applies=%u surface_generation=%u target=%s target_id=%u target_pixels=%ux%u "
                "target_content=%d,%d,%d,%d d3d_viewport=%d,%d,%d,%d gl_viewport=%d,%d,%d,%d "
                "scissor_enabled=%u gl_scissor=%d,%d,%d,%d depth_surface=%ux%u/0x%x "
                "depth_renderbuffer=%s default_format=%s default_rgba8=%u "
                "default_bits=r%d/g%d/b%d/a%d present_src=%d,%d,%d,%d present_dst=%d,%d,%d,%d\n",
                Parameters.BackBufferWidth, Parameters.BackBufferHeight, WindowWidth, WindowHeight,
                SdlDrawableWidth, SdlDrawableHeight, DrawableWidth, DrawableHeight, DisplayRotation,
                SurfaceRotation, rotationApplies, SurfaceGeneration, targetKind, FrameBackTarget,
                TargetWidth, TargetHeight, TargetPlacement.X, TargetPlacement.Y, TargetPlacement.Width,
                TargetPlacement.Height, (int)Viewport.X, (int)Viewport.Y, (int)Viewport.Width,
                (int)Viewport.Height, glViewport[0], glViewport[1], glViewport[2], glViewport[3],
                scissorEnabled ? 1u : 0u, glScissor[0], glScissor[1], glScissor[2], glScissor[3],
                depthWidth, depthHeight, depthFormat, depthStorage, Gl.FramebufferFormat(), defaultRgba8,
                redBits, greenBits, blueBits, alphaBits, PresentSourceRect.X, PresentSourceRect.Y,
                PresentSourceRect.Width, PresentSourceRect.Height, PresentDestinationRect.X,
                PresentDestinationRect.Y, PresentDestinationRect.Width, PresentDestinationRect.Height);
        if (TargetPlacementKnown && !TargetPlacement.empty()) {
                if ((unsigned)Viewport.X > FrameWidth || (unsigned)Viewport.Y > FrameHeight
                        || (unsigned)Viewport.Width > FrameWidth - std::min<unsigned>((unsigned)Viewport.X, FrameWidth)
                        || (unsigned)Viewport.Height > FrameHeight - std::min<unsigned>((unsigned)Viewport.Y, FrameHeight)) {
                        fprintf(stderr, "GlesDevice9: the D3D9 viewport is outside the logical target; it will be clamped\n");
                }
                // Only compare after Apply_State has set the engine viewport.  At startup GL's
                // default viewport is the drawable, and comparing it with the target is a false
                // positive, not a rendering defect.
                if (ViewportApplied && Viewport.X == 0 && Viewport.Y == 0 && Viewport.Width == FrameWidth
                        && Viewport.Height == FrameHeight) {
                        const GlesRect expected = Gles_Map_Rect_To_Target(
                                GlesRect(0, 0, (int)FrameWidth, (int)FrameHeight), FrameWidth, FrameHeight,
                                TargetPlacement, TargetWidth, TargetHeight,
                                SurfaceRotationApplies ? SurfaceRotation : 0);
                        if (!expected.empty()
                                && (glViewport[2] != expected.Width || glViewport[3] != expected.Height
                                || glViewport[0] != expected.X || glViewport[1] != expected.Y)) {
                                fprintf(stderr, "GlesDevice9: the full-frame GL viewport does not match the "
                                        "single target transform\n");
                        }
                }
        }
        if (depthWidth != 0 && depthHeight != 0
                && (depthWidth != FrameWidth || depthHeight != FrameHeight)) {
                fprintf(stderr, "GlesDevice9: depth surface %ux%u does not match the logical target %ux%u; a private target depth is used\n",
                        depthWidth, depthHeight, FrameWidth, FrameHeight);
        }
        if (DrawableWidth != Parameters.BackBufferWidth
                || DrawableHeight != Parameters.BackBufferHeight) {
                fprintf(stderr, "GlesDevice9: logical back buffer and EGL drawable differ; the target is scaled/letterboxed "
                        "%ux%u -> %ux%u (target=%s)\n", Parameters.BackBufferWidth,
                        Parameters.BackBufferHeight, DrawableWidth, DrawableHeight, targetKind);
        }
}

void GlesDevice9::Report_Diagnostics(const char *where)
{
        GlesDiagnosticSnapshot snapshot = {};
        snapshot.Frame = Current_Frame();
        snapshot.ContextSerial = ContextSerial;
        snapshot.DrawRequests = Milestones.Requests_Count();
        snapshot.DrawSubmissions = Milestones.Submitted_Count();
        snapshot.DrawRefusals = Milestones.Refused_Count();
        snapshot.Presents = Milestones.Presents_Count();
        snapshot.Swaps = Milestones.Swaps_Count();
        snapshot.StateChanges = State.State_Changes();
        snapshot.TextureBinds = State.Texture_Binds();
        snapshot.TargetSwitches = State.Target_Switches();
        snapshot.DrawRefusalReasons = (unsigned)Refusals.size();
        snapshot.Viewport[0] = (int)Viewport.X;
        snapshot.Viewport[1] = (int)Viewport.Y;
        snapshot.Viewport[2] = (int)Viewport.Width;
        snapshot.Viewport[3] = (int)Viewport.Height;
        snapshot.ScissorEnabled = RenderStates[D3DRS_SCISSORTESTENABLE] != 0;
        snapshot.Scissor[0] = ScissorRect.x1;
        snapshot.Scissor[1] = ScissorRect.y1;
        snapshot.Scissor[2] = ScissorRect.x2;
        snapshot.Scissor[3] = ScissorRect.y2;
        if (Shaders != NULL) {
                snapshot.ProgramsBuilt = Shaders->Programs_Built();
                snapshot.ProgramsRefused = Shaders->Programs_Refused();
        }
        if (Resources != NULL) {
                snapshot.TextureUploadFailures = Resources->Texture_Upload_Failures();
                snapshot.BufferUploadFailures = Resources->Buffer_Failures();
                snapshot.FramebufferChecks = Resources->Framebuffer_Checks();
                snapshot.FramebufferFailures = Resources->Framebuffer_Failures();
        }
        snapshot.GpuErrorKinds = (unsigned)GpuErrors.size();
        for (std::map<std::string, unsigned>::const_iterator it = GpuErrors.begin(); it != GpuErrors.end(); ++it) {
                snapshot.GpuErrorCount += it->second;
        }
        const std::string line = Gles_Diagnostic_Line(where, snapshot);
        Gles_Log("%s\n", line.c_str());
        // The surface's own counters are kept out of the shared diagnostic line so its format stays
        // stable for the log parsers; they are printed with it, at the same interval.
        char surface[256];
        snprintf(surface, sizeof(surface),
                "GlesDevice9: surface refreshes=%u egl_queries=%u invalidations=%u generation=%u"
                " drawable=%ux%u rotation=%u draws=%u presents=%u",
                SurfaceCache.Refresh_Count(), EglQueries, SurfaceCache.Invalidation_Count(),
                SurfaceGeneration, DrawableWidth, DrawableHeight, SurfaceRotation, Draws, PresentCount);
        Gles_Log("%s\n", surface);
}

void GlesDevice9::Apply_Scissor_State()
{
        const RenderUInt32 *state = RenderStates;
        const bool enabled = state[D3DRS_SCISSORTESTENABLE] != 0;
        State.ScissorTest(enabled);
        if (!enabled) {
                return;
        }
        // D3D9's scissor is a top-left rectangle; rotation and Y flip are applied once here (RAW 7.1).
        const long left = ScissorRect.x1 > 0 ? ScissorRect.x1 : 0;
        const long top = ScissorRect.y1 > 0 ? ScissorRect.y1 : 0;
        const long right = ScissorRect.x2 < (long)FrameWidth ? ScissorRect.x2 : (long)FrameWidth;
        const long bottom = ScissorRect.y2 < (long)FrameHeight ? ScissorRect.y2 : (long)FrameHeight;
        if (right <= left || bottom <= top) {
                fprintf(stderr, "GlesDevice9: degenerate scissor %ld,%ld,%ld,%ld rejected\n",
                        left, top, right, bottom);
                State.Scissor(0, 0, 0, 0);
                return;
        }
        const GlesRect mapped = Map_Target_Rect(GlesRect((int)left, (int)top, (int)(right - left),
                (int)(bottom - top)));
        if (mapped.empty()) {
                State.Scissor(0, 0, 0, 0);
                return;
        }
        const GlesRect gl = Target_Rect_To_GL(mapped);
        if (!gl.empty()) {
                State.Scissor(gl.X, gl.Y, gl.Width, gl.Height);
        }
}

void GlesDevice9::Apply_State()
{
        const RenderUInt32 *state = RenderStates;

        // Blending.  D3DBLEND_BOTHSRCALPHA/BOTHINVSRCALPHA name both factors at once, so the four
        // factors are resolved together; a one-factor-at-a-time mapping loses the destination half
        // and blends the wrong way.
        const bool blend = state[D3DRS_ALPHABLENDENABLE] != 0;
        State.BlendEnabled(blend);
        if (blend) {
                const bool separate = state[D3DRS_SEPARATEALPHABLENDENABLE] != 0;
                const RenderUInt32 sourceAlphaState = separate ? state[D3DRS_SRCBLENDALPHA] : state[D3DRS_SRCBLEND];
                const RenderUInt32 destinationAlphaState = separate ? state[D3DRS_DESTBLENDALPHA] : state[D3DRS_DESTBLEND];
                GLenum source = GL_ONE, destination = GL_ZERO;
                GLenum sourceAlpha = GL_ONE, destinationAlpha = GL_ZERO;
                GLenum equation = GL_FUNC_ADD, alphaEquation = GL_FUNC_ADD;
                if (Gles_Translate_Blend_State(state[D3DRS_SRCBLEND], state[D3DRS_DESTBLEND],
                        sourceAlphaState, destinationAlphaState, source, destination, sourceAlpha, destinationAlpha)) {
                        Gles_Translate_BlendEquation(state[D3DRS_BLENDOP], equation);
                        Gles_Translate_BlendEquation(separate ? state[D3DRS_BLENDOPALPHA] : state[D3DRS_BLENDOP], alphaEquation);
                        State.BlendFuncSeparate(source, destination, sourceAlpha, destinationAlpha);
                        State.BlendEquationSeparate(equation, alphaEquation);
                }
                const RenderUInt32 factor = state[D3DRS_BLENDFACTOR];
                State.BlendColor((GLfloat)((factor >> 16) & 0xFF) / 255.0f,
                        (GLfloat)((factor >> 8) & 0xFF) / 255.0f, (GLfloat)(factor & 0xFF) / 255.0f,
                        (GLfloat)((factor >> 24) & 0xFF) / 255.0f);
        }

        // Depth.  D3DZB_USEW has no GLES equivalent and is refused before this point.
        bool depthTest = false;
        Gles_Translate_DepthTest(state[D3DRS_ZENABLE], depthTest);
        State.DepthTest(depthTest);
        GLenum depthFunction = GL_LEQUAL;
        Gles_Translate_DepthFunction(state[D3DRS_ZFUNC], depthFunction);
        State.DepthFunc(depthFunction);
        State.DepthMask(state[D3DRS_ZWRITEENABLE] != 0);

        // Stencil.  D3D9's reference and masks are eight-bit; GLES ignores the upper bits but making
        // the truncation explicit keeps the cache key and the driver's value the same thing.
        const bool stencil = state[D3DRS_STENCILENABLE] != 0;
        State.StencilTest(stencil);
        if (stencil) {
                GLenum stencilFunction = GL_ALWAYS;
                Gles_Translate_DepthFunction(state[D3DRS_STENCILFUNC], stencilFunction);
                GLenum fail = GL_KEEP, depthFail = GL_KEEP, pass = GL_KEEP;
                Gles_Translate_StencilOperation(state[D3DRS_STENCILFAIL], fail);
                Gles_Translate_StencilOperation(state[D3DRS_STENCILZFAIL], depthFail);
                Gles_Translate_StencilOperation(state[D3DRS_STENCILPASS], pass);
                if (state[D3DRS_TWOSIDEDSTENCILMODE] != 0) {
                        // D3D9's ordinary stencil registers are the clockwise/front face and its
                        // CCW_STENCIL registers are the counter-clockwise/back face.  GL's
                        // FrontFace() has already mapped D3D's clockwise front to GL_FRONT, so the
                        // two sides map directly even for a reversed flat draw.
                        GLenum backFunction = GL_ALWAYS;
                        Gles_Translate_DepthFunction(state[D3DRS_CCW_STENCILFUNC], backFunction);
                        GLenum backFail = GL_KEEP, backDepthFail = GL_KEEP, backPass = GL_KEEP;
                        Gles_Translate_StencilOperation(state[D3DRS_CCW_STENCILFAIL], backFail);
                        Gles_Translate_StencilOperation(state[D3DRS_CCW_STENCILZFAIL], backDepthFail);
                        Gles_Translate_StencilOperation(state[D3DRS_CCW_STENCILPASS], backPass);
                        State.StencilFuncSeparate(GL_FRONT, stencilFunction,
                                (GLint)(state[D3DRS_STENCILREF] & 0xFF),
                                (GLuint)(state[D3DRS_STENCILMASK] & 0xFF));
                        State.StencilFuncSeparate(GL_BACK, backFunction,
                                (GLint)(state[D3DRS_STENCILREF] & 0xFF),
                                (GLuint)(state[D3DRS_STENCILMASK] & 0xFF));
                        State.StencilOpSeparate(GL_FRONT, fail, depthFail, pass);
                        State.StencilOpSeparate(GL_BACK, backFail, backDepthFail, backPass);
                        State.StencilWriteMaskSeparate(GL_FRONT,
                                (GLuint)(state[D3DRS_STENCILWRITEMASK] & 0xFF));
                        State.StencilWriteMaskSeparate(GL_BACK,
                                (GLuint)(state[D3DRS_STENCILWRITEMASK] & 0xFF));
                } else {
                        State.StencilFunc(stencilFunction, (GLint)(state[D3DRS_STENCILREF] & 0xFF),
                                (GLuint)(state[D3DRS_STENCILMASK] & 0xFF));
                        State.StencilOp(fail, depthFail, pass);
                        State.StencilWriteMask((GLuint)(state[D3DRS_STENCILWRITEMASK] & 0xFF));
                }
        }

        // Culling.  Direct3D's front face is clockwise; GLES's default is counter-clockwise.  A flat
        // draw's primitive order is reversed (see GlesPrimitiveOrder.h), so the winding it sees is the
        // opposite; keeping the same cull face with the opposite front face preserves the faces D3D9
        // would have kept and culled.
        GLenum frontFace = GL_CW;
        GLenum cullFace = GL_BACK;
        bool cullEnabled = false;
        Gles_Translate_Cull(state[D3DRS_CULLMODE], ReversedPrimitiveOrder, cullEnabled, frontFace, cullFace);
        State.FrontFace(frontFace);
        State.CullFace(cullEnabled, cullFace);

        // Dithering.  GLES defaults it on; D3D9's default is off, so without this a 565 draw gets
        // the driver's ordered dither the original did not ask for.
        State.Dither(state[D3DRS_DITHERENABLE] != 0);

        // Colour write mask.
        const RenderUInt32 mask = state[D3DRS_COLORWRITEENABLE];
        State.ColorMask((mask & 0x1) != 0, (mask & 0x2) != 0, (mask & 0x4) != 0, (mask & 0x8) != 0);

        // Depth bias.  D3D9's SLOPESCALEDEPTHBIAS maps to GL's factor directly; its DEPTHBIAS is a
        // normalised depth offset, which glPolygonOffset's units are not, so it is converted to the
        // bound depth buffer's resolution first.
        const float slope = *reinterpret_cast<const float *>(&state[D3DRS_SLOPESCALEDEPTHBIAS]);
        const float bias = *reinterpret_cast<const float *>(&state[D3DRS_DEPTHBIAS]);
        unsigned depthBits = 0;
        {
                unsigned bits = 0;
                bool stencil = false;
                if (FrameDepthKey.Format != D3DFMT_UNKNOWN
                        && Gles_Depth_Format_Bits((RenderUInt32)FrameDepthKey.Format, bits, stencil)) {
                        depthBits = bits;
                }
        }
        State.PolygonOffset(slope != 0.0f || bias != 0.0f, slope,
                Gles_Translate_Depth_Bias_Units(bias, depthBits));

        // Viewport and depth range.  D3D9's viewport origin is top-left; GL's is bottom-left.
        // Surface rotation is applied exactly once here (RAW 7.1).
        const GlesRect requested((int)Viewport.X, (int)Viewport.Y, (int)Viewport.Width,
                (int)Viewport.Height);
        const GlesRect mapped = Map_Target_Rect(requested);
        // RAW 7.2: reject degenerate viewports before they reach the driver.
        if (mapped.empty()) {
                fprintf(stderr, "GlesDevice9: degenerate viewport %ux%u rejected\n",
                        Viewport.Width, Viewport.Height);
        } else {
                const GlesRect gl = Target_Rect_To_GL(mapped);
                if (!gl.empty()) {
                        State.Viewport(gl.X, gl.Y, gl.Width, gl.Height);
                        ViewportApplied = true;
                }
        }
        State.DepthRange(Viewport.MinZ, Viewport.MaxZ);
        Apply_Scissor_State();
}

bool GlesDevice9::Validate_State(std::string &refusal) const
{
        const RenderUInt32 *state = RenderStates;
        if (state[D3DRS_FILLMODE] != D3DFILL_SOLID) {
                refusal = "a non-solid fill mode (D3DFILL_POINT/WIREFRAME has no GLES equivalent)";
                return false;
        }
        if (state[D3DRS_CLIPPING] == 0) {
                refusal = "D3DRS_CLIPPING disabled (GLES has no per-draw clip toggle)";
                return false;
        }
        if ((state[D3DRS_COLORWRITEENABLE] & ~0x0000000Fu) != 0) {
                refusal = "a colour-write mask bit outside the four D3D9 channels";
                return false;
        }
        if (state[D3DRS_LASTPIXEL] == 0) {
                refusal = "D3DRS_LASTPIXEL disabled (GLES has no last-pixel rule)";
                return false;
        }
        bool depthTest = false;
        if (!Gles_Translate_DepthTest(state[D3DRS_ZENABLE], depthTest)) {
                refusal = "a w-buffer depth mode (D3DZB_USEW)";
                return false;
        }
        GLenum ignored;
        if (!Gles_Translate_DepthFunction(state[D3DRS_ZFUNC], ignored)) {
                refusal = "an invalid depth comparison";
                return false;
        }
        if (state[D3DRS_ALPHABLENDENABLE] != 0) {
                const bool separate = state[D3DRS_SEPARATEALPHABLENDENABLE] != 0;
                const RenderUInt32 sourceAlphaState = separate ? state[D3DRS_SRCBLENDALPHA] : state[D3DRS_SRCBLEND];
                const RenderUInt32 destinationAlphaState = separate ? state[D3DRS_DESTBLENDALPHA] : state[D3DRS_DESTBLEND];
                GLenum source = GL_ONE, destination = GL_ZERO;
                GLenum sourceAlpha = GL_ONE, destinationAlpha = GL_ZERO;
                if (!Gles_Translate_Blend_State(state[D3DRS_SRCBLEND], state[D3DRS_DESTBLEND],
                        sourceAlphaState, destinationAlphaState, source, destination, sourceAlpha, destinationAlpha)) {
                        refusal = "an invalid blend factor";
                        return false;
                }
                if (destination == GL_SRC_ALPHA_SATURATE || destinationAlpha == GL_SRC_ALPHA_SATURATE) {
                        refusal = "D3DBLEND_SRCALPHASAT as a destination factor (GLES forbids it)";
                        return false;
                }
                if (!Gles_Translate_BlendEquation(state[D3DRS_BLENDOP], ignored)) {
                        refusal = "an invalid blend equation";
                        return false;
                }
                if (separate && !Gles_Translate_BlendEquation(state[D3DRS_BLENDOPALPHA], ignored)) {
                        refusal = "an invalid separate-alpha blend equation";
                        return false;
                }
        }
        if (state[D3DRS_STENCILENABLE] != 0) {
                if (!Gles_Translate_DepthFunction(state[D3DRS_STENCILFUNC], ignored)
                        || !Gles_Translate_StencilOperation(state[D3DRS_STENCILFAIL], ignored)
                        || !Gles_Translate_StencilOperation(state[D3DRS_STENCILZFAIL], ignored)
                        || !Gles_Translate_StencilOperation(state[D3DRS_STENCILPASS], ignored)) {
                        refusal = "an invalid stencil function or operation";
                        return false;
                }
                if (state[D3DRS_TWOSIDEDSTENCILMODE] != 0
                        && (!Gles_Translate_DepthFunction(state[D3DRS_CCW_STENCILFUNC], ignored)
                        || !Gles_Translate_StencilOperation(state[D3DRS_CCW_STENCILFAIL], ignored)
                        || !Gles_Translate_StencilOperation(state[D3DRS_CCW_STENCILZFAIL], ignored)
                        || !Gles_Translate_StencilOperation(state[D3DRS_CCW_STENCILPASS], ignored))) {
                        refusal = "an invalid counter-clockwise stencil function or operation";
                        return false;
                }
        }
        if (state[D3DRS_CULLMODE] != D3DCULL_NONE && state[D3DRS_CULLMODE] != D3DCULL_CW
                && state[D3DRS_CULLMODE] != D3DCULL_CCW) {
                refusal = "an invalid cull mode";
                return false;
        }
        if (state[D3DRS_POINTSPRITEENABLE] != 0) {
                refusal = "point sprites (GLES point size exists, but point-sprite texture coordinates do not)";
                return false;
        }
        if (state[D3DRS_POINTSCALEENABLE] != 0) {
                refusal = "point scaling (GLES has no D3D point-scale formula)";
                return false;
        }
        // D3DRS_SRGBWRITEENABLE: the GLES swap chain has no sRGB framebuffer, so the linear
        // result is presented as-is.  Refusing the draw made any pass enabling sRGB write
        // vanish entirely on Android; a gamma-approximate image beats a missing one, and the
        // state is not advertised in the caps so well-behaved content will not set it.
        return true;
}

bool GlesDevice9::Bind_Constants(const GlesProgram &program, bool engine_vertex, bool engine_pixel,
        const SdlVertexConstants &vertex, const SdlPixelConstants &pixel, std::string &refusal)
{
        if ((VertexUniformBuffer == 0 || PixelUniformBuffer == 0) && !Make_Constant_Buffers()) {
                refusal = "the constant buffers are unavailable";
                return false;
        }
        if (program.VertexBlock >= 0 && program.VertexBlockBytes > 0) {
                const void *data = engine_vertex ? (const void *)&VertexShaderConstants[0][0] : (const void *)&vertex;
                const size_t available = engine_vertex ? sizeof(VertexShaderConstants) : sizeof(SdlVertexConstants);
                if (program.VertexBlockBytes > available) {
                        // Uploading a truncated block would leave the shader reading past the
                        // bound range (undefined behaviour, and a fault on some Mali drivers).
                        // Refuse like the pixel path below instead of silently truncating.
                        refusal = "the vertex constant block is larger than the CPU block";
                        return false;
                }
                const size_t bytes = program.VertexBlockBytes;
                if (!Upload_Constants(VertexUniformBuffer, 0, data, bytes, VertexUploaded, VertexUploadedValid,
                                VertexReferenced, refusal)) {
                        return false;
                }
        }
        if (program.PixelBlock >= 0 && program.PixelBlockBytes > 0) {
                const void *data = (const void *)&pixel;
                size_t bytes = sizeof(SdlPixelConstants);
                if (engine_pixel) {
                        // The GLES engine-pixel HLSL declares only the fixed CombinerConstants
                        // prefix.  Keep the zero fill so a driver that reports a larger block still
                        // gets a complete upload, and never substitute the raw c0..c95 bank, whose
                        // layout is unrelated to this block.
                        Gles_Engine_Pixel_Block_Fill(EnginePixelBlock, program.PixelBlockBytes, &pixel,
                                (unsigned)sizeof(SdlPixelConstants));
                        data = &EnginePixelBlock[0];
                        bytes = EnginePixelBlock.size();
                } else {
                        unsigned declaredBytes = 0;
                        if (!Gles_Fixed_Pixel_Block_Upload(program.PixelBlockBytes,
                                        (unsigned)sizeof(SdlPixelConstants), declaredBytes, refusal)) {
                                return false;
                        }
                        bytes = declaredBytes;
                }
                if (!Upload_Constants(PixelUniformBuffer, 1, data, bytes, PixelUploaded, PixelUploadedValid,
                                PixelReferenced, refusal)) {
                        return false;
                }
        }
        return true;
}

namespace {

/// The device as phase B sees it: every call goes through the state cache, so a binding made here is
/// a binding the cache knows about and the next draw can suppress.
struct Device_Texture_Units : GlesTextureUnits
{
        explicit Device_Texture_Units(GlesState &state) : State(state) {}
        virtual void Bind(GLint unit, GLuint name) { State.BindTexture2D(unit, name); }
        virtual void Parameters(GLint unit, GLuint name, const GlesStageSampler &sampler)
        {
                if (name == 0) {
                        // A stage the draw left empty: no sampler object, so nothing of the previous
                        // draw's sampler state is left sampling whatever was bound here before.
                        State.Clear_Sampler(unit);
                        return;
                }
                State.TextureParameters(unit, name, sampler.MinFilter, sampler.MagFilter, sampler.WrapS,
                        sampler.WrapT, sampler.MaxAnisotropy, sampler.LodBias, sampler.MinLod,
                        sampler.Border, sampler.BorderColour);
        }
        GlesState &State;
};

} // namespace

GLuint GlesDevice9::White_Texture(std::string &refusal)
{
        if (WhiteTexture != 0) {
                return WhiteTexture;
        }
        GlesApi &api = Gl.Api();
        api.GenTextures(1, &WhiteTexture);
        if (WhiteTexture == 0) {
                refusal = "the driver did not create the white fallback texture";
                return 0;
        }
        State.BindTexture2D(0, WhiteTexture);
        static const unsigned char white[4] = { 255, 255, 255, 255 };
        api.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        State.Texture_Object_Parameters(WhiteTexture, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE,
                GL_CLAMP_TO_EDGE);
        return WhiteTexture;
}

bool GlesDevice9::Bind_Textures(const GlesProgram &program, std::string &refusal)
{
        // An engine pixel program samples every stage its text names; a stage the draw leaves empty
        // must read D3D9's opaque white, not the black an unbound GLES unit returns.
        const bool enginePixel = !program.EnginePixelName.empty()
                && program.EnginePixelName != "fixed-function";
        GLuint white = 0;
        if (enginePixel) {
                std::string whiteRefusal;
                white = White_Texture(whiteRefusal);
                if (white == 0) {
                        refusal = "the white fallback for an empty sampled stage: " + whiteRefusal;
                        return false;
                }
        }
        // Phase A: resolve every active stage.  Resolving a stage can create and upload a texture, and
        // an upload binds its own texture to unit 0 to write into it - which is why the units are not
        // bound until every stage has been resolved.  Binding here was the bug: the last stage that
        // needed an upload took unit 0 away from stage 0, so a draw with two new textures sampled the
        // later one twice.
        StageBindings.Clear();
        // One lane per fixed-function stage: 1 when the stage's texture was written by a framebuffer.
        // Such a texture's rows are GL-ordered (v=0 at the bottom), while the engine samples every
        // texture with D3D9's v=0 at the top, so the vertex program flips V for that stage.
        float stageVFlip[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        for (unsigned stage = 0; stage < GlesProgram::MAXIMUM_SAMPLERS; ++stage) {
                const GLint location = program.SamplerLocation[stage];
                if (location < 0) {
                        continue;
                }
                IDirect3DBaseTexture9 *texture = Textures[stage];
                // A run of draws that samples the same texture with the same sampler state reuses
                // only the GL name.  The sampler translation below is rebuilt every draw, so a
                // cached stage can never carry a stale translated filter or address mode.
                Stage_Resolution &cached = StageResolutions[stage];
                bool cacheHit = false;
                GLuint name = 0;
                bool filtered = false;
                unsigned sampledLevels = 0;
                if (cached.Valid && cached.Texture == texture && cached.EnginePixel == enginePixel
                                && memcmp(cached.Sampler, SamplerStates[stage], sizeof(cached.Sampler)) == 0) {
                        bool stale = false;
                        if (texture != NULL) {
                                PosixTexture9 *posix = static_cast<PosixTexture9 *>(static_cast<IDirect3DTexture9 *>(texture));
                                uint64_t version = 0;
                                const unsigned levels = posix->levelCount();
                                for (unsigned level = 0; level < levels; ++level) {
                                        version += posix->level(level).version();
                                }
                                stale = cached.Lifetime != posix->lifetime() || cached.Version != version
                                                || cached.LevelCount != levels || cached.Usage != posix->usage()
                                                || cached.Format != posix->format();
                        }
                        if (!stale) {
                                cacheHit = true;
                                name = cached.Name;
                                filtered = cached.Filtered;
                                sampledLevels = cached.SampledLevels;
                        }
                }
                if (!cacheHit && texture != NULL) {
                        if (texture->GetType() != D3DRTYPE_TEXTURE) {
                                refusal = "a cube or volume texture on a 2D GLES stage";
                                return false;
                        }
                        PosixTexture9 *posix = static_cast<PosixTexture9 *>(static_cast<IDirect3DTexture9 *>(texture));
                        if (posix->levelCount() == 0) {
                                refusal = "a 2D texture with no levels";
                                return false;
                        }
                        sampledLevels = posix->levelCount();
                        std::string textureRefusal;
                        name = Resources->Texture(*posix, textureRefusal);
                        if (name == 0) {
                                refusal = textureRefusal;
                                return false;
                        } else {
                                // D3D9 clamps a mip filter to the levels the texture has, which is why a
                                // one-level texture still draws with one; GLES would sample an incomplete
                                // chain instead - black - so the same clamp is made here.
                                filtered = Gles_Mip_Plan_Of(posix->levelCount(), posix->level(0).width(),
                                        posix->level(0).height(),
                                        (posix->usage() & D3DUSAGE_AUTOGENMIPMAP) != 0).Filtered;
                        }
                }
                // A stage the program samples but the draw leaves empty is still recorded, with no
                // texture: phase B then clears the unit instead of leaving the previous draw's texture
                // and sampler bound to it, which is how a stale stage used to be sampled by mistake.
                const RenderUInt32 *sampler = SamplerStates[stage];
                GlesStageSampler parameters;
                GLenum minFilter = GL_NEAREST;
                GLenum magFilter = GL_NEAREST;
                GLenum wrapS = GL_REPEAT;
                GLenum wrapT = GL_REPEAT;
                const RenderUInt32 mipFilter = (name != 0 && filtered)
                        ? sampler[D3DSAMP_MIPFILTER] : (RenderUInt32)D3DTEXF_NONE;
                if (!Gles_Translate_MinFilter(sampler[D3DSAMP_MINFILTER], mipFilter, minFilter)) {
                        refusal = "the sampler: its minification filter has no GLES equivalent";
                        return false;
                }
                if (!Gles_Translate_TextureFilter(sampler[D3DSAMP_MAGFILTER], false, magFilter)) {
                        refusal = "the sampler: its magnification filter has no GLES equivalent";
                        return false;
                }
                const bool borderClamp = Resources->Border_Clamp_Textures();
                if (!Gles_Translate_AddressMode(sampler[D3DSAMP_ADDRESSU], borderClamp, wrapS)) {
                        refusal = "the sampler: its U address mode has no GLES equivalent";
                        return false;
                }
                if (!Gles_Translate_AddressMode(sampler[D3DSAMP_ADDRESSV], borderClamp, wrapT)) {
                        refusal = "the sampler: its V address mode has no GLES equivalent";
                        return false;
                }
                if (!Resources->Anisotropic_Textures()
                        && (sampler[D3DSAMP_MINFILTER] == D3DTEXF_ANISOTROPIC
                                || sampler[D3DSAMP_MAGFILTER] == D3DTEXF_ANISOTROPIC)) {
                        refusal = "the sampler: anisotropic filtering without the GLES extension";
                        return false;
                }
                parameters.Border = wrapS == GL_CLAMP_TO_BORDER_EXT || wrapT == GL_CLAMP_TO_BORDER_EXT;
                if (parameters.Border) {
                        Gles_Translate_Border_Colour(sampler[D3DSAMP_BORDERCOLOR], parameters.BorderColour);
                }
                parameters.MinFilter = (GLint)minFilter;
                parameters.MagFilter = (GLint)magFilter;
                parameters.WrapS = (GLint)wrapS;
                parameters.WrapT = (GLint)wrapT;
                const RenderUInt32 requestedAnisotropy = sampler[D3DSAMP_MAXANISOTROPY];
                if (requestedAnisotropy > 1 && !Resources->Anisotropic_Textures()) {
                        Report_Unsupported("anisotropic filtering on a driver without "
                                "GL_EXT_texture_filter_anisotropic");
                }
                parameters.MaxAnisotropy = Gles_Translate_Anisotropy(requestedAnisotropy,
                        Resources->Anisotropic_Textures());
                if (parameters.MaxAnisotropy > Resources->Max_Anisotropy()) {
                        parameters.MaxAnisotropy = Resources->Max_Anisotropy();
                }
                parameters.LodBias = Gles_Translate_LodBias(sampler[D3DSAMP_MIPMAPLODBIAS]);
                RenderUInt32 maxMipLevel = sampler[D3DSAMP_MAXMIPLEVEL];
                if (sampledLevels != 0 && maxMipLevel >= sampledLevels) {
                        maxMipLevel = sampledLevels - 1;
                }
                parameters.MinLod = (GLfloat)maxMipLevel;
                if (enginePixel && name == 0) {
                        Report_Unsupported("a sampled texture stage with no texture (D3D9 samples "
                                "opaque white)");
                }
                name = Gles_Sampled_Texture(name, enginePixel ? white : 0);
                // The resource registry knows whether this texture's storage is framebuffer-written
                // (Target_Content); a D3DUSAGE_RENDERTARGET texture that was never bound as a target
                // was uploaded from a CPU image and is already top-ordered, so it must not be flipped.
                if (stage < 4 && texture != NULL && texture->GetType() == D3DRTYPE_TEXTURE) {
                        PosixTexture9 *posix = static_cast<PosixTexture9 *>(
                                static_cast<IDirect3DTexture9 *>(texture));
                        if (posix->levelCount() != 0 && (posix->usage() & D3DUSAGE_RENDERTARGET) != 0
                                && Resources->Target_Content(posix->level(0))) {
                                stageVFlip[stage] = 1.0f;
                        }
                }
                if (!cacheHit) {
                        cached.Texture = texture;
                        cached.EnginePixel = enginePixel;
                        memcpy(cached.Sampler, SamplerStates[stage], sizeof(cached.Sampler));
                        cached.Name = name;
                        cached.Filtered = filtered;
                        cached.SampledLevels = sampledLevels;
                        cached.Valid = true;
                        if (texture != NULL) {
                                PosixTexture9 *posix = static_cast<PosixTexture9 *>(static_cast<IDirect3DTexture9 *>(texture));
                                uint64_t version = 0;
                                const unsigned levels = posix->levelCount();
                                for (unsigned level = 0; level < levels; ++level) {
                                        version += posix->level(level).version();
                                }
                                cached.Lifetime = posix->lifetime();
                                cached.Version = version;
                                cached.LevelCount = levels;
                                cached.Usage = posix->usage();
                                cached.Format = posix->format();
                        } else {
                                cached.Lifetime = 0;
                                cached.Version = 0;
                                cached.LevelCount = 0;
                                cached.Usage = 0;
                                cached.Format = D3DFMT_UNKNOWN;
                        }
                }
                StageBindings.Set((GLint)stage, name, parameters);
        }
        // The flip is program state, so it is uploaded only when the mask changes: ordinary draws
        // leave it at zero and pay nothing, and a render-target draw pays one glUniform4fv.
        if (program.StageVFlipLocation >= 0) {
                unsigned mask = 0;
                for (unsigned stage = 0; stage < 4; ++stage) {
                        if (stageVFlip[stage] != 0.0f) {
                                mask |= 1u << stage;
                        }
                }
                if (program.StageVFlipValue != mask) {
                        Gl.Api().Uniform4fv(program.StageVFlipLocation, 4, stageVFlip);
                        program.StageVFlipValue = mask;
                }
        }
        // Phase B: the units, now that nothing can upload over them.
        Device_Texture_Units units(State);
        StageBindings.Apply(units);
        return true;
}

void GlesDevice9::Milestone(const GlesMilestone &line)
{
        if (!line.Text.empty()) {
                Gles_Log("GlesDevice9: %s\n", line.Text.c_str());
        }
}

void GlesDevice9::Report_Context_Ready(const char *how)
{
        ++ContextSerial;
        Clear_Stage_Resolutions();
        // The context number is part of the line: a recovery is the second or later one, and a
        // renderer that lost its context must not be read as a start that never had one.
        Gles_Log("GlesDevice9: GLES_CONTEXT_READY context=%u frame=%llu how=%s renderer=%s version=%s "
                "default_format=%s requested_rgba8888=%u depth=%d stencil=%d\n", ContextSerial,
                Current_Frame(), how != NULL ? how : "?", Gl.Renderer(), Gl.Version(),
                Gl.FramebufferFormat(), Gl.DefaultFramebufferRGBA8() ? 1u : 0u, Gl.DepthBits(),
                Gl.StencilBits());
        char details[320];
        snprintf(details, sizeof(details), "context=%u how=%s default_format=%s rgba8888=%u depth=%d stencil=%d",
                ContextSerial, how != NULL ? how : "?", Gl.FramebufferFormat(),
                Gl.DefaultFramebufferRGBA8() ? 1u : 0u, Gl.DepthBits(), Gl.StencilBits());
        Milestones.Once(GlesStage::ContextReady, Current_Frame(), details, NULL);
}

void GlesDevice9::Refuse(const std::string &reason)
{
        RenderFowDiagnostics &fow = Render_Fow_Diagnostics();
        if (fow.Active) {
                ++fow.Refused;
                if (!fow.DrawLogged) {
                        fow.DrawLogged = true;
                        fprintf(stderr, "[GX-FOW] GLES shroud draw refused: %s\n", reason.c_str());
                }
        }
        Refuse_Draw(reason);
        ++Refusals[reason];
        Milestones.Refused();
        GlesMilestone line;
        if (Milestones.Refusal(reason, Current_Frame(), Milestones.Counters(), &line)) {
                Milestone(line);
        }
}

void GlesDevice9::Record_Shader_Failure(GlesShaderStatus status, GlesShaderStage stage,
        const std::string &program, const std::string &reason, const std::string &log)
{
        GlesShaderFailure failure;
        failure.Status = status;
        failure.Stage = stage;
        failure.Program = program;
        failure.Reason = reason;
        failure.Log = log;
        // The record is kept either way; only the first of each distinct failure is printed, so a
        // draw refused every frame costs one line, not one a frame.
        if (ShaderFailures.Record(failure)) {
                const std::string line = Gles_Shader_Failure_Line(failure);
                Gles_Log("%s\n", line.c_str());
        }
}

void GlesDevice9::Record_Bound_Shader(const void *shader, GlesShaderStage stage)
{
        if (shader == NULL) {
                return;
        }
        const std::string name = Engine_Name_Of(shader);
        if (EngineShader_From_File(name.c_str()) == ENGINE_SHADER_NONE) {
                Record_Shader_Failure(GLES_SHADER_ENGINE_UNSUPPORTED, stage,
                        name.empty() ? std::string("unnamed engine shader") : name,
                        "no GLES transcription for this engine shader");
        }
}

RenderResult GlesDevice9::SetVertexShader(IDirect3DVertexShader9 *shader)
{
        const RenderResult result = PosixDevice9::SetVertexShader(shader);
        Record_Bound_Shader(shader, GLES_SHADER_STAGE_VERTEX);
        return result;
}

RenderResult GlesDevice9::SetPixelShader(IDirect3DPixelShader9 *shader)
{
        const RenderResult result = PosixDevice9::SetPixelShader(shader);
        Record_Bound_Shader(shader, GLES_SHADER_STAGE_PIXEL);
        return result;
}

void GlesDevice9::Report_Unsupported(const char *what)
{
        if (what == NULL || !UnsupportedSeen.insert(what).second) {
                return;
        }
        fprintf(stderr, "GlesDevice9: unsupported D3D9 state: %s\n", what);
}

bool GlesDevice9::Check_Gpu_Error(const char *where, std::string *refusal)
{
        if (refusal != NULL) {
                refusal->clear();
        }
        GlesApi &api = Gl.Api();
        if (api.GetError == NULL) {
                return true;
        }
        const char *site = where != NULL ? where : "unknown";
        // The first few draws and presents are the ones that expose a bad format, attribute or
        // framebuffer; after that this is opt-in so a release frame does not pay for a sync point.
        static const bool all_sites = getenv("ZH_GLES_GPU_ERRORS") != NULL;
        if (!all_sites && Draws >= 8 && PresentCount >= 8) {
                return true;
        }
        GLenum error = api.GetError();
        if (error == GL_NO_ERROR) {
                return true;
        }
        unsigned &count = GpuErrors[site];
        if (count == 0) {
                fprintf(stderr, "GlesDevice9: %s (0x%04x) at %s\n", gl_error_name(error), (unsigned)error, site);
        }
        ++count;
        if (refusal != NULL) {
                char why[160];
                snprintf(why, sizeof(why), "%s (0x%04x) at %s", gl_error_name(error), (unsigned)error, site);
                *refusal = why;
        }
        // Drain the rest: a later site must report its own error, not this one's backlog.
        while ((error = api.GetError()) != GL_NO_ERROR) {
        }
        return false;
}

bool GlesDevice9::Sample_Frame(GLuint target, std::string &text)
{
        GlesApi &api = Gl.Api();
        if (api.ReadPixels == NULL) {
                return false;
        }
        // The offscreen target is the logical frame; the default framebuffer is the drawable, which
        // need not be the same size (the direct path draws the frame across the whole drawable).
        // The blocks are placed in the pixels the target actually has.
        const int width = target != 0 ? (int)BackTargetWidth
                : (TargetWidth != 0 ? (int)TargetWidth : (int)FrameWidth);
        const int height = target != 0 ? (int)BackTargetHeight
                : (TargetHeight != 0 ? (int)TargetHeight : (int)FrameHeight);
        const int block = 32;
        if (width < block || height < block) {
                return false;
        }
        const int xs[3] = { 0, (width - block) / 2, width - block };
        const int ys[3] = { 0, (height - block) / 2, height - block };
        std::vector<unsigned char> pixels((size_t)block * (size_t)block * 4);
        unsigned nonBlack = 0;
        unsigned samples = 0;
        // The frame is the one about to be swapped, so the read names the same target the present
        // will: the offscreen frame when the surface has one, the default framebuffer otherwise.
        api.BindFramebuffer(GL_READ_FRAMEBUFFER, target);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        for (unsigned row = 0; row < 3; ++row) {
                for (unsigned column = 0; column < 3; ++column) {
                        api.ReadPixels(xs[column], ys[row], block, block, GL_RGBA, GL_UNSIGNED_BYTE, &pixels[0]);
                        nonBlack += Gles_Count_Non_Black(&pixels[0], (size_t)block * block, 8);
                        samples += (unsigned)(block * block);
                }
        }
        State.Invalidate_Framebuffer();
        char line[256];
        snprintf(line, sizeof(line), "sample: %u of %u pixels in 9 blocks of %dx%d are not black", nonBlack,
                samples, block, block);
        text = line;
        return true;
}

RenderResult GlesDevice9::Gpu_Draw(const DrawCall &call)
{
        // Times the whole GLES draw path so a slow frame can say whether the cost is here or in
        // the engine around it.  Two clock reads per draw.
        const double start = now_seconds();
        const RenderResult result = Gpu_Draw_Body(call);
        const double ms = (now_seconds() - start) * 1000.0;
        FrameDrawMs += ms;
        ++FrameDraws;
        if (ms > FrameWorstDrawMs) {
                FrameWorstDrawMs = ms;
                FrameWorstDrawFvf = (unsigned)call.Type | (call.Indexed ? 0x100u : 0u);
                FrameWorstDrawVerts = call.VertexCount;
                FrameWorstDrawPrims = (unsigned)call.PrimitiveCount;
        }
        return result;
}

RenderResult GlesDevice9::Gpu_Draw_Body(const DrawCall &call)
{
        if (!FrameReady) {
                return D3DERR_DEVICELOST;
        }
        if (call.PrimitiveCount == 0) {
                return D3D_OK;
        }
        GLenum primitiveMode = GL_TRIANGLES;
        if (!GlesPrimitiveOrder::GL_Mode(call.Type, primitiveMode)) {
                Refuse("the primitive type: no GLES primitive for this D3D9 type");
                return D3DERR_INVALIDCALL;
        }
        const unsigned reads = vertex_count(call.Type, call.PrimitiveCount);
        if (reads == 0) {
                Refuse("the primitive count: its vertex count overflows");
                return D3DERR_INVALIDCALL;
        }
        std::string refusal;
        GLsizei drawCount = 0;
        if (!GlesResources::Size_To_GLsizei(reads, drawCount, refusal)) {
                Refuse("the draw count: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }
        if (!Ensure_Context(refusal)) {
                Refuse("the context: " + refusal);
                return D3DERR_DEVICELOST;
        }
        // A draw is not a frame.  The surface is validated at the frame's first draw, and every
        // draw after it reuses that one answer; a resize or a surface event drops the cache and the
        // next frame's first draw reads it again.  The result is ignored, exactly as the
        // unconditional call's was: a surface with no size yet still reaches the draw and is
        // refused there for the draw's own reason.
        if (!FrameInProgress) {
                Ensure_Surface_Dimensions();
                FrameInProgress = true;
        }
        // The request is counted before anything can refuse it: a draw the engine asked for and a
        // draw the driver was given are different facts, and a refused draw is neither submitted nor
        // silent - its reason is named once.
        Milestones.Requested();
        // The guard is the point: a stage is named once per session, so the text that names it is only
        // built while it has not fired.  Building it on every draw cost a snprintf and two string
        // allocations per draw, on the hottest path in the renderer, to be thrown away.
        if (!Milestones.Has_Fired(GlesStage::DrawRequested)) {
                char details[256];
                const unsigned streamStride = call.UserVertices != NULL ? call.UserStride : StreamStrides[0];
                const unsigned streamOffset = call.UserVertices != NULL ? 0 : StreamOffsets[0];
                snprintf(details, sizeof(details),
                        "fvf=0x%x prim=%u count=%u viewport=%ux%u stride=%u offset=%u indexed=%u %s",
                        (unsigned)FVF, (unsigned)call.Type, call.PrimitiveCount, (unsigned)Viewport.Width,
                        (unsigned)Viewport.Height, streamStride, streamOffset, call.Indexed ? 1u : 0u,
                        Milestones.Counters().c_str());
                GlesMilestone requested;
                if (Milestones.Once(GlesStage::DrawRequested, Current_Frame(), details, &requested)) {
                        Milestone(requested);
                }
        }
        if (FrameCpuStart <= 0.0) {
                FrameCpuStart = now_seconds();
        }
        if (RenderStates[D3DRS_FILLMODE] == D3DFILL_WIREFRAME) {
                Refuse("the state: a wireframe fill mode (GLES has none)");
                return D3DERR_NOTAVAILABLE;
        }
        if (RenderStates[D3DRS_CLIPPLANEENABLE] != 0) {
                Refuse("the state: user clip planes");
                return D3DERR_NOTAVAILABLE;
        }
        if (!Validate_State(refusal)) {
                Refuse("the state: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }
        if (FVF == 0) {
                Refuse("the vertex format: a vertex declaration and no FVF");
                return D3DERR_NOTAVAILABLE;
        }

        int vertexEngine = ENGINE_SHADER_NONE, pixelEngine = ENGINE_SHADER_NONE;
        if (VertexShader != NULL && !Engine_Program_Of(VertexShader, "vertex", vertexEngine)) {
                Record_Shader_Failure(GLES_SHADER_ENGINE_UNSUPPORTED, GLES_SHADER_STAGE_VERTEX,
                        Engine_Name_Of(VertexShader), "a vertex shader with no GLES transcription");
                Refuse("the shader: a vertex shader with no GLES transcription");
                return D3DERR_NOTAVAILABLE;
        }
        if (PixelShader != NULL && !Engine_Program_Of(PixelShader, "pixel", pixelEngine)) {
                Record_Shader_Failure(GLES_SHADER_ENGINE_UNSUPPORTED, GLES_SHADER_STAGE_PIXEL,
                        Engine_Name_Of(PixelShader), "a pixel shader with no GLES transcription");
                Refuse("the shader: a pixel shader with no GLES transcription");
                return D3DERR_NOTAVAILABLE;
        }
        if (vertexEngine != ENGINE_SHADER_NONE && pixelEngine != ENGINE_SHADER_NONE) {
                Record_Shader_Failure(GLES_SHADER_ENGINE_UNSUPPORTED, GLES_SHADER_STAGE_BOTH,
                        Engine_Name_Of(VertexShader) + "|" + Engine_Name_Of(PixelShader),
                        "an engine vertex program with an engine pixel program");
                Refuse("the shader: an engine vertex program with an engine pixel program");
                return D3DERR_NOTAVAILABLE;
        }
        // D3D9 ignores D3DRS_SHADEMODE while a vertex shader is active.  Only the fixed-function
        // rasterizer has to reject PHONG: it has no such interpolation and must not approximate it.
        if (vertexEngine == ENGINE_SHADER_NONE
                && RenderStates[D3DRS_SHADEMODE] != D3DSHADE_FLAT
                && RenderStates[D3DRS_SHADEMODE] != D3DSHADE_GOURAUD) {
                Refuse("the state: a shading mode other than flat or Gouraud "
                        "(D3DSHADE_PHONG is not fixed-function)");
                return D3DERR_NOTAVAILABLE;
        }

        GlesShaders::Layout layout;
        if (!GlesShaders::Vertex_Layout(FVF, layout, refusal)) {
                Refuse("the vertex format: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }

        CombinerDescription combiner;
        // Zeroed rather than left to the stack: an engine vertex program's text does not depend on the
        // description, and the program cache keys an engine half by its program id alone, but a
        // description nobody built must still be a description of nothing rather than of whatever the
        // previous frame left on the stack.
        VertexPipelineDescription vertex = {};
        Build_Combiner_Description(combiner);
        if (vertexEngine == ENGINE_SHADER_NONE && !Build_Vertex_Description(vertex, &refusal)) {
                Refuse("the vertex pipeline: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }
        // D3DSHADE_FLAT only changes the colour varyings (GlesProgramText marks vDiffuse/vSpecular
        // flat), and honouring it costs a CPU index rewrite plus a fresh index store per draw and
        // keeps the draw off the stream ring.  The volumetric shadow passes set FLAT for every
        // shadow-volume draw (W3DVolumetricShadow: D3DFVF_XYZ, lighting off, colour writes 0), which
        // in a late match is hundreds of draws a frame.  When the shading mode provably cannot change
        // a written pixel, the draw is Gouraud: same depth, same stencil, same colour.
        bool flatElided = false;
        if (vertexEngine == ENGINE_SHADER_NONE && RenderStates[D3DRS_SHADEMODE] == D3DSHADE_FLAT
                && Flat_Shading_Unobservable()) {
                vertex.FlatShading = false;
                combiner.FlatShading = false;
                flatElided = true;
                ++FlatElidedDraws;
        }
        if (vertexEngine == ENGINE_SHADER_NONE) {
                combiner.ShadowReceiving = false;
        } else {
                // D3D9 ignores D3DRS_SHADEMODE while a vertex shader is active.  Carrying the flat
                // qualifier into a fixed-function pixel shader here would also fail to link against
                // the engine vertex program's smooth outputs.
                combiner.FlatShading = false;
        }
        SdlVertexConstants vertexConstants;
        SdlPixelConstants pixelConstants;
        const bool engineVertex = vertexEngine != ENGINE_SHADER_NONE;
        const bool enginePixel = pixelEngine != ENGINE_SHADER_NONE;

        const double programStart = now_seconds();
        const GlesProgram &program = Shaders->Program(engineVertex ? vertexEngine : -1, vertex,
                enginePixel ? pixelEngine : -1, combiner);
        FrameProgramMs += (now_seconds() - programStart) * 1000.0;
        if (program.Program == 0) {
                GlesShaderStatus status = Gles_Shader_Status(program.RefusalPhase, engineVertex, enginePixel);
                if (!Gles_Shader_Status_Is_Failure(status)) {
                        // A program with no GL id is a refusal whatever its phase says; never let it
                        // read as the normal Fixed Function path.
                        status = GLES_SHADER_DRAW_REJECTED_SHADER_FAILURE;
                }
                const GlesShaderStage stage = program.RefusalStage != GLES_SHADER_STAGE_NONE
                        ? program.RefusalStage
                        : (engineVertex && enginePixel ? GLES_SHADER_STAGE_BOTH
                                : engineVertex ? GLES_SHADER_STAGE_VERTEX
                                : enginePixel ? GLES_SHADER_STAGE_PIXEL : GLES_SHADER_STAGE_NONE);
                Record_Shader_Failure(status, stage,
                        Gles_Shader_Program_Id(program.EngineVertexName, program.EnginePixelName, program.Key),
                        program.Refusal);
                // A failed engine program is not an unbound one.  Replacing it with the
                // fixed-function program is allowed only with a proof that the two are equivalent for
                // this draw; no engine program has one, so the gate refuses and the draw is not drawn.
                std::string reason = std::string("the shader: ") + Gles_Shader_Status_Name(status);
                if ((engineVertex || enginePixel)
                        && Gles_Shader_Fallback_Decision(true, false) == GLES_SHADER_FALLBACK_REFUSED) {
                        reason += " (no proven fixed-function equivalent)";
                }
                Refuse(reason);
                return D3DERR_NOTAVAILABLE;
        }
        // The linked program says which blocks it actually reads.  An engine vertex program reads
        // its own constant bank, not SdlVertexConstants; a program with no pixel block reads no
        // pixel constants.  Building a block that Bind_Constants cannot upload is per-draw matrix,
        // light and fog work thrown away.
        const bool buildVertexConstants = !engineVertex
                && program.VertexBlock >= 0 && program.VertexBlockBytes > 0;
        const bool buildPixelConstants = program.PixelBlock >= 0 && program.PixelBlockBytes > 0;
        if (buildVertexConstants || buildPixelConstants) {
                // The terrain's tiles share a transform, a material, lights, fog and a viewport.
                // The serial says whether any setter that feeds Build_Constants ran since the last
                // build; when none did, the matrices and light packing are already in the memo.
                const unsigned serial = Constants_Serial();
                const bool buildVertex = buildVertexConstants && ConstantMemo.Needs_Vertex(serial);
                const bool buildPixel = buildPixelConstants && ConstantMemo.Needs_Pixel(serial);
                if (buildVertex || buildPixel) {
                        Build_Constants(CachedVertexConstants, CachedPixelConstants, false,
                                buildVertex, buildPixel);
                        ConstantMemo.Built(buildVertex, buildPixel, serial);
                        ++FrameWork.UniformBuilds;
                } else {
                        ++FrameWork.ConstantBuildSkips;
                }
                if (buildVertexConstants) {
                        vertexConstants = CachedVertexConstants;
                }
                if (buildPixelConstants) {
                        pixelConstants = CachedPixelConstants;
                }
        } else {
                ++FrameWork.UniformBuildSkips;
        }

        // D3D9 flat shading provokes the first vertex; GLES provokes the last.  Rewrite the
        // primitive order below for a flat draw, and tell Apply_State that triangles are reversed so
        // the cull faces stay the ones D3D9 would have kept.  Lines and points need no cull flip.
        const bool flatShading = vertexEngine == ENGINE_SHADER_NONE && !flatElided
                && RenderStates[D3DRS_SHADEMODE] == D3DSHADE_FLAT;
        ReversedPrimitiveOrder = flatShading && GlesPrimitiveOrder::Draw_Mode(call.Type) == 2;

        if (!Bind_Target(refusal)) {
                Refuse("the render target: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }

        GlesApi &api = Gl.Api();
        const bool newProgram = program.Program != SamplerProgram;
        State.UseProgram(program.Program);
        if (newProgram) {
                // Sampler uniforms are per program: a run of draws with the same program sets each
                // unit once, where it used to be one glUniform1i per stage per draw.
                for (unsigned stage = 0; stage < GlesProgram::MAXIMUM_SAMPLERS; ++stage) {
                        if (program.SamplerLocation[stage] >= 0) {
                                api.Uniform1i(program.SamplerLocation[stage], (GLint)stage);
                        }
                }
                SamplerProgram = program.Program;
        }
        const double constantStart = now_seconds();
        Apply_State();
        // One check per bind stage, so a refusal names the stage that raised the error rather than
        // the three that ran before it.  Each check stops paying for itself after the first frames
        // (see Check_Gpu_Error), so a release frame costs nothing here.
        std::string gpuRefusal;
        if (!Check_Gpu_Error("draw-state", &gpuRefusal)) {
                Refuse("the GL state bind: " + gpuRefusal);
                return D3DERR_NOTAVAILABLE;
        }
        if (!Bind_Constants(program, engineVertex, enginePixel, vertexConstants, pixelConstants, refusal)) {
                Refuse("the constants: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }
        if (!Check_Gpu_Error("draw-constants", &gpuRefusal)) {
                Refuse("the GL constant bind: " + gpuRefusal);
                return D3DERR_NOTAVAILABLE;
        }
        const double textureStart = now_seconds();
        FrameConstantMs += (textureStart - constantStart) * 1000.0;
        const bool texturesBound = Bind_Textures(program, refusal);
        FrameTextureMs += (now_seconds() - textureStart) * 1000.0;
        if (!texturesBound) {
                Refuse("the texture: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }
        if (!Check_Gpu_Error("draw-textures", &gpuRefusal)) {
                Refuse("the GL texture bind: " + gpuRefusal);
                return D3DERR_NOTAVAILABLE;
        }

        // Vertex attributes: the geometry is described once and re-described only when the buffer,
        // the layout, the stride or the base offset changes.
        // One bit per location the layout uses, computed with the layout: the per-draw question is
        // "which of the eight locations does this layout not use", and walking the attributes to
        // answer it made it eight times the layout's size, every draw.
        for (GLuint location = 0; location < (GLuint)GlesState::ATTRIBUTE_SLOTS; ++location) {
                if ((layout.UsedLocations & (1u << location)) == 0) {
                        State.EnableVertexAttribute(location, false);
                }
        }

        const double vertexStart = now_seconds();
        // The persistent stream ring (see GlesStreamRing).  Flat-shaded draws rewrite their
        // index order and keep the older paths.
        const bool ringOn = !flatShading && Make_Stream_Rings();
        bool vertexFromRing = false;
        bool vertexDeferred = false;
        unsigned ringMinVertex = 0;
        unsigned drawStartVertex = call.StartVertex;
        bool indexFromRing = false;
        size_t ringIndexOffset = 0;
        GLuint vertexBuffer = 0;
        PosixVertexBuffer9 *vertexStream = NULL;
        unsigned baseOffset = 0;
        unsigned stride = call.UserVertices != NULL ? call.UserStride : StreamStrides[0];
        if (stride == 0) {
                Refuse("the vertex stream: no stride");
                return D3DERR_NOTAVAILABLE;
        }
        if (stride < layout.Stride) {
                char why[160];
                snprintf(why, sizeof(why),
                        "the vertex stream: its stride %u is smaller than the FVF layout's %u",
                        stride, layout.Stride);
                Refuse(why);
                return D3DERR_NOTAVAILABLE;
        }
        if (call.Indexed && call.UserVertices != NULL) {
                Refuse("the vertex stream: an indexed draw with user vertices");
                return D3DERR_NOTAVAILABLE;
        }
        if (call.UserVertices != NULL) {
                size_t bytes = 0;
                // The user pointer holds the vertices the primitive actually reads, not three per
                // primitive: a line list reads two and a point list one, and uploading three would
                // read past the engine's array.
                if (!GlesResources::Size_Multiply(reads, stride, bytes, refusal)) {
                        Refuse("the streaming vertex upload: " + refusal);
                        return D3DERR_NOTAVAILABLE;
                }
                GLsizeiptr uploadBytes = 0;
                if (!GlesResources::Size_To_GLsizeiptr(bytes, uploadBytes, refusal)) {
                        Refuse("the streaming vertex upload: " + refusal);
                        return D3DERR_NOTAVAILABLE;
                }
                size_t ringOffset = 0;
                if (ringOn && Stream_Write(VertexRing, call.UserVertices, bytes, 16, ringOffset)) {
                        vertexFromRing = true;
                        vertexBuffer = VertexRing.Buffer;
                        baseOffset = (unsigned)ringOffset;
                        FrameWork.BufferUploads += 1;
                        FrameWork.BufferBytes += (unsigned)bytes;
                } else {
                if (UpVertexBuffer == 0) {
                        GlesResources::Drain_Gpu_Errors(api, "streaming vertex buffer creation");
                        api.GenBuffers(1, &UpVertexBuffer);
                        if (UpVertexBuffer == 0) {
                                Refuse("a streaming vertex buffer the driver did not make");
                                return D3DERR_NOTAVAILABLE;
                        }
                }
                State.BindBuffer(GL_ARRAY_BUFFER, UpVertexBuffer);
                GlesResources::Drain_Gpu_Errors(api, "streaming vertex upload");
                const bool whole = bytes > UpVertexCapacity || UpReferenced;
                if (whole) {
                        api.BufferData(GL_ARRAY_BUFFER, uploadBytes, call.UserVertices, GL_STREAM_DRAW);
                } else {
                        api.BufferSubData(GL_ARRAY_BUFFER, 0, uploadBytes, call.UserVertices);
                }
                if (GlesResources::Upload_Error(api, "streaming vertex upload", refusal)) {
                        const GLuint failed = UpVertexBuffer;
                        if (GlesResources::Upload_Log_Enabled()) {
                                fprintf(stderr, "GlesDevice9: streaming vertex upload failed: buffer=%u "
                                        "bytes=%zu capacity=%zu referenced=%d: %s\n", failed, bytes,
                                        UpVertexCapacity, UpReferenced ? 1 : 0, refusal.c_str());
                        }
                        if (failed != 0) {
                                api.DeleteBuffers(1, &failed);
                                State.ForgetBuffer(failed);
                        }
                        UpVertexBuffer = 0;
                        UpVertexCapacity = 0;
                        UpReferenced = false;
                        Refuse("the streaming vertex upload: " + refusal);
                        return D3DERR_NOTAVAILABLE;
                }
                if (whole) {
                        UpVertexCapacity = bytes;
                }
                UpReferenced = false;
                FrameWork.BufferUploads += 1;
                FrameWork.BufferBytes += (unsigned)bytes;
                vertexBuffer = UpVertexBuffer;
                }
        } else {
                PosixVertexBuffer9 *buffer = static_cast<PosixVertexBuffer9 *>(Streams[0]);
                if (buffer == NULL) {
                        Refuse("a draw with no stream 0");
                        return D3DERR_NOTAVAILABLE;
                }
                baseOffset = StreamOffsets[0];
                vertexStream = buffer;
                GlesResources::BufferRange range;
                if (!call.Indexed) {
                        if (!Resources->Buffer_Vertex_Range(buffer->storage().length(), baseOffset, stride,
                                        call.StartVertex, reads, range, refusal)) {
                                Refuse("the vertex buffer: " + refusal);
                                return D3DERR_NOTAVAILABLE;
                        }
                }
                const bool dynamicVertices = (buffer->usage() & D3DUSAGE_DYNAMIC) != 0;
                size_t ringOffset = 0;
                if (ringOn && dynamicVertices && !call.Indexed && range.End > range.Begin
                        && Stream_Write(VertexRing, buffer->storage().bytes() + range.Begin,
                                range.End - range.Begin, 16, ringOffset)) {
                        // Only the vertices this draw reads, copied as they are now: ring vertex 0 is
                        // the draw's first vertex.
                        vertexFromRing = true;
                        vertexBuffer = VertexRing.Buffer;
                        baseOffset = (unsigned)ringOffset;
                        drawStartVertex = 0;
                } else if (ringOn && dynamicVertices && call.Indexed && api.DrawElementsBaseVertex != NULL) {
                        // The vertices an indexed draw reads are known after the index scan.
                        vertexDeferred = true;
                } else {
                        vertexBuffer = Resolve_Vertex_Buffer(buffer);
                        if (vertexBuffer == 0) {
                                Refuse("the vertex buffer upload was refused");
                                return D3DERR_NOTAVAILABLE;
                        }
                }
        }
        FrameVertexMs += (now_seconds() - vertexStart) * 1000.0;
        const double indexStart = now_seconds();

        std::vector<unsigned> flatSource;
        std::vector<unsigned> flatOrder;
        std::vector<unsigned> baseVertexOrder;
        bool baseVertexFallback = false;
        unsigned indexedMinVertex = 0;
        unsigned indexedMaxVertex = 0;
        unsigned indexedIndexSize = 0;
        unsigned indexedBufferLength = 0;
        unsigned indexedVertexBufferLength = vertexStream != NULL ? vertexStream->storage().length() : 0;
        const auto refuse_indexed = [&](const char *why) {
                char details[768];
                snprintf(details, sizeof(details),
                        "draw refused (indexed=%d): type=%u primitives=%u indices=%u formatSize=%u startIndex=%u "
                        "base=%d minHint=%u countHint=%u indexBytes=%u vertexBytes=%u stride=%u "
                        "scanMin=%u scanMax=%u reason=%s",
                        call.Indexed ? 1 : 0, (unsigned)call.Type, call.PrimitiveCount, reads, indexedIndexSize, call.StartIndex,
                        call.BaseVertex, call.MinVertex, call.VertexCount, indexedBufferLength,
                        indexedVertexBufferLength, stride, indexedMinVertex, indexedMaxVertex,
                        why != NULL ? why : "unknown");
                Refuse(details);
        };
        if (call.Indexed) {
                PosixIndexBuffer9 *indices = static_cast<PosixIndexBuffer9 *>(Indices);
                if (indices == NULL) {
                        refuse_indexed("an indexed draw with no index buffer");
                        return D3DERR_NOTAVAILABLE;
                }
                D3DINDEXBUFFER_DESC desc;
                if (indices->GetDesc(&desc) != D3D_OK) {
                        refuse_indexed("an index buffer with no description");
                        return D3DERR_NOTAVAILABLE;
                }
                if (desc.Format != D3DFMT_INDEX16 && desc.Format != D3DFMT_INDEX32) {
                        refuse_indexed("an unsupported index format");
                        return D3DERR_NOTAVAILABLE;
                }
                const unsigned indexSize = desc.Format == D3DFMT_INDEX32 ? 4 : 2;
                indexedIndexSize = indexSize;
                indexedBufferLength = indices->storage().length();
                GlesResources::BufferRange indexRange;
                if (!Resources->Buffer_Index_Range(indexedBufferLength, indexSize, call.StartIndex,
                                reads, indexRange, refusal)) {
                        refuse_indexed(refusal.c_str());
                        return D3DERR_NOTAVAILABLE;
                }

                baseVertexFallback = call.BaseVertex != 0 && api.DrawElementsBaseVertex == NULL;
                std::vector<unsigned> *rewritten = !flatShading && baseVertexFallback ? &baseVertexOrder : NULL;
                if (!Scan_Indexed_Draw(indices, indexSize, reads, call.StartIndex, call.BaseVertex, rewritten,
                                indexedMinVertex, indexedMaxVertex, refusal)) {
                        refuse_indexed(refusal.c_str());
                        return D3DERR_NOTAVAILABLE;
                }
                if (vertexStream == NULL) {
                        refuse_indexed("an indexed draw with no vertex stream");
                        return D3DERR_NOTAVAILABLE;
                }
                indexedVertexBufferLength = vertexStream->storage().length();
                const uint64_t vertexSpan = (uint64_t)indexedMaxVertex - indexedMinVertex + 1u;
                if (vertexSpan == 0 || vertexSpan > 0xFFFFFFFFu) {
                        refuse_indexed("an index range that cannot name a vertex count");
                        return D3DERR_NOTAVAILABLE;
                }
                GlesResources::BufferRange vertexRange;
                if (!Resources->Buffer_Vertex_Range(indexedVertexBufferLength, baseOffset, stride,
                                indexedMinVertex, (unsigned)vertexSpan, vertexRange, refusal)) {
                        refuse_indexed(refusal.c_str());
                        return D3DERR_NOTAVAILABLE;
                }
                if (vertexDeferred) {
                        const double deferredStart = now_seconds();
                        size_t ringOffset = 0;
                        if (!baseVertexFallback && vertexRange.End > vertexRange.Begin
                                && Stream_Write(VertexRing, vertexStream->storage().bytes() + vertexRange.Begin,
                                        vertexRange.End - vertexRange.Begin, 16, ringOffset)) {
                                // Ring vertex 0 is stream vertex indexedMinVertex; the draw's base
                                // vertex is shifted by that much.
                                vertexFromRing = true;
                                vertexBuffer = VertexRing.Buffer;
                                baseOffset = (unsigned)ringOffset;
                                ringMinVertex = indexedMinVertex;
                        } else {
                                vertexBuffer = Resolve_Vertex_Buffer(vertexStream);
                                if (vertexBuffer == 0) {
                                        refuse_indexed("the vertex buffer upload was refused");
                                        return D3DERR_NOTAVAILABLE;
                                }
                        }
                        vertexDeferred = false;
                        const double deferredMs = (now_seconds() - deferredStart) * 1000.0;
                        FrameVertexMs += deferredMs;
                        FrameIndexMs -= deferredMs;
                }

                if (flatShading) {
                        // Read the indices the draw asks for, then rewrite their primitive order.  The
                        // original index buffer is not uploaded: the rewritten list is the only one
                        // the GPU reads for this draw.
                        const uint8_t *bytes = indices->storage().bytes();
                        if (bytes == NULL || reads == 0) {
                                refuse_indexed("an index buffer with no bytes for a flat-shaded draw");
                                return D3DERR_NOTAVAILABLE;
                        }
                        try {
                                flatSource.resize(reads);
                        } catch (const std::exception &) {
                                refuse_indexed("a flat-shaded source list that cannot be allocated");
                                return D3DERR_NOTAVAILABLE;
                        }
                        for (unsigned k = 0; k < reads; ++k) {
                                flatSource[k] = GlesIndexedDraw::Read_Index(bytes,
                                        indexRange.Begin + (size_t)k * indexSize, indexSize);
                        }
                } else if (!baseVertexFallback && ringOn && (indices->usage() & D3DUSAGE_DYNAMIC) != 0
                        && indexRange.End > indexRange.Begin
                        && Stream_Write(IndexRing, indices->storage().bytes() + indexRange.Begin,
                                indexRange.End - indexRange.Begin, 4, ringIndexOffset)) {
                        // Only the indices this draw reads; the draw's offset becomes the ring's.
                        indexFromRing = true;
                        State.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, IndexRing.Buffer);
                } else if (!baseVertexFallback) {
                        const GLenum indexUsage = (indices->usage() & D3DUSAGE_DYNAMIC) != 0
                                ? GL_STREAM_DRAW : GL_STATIC_DRAW;
                        const GLuint indexBuffer = Resources->Buffer(indices->storage(), GL_ELEMENT_ARRAY_BUFFER,
                                                        Gles_Owner(dynamic_cast<const void *>(indices), indices->lifetime()),
                                                        indexUsage);
                        if (indexBuffer == 0) {
                                refuse_indexed("the index buffer upload was refused");
                                return D3DERR_NOTAVAILABLE;
                        }
                        State.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
                }
                if (baseVertexFallback && !flatShading && baseVertexOrder.size() != reads) {
                        refuse_indexed("the BaseVertex fallback list has the wrong index count");
                        return D3DERR_NOTAVAILABLE;
                }
        }

        if (vertexDeferred) {
                // Not resolved by the indexed block (it cannot happen for a non-indexed draw).
                vertexBuffer = Resolve_Vertex_Buffer(vertexStream);
                if (vertexBuffer == 0) {
                        Refuse("the vertex buffer upload was refused");
                        return D3DERR_NOTAVAILABLE;
                }
        }
        FrameIndexMs += (now_seconds() - indexStart) * 1000.0;
        if (vertexFromRing || indexFromRing) {
                ++FrameRingDraws;
        }
        for (unsigned i = 0; i < layout.Count; ++i) {
                const GlesShaders::Attribute &attribute = layout.Attributes[i];
                State.EnableVertexAttribute(attribute.Location, true);
                State.VertexAttribPointer(attribute.Location, attribute.Components, attribute.Type,
                        attribute.Normalised != 0, (GLsizei)stride, baseOffset + attribute.Offset, vertexBuffer);
        }
        const double callStart = now_seconds();
        if (flatShading) {
                if (!GlesPrimitiveOrder::Rewrite(call.Type, call.PrimitiveCount, call.StartVertex,
                                call.Indexed ? (flatSource.empty() ? NULL : &flatSource[0]) : NULL, flatOrder, refusal)) {
                        refuse_indexed(("the flat-shaded primitive order: " + refusal).c_str());
                        return D3DERR_NOTAVAILABLE;
                }
                if (flatOrder.empty()) {
                        refuse_indexed("a flat-shaded draw with no indices");
                        return D3DERR_NOTAVAILABLE;
                }
                GLsizei flatCount = 0;
                const int flatMode = GlesPrimitiveOrder::Draw_Mode(call.Type);
                const GLenum drawMode = flatMode == 0 ? GL_POINTS : flatMode == 1 ? GL_LINES : GL_TRIANGLES;
                if (baseVertexFallback) {
                        std::vector<unsigned> fallback;
                        if (!GlesIndexedDraw::Add_Base_Vertex(flatOrder, call.BaseVertex, fallback, refusal)) {
                                refuse_indexed(("the flat-shaded BaseVertex fallback: " + refusal).c_str());
                                return D3DERR_NOTAVAILABLE;
                        }
                        size_t listOffset = 0;
                        if (!Upload_Index_List(RewrittenIndexBuffer, fallback, "base-vertex flat index upload",
                                        flatCount, refusal, &listOffset)) {
                                refuse_indexed(("the flat-shaded BaseVertex index upload: " + refusal).c_str());
                                return D3DERR_NOTAVAILABLE;
                        }
                        api.DrawElements(drawMode, flatCount, GL_UNSIGNED_INT, (const void *)(uintptr_t)listOffset);
                } else {
                        size_t listOffset = 0;
                        if (!Upload_Index_List(FlatIndexBuffer, flatOrder, "flat index upload", flatCount, refusal,
                                        &listOffset)) {
                                refuse_indexed(("the flat-shaded index upload: " + refusal).c_str());
                                return D3DERR_NOTAVAILABLE;
                        }
                        const void *listPointer = (const void *)(uintptr_t)listOffset;
                        if (call.BaseVertex != 0) {
                                if (api.DrawElementsBaseVertex == NULL) {
                                        Refuse("an indexed draw with a base vertex on a driver without ES 3.2");
                                        return D3DERR_NOTAVAILABLE;
                                }
                                api.DrawElementsBaseVertex(drawMode, flatCount, GL_UNSIGNED_INT, listPointer,
                                        call.BaseVertex);
                        } else {
                                api.DrawElements(drawMode, flatCount, GL_UNSIGNED_INT, listPointer);
                        }
                }
        } else if (call.Indexed) {
                const GLenum mode = primitiveMode;
                if (baseVertexFallback) {
                        GLsizei fallbackCount = 0;
                        if (baseVertexOrder.size() != reads) {
                                refuse_indexed("the BaseVertex fallback list has the wrong index count");
                                return D3DERR_NOTAVAILABLE;
                        }
                        size_t listOffset = 0;
                        if (!Upload_Index_List(RewrittenIndexBuffer, baseVertexOrder, "base-vertex index upload",
                                        fallbackCount, refusal, &listOffset)) {
                                refuse_indexed(("the BaseVertex index upload: " + refusal).c_str());
                                return D3DERR_NOTAVAILABLE;
                        }
                        if (fallbackCount != drawCount) {
                                refuse_indexed("the BaseVertex fallback count does not match the draw count");
                                return D3DERR_NOTAVAILABLE;
                        }
                        // The base is already in the fallback indices; glDrawElements must not see it again.
                        api.DrawElements(mode, fallbackCount, GL_UNSIGNED_INT, (const void *)(uintptr_t)listOffset);
                } else {
                        PosixIndexBuffer9 *indices = static_cast<PosixIndexBuffer9 *>(Indices);
                        const unsigned indexSize = indices->format() == D3DFMT_INDEX32 ? 4 : 2;
                        const GLenum type = indexSize == 4 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
                        size_t offsetBytes = 0;
                        if (indexFromRing) {
                                offsetBytes = ringIndexOffset;
                        } else if (!GlesResources::Size_Multiply(call.StartIndex, indexSize, offsetBytes, refusal)) {
                                refuse_indexed(("the index offset: " + refusal).c_str());
                                return D3DERR_NOTAVAILABLE;
                        }
                        const void *offset = (const void *)(uintptr_t)offsetBytes;
                        // Vertices copied to the ring start at the draw's lowest vertex, so the
                        // base moves by that much (only with glDrawElementsBaseVertex present).
                        const GLint ringBase = (GLint)((int64_t)call.BaseVertex - (int64_t)ringMinVertex);
                        if (vertexFromRing && ringBase != 0 && api.DrawElementsBaseVertex != NULL) {
                                api.DrawElementsBaseVertex(mode, drawCount, type, offset, ringBase);
                        } else if (vertexFromRing && ringBase == 0) {
                                api.DrawElements(mode, drawCount, type, offset);
                        } else if (call.BaseVertex != 0) {
                                if (api.DrawElementsBaseVertex == NULL) {
                                        Refuse("an indexed draw with a base vertex on a driver without ES 3.2");
                                        return D3DERR_NOTAVAILABLE;
                                }
                                api.DrawElementsBaseVertex(mode, drawCount, type, offset, call.BaseVertex);
                        } else {
                                api.DrawElements(mode, drawCount, type, offset);
                        }
                }
        } else {
                GLsizei startVertex = 0;
                if (!GlesResources::Size_To_GLsizei(drawStartVertex, startVertex, refusal)) {
                        Refuse("the start vertex: " + refusal);
                        return D3DERR_NOTAVAILABLE;
                }
                api.DrawArrays(primitiveMode, (GLint)startVertex, drawCount);
        }
        FrameCallMs += (now_seconds() - callStart) * 1000.0;
        if (!Check_Gpu_Error(flatShading ? "draw-flat" : (call.Indexed ? "draw-indexed" : "draw-arrays"),
                        &gpuRefusal)) {
                Refuse("the GL submission: " + gpuRefusal);
                return D3DERR_NOTAVAILABLE;
        }

        // These stores are being read by a submitted draw now; a change to any of them must not be
        // written into the store they were recorded against.
        if (program.VertexBlock >= 0 && program.VertexBlockBytes > 0) {
                VertexReferenced = true;
        }
        if (program.PixelBlock >= 0 && program.PixelBlockBytes > 0) {
                PixelReferenced = true;
        }
        if (call.UserVertices != NULL) {
                UpReferenced = true;
        } else {
                PosixVertexBuffer9 *stream = static_cast<PosixVertexBuffer9 *>(Streams[0]);
                if (stream != NULL) {
                        Resources->Mark_Referenced(stream->storage());
                }
        }
        if (call.Indexed && Indices != NULL) {
                PosixIndexBuffer9 *indexBuffer = static_cast<PosixIndexBuffer9 *>(Indices);
                Resources->Mark_Referenced(indexBuffer->storage());
        }
        ++Draws;
        ++DrawsRecorded;
        ++FrameWork.Draws;
        // Draw-category counters for the session summary.  The former per-terrain forensic
        // tracing (tile windows, pass bounds, per-tile readbacks and anomaly reports) was removed:
        // it ran a branch on every terrain draw and, while enabled, resolved stages 0-3 through
        // Resources->Texture inside the draw, which could upload and rebind textures there.
        // The terrain FVFs are the ones HeightMap uses (with and without normals).
        const bool terrainFvf = FVF == (D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2)
                || FVF == (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2);
        const bool uiFvf = (FVF & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;
        if (SunActive) {
                ++ShadowDraws;
        } else if (terrainFvf) {
                ++TerrainDraws;
        } else {
                // The key is searched only for what is left: terrain and shadows are already
                // classified, and three substring scans ran on the renderer's hottest path.
                const bool waterKey = program.Key.find("water") != std::string::npos
                        || program.Key.find("river") != std::string::npos
                        || program.Key.find("ocean") != std::string::npos;
                if (waterKey) {
                        ++WaterDraws;
                } else if (uiFvf) {
                        ++UiDraws;
                } else {
                        ++ModelDraws;
                }
        }
        
        Milestones.Submitted();
        if (!Milestones.Has_Fired(GlesStage::DrawSubmitted)) {
                GlesMilestone submitted;
                std::string details = "program=";
                // The program's own key is its identity: two draws with the same key took the same
                // pipeline, and a first draw on the wrong one is readable from this line.
                details += program.Key.size() > 120 ? program.Key.substr(0, 120) + "..." : program.Key;
                char identity[256];
                snprintf(identity, sizeof(identity),
                        " program_id=%u fvf=0x%x stride=%u base=%u prim=%u count=%u indexed=%u start=%u base_vertex=%d",
                        (unsigned)program.Program, (unsigned)FVF, stride, baseOffset, (unsigned)call.Type,
                        call.PrimitiveCount, call.Indexed ? 1u : 0u,
                        call.Indexed ? (unsigned)call.StartIndex : (unsigned)call.StartVertex, (int)call.BaseVertex);
                details += identity;
                details += " ";
                details += Milestones.Counters();
                if (Milestones.Once(GlesStage::DrawSubmitted, Current_Frame(), details, &submitted)) {
                        Milestone(submitted);
                }
        }
        if (call.Indexed) {
                ++FrameWork.IndexedDraws;
        }
        {
                RenderFowDiagnostics &fow = Render_Fow_Diagnostics();
                if (fow.Active) {
                        ++fow.Submitted;
                        if (!fow.DrawLogged) {
                                fow.DrawLogged = true;
                                fow.UploadsAtDraw = Resources != NULL ? Resources->Textures_Uploaded() : 0;
                                fow.Program = (unsigned)program.Program;
                                fow.TextureBound = Textures[0] != NULL;
                                fow.ZFunc = RenderStates[D3DRS_ZFUNC];
                                fow.AlphaBlend = RenderStates[D3DRS_ALPHABLENDENABLE];
                                fow.SrcBlend = RenderStates[D3DRS_SRCBLEND];
                                fow.DestBlend = RenderStates[D3DRS_DESTBLEND];
                                fprintf(stderr, "[GX-FOW] GLES shroud draw submitted program=%u texture_bound=%d "
                                        "zfunc=%u blend=%u src=%u dst=%u uploads=%u requested=%u submitted=%u refused=%u\n",
                                        fow.Program, fow.TextureBound ? 1 : 0, fow.ZFunc, fow.AlphaBlend,
                                        fow.SrcBlend, fow.DestBlend, fow.UploadsAtDraw, fow.Requested,
                                        fow.Submitted, fow.Refused);
                        }
                }
        }
        return D3D_OK;
}

RenderResult GlesDevice9::BeginScene()
{
        return PosixDevice9::BeginScene();
}

RenderResult GlesDevice9::EndScene()
{
        return PosixDevice9::EndScene();
}

RenderResult GlesDevice9::Clear(RenderUInt32 count, const D3DRECT *rects, RenderUInt32 flags, D3DCOLOR color, float z,
        RenderUInt32 stencil)
{
        if (!FrameReady) {
                return D3DERR_DEVICELOST;
        }
        if ((count != 0 && rects == NULL) || (count == 0 && rects != NULL)) {
                return D3DERR_INVALIDCALL;
        }
        if ((flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) != 0 && DepthStencil == NULL) {
                return D3DERR_INVALIDCALL;
        }
        std::string refusal;
        if (!Ensure_Context(refusal)) {
                Refuse("the context: " + refusal);
                return D3DERR_DEVICELOST;
        }
        // A clear is normally the first call of a frame, and it binds a target before it runs, so
        // it validates the surface exactly as the frame's first draw would.
        if (!FrameInProgress) {
                Ensure_Surface_Dimensions();
                FrameInProgress = true;
        }
        if (!Bind_Target(refusal)) {
                ++Refusals[refusal];
                return D3DERR_DEVICELOST;
        }
        if (FrameCpuStart <= 0.0) {
                FrameCpuStart = now_seconds();
        }
        GLbitfield bits = 0;
        if (flags & D3DCLEAR_TARGET) bits |= GL_COLOR_BUFFER_BIT;
        if (flags & D3DCLEAR_ZBUFFER) bits |= GL_DEPTH_BUFFER_BIT;
        if (flags & D3DCLEAR_STENCIL) bits |= GL_STENCIL_BUFFER_BIT;
        if (bits == 0) {
                return D3D_OK;
        }
        // D3D9's Clear ignores the colour, depth and stencil write masks.  GLES's glClear honours
        // them, so force them open for the clear and restore the D3D state afterwards.
        const RenderUInt32 colourWrite = RenderStates[D3DRS_COLORWRITEENABLE];
        const bool depthWrite = RenderStates[D3DRS_ZWRITEENABLE] != 0;
        const RenderUInt32 stencilWrite = RenderStates[D3DRS_STENCILWRITEMASK] & 0xFF;
        State.ColorMask(true, true, true, true);
        State.DepthMask(true);
        State.StencilWriteMask(0xFF);
        GlesApi &api = Gl.Api();

        // D3D9 clears the viewport, not the whole target, and clips each rectangle to the
        // viewport.  The scissor test also affects Clear, so the clear region is the intersection
        // of the requested rectangle, the viewport and the enabled scissor.  Clearing only the
        // scissor (or the whole target) leaves stale pixels outside the viewport and paints over
        // pixels D3D9 would leave alone.
        auto clamp_rect = [&](long x1, long y1, long x2, long y2) -> GlesRect {
                const long left = std::max<long>(0, x1);
                const long top = std::max<long>(0, y1);
                const long right = std::min<long>((long)FrameWidth, x2);
                const long bottom = std::min<long>((long)FrameHeight, y2);
                if (right <= left || bottom <= top) {
                        return GlesRect();
                }
                return GlesRect((int)left, (int)top, (int)(right - left), (int)(bottom - top));
        };
        auto clear_region = [&](long x1, long y1, long x2, long y2) -> GlesRect {
                if (!Gles_Viewport_Valid(Viewport.X, Viewport.Y, Viewport.Width, Viewport.Height)) {
                        return GlesRect();
                }
                GlesRect region = clamp_rect(x1, y1, x2, y2);
                const GlesRect viewport((int)Viewport.X, (int)Viewport.Y, (int)Viewport.Width,
                        (int)Viewport.Height);
                region = Gles_Intersect_Rect(region, viewport);
                if (RenderStates[D3DRS_SCISSORTESTENABLE] != 0) {
                        region = Gles_Intersect_Rect(region, clamp_rect(ScissorRect.x1, ScissorRect.y1,
                                ScissorRect.x2, ScissorRect.y2));
                }
                return region;
        };
        auto apply_clear_region = [&](const GlesRect &region) -> bool {
                if (region.empty()) {
                        return false;
                }
                const GlesRect mapped = Map_Target_Rect(region);
                if (mapped.empty()) {
                        return false;
                }
                const GlesRect gl = Target_Rect_To_GL(mapped);
                if (gl.empty()) {
                        return false;
                }
                State.ScissorTest(true);
                State.Scissor(gl.X, gl.Y, gl.Width, gl.Height);
                return true;
        };
        const float red = (float)((color >> 16) & 0xFF) / 255.0f;
        const float green = (float)((color >> 8) & 0xFF) / 255.0f;
        const float blue = (float)(color & 0xFF) / 255.0f;
        const float alpha = (float)((color >> 24) & 0xFF) / 255.0f;

        api.ClearColor(red, green, blue, alpha);
        api.ClearDepthf(z);
        api.ClearStencil((GLint)stencil);
        Milestones.Cleared();
        if (!Milestones.Has_Fired(GlesStage::FirstClear)) {
                char details[192];
                const bool backBuffer = RenderTargets[0] == BackBuffer;
                snprintf(details, sizeof(details), "target=%s colour=0x%08x flags=0x%x %s",
                        backBuffer ? "backbuffer" : "render-target", (unsigned)color, (unsigned)flags,
                        Milestones.Counters().c_str());
                GlesMilestone cleared;
                if (Milestones.Once(GlesStage::FirstClear, Current_Frame(), details, &cleared)) {
                        Milestone(cleared);
                }
        }
        if (count == 0) {
                const GlesRect region = clear_region(0, 0, (long)FrameWidth, (long)FrameHeight);
                if (apply_clear_region(region)) {
                        api.Clear(bits);
                        Check_Gpu_Error("clear");
                }
        } else {
                Resources->Collect_Dead();
                for (unsigned i = 0; i < count; ++i) {
                        const D3DRECT &rect = rects[i];
                        const GlesRect region = clear_region(rect.x1, rect.y1, rect.x2, rect.y2);
                        if (!apply_clear_region(region)) {
                                continue;
                        }
                        // D3D9 rects are top-left; apply_clear_region maps them into the actual
                        // target before Target_Rect_To_GL flips the Y axis.
                        api.Clear(bits);
                        Check_Gpu_Error("clear");
                }
        }
        // The clear did not change D3D state; restore what the next draw expects.
        State.ColorMask((colourWrite & 0x1) != 0, (colourWrite & 0x2) != 0,
                (colourWrite & 0x4) != 0, (colourWrite & 0x8) != 0);
        State.DepthMask(depthWrite);
        State.StencilWriteMask(stencilWrite);
        Apply_Scissor_State();
        return D3D_OK;
}

RenderResult GlesDevice9::SetRenderTarget(RenderUInt32 index, IDirect3DSurface9 *surface)
{
        const RenderResult result = PosixDevice9::SetRenderTarget(index, surface);
        if (result == D3D_OK && index == 0 && surface != NULL) {
                // D3D9 resets the scissor rectangle to the full render target when render target 0
                // changes, just as it resets the viewport.  The base class already resets the
                // viewport; leaving the old target's scissor here clips the next target's draws.
                const PosixImage &image = static_cast<PosixSurface9 *>(surface)->image();
                ScissorRect.x1 = 0;
                ScissorRect.y1 = 0;
                ScissorRect.x2 = (long)image.width();
                ScissorRect.y2 = (long)image.height();
        }
        return result;
}

RenderResult GlesDevice9::SetViewport(const D3DVIEWPORT9 *viewport)
{
        if (viewport == NULL
                || !Gles_Viewport_Valid(viewport->X, viewport->Y, viewport->Width, viewport->Height)) {
                return D3DERR_INVALIDCALL;
        }
        return PosixDevice9::SetViewport(viewport);
}

void GlesDevice9::Report_Context_Loss(const char *where)
{
        if (LossReported) {
                return;
        }
        LossReported = true;
        fprintf(stderr, "GlesDevice9: the GLES context is no longer current at %s; the surface was "
                "destroyed or the context was lost, and the engine's reset will re-create it\n", where);
}

bool GlesDevice9::Ensure_Present_Program(std::string &refusal)
{
        if (PresentProgramTried) {
                refusal = PresentProgramRefusal;
                return PresentProgram != 0;
        }
        PresentProgramTried = true;
        GlesApi &api = Gl.Api();
        GLuint vertex = compile_present_shader(api, GL_VERTEX_SHADER, PRESENT_VERTEX, refusal);
        if (vertex == 0) {
                PresentProgramRefusal = refusal;
                return false;
        }
        GLuint pixel = compile_present_shader(api, GL_FRAGMENT_SHADER, PRESENT_PIXEL, refusal);
        if (pixel == 0) {
                api.DeleteShader(vertex);
                PresentProgramRefusal = refusal;
                return false;
        }
        GLuint program = api.CreateProgram();
        if (program == 0) {
                api.DeleteShader(vertex);
                api.DeleteShader(pixel);
                refusal = "glCreateProgram failed for the rotated present";
                PresentProgramRefusal = refusal;
                return false;
        }
        api.AttachShader(program, vertex);
        api.AttachShader(program, pixel);
        api.LinkProgram(program);
        GLint linked = 0;
        api.GetProgramiv(program, GL_LINK_STATUS, &linked);
        api.DeleteShader(vertex);
        api.DeleteShader(pixel);
        if (linked == 0) {
                char log[512] = {};
                api.GetProgramInfoLog(program, sizeof(log), NULL, log);
                refusal = std::string("present program link: ") + log;
                api.DeleteProgram(program);
                PresentProgramRefusal = refusal;
                return false;
        }
        PresentProgram = program;
        PresentSampler = api.GetUniformLocation(program, "uSource");
        PresentUvX = api.GetUniformLocation(program, "uUvX");
        PresentUvY = api.GetUniformLocation(program, "uUvY");
        PresentUvOffset = api.GetUniformLocation(program, "uUvOffset");
        if (PresentSampler < 0 || PresentUvX < 0 || PresentUvY < 0 || PresentUvOffset < 0) {
                refusal = "the rotated present program has no sampler or UV uniforms";
                PresentProgramRefusal = refusal;
                api.DeleteProgram(PresentProgram);
                PresentProgram = 0;
                return false;
        }
        return true;
}

bool GlesDevice9::Present_Rotated(GLuint source, unsigned sourceWidth, unsigned sourceHeight,
        const GlesRect &sourceRect, const GlesRect &destination)
{
        if (source == 0 || sourceRect.empty() || destination.empty()) {
                Gles_Log("GlesDevice9: rotated present refused: an empty source or destination\n");
                return false;
        }
        std::string refusal;
        if (!Ensure_Present_Program(refusal)) {
                Gles_Log("GlesDevice9: rotated present unavailable: %s\n", refusal.c_str());
                return false;
        }
        GlesApi &api = Gl.Api();
        State.BindFramebuffer(0);
        // Presentation is not part of the game's D3D9 scissor; a UI clip left enabled would
        // cut the composed frame and leave stale pixels outside it.  Blend/depth/cull are also
        // game state, not presentation state.
        State.ScissorTest(false);
        State.BlendEnabled(false);
        State.DepthTest(false);
        State.CullFace(false, GL_BACK);
        State.ColorMask(true, true, true, true);
        State.UseProgram(PresentProgram);
        State.BindTexture2D(0, source);
        State.TextureParameters(0, source, GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
        api.Uniform1i(PresentSampler, 0);
        const GlesUvTransform uv = Gles_Rotation_Uv_Rect(SurfaceRotation, sourceRect, sourceWidth,
                sourceHeight);
        api.Uniform2f(PresentUvX, uv.Xx, uv.Xy);
        api.Uniform2f(PresentUvY, uv.Yx, uv.Yy);
        api.Uniform2f(PresentUvOffset, uv.OffsetX, uv.OffsetY);
        State.Viewport(destination.X, destination.Y, destination.Width, destination.Height);
        api.DrawArrays(GL_TRIANGLES, 0, 3);
        State.Forget_All_Bindings();
        SamplerProgram = 0;
        return true;
}

RenderResult GlesDevice9::Present(const RenderRect *source, const RenderRect *dest, RenderWindow, const void *)
{
        if (!FrameReady) {
                return D3DERR_DEVICELOST;
        }
        if (!Gl.Current()) {
                Report_Context_Loss("Present");
                return D3DERR_DEVICELOST;
        }
        // glBlitFramebuffer is required by the GLES 3.1 loader.  Keep the direct check here as
        // well: Present must never call a null entry point if a malformed table was supplied.
        if (Gl.Api().BlitFramebuffer == NULL) {
                Gles_Log("GlesDevice9: Present refused: glBlitFramebuffer was not loaded\n");
                return D3DERR_NOTAVAILABLE;
        }
        // The present closes the frame: the next draw starts a new one and validates again.
        FrameInProgress = false;
        // Validate before the blit so its destination matches the current drawable.  A resize that
        // arrived while this frame's draws were issued is picked up here, which is why the present
        // does not rely on the frame-start answer alone.
        Ensure_Surface_Dimensions();
        // The frame's draws are all issued: a texture the engine destroyed while building it can go
        // now, on the thread that owns the context, which is what Collect_Dead is for.
        Resources->Collect_Dead();
        const double swapStart = now_seconds();
        const double cpuMilliseconds = FrameCpuStart > 0.0 ? (swapStart - FrameCpuStart) * 1000.0 : 0.0;
        if (PresentCount == 0) {
                // The frame that ends the cold start, named while it is the one being drawn.  Before it,
                // every frame of the start was still being built; after its swap returns, the loop runs.
                Profiler.Set_Phase(GlesProfiler::FIRST_FRAME);
        }
        // Entering Present is not presenting: the counters tell the two apart, and so does the log.
        Milestones.Present_Entered();
        {
                GlesMilestone begun;
                if (Milestones.Once(GlesStage::PresentBegin, Current_Frame(), Milestones.Counters(), &begun)) {
                        Milestone(begun);
                }
        }
        // One sample per context, taken here and nowhere else: a read-back of the frame that is
        // about to be handed over, to tell "drew something" from "drew black".  Never per frame.
        // A render-target draw leaves FrameWidth/Height at the target's size.  The present is the
        // back buffer's, so name that size before sampling or deciding whether the frame needs a target.
        FrameWidth = Parameters.BackBufferWidth;
        FrameHeight = Parameters.BackBufferHeight;
        // Keep the target the frame actually drew into.  Asking Back_Target() again here can create a
        // different, empty FBO after a direct-path frame, which would then be blitted over a good one.
        const GLuint presentTarget = FrameBackTargetKnown ? FrameBackTarget : 0;
        // The present is always the default framebuffer's geometry.  An offscreen frame is
        // composed into that target: blitted when unrotated, textured when the surface is rotated.
        Set_Target_Geometry(true);
        if (presentTarget == 0 && (source != NULL || dest != NULL)) {
                // The direct path drew straight into the default framebuffer, which cannot be bound
                // as a texture and cannot be the source and destination of one glBlitFramebuffer.
                // Refuse the rectangle instead of silently presenting the whole frame.
                Gles_Log("GlesDevice9: Present refused a source/destination rectangle on the direct "
                        "default-framebuffer path; the offscreen path honours them\n");
                return D3DERR_NOTAVAILABLE;
        }
        std::string sample;
        if (FrameSampleArmed) {
                FrameSampleArmed = false;
                // The sample is nine glReadPixels, each one a synchronisation with the GPU, taken to
                // prove the first frame after a reset was not black.  It is a diagnostic, so it runs
                // only when the diagnostics are asked for: a normal launch must not wait on the frame
                // it has just drawn.
                if (DiagnosticsEnabled) {
                        Sample_Frame(presentTarget, sample);
                }
        }
        if (presentTarget == 0) {
                // The frame is the surface's size, but the last draw may still have been a render-to-
                // texture pass.  Present always hands over the default framebuffer.
                State.BindFramebuffer(0);
                PresentSourceRect = GlesRect(0, 0, (int)FrameWidth, (int)FrameHeight);
                PresentDestinationRect = Target_Rect_To_GL(TargetPlacement);
                // D3D9 Clear is confined to the logical viewport.  On a rotated or otherwise fitted
                // direct path, the area outside that viewport is outside the engine's target and
                // would otherwise keep the previous frame.
                Clear_Default_Bars();
        }
        if (presentTarget != 0 && SurfaceRotation != 0) {
                // glBlitFramebuffer cannot rotate.  Compose the FBO through the presentation
                // program.  The source and destination rectangles are honoured here too; a null
                // pair is the engine's normal full-frame present.
                const unsigned presentWidth = BackTargetWidth;
                const unsigned presentHeight = BackTargetHeight;
                const GlesRect requestedSource = source != NULL
                        ? GlesRect(source->left, source->top, source->right - source->left,
                                source->bottom - source->top)
                        : GlesRect(0, 0, (int)presentWidth, (int)presentHeight);
                const GlesRect presentSource = Gles_Clamp_Rect(requestedSource, (int)presentWidth,
                        (int)presentHeight);
                const GlesRect requestedDestination = dest != NULL
                        ? GlesRect(dest->left, dest->top, dest->right - dest->left,
                                dest->bottom - dest->top)
                        : GlesRect();
                const GlesRect destination = Gles_Present_Destination(presentSource, presentWidth,
                        presentHeight, DrawableWidth, DrawableHeight, SurfaceRotation,
                        dest != NULL ? &requestedDestination : NULL);
                PresentSourceRect = presentSource;
                PresentDestinationRect = destination;
                if (!presentSource.empty() && !destination.empty()) {
                        // The rotated shader writes only the destination rectangle; clear the whole
                        // default framebuffer first so bars and an explicit destination both have a
                        // defined colour.
                        Clear_Default_Colour();
                        if (Present_Rotated(BackTargetColour, presentWidth, presentHeight,
                                presentSource, destination)) {
                                ++FrameWork.Blits;
                        } else {
                                Gles_Log("GlesDevice9: rotated present failed\n");
                        }
                } else {
                        Gles_Log("GlesDevice9: rotated present refused: the source or destination "
                                "has no pixels\n");
                }
                State.Invalidate_Framebuffer();
                State.BindFramebuffer(0);
        } else if (presentTarget != 0) {
                // The frame is not the surface's size: one scaled blit puts it on the default
                // framebuffer, which is what Swap presents.  The blit writes only the fitted source,
                // so the surrounding bars are cleared first.
                if (DrawableWidth > 0 && DrawableHeight > 0) {
                        GlesApi &api = Gl.Api();
                        // The present source is the recorded frame target, not the logical back
                        // buffer: they are normally equal, but a custom target's last size must not
                        // make the blit read past the back target.
                        const unsigned presentWidth = presentTarget != 0 ? BackTargetWidth : FrameWidth;
                        const unsigned presentHeight = presentTarget != 0 ? BackTargetHeight : FrameHeight;
                        // A source rect outside the FBO would make glBlitFramebuffer read undefined
                        // pixels (or fail); clamp it to the target before the Y flip.
                        int srcLeft = source != NULL ? source->left : 0;
                        int srcTop = source != NULL ? source->top : 0;
                        int srcRight = source != NULL ? source->right : (int)presentWidth;
                        int srcBottom = source != NULL ? source->bottom : (int)presentHeight;
                        srcLeft = std::max(0, std::min(srcLeft, (int)presentWidth));
                        srcTop = std::max(0, std::min(srcTop, (int)presentHeight));
                        srcRight = std::max(0, std::min(srcRight, (int)presentWidth));
                        srcBottom = std::max(0, std::min(srcBottom, (int)presentHeight));
                        // RAW 7.2: when no explicit dest rect is given, letterbox/pillarbox the
                        // logical back buffer into the drawable, preserving the aspect ratio
                        // instead of stretching.  When a dest rect is given, the engine asked for
                        // exactly that placement.
                        int dstLeft, dstTop, dstRight, dstBottom;
                        if (dest != NULL) {
                                dstLeft = dest->left;
                                dstTop = dest->top;
                                dstRight = dest->right;
                                dstBottom = dest->bottom;
                        } else {
                                const int srcW = srcRight - srcLeft;
                                const int srcH = srcBottom - srcTop;
                                if (srcW > 0 && srcH > 0) {
                                        // Scale to fit inside the drawable, centred.  Use the same
                                        // integer rule as the direct-path target placement so a
                                        // fallback and an FBO present cannot differ by a pixel.
                                        const GlesRect fitted = Gles_Fit_Rect((unsigned)srcW, (unsigned)srcH,
                                                DrawableWidth, DrawableHeight);
                                        dstLeft = fitted.X;
                                        dstTop = fitted.Y;
                                        dstRight = fitted.X + fitted.Width;
                                        dstBottom = fitted.Y + fitted.Height;
                                } else {
                                        dstLeft = 0;
                                        dstTop = 0;
                                        dstRight = (int)DrawableWidth;
                                        dstBottom = (int)DrawableHeight;
                                }
                        }
                        // The same rule for the drawable: a destination outside it must not make the
                        // default framebuffer read/write out of bounds.
                        dstLeft = std::max(0, std::min(dstLeft, (int)DrawableWidth));
                        dstTop = std::max(0, std::min(dstTop, (int)DrawableHeight));
                        dstRight = std::max(0, std::min(dstRight, (int)DrawableWidth));
                        dstBottom = std::max(0, std::min(dstBottom, (int)DrawableHeight));
                        PresentSourceRect = GlesRect(srcLeft, srcTop, srcRight - srcLeft,
                                srcBottom - srcTop);
                        PresentDestinationRect = GlesRect(dstLeft, dstTop, dstRight - dstLeft,
                                dstBottom - dstTop);
                        if (srcRight > srcLeft && srcBottom > srcTop && dstRight > dstLeft && dstBottom > dstTop) {
                                // The blit writes only the centred source, so make the surrounding
                                // bars black rather than leaving the previous frame there.
                                Clear_Default_Colour();
                                api.BindFramebuffer(GL_READ_FRAMEBUFFER, presentTarget);
                                api.BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                                // D3D9 rects are top-left; glBlitFramebuffer is bottom-left.
                                api.BlitFramebuffer((GLint)srcLeft, (GLint)((int)presentHeight - srcBottom),
                                        (GLint)srcRight, (GLint)((int)presentHeight - srcTop), (GLint)dstLeft,
                                        (GLint)((int)DrawableHeight - dstBottom), (GLint)dstRight,
                                        (GLint)((int)DrawableHeight - dstTop), GL_COLOR_BUFFER_BIT, GL_LINEAR);
                                // Both targets were bound behind the cache's back; give it the default one back.
                                State.Invalidate_Framebuffer();
                                State.BindFramebuffer(0);
                                State.Viewport(dstLeft, (int)DrawableHeight - dstBottom,
                                        dstRight - dstLeft, dstBottom - dstTop);
                                ++FrameWork.Blits;
                        } else {
                                State.BindFramebuffer(0);
                        }
                } else {
                        State.BindFramebuffer(0);
                }
        }
        Make_Default_Opaque();
        Report_Frame_Target();
        if (DiagnosticsEnabled && (PresentCount <= 1
                || (DiagnosticInterval != 0 && PresentCount % DiagnosticInterval == 0))) {
                Report_Diagnostics("present");
        }
        // After the present blit: the frame's counters include it.
        Check_Gpu_Error("present");
        Collect_Counters();
        if (StreamRingEnabled) {
                // One fence per frame: the part this frame wrote is reused SEGMENTS-1 frames later.
                if (VertexRing.Head != 0) Advance_Stream_Ring(VertexRing);
                if (IndexRing.Head != 0) Advance_Stream_Ring(IndexRing);
                if (UniformRing.Head != 0) Advance_Stream_Ring(UniformRing);
        }
        if (presentTarget != 0 && Gl.Api().InvalidateFramebuffer != NULL && InvalidateDefaultDepth) {
                // The offscreen path composes the frame into the default framebuffer with one blit
                // or one textured quad: nothing ever tests against, or writes, the window's depth
                // and stencil.  Saying so lets a tiled GPU skip their tile resolve to memory - at
                // 2640x1200 that is ~12 MB of bandwidth a frame Adreno otherwise spends for nothing.
                // ZH_GLES_INVALIDATE=0 turns it off.
                State.BindFramebuffer(0);
                const GLenum dead[2] = { GL_DEPTH, GL_STENCIL };
                Gl.Api().InvalidateFramebuffer(GL_FRAMEBUFFER, 2, dead);
        }
        ++PresentCount;
        FrameBackTarget = 0;
        FrameBackTargetKnown = false;
        const double paceMilliseconds = Pace_Present();
        Gl.Swap();
        // The swap returned.  This is the furthest the device can see: it says the picture was
        // handed to the display, not that the display is showing it, and the sample says whether
        // what was handed over had anything but black in it.
        Milestones.Swap_Returned();
        bool firstSwap = false;
        {
                GlesMilestone returned;
                std::string details = Milestones.Counters();
                if (!sample.empty()) {
                        details += "; ";
                        details += sample;
                }
                firstSwap = Milestones.Once(GlesStage::PresentReturned, PresentCount, details, &returned);
                if (firstSwap) {
                        Milestone(returned);
                        // The launcher's journal takes its FIRST_FRAME_PRESENTED from here and from
                        // nowhere in Java: a frame the device finished and swapped, not an init that
                        // returned.
                        GLES_RUN_STAGE("FIRST_FRAME_PRESENTED", returned.Text.c_str());
                } else if (!sample.empty()) {
                        Gles_Log("GlesDevice9: PRESENT_RETURNED frame=%u after a reset: %s\n", PresentCount,
                                sample.c_str());
                }
        }
        const double swapEnd = now_seconds();
        // The pacer's wait is not swap cost: it is taken out so the swap span stays the driver's.
        const double swapMilliseconds = std::max(0.0, (swapEnd - swapStart) * 1000.0 - paceMilliseconds);
        PacedSwapEnd = swapEnd;
        LastPaceMs = paceMilliseconds;

        // Session totals, always on and two additions per frame: the same two wall-clock spans the
        // profiler takes, kept so the shutdown line can name them without ZH_GLES_PROFILE.
        CpuMillisecondsTotal += cpuMilliseconds;
        SwapMillisecondsTotal += swapMilliseconds;
        // The frame is closed before it is described: End_Frame is what adds this frame's counters to
        // the cumulative ones the summary reads, so a summary written first would say "0 frames, 0
        // draws" about the very frame it was called for.
        Profiler.End_Frame(cpuMilliseconds, swapMilliseconds, swapEnd);
        Report_Slow_Frame(cpuMilliseconds, swapMilliseconds, swapEnd);
        if (firstSwap && Profiler.Enabled()) {
                char summary[512];
                Profiler.Write_Cold_Start(summary, sizeof(summary), (swapEnd - SessionStart) * 1000.0);
                Gles_Log("GLES perf: %s\n", summary);
        }
        if (firstSwap) {
                Profiler.Set_Phase(GlesProfiler::RUNNING);
        }
        FrameWork.Clear();
        FrameCpuStart = 0.0;
        return D3D_OK;
}

RenderResult GlesDevice9::Reset(D3DPRESENT_PARAMETERS *parameters)
{
        if (parameters == NULL || parameters->BackBufferWidth == 0 || parameters->BackBufferHeight == 0) {
                return D3DERR_INVALIDCALL;
        }
        const D3DFORMAT format = parameters->BackBufferFormat == D3DFMT_UNKNOWN ? D3DFMT_X8R8G8B8 : parameters->BackBufferFormat;
        if (!posixFormatSupported(D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, format)) {
                return D3DERR_INVALIDCALL;
        }
        PosixSurface9 *back = PosixSurface9::createStandalone(parameters->BackBufferWidth, parameters->BackBufferHeight,
                format, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, parameters->MultiSampleType, parameters->MultiSampleQuality);
        if (back == NULL) {
                return D3DERR_OUTOFVIDEOMEMORY;
        }
        PosixSurface9 *depth = NULL;
        if (parameters->EnableAutoDepthStencil) {
                depth = PosixSurface9::createStandalone(parameters->BackBufferWidth, parameters->BackBufferHeight,
                        parameters->AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT,
                        parameters->MultiSampleType, parameters->MultiSampleQuality);
                if (depth == NULL) {
                        back->Release();
                        return D3DERR_OUTOFVIDEOMEMORY;
                }
        }
        if (Resources != NULL) {
                Resources->Release_All();
        }
        Release_Surfaces();
        Parameters = *parameters;
        if (Parameters.hDeviceWindow != NULL) {
                Window = Parameters.hDeviceWindow;
        }
        Viewport.X = 0;
        Viewport.Y = 0;
        Viewport.Width = Parameters.BackBufferWidth;
        Viewport.Height = Parameters.BackBufferHeight;
        Viewport.MinZ = 0.0f;
        Viewport.MaxZ = 1.0f;
        ConstantMemo.Invalidate();
        ScissorRect.x1 = 0;
        ScissorRect.y1 = 0;
        ScissorRect.x2 = Parameters.BackBufferWidth;
        ScissorRect.y2 = Parameters.BackBufferHeight;
        // A reset retires the old surface and every target made for it.  A stale recorded frame
        // target would make Present blit a deleted FBO; the next Bind_Target records the new one.
        FrameBackTarget = 0;
        FrameBackTargetKnown = false;
        FrameDepthKey = Gles_Depth_Key();
        SurfaceRotationApplies = false;
        BackTargetHasStencil = false;
        ++SurfaceGeneration;
        ViewportApplied = false;
        ReportedFrameTarget.clear();
        ReportedFrameTargetKey.clear();
        ReportedSurfaceTuple.clear();
        BackBuffer = back;
        Posix_Bind(RenderTargets[0], BackBuffer);
        DepthSurface = depth;
        Posix_Bind(DepthStencil, DepthSurface);
        fprintf(stderr, "GlesDevice9: surface reset to %ux%u%s\n", Parameters.BackBufferWidth,
                Parameters.BackBufferHeight, depth != NULL ? " with depth" : "");
        // Every reset is a fresh claim to draw: the frame sample is armed again, because the first
        // frame after a reset is exactly the frame a context recovery has to prove.
        FrameSampleArmed = true;
        Gles_Log("GlesDevice9: GLES_DEVICE_READY frame=%llu reset=%u %ux%u format=0x%x depth=%s\n",
                Current_Frame(), ++Resets, Parameters.BackBufferWidth, Parameters.BackBufferHeight,
                (unsigned)format, depth != NULL ? "yes" : "none");
        if (Gl.Current() && ContextSerial == 0) {
                Report_Context_Ready("first");
        }
        FrameWidth = Parameters.BackBufferWidth;
        FrameHeight = Parameters.BackBufferHeight;
        Release_Back_Target();
        State.Forget_All_Bindings();
        // The index scan names a storage address and a version.  A reset retires every buffer, and
        // the allocator can hand the same address to the next one; the old scan must not answer for it.
        IndexScanCached = false;
        IndexScanValid = false;
        IndexScanStorage = NULL;
        SamplerProgram = 0;
        std::string refusal;
        if (!Ensure_Context(refusal)) {
                Refuse("the context: " + refusal);
                return D3DERR_DEVICELOST;
        }
        // A reset retires the surface the cached dimensions described.
        Invalidate_Surface_Dimensions("a device reset");
        Ensure_Surface_Dimensions();
        Set_Target_Geometry(true);
        return D3D_OK;
}

RenderResult GlesDevice9::GetRenderTargetData(IDirect3DSurface9 *render_target, IDirect3DSurface9 *dest)
{
        if (render_target == NULL || dest == NULL || Resources == NULL) {
                return D3DERR_INVALIDCALL;
        }
        PosixSurface9 *from = static_cast<PosixSurface9 *>(render_target);
        PosixSurface9 *to = static_cast<PosixSurface9 *>(dest);
        PosixImage &source = from->image();
        PosixImage &target = to->image();
        if (source.format() != target.format() || source.width() != target.width() || source.height() != target.height()) {
                return D3DERR_INVALIDCALL;
        }
        GLuint framebuffer = 0;
        if (render_target != BackBuffer) {
                std::string framebufferRefusal;
                framebuffer = Resources->Framebuffer(render_target, DepthStencil, source.width(), source.height(),
                        framebufferRefusal);
                if (framebuffer == 0) {
                        ++Refusals[framebufferRefusal];
                        return D3DERR_INVALIDCALL;
                }
        } else {
                const bool customDepth = DepthStencil != NULL && DepthStencil != DepthSurface;
                std::string backRefusal;
                framebuffer = Back_Target(&backRefusal, DepthStencil, customDepth);
                if (framebuffer == 0 && !backRefusal.empty()) {
                        ++Refusals[backRefusal];
                        return D3DERR_INVALIDCALL;
                }
        }
        std::string refusal;
        const double started = now_seconds();
        if (!Resources->Read_Framebuffer_Into_Image(framebuffer, target, source.width(), source.height(), refusal)) {
                ++Refusals[refusal];
                return D3DERR_INVALIDCALL;
        }
        ++FrameWork.Readbacks;
        FrameWork.ReadbackBytes += source.width() * source.height() * 4;
        const double elapsed = (now_seconds() - started) * 1000.0;
        FrameWork.ReadbackMilliseconds += elapsed;
        ++ReadbackCount;
        ReadbackBytesTotal += (unsigned long long)source.width() * source.height() * 4;
        ReadbackMillisecondsTotal += elapsed;
        if (elapsed > ReadbackMaxMilliseconds) ReadbackMaxMilliseconds = elapsed;
        return D3D_OK;
}

bool GlesDevice9::Is_Gpu_Surface(IDirect3DSurface9 *surface) const
{
        if (surface == NULL || surface == DepthSurface) {
                return false;
        }
        if (surface == BackBuffer) {
                return true;
        }
        D3DSURFACE_DESC desc;
        return surface->GetDesc(&desc) == D3D_OK
                && (desc.Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) != 0;
}

bool GlesDevice9::Blit_To_Target(IDirect3DSurface9 *source, const RenderRect *source_rect,
        IDirect3DSurface9 *dest, const RenderRect *dest_rect, D3DTEXTUREFILTERTYPE filter,
        bool destination_is_target)
{
        GlesApi &api = Gl.Api();
        if (api.BlitFramebuffer == NULL || source == NULL || dest == NULL || Resources == NULL) {
                return false;
        }
        if (source == dest) {
                return false;
        }
        // A destination nobody draws into is not a render target, and its CPU image is the copy the
        // engine reads: only a surface whose usage says render target has the same "the GPU owns it
        // until it is downloaded" contract the blit assumes.  The back buffer is the one GPU
        // surface whose storage is not a texture in the resource registry.  A CopyRects replacement
        // has no such rule - D3D9 copied a target into any surface - so it passes false and the
        // blit marks the texture uploaded instead.
        if (dest == DepthSurface || (destination_is_target && !Is_Gpu_Surface(dest) && dest != BackBuffer)) {
                return false;
        }
        PosixSurface9 *from = static_cast<PosixSurface9 *>(source);
        PosixSurface9 *to = static_cast<PosixSurface9 *>(dest);
        PosixImage &source_image = from->image();
        PosixImage &dest_image = to->image();
        Gles_Texture_Storage sourceStorage, destStorage;
        std::string refusal;
        if (!Gles_Texture_Storage_Of(source_image.format(), Resources->Compressed_Textures(), sourceStorage, refusal)
                || !Gles_Texture_Storage_Of(dest_image.format(), Resources->Compressed_Textures(), destStorage, refusal)
                || sourceStorage.Compressed || destStorage.Compressed || sourceStorage.Decode || destStorage.Decode
                || sourceStorage.Internal != destStorage.Internal) {
                return false;
        }

        // D3D rects name rows from the top, GL from the bottom: the y values are flipped here.
        const int sourceWidth = (int)source_image.width();
        const int sourceHeight = (int)source_image.height();
        const int destWidth = (int)dest_image.width();
        const int destHeight = (int)dest_image.height();
        if (sourceWidth <= 0 || sourceHeight <= 0 || destWidth <= 0 || destHeight <= 0) {
                return false;
        }
        const int srcLeft = source_rect != NULL ? source_rect->left : 0;
        const int srcTop = source_rect != NULL ? source_rect->top : 0;
        const int srcRight = source_rect != NULL ? source_rect->right : sourceWidth;
        const int srcBottom = source_rect != NULL ? source_rect->bottom : sourceHeight;
        const int dstLeft = dest_rect != NULL ? dest_rect->left : 0;
        const int dstTop = dest_rect != NULL ? dest_rect->top : 0;
        const int dstRight = dest_rect != NULL ? dest_rect->right : destWidth;
        const int dstBottom = dest_rect != NULL ? dest_rect->bottom : destHeight;
        if (srcLeft < 0 || srcTop < 0 || srcRight > sourceWidth || srcBottom > sourceHeight
                || dstLeft < 0 || dstTop < 0 || dstRight > destWidth || dstBottom > destHeight
                || srcRight <= srcLeft || srcBottom <= srcTop || dstRight <= dstLeft
                || dstBottom <= dstTop) {
                return false;
        }

        GLuint readFramebuffer = 0;
        if (source == BackBuffer) {
                const bool customDepth = DepthStencil != NULL && DepthStencil != DepthSurface;
                std::string backRefusal;
                readFramebuffer = Back_Target(&backRefusal, DepthStencil, customDepth);
                if (readFramebuffer == 0 && !backRefusal.empty()) {
                        refusal = backRefusal;
                        return false;
                }
        } else {
                // A colour-only attachment of the source's texture, not the draw target's own
                // framebuffer: the blit reads colour, and the target's framebuffer is keyed by the
                // depth it was made with, which a copy made outside the pass need not still hold.
                readFramebuffer = Resources->Blit_Target(source_image, Gles_Owner_Of(from), refusal);
                if (readFramebuffer == 0) {
                        return false;
                }
        }
        GLuint drawFramebuffer = 0;
        if (dest == BackBuffer) {
                // A blit to the back buffer must write the storage the next Present will hand over:
                // the offscreen back target when one exists, or the default framebuffer on the
                // direct path.  A texture made from BackBuffer's CPU image would be a third,
                // never-presented copy.
                if (DrawableWidth == 0 || DrawableHeight == 0) {
                        return false;
                }
                const bool customDepth = DepthStencil != NULL && DepthStencil != DepthSurface;
                std::string backRefusal;
                drawFramebuffer = Back_Target(&backRefusal, DepthStencil, customDepth);
                if (drawFramebuffer == 0 && !backRefusal.empty()) {
                        refusal = backRefusal;
                        return false;
                }
                FrameBackTarget = drawFramebuffer;
                FrameBackTargetKnown = true;
        } else {
                drawFramebuffer = Resources->Blit_Target(dest_image, Gles_Owner_Of(to), refusal);
                if (drawFramebuffer == 0) {
                        return false;
                }
        }

        api.BindFramebuffer(GL_READ_FRAMEBUFFER, readFramebuffer);
        api.BindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFramebuffer);
        const GLenum scaling = filter == D3DTEXF_POINT || filter == D3DTEXF_NONE ? GL_NEAREST : GL_LINEAR;
        api.BlitFramebuffer((GLint)srcLeft, (GLint)(sourceHeight - srcBottom), (GLint)srcRight,
                (GLint)(sourceHeight - srcTop), (GLint)dstLeft, (GLint)(destHeight - dstBottom), (GLint)dstRight,
                (GLint)(destHeight - dstTop), GL_COLOR_BUFFER_BIT, scaling);
        // The blit named the read and draw bindings itself; both are unknown to the cache now.
        State.Invalidate_Framebuffer();
        // The GL texture holds what was just written, so a later bind must not upload a stale CPU copy.
        Resources->Mark_Uploaded(dest_image);
        ++FrameWork.Blits;
        return true;
}

RenderResult GlesDevice9::StretchRect(IDirect3DSurface9 *source, const RenderRect *source_rect,
        IDirect3DSurface9 *dest, const RenderRect *dest_rect, D3DTEXTUREFILTERTYPE filter)
{
        if (Blit_To_Target(source, source_rect, dest, dest_rect, filter, true)) {
                return D3D_OK;
        }
        if (dest == BackBuffer) {
                Gles_Log("GlesDevice9: StretchRect refused the back buffer after the GPU blit failed; "
                        "a CPU fallback would write a copy Present never sees\n");
                return D3DERR_INVALIDCALL;
        }
        if (Is_Gpu_Surface(source)) {
                const RenderResult download = GetRenderTargetData(source, source);
                if (Render_Failed(download)) {
                        return download;
                }
        }
        return PosixDevice9::StretchRect(source, source_rect, dest, dest_rect, filter);
}

RenderResult GlesDevice9::CopyRenderTargetRect(IDirect3DSurface9 *source, const RenderRect *source_rect,
        IDirect3DSurface9 *dest, const RenderRect *dest_rect)
{
        // The engine's CopyRects replacement asks for this before it downloads a render target: a
        // projected shadow renders its silhouette into a 512x512 target and copies it into a texture
        // every time the light moves.  Read back, that is a blocking glReadPixels of the whole
        // target, a CPU copy and an upload per shadow per update - the frame's largest stall and the
        // reason a lit map crawls.  The blit is the same picture without leaving the GPU.
        if (!Is_Gpu_Surface(source)) {
                return D3DERR_NOTAVAILABLE;
        }
        if (!Blit_To_Target(source, source_rect, dest, dest_rect, D3DTEXF_NONE, false)) {
                return D3DERR_NOTAVAILABLE;
        }
        return D3D_OK;
}

RenderResult GlesDevice9::UpdateSurface(IDirect3DSurface9 *source, const RenderRect *source_rect,
        IDirect3DSurface9 *dest, const RenderPoint *dest_point)
{
        if (source == NULL || dest == NULL || Resources == NULL) {
                return D3DERR_INVALIDCALL;
        }
        PosixSurface9 *from = static_cast<PosixSurface9 *>(source);
        PosixSurface9 *to = static_cast<PosixSurface9 *>(dest);
        if (from->image().format() != to->image().format()) {
                return D3DERR_INVALIDCALL;
        }
        PosixRegion sourceRegion;
        if (!posixRegionOf(from->image(), source_rect, &sourceRegion)) {
                return D3DERR_INVALIDCALL;
        }
        const int destX = dest_point != NULL ? dest_point->x : 0;
        const int destY = dest_point != NULL ? dest_point->y : 0;
        const unsigned width = sourceRegion.right - sourceRegion.left;
        const unsigned height = sourceRegion.bottom - sourceRegion.top;
        if (destX < 0 || destY < 0 || (unsigned)destX + width > to->image().width()
                || (unsigned)destY + height > to->image().height()) {
                return D3DERR_INVALIDCALL;
        }
        // D3D9 requires UpdateSurface's source to be a system-memory surface, so it is always current
        // on the CPU.  A render-target destination is not: its pixels are the framebuffer's.  Copy
        // into its CPU image first, then push that region back into the target texture; a CPU-only
        // write would leave the GPU sampling the old pixels forever.
        if (Is_Gpu_Surface(dest)) {
                if (dest == BackBuffer) {
                        Gles_Log("GlesDevice9: UpdateSurface refused the back buffer; use StretchRect "
                                "so the write reaches the target Present will swap\n");
                        return D3DERR_INVALIDCALL;
                }
                const RenderResult download = GetRenderTargetData(dest, dest);
                if (Render_Failed(download)) {
                        return download;
                }
                const RenderResult copied = PosixDevice9::UpdateSurface(source, source_rect, dest,
                        dest_point);
                if (Render_Failed(copied)) {
                        return copied;
                }
                std::string refusal;
                if (!Resources->Upload_Target(dest, (unsigned)destX, (unsigned)destY, width, height,
                        refusal)) {
                        ++Refusals[refusal];
                        return D3DERR_INVALIDCALL;
                }
                return D3D_OK;
        }
        return PosixDevice9::UpdateSurface(source, source_rect, dest, dest_point);
}

RenderResult GlesDevice9::GetFrontBufferData(unsigned int swap_chain, IDirect3DSurface9 *dest)
{
        if (swap_chain != 0 || dest == NULL || BackBuffer == NULL || Resources == NULL) {
                return D3DERR_INVALIDCALL;
        }
        PosixSurface9 *to = static_cast<PosixSurface9 *>(dest);
        PosixImage &target = to->image();
        PosixSurface9 *back = static_cast<PosixSurface9 *>(BackBuffer);
        if (target.width() < back->image().width() || target.height() < back->image().height()) {
                return D3DERR_INVALIDCALL;
        }
        std::string refusal;
        const double started = now_seconds();
        if (!Resources->Read_Default_Into_Image(target, back->image().width(), back->image().height(), refusal)) {
                ++Refusals[refusal];
                return D3DERR_INVALIDCALL;
        }
        ++FrameWork.Readbacks;
        FrameWork.ReadbackBytes += back->image().width() * back->image().height() * 4;
        const double elapsed = (now_seconds() - started) * 1000.0;
        FrameWork.ReadbackMilliseconds += elapsed;
        ++ReadbackCount;
        ReadbackBytesTotal += (unsigned long long)back->image().width() * back->image().height() * 4;
        ReadbackMillisecondsTotal += elapsed;
        if (elapsed > ReadbackMaxMilliseconds) ReadbackMaxMilliseconds = elapsed;
        return D3D_OK;
}

RenderResult GlesDevice9::TestCooperativeLevel()
{
        if (!FrameReady) {
                return D3DERR_DEVICELOST;
        }
        if (!Gl.Current()) {
                Report_Context_Loss("TestCooperativeLevel");
                return D3DERR_DEVICELOST;
        }
        return D3D_OK;
}

std::string GlesDevice9::Backend_Details()
{
        if (!Gl.Valid()) {
                return "no GLES context";
        }
        if (!Gl.CapabilitiesValid()) {
                std::string details = "GLES capability query failed: ";
                details += Gl.CapabilityRefusal();
                return details;
        }
        std::string details = Gles_Capability_Report(Gl.Capabilities());
        if (Gl.ConfigurationWarning()[0] != '\0') {
                details += "  EGLConfig warning: ";
                details += Gl.ConfigurationWarning();
                details += "\n";
        }
        return details;
}
