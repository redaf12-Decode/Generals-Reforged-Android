// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The GLES device: the Direct3D 9 device the engine talks to when the OpenGL ES backend is selected.
**
** It shares PosixDevice9's backend-neutral front end - the render state, transforms, lights,
** material, streams, shaders and the description/constant builders - and replaces every GPU
** execution path with its own: an SDL OpenGL ES context (GlesContext), GL resources mirrored from
** the CPU images (GlesResources), and GLSL ES programs (GlesShaders).  It uses no SDL_GPU call, no
** SdlGpuFrame, no SdlProgramCache and no Vulkan object.  The two devices are selected once, in
** Direct3DCreate9, from Graphics_Backend_Selected().
**
** What the GLES backend carries: transforms (world/view/projection, texture matrices), vertex
** lighting with up to four lights, the texture-stage cascade, fog, the alpha test, the specular add,
** blending, depth and stencil, viewports, render targets through framebuffers, textures (including
** the DXT formats the game ships) and the engine's own shader programs (HLSL -> SPIR-V -> GLSL ES).
**
** What it does not carry, and reports rather than approximating: the SDL_GPU-only post-processing,
** sun shadow map, modern water FFT, soft particles, hazard clouds and shore overlays.  Those engine
** features are gated on PosixWaterGpuAvailable()/Supports_Per_Pixel_Lighting(), which answer false
** for this device, so the engine takes its classic paths instead of drawing half of one.
*/

#pragma once

#ifndef GLESDEVICE9_H
#define GLESDEVICE9_H

#include "PosixDevice9.h"
#include "GlesConstantCache.h"
#include "GlesContext.h"
#include "GlesMilestones.h"
#include "GlesProfiler.h"
#include "GlesResources.h"
#include "GlesShaders.h"
#include "GlesStageBindings.h"
#include "GlesState.h"
#include "GlesSurfaceCache.h"
#include "GlesViewport.h"
#include "SdlConstants.h"

#include <map>
#include <set>
#include <stdint.h>
#include <string>
#include <vector>

/// A persistently mapped streaming store (GL_EXT_buffer_storage).  Draws from D3D dynamic buffers,
/// DrawPrimitiveUP and the constant blocks copy the bytes they read straight into mapped memory:
/// no glMapBufferRange/glUnmapBuffer, glBufferSubData or glBufferData per draw.  On Adreno each of
/// those calls costs ~0.7-1.3 ms on a store queued draws still read (the in-game frames measured at
/// ~850-1200 ms in gles_draw "other" with ~690 draws), and NOOVERWRITE's unsynchronized map did not
/// remove it.  The store is cut in SEGMENTS parts; each part is fenced when it is left and waited on
/// before it is written again, so the GPU never reads bytes the CPU is overwriting.
struct GlesStreamRing
{
        enum { SEGMENTS = 3 };
        GLenum Target;
        GLuint Buffer;
        unsigned char *Mapped;
        size_t SegmentBytes;
        unsigned Segment;
        size_t Head;              ///< write position inside the current segment
        GLsync Fences[SEGMENTS];
        unsigned long long Bytes, Writes, Waits, Advances, TooLarge;
        double WaitMs;
        GlesStreamRing() : Target(0), Buffer(0), Mapped(NULL), SegmentBytes(0), Segment(0), Head(0),
                Bytes(0), Writes(0), Waits(0), Advances(0), TooLarge(0), WaitMs(0.0)
        {
                for (unsigned i = 0; i < SEGMENTS; ++i) Fences[i] = NULL;
        }
        bool Valid() const { return Mapped != NULL && Buffer != 0; }
};

class GlesDevice9 : public PosixDevice9
{
public:
        GlesDevice9(PosixDirect3D9 *adapter, RenderWindow window, const D3DPRESENT_PARAMETERS &parameters);
        ~GlesDevice9() override;

        /// Creates the SDL OpenGL ES context on the device's window, loads GLES and makes the
        /// resources and shader caches.  False with the reason when the device cannot be a GLES one.
        RenderResult Gles_Create_Frame();
        /// A graphics test's report: the GL strings and the limits the renderer needs.
        const char *Backend_Name() override { return "OpenGL ES"; }
        std::string Backend_Details() override;

        /// The context, for the probe's identity strings.
        const GlesContext &Context() const { return Gl; }

        /// What the session's start proved: which firsts happened, and whether a swap returned.
        /// Not a frame counter - see GlesMilestones for what each number is and is not.
        const GlesMilestones &Start_Milestones() const { return Milestones; }

        /// The adapter's D3D9 caps, clamped to what this context actually exposes.  The adapter
        /// cannot know the context's limits; this device can, so the engine never creates a texture
        /// the GLES implementation will refuse at upload.
        RenderResult GetDeviceCaps(D3DCAPS9 *caps) override;
        RenderResult CreateTexture(unsigned int width, unsigned int height, unsigned int levels, RenderUInt32 usage,
                D3DFORMAT format, D3DPOOL pool, IDirect3DTexture9 **texture, void **shared) override;
        RenderResult CreateRenderTarget(unsigned int width, unsigned int height, D3DFORMAT format,
                D3DMULTISAMPLE_TYPE multisample, RenderUInt32 quality, int lockable,
                IDirect3DSurface9 **surface, void **shared) override;
        RenderResult CreateDepthStencilSurface(unsigned int width, unsigned int height, D3DFORMAT format,
                D3DMULTISAMPLE_TYPE multisample, RenderUInt32 quality, int discard,
                IDirect3DSurface9 **surface, void **shared) override;
        RenderResult Gpu_Draw(const DrawCall &call) override;
        /// Binding is where the engine's shader name is known, so an engine program with no GLES
        /// transcription is recorded here, before any draw.  The return value is still D3D_OK: the
        /// engine's DX8CALL discards it, and DX8_ErrorCode asserts on a failure in debug, so an
        /// error here would not inform the engine - it would abort it.
        RenderResult SetVertexShader(IDirect3DVertexShader9 *shader) override;
        RenderResult SetPixelShader(IDirect3DPixelShader9 *shader) override;

        /// The last shader failure this device recorded, and how many distinct ones it has seen.
        /// The engine's draw result is discarded, so this is the safe place for a test, a debug
        /// overlay or a future engine integration to read a refusal.
        const GlesShaderFailure &Last_Shader_Failure() const { return ShaderFailures.Last(); }
        bool Has_Shader_Failure() const { return ShaderFailures.Has_Failure(); }
        unsigned Shader_Failure_Count() const { return ShaderFailures.Total(); }
        unsigned Shader_Failure_Kinds() const { return ShaderFailures.Distinct(); }
        RenderResult BeginScene() override;
        RenderResult EndScene() override;
        RenderResult Clear(RenderUInt32 count, const D3DRECT *rects, RenderUInt32 flags, D3DCOLOR color, float z,
                RenderUInt32 stencil) override;
        RenderResult Present(const RenderRect *source, const RenderRect *dest, RenderWindow override_window,
                const void *dirty_region) override;
        RenderResult SetRenderTarget(RenderUInt32 index, IDirect3DSurface9 *surface) override;
        RenderResult SetViewport(const D3DVIEWPORT9 *viewport) override;
        RenderResult Reset(D3DPRESENT_PARAMETERS *parameters) override;
        RenderResult GetRenderTargetData(IDirect3DSurface9 *render_target, IDirect3DSurface9 *dest) override;
        /// A render target's pixels are the framebuffer's until they are read back, so the base
        /// class's CPU blit is only correct after a download.  Textures are already current.
        RenderResult StretchRect(IDirect3DSurface9 *source, const RenderRect *source_rect,
                IDirect3DSurface9 *dest, const RenderRect *dest_rect, D3DTEXTUREFILTERTYPE filter) override;
        /// The same blit, for a destination the engine never draws into (a shadow texture): D3D9's
        /// CopyRects could copy a render target into any surface, and doing it here keeps the
        /// shadow pass off the CPU read-back path.
        RenderResult CopyRenderTargetRect(IDirect3DSurface9 *source, const RenderRect *source_rect,
                IDirect3DSurface9 *dest, const RenderRect *dest_rect) override;
        RenderResult UpdateSurface(IDirect3DSurface9 *source, const RenderRect *source_rect,
                IDirect3DSurface9 *dest, const RenderPoint *dest_point) override;
        RenderResult GetFrontBufferData(unsigned int swap_chain, IDirect3DSurface9 *dest) override;
        RenderResult TestCooperativeLevel() override;

private:
        bool Bind_Target(std::string &refusal);
        /// Applies the context's capability record to the resource registry and the state cache.
        void Apply_Context_Capabilities();
        void Apply_State();
        void Apply_Scissor_State();
        /// A newly made private depth renderbuffer starts undefined.  D3D9's shared depth surface does
        /// not; clearing it to 1.0 is the only safe value before the first draw.
        void Clear_Fresh_Target_Depth();
        /// D3D9's Present does not composite the back-buffer alpha.  If the SDL/EGL config has an
        /// alpha channel, leave it opaque so the Android compositor cannot make the window translucent.
        void Make_Default_Opaque();
        /// Caches GL_RED_BITS, GL_GREEN_BITS, GL_BLUE_BITS, GL_ALPHA_BITS once per surface generation.
        void Refresh_Buffer_Bits();
        /// Clears the default framebuffer to black before a scaled present writes a letterboxed frame,
        /// so the bars cannot retain the previous frame.
        void Clear_Default_Colour();
        /// Clears only the letterbox/pillarbox bars around the direct-path frame.  A direct-path
        /// frame is drawn straight into the default framebuffer, so D3D9's Clear (which is limited
        /// to the logical viewport) never touches the bars.
        void Clear_Default_Bars();
        /// True when the EGL default framebuffer can hold the depth/stencil storage the bound D3D9
        /// depth surface requires.  A 565/444 colour config can still have no depth, and a direct
        /// draw then silently loses depth testing.
        bool Default_Depth_Usable(IDirect3DSurface9 *depth, bool &needsStencil) const;
        /// Logs the logical back buffer, SDL window points, drawable pixels, viewport and target once
        /// per distinct combination.  A mismatch here is a scale/crop report, not a guess.
        void Report_Frame_Target();
        bool Validate_State(std::string &refusal) const;
        bool Bind_Constants(const GlesProgram &program, bool engine_vertex, bool engine_pixel,
                const SdlVertexConstants &vertex, const SdlPixelConstants &pixel, std::string &refusal);
        bool Bind_Textures(const GlesProgram &program, std::string &refusal);
        /// The opaque white D3D9 leaves in a sampled stage the draw left empty.  Made once, on first
        /// use; a new context makes a new one.
        GLuint White_Texture(std::string &refusal);
        bool Ensure_Context(std::string &refusal);
        /// The frame the device is building: presents are counted as they are entered, so between
        /// one present and the next the frame under construction is the count plus one.
        unsigned long long Current_Frame() const { return (unsigned long long)PresentCount + 1; }
        bool Is_Gpu_Surface(IDirect3DSurface9 *surface) const;
        /// A render-target copy kept on the GPU with glBlitFramebuffer.  False when the source, the
        /// destination or the driver cannot do it, in which case the caller takes the CPU path.
        /// `destination_is_target` is D3D9's StretchRect rule (the destination must be something the
        /// device draws into); a CopyRects replacement has no such rule, so it passes false.
        bool Blit_To_Target(IDirect3DSurface9 *source, const RenderRect *source_rect, IDirect3DSurface9 *dest,
                const RenderRect *dest_rect, D3DTEXTUREFILTERTYPE filter, bool destination_is_target = true);
        /// Queries SDL for the window's point size, the surface's drawable pixels and the display
        /// orientation associated with this window, and stores them.  Called at frame start and
        /// after any surface event.  Returns false when the surface has no size yet.
        bool Update_Surface_Dimensions();
        /// Validates the cached dimensions for the frame about to be drawn: consumes the platform's
        /// surface-event counter, and reads SDL/EGL only when something invalidated the cache.
        /// Every draw in a frame after the first reuses the answer; a frame boundary is the first
        /// draw/clear after a present.  Returns false only when the surface still has no size.
        bool Ensure_Surface_Dimensions();
        /// Drops the cached dimensions after a resize event, a context re-creation or a reset.
        /// Rate-limits its own log line so a storm of events cannot flood a phone log.
        void Invalidate_Surface_Dimensions(const char *reason);
        /// The active draw target's geometry: the actual pixel size and where the logical render
        /// target lands inside it.  A back-buffer FBO and a custom FBO fill their target; the
        /// default framebuffer may need a letterbox and is the only case that differs.
        void Set_Target_Geometry(bool default_framebuffer);
        /// Maps a D3D9 top-left rectangle from the logical render target into the active GL target.
        GlesRect Map_Target_Rect(const GlesRect &rectangle) const;
        /// Applies the surface rotation to a rectangle already in the target canvas, returning
        /// the GLES bottom-left rectangle.  Exactly once per frame.
        GlesRect Target_Rect_To_GL(const GlesRect &rectangle) const;
        /// The drawable (surface) width and height after rotation, for the present blit.
        void Drawable_Rotated(unsigned &w, unsigned &h) const;
        /// Presents an offscreen frame through a full-target textured triangle when the surface is
        /// rotated.  glBlitFramebuffer cannot rotate; refusing the frame was not a presentation.
        /// `sourceRect` is in source top-left pixels and `destination` is GL bottom-left pixels.
        bool Present_Rotated(GLuint source, unsigned sourceWidth, unsigned sourceHeight,
                const GlesRect &sourceRect, const GlesRect &destination);
        bool Ensure_Present_Program(std::string &refusal);

        /// The framebuffer the back buffer is drawn into: 0 when the frame is the surface's own
        /// size and goes straight to the default framebuffer, otherwise the offscreen target, made
        /// again when the frame's size changes.  A target that cannot be completed returns 0 so the
        /// frame is still drawn through the default framebuffer's letterboxed placement rather than
        /// not drawn.
        /// The offscreen back-buffer target.  `depth` is the D3D9 depth surface that must be attached;
        /// a custom DepthStencil forces an offscreen target because the EGL default framebuffer's depth
        /// is not that surface.  A refusal is returned in `refusal` (NULL for a direct-path query);
        /// 0 with an empty refusal is the legitimate direct default-framebuffer path.
        GLuint Back_Target(std::string *refusal = NULL, IDirect3DSurface9 *depth = NULL,
                bool force_offscreen = false);
        void Release_Back_Target();
        void Report_Context_Loss(const char *where);
        /// Uploads a constant block only when its bytes differ from the last upload of that block,
        /// and with glBufferSubData rather than a fresh store: the block is never resized in practice.
        bool Upload_Constants_Ring(GLuint buffer, GLuint slot, const void *data, GLsizeiptr bytes,
                std::vector<unsigned char> &uploaded, bool &valid, bool &referenced, std::string &refusal);
        bool Upload_Constants(GLuint buffer, GLuint slot, const void *data, size_t bytes,
                std::vector<unsigned char> &uploaded, bool &valid, bool &referenced, std::string &refusal);
        bool Make_Constant_Buffers();
        /// Scans the exact indices a draw reads, with a version/lifetime cache.  When `rewritten` is
        /// non-null it also receives the BaseVertex-applied 32-bit fallback list.
        bool Scan_Indexed_Draw(PosixIndexBuffer9 *indices, unsigned indexSize, unsigned indexCount,
                unsigned startIndex, int baseVertex, std::vector<unsigned> *rewritten,
                unsigned &minVertex, unsigned &maxVertex, std::string &refusal);
        /// Uploads a transient index list (flat ordering or BaseVertex fallback) transactionally.
        bool Upload_Index_List(GLuint &buffer, const std::vector<unsigned> &indices, const char *operation,
                GLsizei &count, std::string &refusal,
                size_t *ringOffset = NULL);
        bool Flat_Shading_Unobservable() const;
        /// Ends the frame's counters at the swap, where a frame really ends.
        void Collect_Counters();
        /// The draw's texture units: phase A records each resolved stage, phase B binds them.
        GlesStageBindings StageBindings;
        /// The last resolved answer per stage.  A run of draws that samples the same textures with
        /// the same sampler states (terrain tiles, road decals) skips the per-stage resolution:
        /// Resources->Texture, the filter/address translation and the mip plan are not repeated.
        /// The key carries the texture's lifetime and the sum of every level's write version, so a
        /// texture that is written or recycled is resolved again.  The table is dropped when the
        /// GL context is replaced, because the names belong to the old one.
        struct Stage_Resolution
        {
                IDirect3DBaseTexture9 *Texture = NULL;
                PosixResourceLifetime Lifetime = 0;
                uint64_t Version = 0;
                unsigned LevelCount = 0;
                RenderUInt32 Usage = 0;
                D3DFORMAT Format = D3DFMT_UNKNOWN;
                bool EnginePixel = false;
                RenderUInt32 Sampler[SAMPLER_STATE_COUNT] = {};
                GLuint Name = 0;
                bool Filtered = false;
                unsigned SampledLevels = 0;
                bool Valid = false;
        };
        Stage_Resolution StageResolutions[SAMPLER_COUNT];
        void Clear_Stage_Resolutions();
        std::set<std::string> UnsupportedSeen;
        /// The classified shader failures: the dedup key is (status, stage, program), so a draw that
        /// fails every frame prints once, not once a frame.
        GlesShaderFailureLog ShaderFailures;
        /// The shader cache's build reporter: names the one program build that cost the most.
        static void Build_Reported(void *user, const char *key, double generate_ms, double translate_ms,
                double compile_ms, double link_ms);
        /// Prints a milestone once, to stderr and - on Android - to the launcher's log tag.
        void Milestone(const GlesMilestone &line);
        /// A context became current: on the first one and on each re-creation after a loss.
        void Report_Context_Ready(const char *how);
        /// Reads a few blocks of the frame that is about to be swapped: is there anything but black?
        /// One-shot by contract - called while the frame sample is armed, never per frame.
        bool Sample_Frame(GLuint target, std::string &text);
        /// A refusal from the draw path: the shared counter, and the first of each reason named once.
        void Refuse(const std::string &reason);
        /// Records a classified shader failure; the one-line record is printed the first time this
        /// (status, stage, program) is seen, never per draw.
        void Record_Shader_Failure(GlesShaderStatus status, GlesShaderStage stage,
                const std::string &program, const std::string &reason,
                const std::string &log = std::string());
        /// Records an engine shader with no GLES transcription at bind time, where its name is known.
        void Record_Bound_Shader(const void *shader, GlesShaderStage stage);
        /// A D3D9 state combination with no GLES equivalent, named once per session.
        void Report_Unsupported(const char *what);
        /// Drains and reports a GL error at a named site.  The first error of each site is printed;
        /// later ones are counted.  Called only on the first few draws/presents unless
        /// ZH_GLES_GPU_ERRORS is set, so it is diagnostic without becoming a per-draw stall.  False
        /// means an error was found; `refusal`, when given, names the error and the site.
        bool Check_Gpu_Error(const char *where, std::string *refusal = NULL);

        GlesContext Gl;
        /// The one state cache: every state change and binding in this backend goes through it.
        GlesState State;
        GlesProfiler Profiler;
        GlesShaders *Shaders;
        GlesResources *Resources;
        GLuint VertexUniformBuffer;
        GLuint PixelUniformBuffer;
        /// The constant blocks stream through one ring per slot (0 vertex, 1 pixel): each changed
        /// block is written once, unsynchronized, at a fresh aligned offset and bound with
        /// glBindBufferRange.  The store is orphaned only when the ring wraps, instead of the old
        /// glBufferData re-specification on every draw that changed a constant.
        bool ConstantRing;
        GLsizeiptr ConstantRingCapacity;
        GLintptr ConstantRingAlignment;
        GLintptr ConstantRingHead[2];
        GLintptr ConstantRingOffset[2];
        GLsizeiptr ConstantRingSize[2];
        unsigned ConstantRingWraps;
        /// The persistent streaming rings (vertex, index, constant).  Off when the driver lacks
        /// GL_EXT_buffer_storage or ZH_GLES_STREAM_RING=0; the older per-buffer paths then run.
        GlesStreamRing VertexRing, IndexRing, UniformRing;
        bool ConstantRingFromStream[2];
        unsigned long long ConstantRingStreamAdvance[2];
        bool StreamRingTried;
        bool StreamRingEnabled;
        bool Make_Stream_Rings();
        GLuint Resolve_Vertex_Buffer(PosixVertexBuffer9 *buffer);
        /// The constant block written into the persistent ring; false when the ring is off or full.
        bool Stream_Constants(GLuint slot, const void *data, GLsizeiptr glBytes,
                std::vector<unsigned char> &uploaded, bool &valid, bool &referenced);
        bool Make_Stream_Ring(GlesStreamRing &ring, GLenum target, size_t segmentBytes);
        void Release_Stream_Ring(GlesStreamRing &ring, bool contextAlive);
        void Advance_Stream_Ring(GlesStreamRing &ring);
        /// Copies `bytes` into the ring at an `align`-aligned offset; false if it cannot fit.
        bool Stream_Write(GlesStreamRing &ring, const void *source, size_t bytes, size_t align, size_t &offset);
        double FrameVertexMs, FrameIndexMs, FrameCallMs;
        double SessionVertexMs, SessionIndexMs, SessionCallMs;
        unsigned FrameRingDraws;
        unsigned FlatElidedDraws;
        bool InvalidateDefaultDepth;
        bool FrameReady;
        unsigned FrameWidth;
        unsigned FrameHeight;
        /// The actual GL target pixels and the placement of the logical frame in them.  These are
        /// set by Bind_Target and used by the viewport, scissor, clear and present paths, so a
        /// logical 1920x1080 frame can be letterboxed on a 2390x1077 drawable without a hardcoded
        /// size or a second EGL surface.
        unsigned TargetWidth;
        unsigned TargetHeight;
        GlesRect TargetPlacement;
        bool TargetPlacementKnown;

        /// The SDL window in points.  It is not the drawable in pixels and not the logical back
        /// buffer, and is reported separately so a density/inset mismatch is visible.
        unsigned WindowWidth;
        unsigned WindowHeight;
        /// SDL_GetWindowSizeInPixels.  Kept only for the diagnostic; it is not authoritative when
        /// it disagrees with the EGL surface, which is what GL actually draws into.
        unsigned SdlDrawableWidth;
        unsigned SdlDrawableHeight;
        /// The actual EGL/GL drawable pixels, queried from the draw surface.  Separate from
        /// FrameWidth/FrameHeight (the logical back buffer) so rotation and letterboxing can be
        /// computed exactly once, in one place.
        unsigned DrawableWidth;
        unsigned DrawableHeight;
        /// The display's natural-to-current delta, reported separately from the surface rotation.
        unsigned DisplayRotation;
        /// SDL's natural and current display orientations in degrees (0/90/180/270), or -1 when SDL
        /// does not know.  Reported with the delta so a capture can tell "the panel is portrait-
        /// native and the display is landscape" from "the display is landscape-native".
        int NaturalOrientationDegrees;
        int CurrentOrientationDegrees;
        /// Clockwise turn the renderer applies to the logical frame so it matches the drawable.
        /// It is zero when the logical and drawable orientations already agree: Android/SDL have
        /// already oriented the SurfaceView, and applying the display delta again double-rotates it.
        unsigned SurfaceRotation;
        bool SurfaceRotationKnown;
        bool RotationUnknownReported;
        /// True only while the default framebuffer is the draw target.  Render targets hold logical
        /// D3D9 pixels and must not be rotated; the transform belongs to the window's presentation.
        bool SurfaceRotationApplies;
        /// Incremented whenever the actual drawable size or effective rotation changes.  The
        /// diagnostic and the target cache use it to distinguish a new surface from a stale one.
        unsigned SurfaceGeneration;
        /// Cached GL buffer bit counts per surface generation, to avoid repeated GetIntegerv calls.
        GLint CacheRedBits;
        GLint CacheGreenBits;
        GLint CacheBlueBits;
        GLint CacheAlphaBits;
        unsigned BitsGeneration;
        bool BitsValid;
        /// Whether the dimensions above may be used, and how often they were read and dropped.
        /// A draw is not a frame: the device validates once per frame boundary, so a frame's
        /// thousands of draws share one read of SDL and EGL.
        GlesSurfaceCache SurfaceCache;
        /// True between the first draw/clear of a frame and the present that closes it.
        bool FrameInProgress;
        /// eglQuerySurface pairs issued, counted where they are issued so the cost is visible.
        unsigned EglQueries;
        /// How many invalidation lines were printed; the log is capped, the counter is not.
        unsigned SurfaceInvalidationsLogged;
        /// The frame of the last periodic re-read, so a change no event reported is still seen.
        unsigned long long LastSurfaceSafetyFrame;
        /// Cumulative wall-clock frame processing and swap time over the session, in milliseconds.
        /// These are CPU-observed spans (the same two the profiler uses), never GPU time.
        double CpuMillisecondsTotal;
        double SwapMillisecondsTotal;
        /// True once Apply_State has set a viewport for the current target; startup diagnostics
        /// must not compare GL's default viewport with the engine's target before this.
        bool ViewportApplied;
        /// The last present rectangles, in their own spaces, for the diagnostic.
        GlesRect PresentSourceRect;
        GlesRect PresentDestinationRect;
        /// The last drawable/SDL/EGL tuple reported, so a mismatch is logged once per change.
        std::string ReportedSurfaceTuple;
        /// The cached-state key the frame-target line was last read for: the GL queries behind it
        /// run only when the key changes, never once per frame.
        std::string ReportedFrameTargetKey;
        /// The presentation program for a rotated offscreen target.  Built lazily; zero means it
        /// has not been built or the driver refused it.
        GLuint PresentProgram;
        GLint PresentSampler;
        GLint PresentUvX;
        GLint PresentUvY;
        GLint PresentUvOffset;
        bool PresentProgramTried;
        std::string PresentProgramRefusal;

        /// The frame's own framebuffer, used only when the game's back buffer is not the window's
        /// size or a custom DepthStencil must be attached: GLES presents whatever the default
        /// framebuffer holds at the surface's size, with no scaling of its own, so a frame asked for
        /// with -xres/-yres is drawn here and blitted to the default framebuffer at the drawable's
        /// size.  All zero is the direct path, which is what a frame at the surface's size takes - no
        /// copy, no extra target.
        GLuint BackTarget;
        /// The shared depth renderbuffer attached to BackTarget.  It is registry-owned; this
        /// device holds one reference through BackTargetDepthKey and never deletes the name itself.
        GLuint BackTargetDepth;
        /// The surface, its lifetime and this target's size: the same depth surface used at another
        /// size is a different renderbuffer, so the key has to carry the size.
        Gles_Depth_Key BackTargetDepthKey;
        GLuint BackTargetColour;
        unsigned BackTargetWidth;
        unsigned BackTargetHeight;
        /// The surface generation that produced this target.  A resized/recreated surface must not
        /// reuse an FBO made for the previous drawable, but Present still needs the frame that was
        /// actually drawn into it.
        unsigned BackTargetGeneration;
        /// Whether the back target's depth attachment also has stencil.  A driver that rejected a
        /// packed depth/stencil renderbuffer was given depth-only storage instead.
        bool BackTargetHasStencil;
        /// The target the frame's back-buffer draws actually used.  0 means the default framebuffer,
        /// and a non-zero value is the offscreen target that was drawn into.  Present and the frame
        /// sample read this rather than asking for a new target after the draws.
        GLuint FrameBackTarget;
        bool FrameBackTargetKnown;
        /// The depth storage the frame's target uses: the D3D9 surface, the target size, the format
        /// and stencil, exactly the registry key.  Invalid means the target has no depth attachment;
        /// the EGL default framebuffer's own depth is not a registry entry and is reported as such.
        Gles_Depth_Key FrameDepthKey;
        /// How many times an existing back-buffer target had to be released and made again.  A target
        /// rebuilt every frame is the resource churn RAW 01 removed, made countable.
        unsigned BackTargetRebuilds;

        // The constant blocks' last uploaded bytes, so an unchanged draw uploads nothing.
        std::vector<unsigned char> VertexUploaded;
        std::vector<unsigned char> PixelUploaded;
        /// The last fixed-function constant blocks built, and the state serial they were built
        /// from.  A terrain pass changes none of the inputs between tiles, so the matrix, light and
        /// material work happens once instead of once per tile.  The upload byte comparison above
        /// still decides whether the GPU store changes.
        SdlVertexConstants CachedVertexConstants;
        SdlPixelConstants CachedPixelConstants;
        GlesConstantMemo ConstantMemo;
        /// An engine pixel program declares the whole CombinerConstants block, whose first three
        /// fields are the fixed-function pixel block.  The device fills those and zeroes the rest.
        std::vector<unsigned char> EnginePixelBlock;
        bool VertexUploadedValid;
        bool PixelUploadedValid;
        /// A draw was issued that reads the block since it was last uploaded: a change then has to
        /// re-specify the store rather than write into it while the GPU may still read it.
        bool VertexReferenced;
        bool PixelReferenced;
        /// The user-vertex buffer was drawn from since its last upload, same rule as above.
        bool UpReferenced;
        /// The program whose sampler uniforms are already set: they are per program, so one draw in
        /// a run of draws with the same program sets them once.
        GLuint SamplerProgram;

        // What the profiler's deltas are taken against.
        unsigned LastStateChanges;
        unsigned LastStateSuppressed;
        unsigned LastTextureBinds;
        unsigned LastUnitSwitches;
        unsigned LastProgramSwitches;
        unsigned LastTargetSwitches;
        unsigned LastTextureBytes;
        unsigned LastBufferBytes;
        unsigned LastProgramsBuilt;
        unsigned LastProgramLookups;
        unsigned LastProgramHits;
        unsigned LastProgramMisses;
        unsigned LastProgramMapHits;
        double LastProgramLookupMs;
        double LastProgramGenerateMs;
        double LastProgramTranslateMs;
        double LastProgramCompileMs;
        double LastProgramLinkMs;
        double FrameCpuStart;   ///< seconds, at the frame's first state work
        // Slow-frame breakdown, always on: where a long frame's wall time went (inside the GLES
        // draw path versus the engine around it).  Reported only for frames over the threshold.
        RenderResult Gpu_Draw_Body(const DrawCall &call);
        void Report_Slow_Frame(double cpu_ms, double swap_ms, double swap_end);
        double LastSwapEnd;         ///< seconds, when the previous swap returned
        // 60 Hz presentation pacing (Pace_Present): logic 30 Hz, units blended to the picture rate.
        double Pace_Present();
        double PacedSwapEnd;
        double PacedMilliseconds;
        unsigned PacedPresents;
        unsigned PacedNotes;
        double LastPaceMs;
        double SessionDrawMs, SessionTextureMs, SessionProgramMs, SessionConstantMs, SessionLogicMs;
        double FrameDrawMs;         ///< ms inside Gpu_Draw this frame
        double FrameProgramMs;      ///< ms of that in program lookup/build
        double FrameConstantMs;     ///< ms of that in state apply + constant upload
        double FrameTextureMs;      ///< ms of that in texture bind/upload
        double FrameWorstDrawMs;    ///< the slowest single draw this frame
        unsigned FrameWorstDrawFvf;
        unsigned FrameWorstDrawPrims;
        unsigned FrameWorstDrawVerts;
        unsigned FrameDraws;
        unsigned LastTexturesUploaded;
        unsigned SlowFrames;
        unsigned SlowFrameReports;
        struct GlesFrameStats FrameWork;

        // A transient buffer for DrawPrimitiveUP's user vertices, re-used rather than re-made.
        GLuint UpVertexBuffer;
        size_t UpVertexCapacity;
        // The opaque white a sampled stage the draw left empty would sample as in D3D9.
        GLuint WhiteTexture;

        // A flat-shaded draw's reversed primitive order is uploaded here and drawn as index lists,
        // so the GLES last-vertex flat convention provokes D3D9's first vertex.  Re-used, and reset
        // when the context is replaced because the name belongs to the old context.
        GLuint FlatIndexBuffer;
        // A non-flat draw's BaseVertex-applied index list when glDrawElementsBaseVertex is absent.
        // Separate from FlatIndexBuffer because a flat draw's order must not be overwritten by a
        // following non-flat draw's fallback (or the reverse).
        GLuint RewrittenIndexBuffer;
        // The last validated index range.  The key includes the CPU shadow version and the resource
        // lifetime, so a recycled address or an edited index buffer cannot reuse a stale answer.
        const void *IndexScanStorage;
        unsigned long long IndexScanLifetime;
        uint32_t IndexScanVersion;
        unsigned IndexScanLength;
        unsigned IndexScanIndexSize;
        unsigned IndexScanStartIndex;
        unsigned IndexScanIndexCount;
        int IndexScanBaseVertex;
        bool IndexScanCached;
        bool IndexScanValid;
        unsigned IndexScanMinVertex;
        unsigned IndexScanMaxVertex;
        unsigned IndexScanInvalidIndex;
        int64_t IndexScanInvalidFinalVertex;
        std::string IndexScanRefusal;
        /// Whether the current draw's triangles were rewritten; Apply_State flips the front face for it.
        bool ReversedPrimitiveOrder;
        unsigned Draws;

        /// What the session submitted, split by the only categories the device can tell apart
        /// without an engine-side tag: the terrain FVFs, the water program keys, the sun capture,
        /// pretransformed UI vertices, and everything else.  This is the draw-category evidence the
        /// 892-draw session could not provide.
        unsigned long long TerrainDraws;
        unsigned long long ModelDraws;
        unsigned long long WaterDraws;
        unsigned long long ShadowDraws;
        unsigned long long UiDraws;
        /// Session totals for the blocking GPU readback (GetRenderTargetData and the default-target
        /// read), kept beside the draw counters so the summary can say how much CPU time the
        /// synchronisation cost.  CPU-observed spans, not GPU time.
        unsigned long long ReadbackCount;
        unsigned long long ReadbackBytesTotal;
        double ReadbackMillisecondsTotal;
        double ReadbackMaxMilliseconds;
        /// A lost context is reported once, not once per frame, until it is re-created.
        bool LossReported;
        std::map<std::string, unsigned> Refusals;
        /// GL errors seen at each diagnostic site; the value is the count, printed only on the first.
        std::map<std::string, unsigned> GpuErrors;

        GlesMilestones Milestones;
        /// Counts the contexts this device has made current, so a recovery is not read as the first.
        unsigned ContextSerial;
        /// Armed by Reset, disarmed by the next present: one sample per context, never per frame.
        bool FrameSampleArmed;
        /// How many surface resets the device has made: a recovery is the second or later one.
        unsigned Resets;
        /// The last frame-target combination printed, so the diagnostic is not a per-frame line.
        std::string ReportedFrameTarget;
        /// Opt-in `ZH_GLES_DIAGNOSTICS` record: counters, state and viewport, never a per-draw query.
        bool DiagnosticsEnabled;
        unsigned DiagnosticInterval;
        void Report_Diagnostics(const char *where);
        /// A zero-sized drawable is reported once, not once per frame while the surface is pending.
        bool DrawableMissingReported;
        /// When the device was made: the cold start's own elapsed time is measured from here.
        double SessionStart;
};

#endif // GLESDEVICE9_H
