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
#include "GlesContext.h"
#include "GlesResources.h"
#include "GlesShaders.h"

#include <map>
#include <string>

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

        RenderResult Gpu_Draw(const DrawCall &call) override;
        RenderResult Clear(RenderUInt32 count, const D3DRECT *rects, RenderUInt32 flags, D3DCOLOR color, float z,
                RenderUInt32 stencil) override;
        RenderResult Present(const RenderRect *source, const RenderRect *dest, RenderWindow override_window,
                const void *dirty_region) override;
        RenderResult Reset(D3DPRESENT_PARAMETERS *parameters) override;
        RenderResult GetRenderTargetData(IDirect3DSurface9 *render_target, IDirect3DSurface9 *dest) override;
        /// A render target's pixels are the framebuffer's until they are read back, so the base
        /// class's CPU blit is only correct after a download.  Textures are already current.
        RenderResult StretchRect(IDirect3DSurface9 *source, const RenderRect *source_rect,
                IDirect3DSurface9 *dest, const RenderRect *dest_rect, D3DTEXTUREFILTERTYPE filter) override;
        RenderResult UpdateSurface(IDirect3DSurface9 *source, const RenderRect *source_rect,
                IDirect3DSurface9 *dest, const RenderPoint *dest_point) override;
        RenderResult GetFrontBufferData(unsigned int swap_chain, IDirect3DSurface9 *dest) override;
        RenderResult TestCooperativeLevel() override;

private:
        bool Bind_Target(std::string &refusal);
        void Apply_State();
        void Bind_Constants(const GlesProgram &program, bool engine_vertex, bool engine_pixel,
                const SdlVertexConstants &vertex, const SdlPixelConstants &pixel);
        void Bind_Textures(const GlesProgram &program);
        bool Ensure_Context(std::string &refusal);
        bool Is_Gpu_Surface(IDirect3DSurface9 *surface) const;
        void Report_Context_Loss(const char *where);

        GlesContext Gl;
        GlesShaders *Shaders;
        GlesResources *Resources;
        GLuint VertexUniformBuffer;
        GLuint PixelUniformBuffer;
        bool FrameReady;
        unsigned FrameWidth;
        unsigned FrameHeight;

        // The last state applied, so a draw skips the GL calls that would not change anything.
        struct AppliedState
        {
                bool Blend = false, Depth = false, Cull = false, Stencil = false, Offset = false;
                GLenum Source = 0, Destination = 0, SourceAlpha = 0, DestinationAlpha = 0;
                GLenum BlendEquation = 0, DepthFunction = 0;
                GLboolean DepthWrite = GL_TRUE;
                GLenum CullFace = 0;
                GLboolean ColourMask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
                GLfloat OffsetFactor = 0.0f, OffsetUnits = 0.0f;
                GLuint Program = 0;
                GLint Viewport[4] = { -1, -1, -1, -1 };
                GLfloat DepthRange[2] = { 0.0f, 1.0f };
                bool Valid = false;
        } Applied;

        // A transient buffer for DrawPrimitiveUP's user vertices, re-used rather than re-made.
        GLuint UpVertexBuffer;
        size_t UpVertexCapacity;
        unsigned Draws;
        /// A lost context is reported once, not once per frame, until it is re-created.
        bool LossReported;
        std::map<std::string, unsigned> Refusals;
};

#endif // GLESDEVICE9_H
