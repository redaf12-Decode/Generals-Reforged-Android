// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GLES device.  See GlesDevice9.h.

#include "GlesDevice9.h"
#include "PosixD3D9Caps.h"

#include "PosixResources9.h"
#include "SdlConstants.h"
#include "engineshader.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

namespace {

unsigned vertex_count(D3DPRIMITIVETYPE type, unsigned primitives)
{
        switch (type) {
        case D3DPT_POINTLIST: return primitives;
        case D3DPT_LINELIST: return primitives * 2;
        case D3DPT_LINESTRIP: return primitives + 1;
        case D3DPT_TRIANGLELIST: return primitives * 3;
        case D3DPT_TRIANGLESTRIP: return primitives + 2;
        case D3DPT_TRIANGLEFAN: return primitives + 2;
        default: return 0;
        }
}

GLenum primitive_mode(D3DPRIMITIVETYPE type)
{
        switch (type) {
        case D3DPT_POINTLIST: return GL_POINTS;
        case D3DPT_LINELIST: return GL_LINES;
        case D3DPT_LINESTRIP: return GL_LINE_STRIP;
        case D3DPT_TRIANGLELIST: return GL_TRIANGLES;
        case D3DPT_TRIANGLESTRIP: return GL_TRIANGLE_STRIP;
        case D3DPT_TRIANGLEFAN: return GL_TRIANGLE_FAN;
        default: return GL_TRIANGLES;
        }
}

GLenum blend_factor(RenderUInt32 blend)
{
        switch (blend) {
        case D3DBLEND_ZERO: return GL_ZERO;
        case D3DBLEND_ONE: return GL_ONE;
        case D3DBLEND_SRCCOLOR: return GL_SRC_COLOR;
        case D3DBLEND_INVSRCCOLOR: return GL_ONE_MINUS_SRC_COLOR;
        case D3DBLEND_SRCALPHA: return GL_SRC_ALPHA;
        case D3DBLEND_INVSRCALPHA: return GL_ONE_MINUS_SRC_ALPHA;
        case D3DBLEND_DESTALPHA: return GL_DST_ALPHA;
        case D3DBLEND_INVDESTALPHA: return GL_ONE_MINUS_DST_ALPHA;
        case D3DBLEND_DESTCOLOR: return GL_DST_COLOR;
        case D3DBLEND_INVDESTCOLOR: return GL_ONE_MINUS_DST_COLOR;
        case D3DBLEND_SRCALPHASAT: return GL_SRC_ALPHA_SATURATE;
        default: return GL_ONE;
        }
}

GLenum blend_equation(RenderUInt32 op)
{
        switch (op) {
        case D3DBLENDOP_ADD: return GL_FUNC_ADD;
        case D3DBLENDOP_SUBTRACT: return GL_FUNC_SUBTRACT;
        case D3DBLENDOP_REVSUBTRACT: return GL_FUNC_REVERSE_SUBTRACT;
        case D3DBLENDOP_MIN: return GL_MIN;
        case D3DBLENDOP_MAX: return GL_MAX;
        default: return GL_FUNC_ADD;
        }
}

GLenum depth_function(RenderUInt32 compare)
{
        switch (compare) {
        case D3DCMP_NEVER: return GL_NEVER;
        case D3DCMP_LESS: return GL_LESS;
        case D3DCMP_EQUAL: return GL_EQUAL;
        case D3DCMP_LESSEQUAL: return GL_LEQUAL;
        case D3DCMP_GREATER: return GL_GREATER;
        case D3DCMP_NOTEQUAL: return GL_NOTEQUAL;
        case D3DCMP_GREATEREQUAL: return GL_GEQUAL;
        case D3DCMP_ALWAYS: return GL_ALWAYS;
        default: return GL_LEQUAL;
        }
}

GLenum stencil_operation(RenderUInt32 op)
{
        switch (op) {
        case D3DSTENCILOP_KEEP: return GL_KEEP;
        case D3DSTENCILOP_ZERO: return GL_ZERO;
        case D3DSTENCILOP_REPLACE: return GL_REPLACE;
        case D3DSTENCILOP_INCRSAT: return GL_INCR;
        case D3DSTENCILOP_DECRSAT: return GL_DECR;
        case D3DSTENCILOP_INVERT: return GL_INVERT;
        case D3DSTENCILOP_INCR: return GL_INCR_WRAP;
        case D3DSTENCILOP_DECR: return GL_DECR_WRAP;
        default: return GL_KEEP;
        }
}

GLenum address_mode(RenderUInt32 address)
{
        switch (address) {
        case D3DTADDRESS_WRAP: return GL_REPEAT;
        case D3DTADDRESS_MIRROR: return GL_MIRRORED_REPEAT;
        case D3DTADDRESS_CLAMP: return GL_CLAMP_TO_EDGE;
        case D3DTADDRESS_BORDER: return GL_CLAMP_TO_EDGE;       // GLES has no border colour
        case D3DTADDRESS_MIRRORONCE: return GL_CLAMP_TO_EDGE;
        default: return GL_REPEAT;
        }
}

GLenum texture_filter(RenderUInt32 filter, bool mip)
{
        switch (filter) {
        case D3DTEXF_POINT: return mip ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST;
        case D3DTEXF_LINEAR: return mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR;
        case D3DTEXF_ANISOTROPIC: return mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR;
        default: return mip ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST;
        }
}

} // namespace

GlesDevice9::GlesDevice9(PosixDirect3D9 *adapter, RenderWindow window, const D3DPRESENT_PARAMETERS &parameters) :
        PosixDevice9(adapter, window, parameters),
        Shaders(NULL),
        Resources(NULL),
        VertexUniformBuffer(0),
        PixelUniformBuffer(0),
        FrameReady(false),
        FrameWidth(parameters.BackBufferWidth),
        FrameHeight(parameters.BackBufferHeight),
        UpVertexBuffer(0),
        UpVertexCapacity(0),
        Draws(0),
        LossReported(false)
{
}

GlesDevice9::~GlesDevice9()
{
        unsigned built = 0, refused = 0;
        if (Shaders != NULL) {
                built = Shaders->Programs_Built();
                refused = Shaders->Programs_Refused();
        }
        if (Resources != NULL) {
                Resources->Release_All();
                delete Resources;
                Resources = NULL;
        }
        if (Shaders != NULL) {
                Shaders->Release_All();
                delete Shaders;
                Shaders = NULL;
        }
        if (Gl.Valid()) {
                GlesApi &api = Gl.Api();
                if (UpVertexBuffer != 0) api.DeleteBuffers(1, &UpVertexBuffer);
                if (VertexUniformBuffer != 0) api.DeleteBuffers(1, &VertexUniformBuffer);
                if (PixelUniformBuffer != 0) api.DeleteBuffers(1, &PixelUniformBuffer);
        }
        Gl.Destroy();
        if (Draws != 0 || !Refusals.empty()) {
                fprintf(stderr, "GlesDevice9: %u draws, %u presents, %u programs built, %u refused\n", Draws, PresentCount,
                        built, refused);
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
        Shaders = new GlesShaders(Gl.Api());
        Resources = new GlesResources(Gl.Api());
        GlesApi &api = Gl.Api();
        api.GenBuffers(1, &VertexUniformBuffer);
        api.BindBuffer(GL_UNIFORM_BUFFER, VertexUniformBuffer);
        api.BufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)sizeof(SdlVertexConstants), NULL, GL_DYNAMIC_DRAW);
        api.BindBufferBase(GL_UNIFORM_BUFFER, 0, VertexUniformBuffer);
        api.GenBuffers(1, &PixelUniformBuffer);
        api.BindBuffer(GL_UNIFORM_BUFFER, PixelUniformBuffer);
        api.BufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)sizeof(SdlPixelConstants), NULL, GL_DYNAMIC_DRAW);
        api.BindBufferBase(GL_UNIFORM_BUFFER, 1, PixelUniformBuffer);
        api.BindBuffer(GL_UNIFORM_BUFFER, 0);
        FrameWidth = Parameters.BackBufferWidth;
        FrameHeight = Parameters.BackBufferHeight;
        FrameReady = true;
        fprintf(stderr, "GlesDevice9: OpenGL ES %d.%d, %s / %s (%s)\n", Gl.MajorVersion(), Gl.MinorVersion(),
                Gl.Vendor(), Gl.Renderer(), Gl.Version());
        return D3D_OK;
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
        // A new context has no objects; the caches hold names from the old one.
        if (Shaders != NULL) Shaders->Release_All();
        if (Resources != NULL) Resources->Release_All();
        GlesApi &api = Gl.Api();
        api.GenBuffers(1, &VertexUniformBuffer);
        api.BindBuffer(GL_UNIFORM_BUFFER, VertexUniformBuffer);
        api.BufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)sizeof(SdlVertexConstants), NULL, GL_DYNAMIC_DRAW);
        api.BindBufferBase(GL_UNIFORM_BUFFER, 0, VertexUniformBuffer);
        api.GenBuffers(1, &PixelUniformBuffer);
        api.BindBuffer(GL_UNIFORM_BUFFER, PixelUniformBuffer);
        api.BufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)sizeof(SdlPixelConstants), NULL, GL_DYNAMIC_DRAW);
        api.BindBufferBase(GL_UNIFORM_BUFFER, 1, PixelUniformBuffer);
        api.BindBuffer(GL_UNIFORM_BUFFER, 0);
        FrameReady = true;
        return true;
}

bool GlesDevice9::Bind_Target(std::string &refusal)
{
        IDirect3DSurface9 *colour = RenderTargets[0];
        if (colour == NULL) {
                refusal = "no render target is bound";
                return false;
        }
        if (colour == BackBuffer) {
                Gl.Api().BindFramebuffer(GL_FRAMEBUFFER, 0);
                FrameWidth = Parameters.BackBufferWidth;
                FrameHeight = Parameters.BackBufferHeight;
                return true;
        }
        PosixSurface9 *surface = static_cast<PosixSurface9 *>(colour);
        const GLuint framebuffer = Resources->Framebuffer(colour, DepthStencil, surface->image().width(),
                surface->image().height(), refusal);
        if (framebuffer == 0) {
                return false;
        }
        Gl.Api().BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        FrameWidth = surface->image().width();
        FrameHeight = surface->image().height();
        return true;
}

void GlesDevice9::Apply_State()
{
        GlesApi &api = Gl.Api();
        const RenderUInt32 *state = RenderStates;

        // Blending.
        const bool blend = state[D3DRS_ALPHABLENDENABLE] != 0;
        const GLenum source = blend_factor(state[D3DRS_SRCBLEND]);
        const GLenum destination = blend_factor(state[D3DRS_DESTBLEND]);
        const bool separate = state[D3DRS_SEPARATEALPHABLENDENABLE] != 0;
        const GLenum sourceAlpha = separate ? blend_factor(state[D3DRS_SRCBLENDALPHA]) : source;
        const GLenum destinationAlpha = separate ? blend_factor(state[D3DRS_DESTBLENDALPHA]) : destination;
        const GLenum equation = blend_equation(state[D3DRS_BLENDOP]);
        const GLenum alphaEquation = separate ? blend_equation(state[D3DRS_BLENDOPALPHA]) : equation;
        if (blend) {
                api.Enable(GL_BLEND);
                api.BlendFuncSeparate(source, destination, sourceAlpha, destinationAlpha);
                api.BlendEquationSeparate(equation, alphaEquation);
        } else {
                api.Disable(GL_BLEND);
        }
        Applied.Blend = blend;

        // Depth.
        if (state[D3DRS_ZENABLE] != 0) {
                api.Enable(GL_DEPTH_TEST);
                api.DepthFunc(depth_function(state[D3DRS_ZFUNC]));
        } else {
                api.Disable(GL_DEPTH_TEST);
        }
        api.DepthMask(state[D3DRS_ZWRITEENABLE] != 0 ? GL_TRUE : GL_FALSE);

        // Stencil.
        if (state[D3DRS_STENCILENABLE] != 0) {
                api.Enable(GL_STENCIL_TEST);
                api.StencilFuncSeparate(GL_FRONT_AND_BACK, depth_function(state[D3DRS_STENCILFUNC]),
                        (GLint)(state[D3DRS_STENCILREF] & 0xFF), (GLuint)state[D3DRS_STENCILMASK]);
                api.StencilOpSeparate(GL_FRONT_AND_BACK, stencil_operation(state[D3DRS_STENCILFAIL]),
                        stencil_operation(state[D3DRS_STENCILZFAIL]), stencil_operation(state[D3DRS_STENCILPASS]));
                api.StencilMaskSeparate(GL_FRONT_AND_BACK, (GLuint)state[D3DRS_STENCILWRITEMASK]);
        } else {
                api.Disable(GL_STENCIL_TEST);
        }

        // Culling.  Direct3D's front face is clockwise; GLES's default is counter-clockwise.
        api.FrontFace(GL_CW);
        const RenderUInt32 cull = state[D3DRS_CULLMODE];
        if (cull == D3DCULL_NONE) {
                api.Disable(GL_CULL_FACE);
        } else {
                api.Enable(GL_CULL_FACE);
                api.CullFace(cull == D3DCULL_CW ? GL_FRONT : GL_BACK);
        }

        // Colour write mask.
        const RenderUInt32 mask = state[D3DRS_COLORWRITEENABLE];
        api.ColorMask((mask & 0x1) != 0, (mask & 0x2) != 0, (mask & 0x4) != 0, (mask & 0x8) != 0);

        // Depth bias.  D3D's two states are GL's factor and units.
        const float slope = *reinterpret_cast<const float *>(&state[D3DRS_SLOPESCALEDEPTHBIAS]);
        const float bias = *reinterpret_cast<const float *>(&state[D3DRS_DEPTHBIAS]);
        if (slope != 0.0f || bias != 0.0f) {
                api.Enable(GL_POLYGON_OFFSET_FILL);
                api.PolygonOffset(slope, bias);
        } else {
                api.Disable(GL_POLYGON_OFFSET_FILL);
        }

        // Viewport and depth range.
        if (Applied.Viewport[0] != (GLint)Viewport.X || Applied.Viewport[1] != (GLint)Viewport.Y
                || Applied.Viewport[2] != (GLint)Viewport.Width || Applied.Viewport[3] != (GLint)Viewport.Height) {
                api.Viewport((GLint)Viewport.X, (GLint)Viewport.Y, (GLsizei)Viewport.Width, (GLsizei)Viewport.Height);
                Applied.Viewport[0] = (GLint)Viewport.X;
                Applied.Viewport[1] = (GLint)Viewport.Y;
                Applied.Viewport[2] = (GLint)Viewport.Width;
                Applied.Viewport[3] = (GLint)Viewport.Height;
        }
        if (Applied.DepthRange[0] != Viewport.MinZ || Applied.DepthRange[1] != Viewport.MaxZ) {
                api.DepthRangef(Viewport.MinZ, Viewport.MaxZ);
                Applied.DepthRange[0] = Viewport.MinZ;
                Applied.DepthRange[1] = Viewport.MaxZ;
        }
        Applied.Valid = true;
}

void GlesDevice9::Bind_Constants(const GlesProgram &program, bool engine_vertex, bool engine_pixel,
        const SdlVertexConstants &vertex, const SdlPixelConstants &pixel)
{
        GlesApi &api = Gl.Api();
        if (program.VertexBlock >= 0 && program.VertexBlockBytes > 0) {
                const void *data = engine_vertex ? (const void *)&VertexShaderConstants[0][0] : (const void *)&vertex;
                const size_t available = engine_vertex ? sizeof(VertexShaderConstants) : sizeof(SdlVertexConstants);
                const size_t bytes = program.VertexBlockBytes < available ? program.VertexBlockBytes : available;
                api.BindBuffer(GL_UNIFORM_BUFFER, VertexUniformBuffer);
                api.BufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)bytes, data, GL_DYNAMIC_DRAW);
                api.BindBufferBase(GL_UNIFORM_BUFFER, 0, VertexUniformBuffer);
        }
        if (program.PixelBlock >= 0 && program.PixelBlockBytes > 0) {
                const void *data = engine_pixel ? (const void *)&PixelShaderConstants[0][0] : (const void *)&pixel;
                const size_t available = engine_pixel ? sizeof(PixelShaderConstants) : sizeof(SdlPixelConstants);
                const size_t bytes = program.PixelBlockBytes < available ? program.PixelBlockBytes : available;
                api.BindBuffer(GL_UNIFORM_BUFFER, PixelUniformBuffer);
                api.BufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)bytes, data, GL_DYNAMIC_DRAW);
                api.BindBufferBase(GL_UNIFORM_BUFFER, 1, PixelUniformBuffer);
        }
        api.BindBuffer(GL_UNIFORM_BUFFER, 0);
}

void GlesDevice9::Bind_Textures(const GlesProgram &program)
{
        GlesApi &api = Gl.Api();
        for (unsigned stage = 0; stage < GlesProgram::MAXIMUM_SAMPLERS; ++stage) {
                const GLint location = program.SamplerLocation[stage];
                if (location < 0) {
                        continue;
                }
                api.ActiveTexture(GL_TEXTURE0 + stage);
                api.Uniform1i(location, (GLint)stage);
                IDirect3DBaseTexture9 *texture = Textures[stage];
                GLuint name = 0;
                if (texture != NULL && texture->GetType() == D3DRTYPE_TEXTURE) {
                        PosixTexture9 *posix = static_cast<PosixTexture9 *>(static_cast<IDirect3DTexture9 *>(texture));
                        std::string refusal;
                        name = Resources->Texture(posix->level(0), refusal);
                        if (name == 0) {
                                ++Refusals[refusal];
                        }
                }
                api.BindTexture(GL_TEXTURE_2D, name);
                if (name != 0) {
                        const RenderUInt32 *sampler = SamplerStates[stage];
                        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)texture_filter(sampler[D3DSAMP_MINFILTER],
                                sampler[D3DSAMP_MIPFILTER] != D3DTEXF_NONE));
                        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)texture_filter(sampler[D3DSAMP_MAGFILTER], false));
                        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)address_mode(sampler[D3DSAMP_ADDRESSU]));
                        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)address_mode(sampler[D3DSAMP_ADDRESSV]));
                }
        }
        api.ActiveTexture(GL_TEXTURE0);
}

RenderResult GlesDevice9::Gpu_Draw(const DrawCall &call)
{
        if (!FrameReady) {
                return D3DERR_DEVICELOST;
        }
        if (call.PrimitiveCount == 0) {
                return D3D_OK;
        }
        const unsigned reads = vertex_count(call.Type, call.PrimitiveCount);
        if (reads == 0) {
                return D3DERR_INVALIDCALL;
        }
        std::string refusal;
        if (!Ensure_Context(refusal)) {
                ++Refusals[refusal];
                return D3DERR_DEVICELOST;
        }
        if (RenderStates[D3DRS_FILLMODE] == D3DFILL_WIREFRAME) {
                refusal = "a wireframe fill mode (GLES has none)";
                Refuse_Draw(refusal);
                return D3DERR_NOTAVAILABLE;
        }
        if (RenderStates[D3DRS_CLIPPLANEENABLE] != 0) {
                refusal = "user clip planes";
                Refuse_Draw(refusal);
                return D3DERR_NOTAVAILABLE;
        }
        if (FVF == 0) {
                refusal = "a vertex declaration and no FVF";
                Refuse_Draw(refusal);
                return D3DERR_NOTAVAILABLE;
        }

        int vertexEngine = ENGINE_SHADER_NONE, pixelEngine = ENGINE_SHADER_NONE;
        if (VertexShader != NULL && !Engine_Program_Of(VertexShader, "vertex", vertexEngine)) {
                return D3DERR_NOTAVAILABLE;
        }
        if (PixelShader != NULL && !Engine_Program_Of(PixelShader, "pixel", pixelEngine)) {
                return D3DERR_NOTAVAILABLE;
        }
        if (vertexEngine != ENGINE_SHADER_NONE && pixelEngine != ENGINE_SHADER_NONE) {
                refusal = "an engine vertex program with an engine pixel program";
                Refuse_Draw(refusal);
                return D3DERR_NOTAVAILABLE;
        }

        GlesShaders::Layout layout;
        if (!GlesShaders::Vertex_Layout(FVF, layout, refusal)) {
                Refuse_Draw("the vertex format: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }

        CombinerDescription combiner;
        VertexPipelineDescription vertex;
        Build_Combiner_Description(combiner);
        if (vertexEngine == ENGINE_SHADER_NONE && !Build_Vertex_Description(vertex, &refusal)) {
                Refuse_Draw(refusal);
                return D3DERR_NOTAVAILABLE;
        }
        if (vertexEngine == ENGINE_SHADER_NONE) {
                combiner.ShadowReceiving = false;
        }
        SdlVertexConstants vertexConstants;
        SdlPixelConstants pixelConstants;
        const bool engineVertex = vertexEngine != ENGINE_SHADER_NONE;
        const bool enginePixel = pixelEngine != ENGINE_SHADER_NONE;
        if (!engineVertex || !enginePixel) {
                Build_Constants(vertexConstants, pixelConstants);
        }

        const GlesProgram &program = Shaders->Program(engineVertex ? vertexEngine : -1, vertex,
                enginePixel ? pixelEngine : -1, combiner);
        if (program.Program == 0) {
                Refuse_Draw(program.Refusal);
                return D3DERR_NOTAVAILABLE;
        }

        if (!Bind_Target(refusal)) {
                Refuse_Draw("the render target: " + refusal);
                return D3DERR_NOTAVAILABLE;
        }

        GlesApi &api = Gl.Api();
        if (Applied.Program != program.Program) {
                api.UseProgram(program.Program);
                Applied.Program = program.Program;
        }
        Apply_State();
        Bind_Constants(program, engineVertex, enginePixel, vertexConstants, pixelConstants);
        Bind_Textures(program);

        // Vertex attributes.
        for (GLuint location = 0; location < 8; ++location) {
                bool used = false;
                for (unsigned i = 0; i < layout.Count; ++i) {
                        if (layout.Attributes[i].Location == location) used = true;
                }
                if (!used) {
                        api.DisableVertexAttribArray(location);
                }
        }

        GLuint vertexBuffer = 0;
        unsigned baseOffset = 0;
        unsigned stride = layout.Stride;
        if (call.UserVertices != NULL) {
                stride = call.UserStride;
                const size_t bytes = (size_t)call.PrimitiveCount * 3 * stride;   // an upper bound for the upload
                if (UpVertexBuffer == 0) {
                        api.GenBuffers(1, &UpVertexBuffer);
                }
                api.BindBuffer(GL_ARRAY_BUFFER, UpVertexBuffer);
                if (bytes > UpVertexCapacity) {
                        api.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)bytes, call.UserVertices, GL_STREAM_DRAW);
                        UpVertexCapacity = bytes;
                } else {
                        api.BufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, call.UserVertices);
                }
                vertexBuffer = UpVertexBuffer;
        } else {
                PosixVertexBuffer9 *buffer = static_cast<PosixVertexBuffer9 *>(Streams[0]);
                if (buffer == NULL) {
                        Refuse_Draw("a draw with no stream 0");
                        return D3DERR_NOTAVAILABLE;
                }
                vertexBuffer = Resources->Buffer(buffer->storage(), GL_ARRAY_BUFFER);
                baseOffset = StreamOffsets[0];
        }
        api.BindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
        for (unsigned i = 0; i < layout.Count; ++i) {
                const GlesShaders::Attribute &attribute = layout.Attributes[i];
                api.EnableVertexAttribArray(attribute.Location);
                api.VertexAttribPointer(attribute.Location, attribute.Components, attribute.Type, attribute.Normalised,
                        (GLsizei)stride, (const void *)(uintptr_t)(baseOffset + attribute.Offset));
        }

        const GLenum mode = primitive_mode(call.Type);
        if (call.Indexed) {
                PosixIndexBuffer9 *indices = static_cast<PosixIndexBuffer9 *>(Indices);
                if (indices == NULL) {
                        Refuse_Draw("an indexed draw with no index buffer");
                        return D3DERR_NOTAVAILABLE;
                }
                D3DINDEXBUFFER_DESC desc;
                if (indices->GetDesc(&desc) != D3D_OK) {
                        Refuse_Draw("an index buffer with no description");
                        return D3DERR_NOTAVAILABLE;
                }
                const GLenum type = desc.Format == D3DFMT_INDEX32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
                const GLuint indexBuffer = Resources->Buffer(indices->storage(), GL_ELEMENT_ARRAY_BUFFER);
                api.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
                const size_t indexSize = desc.Format == D3DFMT_INDEX32 ? 4 : 2;
                const void *offset = (const void *)(uintptr_t)(call.StartIndex * indexSize);
                if (call.BaseVertex != 0) {
                        if (api.DrawElementsBaseVertex == NULL) {
                                Refuse_Draw("an indexed draw with a base vertex on a driver without ES 3.2");
                                return D3DERR_NOTAVAILABLE;
                        }
                        api.DrawElementsBaseVertex(mode, (GLsizei)reads, type, offset, call.BaseVertex);
                } else {
                        api.DrawElements(mode, (GLsizei)reads, type, offset);
                }
        } else {
                api.DrawArrays(mode, (GLint)call.StartVertex, (GLsizei)reads);
        }
        ++Draws;
        ++DrawsRecorded;
        return D3D_OK;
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
        if (!Ensure_Context(refusal) || !Bind_Target(refusal)) {
                ++Refusals[refusal];
                return D3DERR_DEVICELOST;
        }
        GlesApi &api = Gl.Api();
        const float red = (float)((color >> 16) & 0xFF) / 255.0f;
        const float green = (float)((color >> 8) & 0xFF) / 255.0f;
        const float blue = (float)(color & 0xFF) / 255.0f;
        const float alpha = (float)((color >> 24) & 0xFF) / 255.0f;
        api.ClearColor(red, green, blue, alpha);
        api.ClearDepthf(z);
        api.ClearStencil((GLint)stencil);
        GLbitfield bits = 0;
        if (flags & D3DCLEAR_TARGET) bits |= GL_COLOR_BUFFER_BIT;
        if (flags & D3DCLEAR_ZBUFFER) bits |= GL_DEPTH_BUFFER_BIT;
        if (flags & D3DCLEAR_STENCIL) bits |= GL_STENCIL_BUFFER_BIT;
        if (bits == 0) {
                return D3D_OK;
        }
        if (count == 0) {
                api.Clear(bits);
                return D3D_OK;
        }
        api.Enable(GL_SCISSOR_TEST);
        for (unsigned i = 0; i < count; ++i) {
                const D3DRECT &rect = rects[i];
                const int left = rect.x1 > 0 ? rect.x1 : 0;
                const int top = rect.y1 > 0 ? rect.y1 : 0;
                const int right = rect.x2 < (long)FrameWidth ? rect.x2 : (long)FrameWidth;
                const int bottom = rect.y2 < (long)FrameHeight ? rect.y2 : (long)FrameHeight;
                if (right <= left || bottom <= top) {
                        continue;
                }
                api.Scissor(left, top, right - left, bottom - top);
                api.Clear(bits);
        }
        api.Disable(GL_SCISSOR_TEST);
        return D3D_OK;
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

RenderResult GlesDevice9::Present(const RenderRect *, const RenderRect *, RenderWindow, const void *)
{
        if (!FrameReady) {
                return D3DERR_DEVICELOST;
        }
        if (!Gl.Current()) {
                Report_Context_Loss("Present");
                return D3DERR_DEVICELOST;
        }
        ++PresentCount;
        Gl.Swap();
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
        BackBuffer = back;
        Posix_Bind(RenderTargets[0], BackBuffer);
        DepthSurface = depth;
        Posix_Bind(DepthStencil, DepthSurface);
        fprintf(stderr, "GlesDevice9: surface reset to %ux%u%s\n", Parameters.BackBufferWidth,
                Parameters.BackBufferHeight, depth != NULL ? " with depth" : "");
        FrameWidth = Parameters.BackBufferWidth;
        FrameHeight = Parameters.BackBufferHeight;
        Applied = AppliedState();
        std::string refusal;
        if (!Ensure_Context(refusal)) {
                ++Refusals[refusal];
                return D3DERR_DEVICELOST;
        }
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
        GlesApi &api = Gl.Api();
        if (render_target == BackBuffer) {
                api.BindFramebuffer(GL_FRAMEBUFFER, 0);
        } else {
                std::string refusal;
                const GLuint framebuffer = Resources->Framebuffer(render_target, DepthStencil, source.width(), source.height(),
                        refusal);
                if (framebuffer == 0) {
                        ++Refusals[refusal];
                        return D3DERR_INVALIDCALL;
                }
                api.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        }
        GLenum internal = 0, external = 0, type = 0;
        bool compressed = false;
        std::string refusal;
        if (!Gles_Format(source.format(), internal, external, type, compressed, refusal) || compressed) {
                api.BindFramebuffer(GL_FRAMEBUFFER, 0);
                return D3DERR_INVALIDCALL;
        }
        api.PixelStorei(GL_PACK_ALIGNMENT, 1);
        api.ReadPixels(0, 0, (GLsizei)source.width(), (GLsizei)source.height(), external, type, target.bytes());
        api.BindFramebuffer(GL_FRAMEBUFFER, 0);
        target.markWritten();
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

RenderResult GlesDevice9::StretchRect(IDirect3DSurface9 *source, const RenderRect *source_rect,
        IDirect3DSurface9 *dest, const RenderRect *dest_rect, D3DTEXTUREFILTERTYPE filter)
{
        if (Is_Gpu_Surface(source)) {
                const RenderResult download = GetRenderTargetData(source, source);
                if (Render_Failed(download)) {
                        return download;
                }
        }
        return PosixDevice9::StretchRect(source, source_rect, dest, dest_rect, filter);
}

RenderResult GlesDevice9::UpdateSurface(IDirect3DSurface9 *source, const RenderRect *source_rect,
        IDirect3DSurface9 *dest, const RenderPoint *dest_point)
{
        // D3D9 requires UpdateSurface's source to be a system-memory surface, so it is always current
        // on the CPU.  A render-target destination is not: its pixels are the framebuffer's, and the
        // base class's partial write would otherwise merge into a stale image.
        if (Is_Gpu_Surface(dest)) {
                const RenderResult download = GetRenderTargetData(dest, dest);
                if (Render_Failed(download)) {
                        return download;
                }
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
        GlesApi &api = Gl.Api();
        api.BindFramebuffer(GL_FRAMEBUFFER, 0);
        api.PixelStorei(GL_PACK_ALIGNMENT, 1);
        api.ReadPixels(0, 0, (GLsizei)back->image().width(), (GLsizei)back->image().height(), GL_BGRA, GL_UNSIGNED_BYTE,
                target.bytes());
        target.markWritten();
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
        GlesApi &api = Gl.Api();
        GLint maxTexture = 0, maxUnits = 0, maxRenderbuffer = 0;
        api.GetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
        api.GetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &maxUnits);
        api.GetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &maxRenderbuffer);
        char line[512];
        snprintf(line, sizeof(line),
                "GL_VENDOR: %s\nGL_RENDERER: %s\nGL_VERSION: %s\nGL_SHADING_LANGUAGE_VERSION: %s\n"
                "GL_MAX_TEXTURE_SIZE: %d\nGL_MAX_COMBINED_TEXTURE_IMAGE_UNITS: %d\nGL_MAX_RENDERBUFFER_SIZE: %d",
                Gl.Vendor(), Gl.Renderer(), Gl.Version(), Gl.ShadingLanguage(), maxTexture, maxUnits,
                maxRenderbuffer);
        return std::string(line);
}
