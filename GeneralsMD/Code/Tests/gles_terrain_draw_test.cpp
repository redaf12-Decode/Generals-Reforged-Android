// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.
//
// The terrain draw through the real GLES device on this machine's GLES driver (Mesa's llvmpipe in
// CI), read back from the frame.  It issues the calls HeightMapRenderObjClass::Render and
// TerrainShaderPixelShader::set make: the 16-bit terrain atlas (D3DFMT_A1R5G5B5, a full mip chain)
// on stages 0 and 1, the terrain FVF (XYZ | DIFFUSE | TEX2), a pixel shader registered as
// "terrain.pso", CLAMP addressing, the stage-1 LINEAR mip filter, and the per-vertex blend alpha.
//
// It is the loop the black-terrain report needed: before this test every GLES host check passed
// while the device drew the ground black.  The checks are colours, not "the draw returned D3D_OK".
//
// Exit 77 (skip) when the machine has no GLES 3.1 context; any wrong pixel is a failure.

#include "PosixDevice9.h"
#include "GlesApi.h"
#include "GlesContext.h"
#include "GlesDirect3D9.h"
#include "Platform/EngineShaderName.h"
#include "engineshader.h"
#include "sdl3shadercompile.h"

#include <SDL3/SDL.h>

#include <atomic>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

// The platform counter SdlGameEngine.cpp owns in the game; the device only reads it.
std::atomic<unsigned> SdlSurfaceEvents(0);

static int failures = 0;

#define CHECK(condition) \
        do { if (!(condition)) { ++failures; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static const unsigned SIZE = 64;

struct TerrainVertex
{
        float x, y, z;
        uint32_t diffuse;
        float u0, v0, u1, v1;
};
static const RenderUInt32 TERRAIN_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2;

static uint32_t pixel_at(const std::vector<uint8_t> &rgba, unsigned x, unsigned y)
{
        // glReadPixels rows run bottom-up; the test speaks D3D's top-down rows.
        const uint8_t *p = &rgba[((SIZE - 1 - y) * SIZE + x) * 4];
        return 0xFF000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static bool near_colour(uint32_t a, uint32_t b, int tolerance)
{
        for (int shift = 0; shift < 24; shift += 8) {
                const int d = (int)((a >> shift) & 0xFF) - (int)((b >> shift) & 0xFF);
                if (d > tolerance || d < -tolerance) return false;
        }
        return true;
}

static std::vector<uint8_t> read_frame()
{
        GlesApi &gl = Gles_Api();
        std::vector<uint8_t> rgba(SIZE * SIZE * 4, 0);
        gl.Finish();
        gl.ReadPixels(0, 0, SIZE, SIZE, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        return rgba;
}

#define CHECK_PIXEL(frame, x, y, expected, tolerance, what) \
        do { const uint32_t got_ = pixel_at(frame, x, y); if (!near_colour(got_, expected, tolerance)) { ++failures; \
                printf("FAIL %s:%d: %s: pixel (%u, %u) is %08x, expected %08x\n", __FILE__, __LINE__, what, \
                        (unsigned)(x), (unsigned)(y), got_, (unsigned)(expected)); } } while (0)

// One A1R5G5B5 word for an 8-bit colour, alpha set (the atlas's tiles are opaque).
static uint16_t a1r5g5b5(unsigned r, unsigned g, unsigned b)
{
        return (uint16_t)(0x8000u | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
}

// The terrain atlas the way TerrainTextureClass makes it: A1R5G5B5, every level written (the
// engine fills level 0 and D3DXFilterTexture the rest).  `levels` 0 is D3D9's "the whole chain".
static IDirect3DTexture9 *make_atlas(IDirect3DDevice9 *device, unsigned levels, uint16_t colour)
{
        IDirect3DTexture9 *texture = NULL;
        CHECK(device->CreateTexture(SIZE, SIZE, levels, 0, D3DFMT_A1R5G5B5, D3DPOOL_MANAGED, &texture, NULL) == D3D_OK);
        if (texture == NULL) return NULL;
        const unsigned count = texture->GetLevelCount();
        for (unsigned level = 0; level < count; ++level) {
                D3DSURFACE_DESC desc;
                texture->GetLevelDesc(level, &desc);
                D3DLOCKED_RECT locked;
                CHECK(texture->LockRect(level, &locked, NULL, 0) == D3D_OK);
                for (unsigned y = 0; y < desc.Height; ++y) {
                        uint16_t *row = (uint16_t *)((uint8_t *)locked.pBits + (size_t)y * locked.Pitch);
                        for (unsigned x = 0; x < desc.Width; ++x) row[x] = colour;
                }
                texture->UnlockRect(level);
        }
        return texture;
}

// A quad over the whole target at depth `z`, with identity transforms: clip space is the vertex.
static void terrain_quad(TerrainVertex *out, float z, uint32_t diffuse)
{
        const TerrainVertex corners[4] = {
                { -1.0f,  1.0f, z, diffuse, 0.25f, 0.25f, 0.25f, 0.25f },
                {  1.0f,  1.0f, z, diffuse, 0.75f, 0.25f, 0.75f, 0.25f },
                { -1.0f, -1.0f, z, diffuse, 0.25f, 0.75f, 0.25f, 0.75f },
                {  1.0f, -1.0f, z, diffuse, 0.75f, 0.75f, 0.75f, 0.75f } };
        out[0] = corners[0]; out[1] = corners[1]; out[2] = corners[2];
        out[3] = corners[1]; out[4] = corners[3]; out[5] = corners[2];
}

static void identity(D3DMATRIX &m)
{
        memset(&m, 0, sizeof(m));
        m._11 = m._22 = m._33 = m._44 = 1.0f;
}

// TerrainShaderPixelShader::set, stage for stage.
static void set_terrain_stages(IDirect3DDevice9 *device, IDirect3DTexture9 *stage0, IDirect3DTexture9 *stage1)
{
        device->SetTexture(0, stage0);
        device->SetTexture(1, stage1);
        for (unsigned stage = 0; stage < 2; ++stage) {
                device->SetSamplerState(stage, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
                device->SetSamplerState(stage, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
                device->SetSamplerState(stage, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
                device->SetSamplerState(stage, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
                device->SetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, stage);
        }
        device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_POINT);
        device->SetSamplerState(1, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
        // What WW3D's ShaderClass leaves on the first two stages for a textured, unlit terrain.
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}

static void begin_frame(IDirect3DDevice9 *device)
{
        device->BeginScene();
        device->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF0000FFu, 1.0f, 0);
        D3DMATRIX m;
        identity(m);
        device->SetTransform(D3DTS_WORLD, &m);
        device->SetTransform(D3DTS_VIEW, &m);
        device->SetTransform(D3DTS_PROJECTION, &m);
        device->SetRenderState(D3DRS_LIGHTING, 0);
        device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
        device->SetRenderState(D3DRS_ZWRITEENABLE, 1);
        device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
        device->SetRenderState(D3DRS_FOGENABLE, 0);
        device->SetFVF(TERRAIN_FVF);
}

static void end_frame(IDirect3DDevice9 *device)
{
        device->EndScene();
        device->Present(NULL, NULL, NULL, NULL);
}

// The ground the user reported black: the base terrain program over a full-chain 16-bit atlas.
static void check_terrain_base(IDirect3DDevice9 *device, IDirect3DPixelShader9 *terrain, unsigned levels,
        const char *what)
{
        const uint16_t green = a1r5g5b5(0, 255, 0), red = a1r5g5b5(255, 0, 0);
        IDirect3DTexture9 *atlas0 = make_atlas(device, levels, green);
        IDirect3DTexture9 *atlas1 = make_atlas(device, levels, red);
        TerrainVertex v[6];

        // Blend alpha 0: lerp(texel0, texel1, 0) = the stage-0 atlas, times a white diffuse.
        begin_frame(device);
        set_terrain_stages(device, atlas0, atlas1);
        device->SetPixelShader(terrain);
        terrain_quad(v, 0.5f, 0x00FFFFFFu);
        CHECK(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(TerrainVertex)) == D3D_OK);
        std::vector<uint8_t> frame = read_frame();
        CHECK_PIXEL(frame, SIZE / 2, SIZE / 2, 0xFF00FF00u, 12, what);
        end_frame(device);

        // Blend alpha 1: the stage-1 atlas.
        begin_frame(device);
        set_terrain_stages(device, atlas0, atlas1);
        device->SetPixelShader(terrain);
        terrain_quad(v, 0.5f, 0xFFFFFFFFu);
        CHECK(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(TerrainVertex)) == D3D_OK);
        frame = read_frame();
        CHECK_PIXEL(frame, SIZE / 2, SIZE / 2, 0xFFFF0000u, 12, what);
        end_frame(device);

        // The diffuse lights the ground: half grey halves it.
        begin_frame(device);
        set_terrain_stages(device, atlas0, atlas1);
        device->SetPixelShader(terrain);
        terrain_quad(v, 0.5f, 0x00808080u);
        CHECK(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(TerrainVertex)) == D3D_OK);
        frame = read_frame();
        CHECK_PIXEL(frame, SIZE / 2, SIZE / 2, 0xFF008000u, 14, what);
        end_frame(device);

        // The control, drawn after the terrain so the terrain's first draw meets fresh textures as in
        // the game: the same atlas through the fixed-function stage 0 (no pixel shader).  A texture
        // that never reached the GPU fails here as well; a terrain-only failure is the engine
        // program's sampler binding.
        begin_frame(device);
        set_terrain_stages(device, atlas0, atlas1);
        device->SetPixelShader(NULL);
        terrain_quad(v, 0.5f, 0x00FFFFFFu);
        CHECK(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(TerrainVertex)) == D3D_OK);
        frame = read_frame();
        CHECK_PIXEL(frame, SIZE / 2, SIZE / 2, 0xFF00FF00u, 12, "fixed-function control");
        end_frame(device);

        device->SetPixelShader(NULL);
        device->SetTexture(0, NULL);
        device->SetTexture(1, NULL);
        if (atlas0) atlas0->Release();
        if (atlas1) atlas1->Release();
}

// Every engine pixel program the GLES device builds, through the shipping HLSL -> SPIR-V -> GLSL ES
// path (not the spirv-cross tool the text tests run): each sampler2D it declares must be named so
// GlesShaders::Introspect finds its stage, i.e. it ends in the stage number and is not SPIRV-Cross's
// "_<id>".  An unnamed sampler is read from unit 0 whatever the stage: the black, smeared ground.
static void check_engine_sampler_names()
{
        static const EngineShaderProgram programs[] = {
                ENGINE_SHADER_TERRAIN, ENGINE_SHADER_TERRAIN_NOISE, ENGINE_SHADER_TERRAIN_NOISE_2,
                ENGINE_SHADER_FLAT_TERRAIN, ENGINE_SHADER_FLAT_TERRAIN_BASE, ENGINE_SHADER_FLAT_TERRAIN_NOISE,
                ENGINE_SHADER_FLAT_TERRAIN_NOISE_2, ENGINE_SHADER_ROAD_NOISE_2, ENGINE_SHADER_MONOCHROME,
                ENGINE_SHADER_WATER_CLASSIC_TRAPEZOID, ENGINE_SHADER_WATER_CLASSIC_RIVER,
                ENGINE_SHADER_WATER_REFLECTION };
        unsigned checked = 0;
        for (EngineShaderProgram program : programs) {
                PixelPipelineDescription pipeline;
                memset(&pipeline, 0, sizeof(pipeline));
                std::string hlsl, glsl, log;
                if (!EngineShader_Pixel_Program(program, pipeline, hlsl, COMBINER_SHADER_TARGET_GLES)) {
                        continue;       // not a GLES program; the device refuses it by name
                }
                std::vector<unsigned char> spirv;
                const bool translated = SDL3_Compile_HLSL_To_SPIRV(hlsl, false, spirv, log)
                        && SDL3_Translate_SPIRV_To_GLSL_ES(spirv, false, glsl, log);
                if (!translated) {
                        ++failures;
                        printf("FAIL %s does not translate: %s\n", EngineShader_Name(program), log.c_str());
                        continue;
                }
                ++checked;
                unsigned samplers = 0;
                for (size_t at = glsl.find("sampler2D "); at != std::string::npos; at = glsl.find("sampler2D ", at + 1)) {
                        size_t begin = at + 10, end = begin;
                        while (end < glsl.size() && (isalnum((unsigned char)glsl[end]) || glsl[end] == '_')) ++end;
                        const std::string name = glsl.substr(begin, end - begin);
                        ++samplers;
                        const bool named = name.compare(0, 20, "SPIRV_Cross_Combined") == 0 && end > begin
                                && isdigit((unsigned char)glsl[end - 1]);
                        if (!named) {
                                ++failures;
                                printf("FAIL %s declares sampler '%s', which names no texture stage\n",
                                        EngineShader_Name(program), name.c_str());
                        }
                }
                if (samplers == 0 && program != ENGINE_SHADER_MONOCHROME) {
                        ++failures;
                        printf("FAIL %s declares no sampler at all\n", EngineShader_Name(program));
                }
        }
        CHECK(checked >= 8);
}

int main()
{
        if (getenv("SDL_VIDEO_DRIVER") == NULL) {
                SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        }
        if (!SDL_Init(SDL_INIT_VIDEO)) {
                printf("gles_terrain_draw_selfcheck: SKIP - SDL video: %s\n", SDL_GetError());
                return 77;
        }
        char error[512] = { 0 };
        if (!GlesContext::Set_Window_Attributes(error, sizeof(error))) {
                printf("gles_terrain_draw_selfcheck: SKIP - %s\n", error);
                return 77;
        }
        SDL_Window *window = SDL_CreateWindow("gles terrain", SIZE, SIZE, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (window == NULL) {
                printf("gles_terrain_draw_selfcheck: SKIP - no GLES window: %s\n", SDL_GetError());
                return 77;
        }
        IDirect3D9 *d3d = Gles_Create_Direct3D9();
        D3DPRESENT_PARAMETERS parameters;
        memset(&parameters, 0, sizeof(parameters));
        parameters.BackBufferWidth = SIZE;
        parameters.BackBufferHeight = SIZE;
        parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
        parameters.Windowed = 1;
        parameters.EnableAutoDepthStencil = 1;
        parameters.AutoDepthStencilFormat = D3DFMT_D24S8;
        parameters.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        parameters.hDeviceWindow = reinterpret_cast<RenderWindow>(window);
        IDirect3DDevice9 *device = NULL;
        if (d3d->CreateDevice(0, D3DDEVTYPE_HAL, reinterpret_cast<RenderWindow>(window), 0, &parameters, &device)
                        != D3D_OK || device == NULL) {
                printf("gles_terrain_draw_selfcheck: SKIP - no GLES 3.1 device here\n");
                d3d->Release();
                return 77;
        }

        check_engine_sampler_names();

        const RenderUInt32 tokens[] = { 0xffff0101u, 0x0000ffffu };
        IDirect3DPixelShader9 *terrain = NULL;
        CHECK(device->CreatePixelShader(tokens, &terrain) == D3D_OK);
        PosixDevice_Name_Shader(terrain, "shaders\\terrain.pso");

        check_terrain_base(device, terrain, 1, "terrain, one-level atlas");
        check_terrain_base(device, terrain, 0, "terrain, full-chain atlas");
        check_terrain_base(device, terrain, 3, "terrain, three-level atlas");

        if (terrain) terrain->Release();
        device->Release();
        d3d->Release();
        SDL_DestroyWindow(window);
        SDL_Quit();
        if (failures != 0) {
                printf("FAIL %d terrain draw checks failed\n", failures);
                return 1;
        }
        printf("OK the terrain draws its atlas through the GLES device\n");
        return 0;
}
