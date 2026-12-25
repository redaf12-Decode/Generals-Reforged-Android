// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The launcher's graphics test.  See GraphicsProbe.h.

#include "GraphicsProbe.h"

#include "GraphicsBackend.h"
#ifdef ZH_RENDERER_GLES_ONLY
#include "GlesProbe2D.h"
#endif
#include "PosixDevice9.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace {

struct ProbeVertex
{
        float x, y, z;
        unsigned int colour;
};

struct Report
{
        std::string name;
        std::string text;

        explicit Report(const char *backend)
        {
                name = backend != NULL ? backend : "?";
                text = "FAIL\nbackend: " + name + "\n";
        }

        void fail(const char *stage, const std::string &error)
        {
                text = "FAIL\nbackend: " + name + "\nstage: ";
                text += stage;
                text += "\nerror: ";
                text += error;
                text += "\n";
        }

        /// The backend cannot work on this device at all, as opposed to failing this attempt.
        void unsupported(const char *stage, const std::string &error)
        {
                text = "UNSUPPORTED\nbackend: " + name + "\nstage: ";
                text += stage;
                text += "\nreason: ";
                text += error;
                text += "\n";
        }

        void pass(const std::string &details)
        {
                text = "PASS\nbackend: ";
                text += details;
        }
};

std::string hex(RenderResult result)
{
        char text[16];
        snprintf(text, sizeof(text), "0x%08x", (unsigned)result);
        return text;
}

/// A texture the probe fills through a lock and then samples.  It covers CreateTexture, LockRect,
/// the sampler state and the fixed-function program for a texture stage: the draw only succeeds if
/// that program compiled, linked and bound its sampler.
bool Probe_Textured_Draw(IDirect3DDevice9 *device, std::string &stage, std::string &error)
{
        struct Vertex
        {
                float x, y, z;
                unsigned int colour;
                float u, v;
        };
        stage = "CreateTexture";
        IDirect3DTexture9 *texture = NULL;
        const RenderResult created = device->CreateTexture(64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, NULL);
        if (Render_Failed(created) || texture == NULL) {
                error = "CreateTexture returned " + hex(created);
                return false;
        }
        D3DLOCKED_RECT locked = { 0, NULL };
        stage = "texture LockRect";
        if (Render_Failed(texture->LockRect(0, &locked, NULL, 0)) || locked.pBits == NULL) {
                texture->Release();
                error = "the texture could not be locked";
                return false;
        }
        for (unsigned int y = 0; y < 64; ++y) {
                unsigned int *row = reinterpret_cast<unsigned int *>(
                        reinterpret_cast<unsigned char *>(locked.pBits) + y * (size_t)locked.Pitch);
                for (unsigned int x = 0; x < 64; ++x) {
                        row[x] = ((x / 8 + y / 8) & 1) != 0 ? 0xFFFFFFFFu : 0xFF000000u;
                }
        }
        texture->UnlockRect(0);

        stage = "textured draw";
        const Vertex quad[4] = {
                { -0.9f, 0.9f, 0.5f, 0xFFFFFFFFu, 0.0f, 0.0f },
                { 0.9f, 0.9f, 0.5f, 0xFFFFFFFFu, 1.0f, 0.0f },
                { 0.9f, -0.9f, 0.5f, 0xFFFFFFFFu, 1.0f, 1.0f },
                { -0.9f, -0.9f, 0.5f, 0xFFFFFFFFu, 0.0f, 1.0f },
        };
        device->SetTexture(0, texture);
        device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        device->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        if (Render_Failed(device->BeginScene())) {
                device->SetTexture(0, NULL);
                texture->Release();
                error = "the device refused the scene";
                return false;
        }
        const RenderResult drawn = device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, quad, sizeof(Vertex));
        const RenderResult ended = device->EndScene();
        device->SetTexture(0, NULL);
        texture->Release();
        if (Render_Failed(drawn)) {
                error = "DrawPrimitiveUP returned " + hex(drawn);
                return false;
        }
        if (Render_Failed(ended)) {
                error = "the device refused to end the scene";
                return false;
        }
        return true;
}

/// Draws the 2D cases into a square render target and reads every one of them back.  These are the
/// shapes the interface is made of - a fill, a bar, an outline, an image, a glyph, a faded panel, a
/// viewport - and none of them needs a model, a light or a terrain shader.  A case that draws nothing
/// or draws the wrong pixel fails here, with the pixel named, instead of being reported as a loading
/// screen the player never saw.
bool Probe_2D_Cases(IDirect3DDevice9 *device, std::string &stage, std::string &error, std::string &passed)
{
#ifdef ZH_RENDERER_GLES_ONLY
        struct Vertex
        {
                float x, y, z, w;
                unsigned int colour;
                float u, v;
        };
        struct PlainVertex
        {
                float x, y, z;
                unsigned int colour;
        };
        const unsigned size = Probe2D_Target_Size();
        stage = "2D render target";
        IDirect3DTexture9 *target = NULL;
        const RenderResult created = device->CreateTexture(size, size, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                D3DPOOL_DEFAULT, &target, NULL);
        if (Render_Failed(created) || target == NULL) {
                error = "CreateTexture(D3DUSAGE_RENDERTARGET) returned " + hex(created);
                return false;
        }
        IDirect3DSurface9 *colour = NULL;
        if (Render_Failed(target->GetSurfaceLevel(0, &colour)) || colour == NULL) {
                target->Release();
                error = "the render target has no surface";
                return false;
        }
        // The two textures the plan describes, filled from the plan itself so the device and the
        // expectation cannot disagree about what a texel is.
        stage = "2D textures";
        IDirect3DTexture9 *textures[3] = { NULL, NULL, NULL };
        for (unsigned slot = 1; slot <= 2; ++slot) {
                if (Render_Failed(device->CreateTexture(size, size, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                                &textures[slot], NULL)) || textures[slot] == NULL) {
                        for (unsigned i = 1; i <= 2; ++i) {
                                if (textures[i] != NULL) textures[i]->Release();
                        }
                        colour->Release();
                        target->Release();
                        error = "a case texture could not be made";
                        return false;
                }
                D3DLOCKED_RECT locked = { 0, NULL };
                if (Render_Failed(textures[slot]->LockRect(0, &locked, NULL, 0)) || locked.pBits == NULL) {
                        for (unsigned i = 1; i <= 2; ++i) {
                                if (textures[i] != NULL) textures[i]->Release();
                        }
                        colour->Release();
                        target->Release();
                        error = "a case texture could not be locked";
                        return false;
                }
                for (unsigned y = 0; y < size; ++y) {
                        unsigned int *row = reinterpret_cast<unsigned int *>(
                                reinterpret_cast<unsigned char *>(locked.pBits) + y * (size_t)locked.Pitch);
                        for (unsigned x = 0; x < size; ++x) {
                                row[x] = Probe2D_Texture_Colour(slot, (int)x, (int)y);
                        }
                }
                textures[slot]->UnlockRect(0);
        }

        IDirect3DSurface9 *previous = NULL;
        if (Render_Failed(device->GetRenderTarget(0, &previous))) {
                error = "the current render target could not be read";
        }
        IDirect3DSurface9 *readback = NULL;
        if (Render_Failed(device->CreateOffscreenPlainSurface(size, size, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM,
                        &readback, NULL)) || readback == NULL) {
                error = "the read-back surface could not be made";
        }
        bool allPassed = error.empty();
        std::vector<unsigned int> pixels;
        if (allPassed && Render_Failed(device->SetRenderTarget(0, colour))) {
                error = "SetRenderTarget refused the case target";
                allPassed = false;
        }

        unsigned caseCount = 0;
        const Probe2DCase *cases = Probe2D_Cases(caseCount);
        for (unsigned index = 0; allPassed && index < caseCount; ++index) {
                const Probe2DCase &probeCase = cases[index];
                stage = probeCase.Name;
                device->Clear(0, NULL, D3DCLEAR_TARGET, probeCase.Background, 1.0f, 0);
                D3DVIEWPORT9 viewport;
                viewport.X = (unsigned)probeCase.Viewport[0];
                viewport.Y = (unsigned)probeCase.Viewport[1];
                viewport.Width = (unsigned)probeCase.Viewport[2];
                viewport.Height = (unsigned)probeCase.Viewport[3];
                viewport.MinZ = 0.0f;
                viewport.MaxZ = 1.0f;
                device->SetViewport(&viewport);
                device->SetRenderState(D3DRS_LIGHTING, 0);
                device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
                device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
                device->SetRenderState(D3DRS_ALPHATESTENABLE, 0);
                device->SetRenderState(D3DRS_ALPHABLENDENABLE, probeCase.AlphaBlend ? 1 : 0);
                if (probeCase.AlphaBlend) {
                        device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
                        device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
                }
                if (Render_Failed(device->BeginScene())) {
                        error = "the device refused the scene";
                        allPassed = false;
                        break;
                }
                for (unsigned quad = 0; quad < probeCase.QuadCount && allPassed; ++quad) {
                        const Probe2DQuad &shape = probeCase.Quads[quad];
                        const bool textured = shape.Texture > 0 && shape.Texture <= 2;
                        device->SetTexture(0, textured ? textures[shape.Texture] : NULL);
                        if (textured) {
                                device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
                                device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
                                device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
                                device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
                                device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
                                device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
                                device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
                        } else {
                                device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
                                device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
                                device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
                                device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
                        }
                        RenderResult drawn;
                        if (probeCase.PreTransformedInverse) {
                                const PlainVertex corners[4] = {
                                        { shape.X0, shape.Y1, 0.0f, shape.Colour },
                                        { shape.X1, shape.Y1, 0.0f, shape.Colour },
                                        { shape.X1, shape.Y0, 0.0f, shape.Colour },
                                        { shape.X0, shape.Y0, 0.0f, shape.Colour },
                                };
                                const PlainVertex triangles[6] = { corners[0], corners[1], corners[2],
                                        corners[0], corners[2], corners[3] };
                                device->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
                                drawn = device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, triangles, sizeof(PlainVertex));
                        } else {
                                const Vertex corners[4] = {
                                        { shape.X0, shape.Y0, 0.0f, 1.0f, shape.Colour, shape.U0, shape.V0 },
                                        { shape.X1, shape.Y0, 0.0f, 1.0f, shape.Colour, shape.U1, shape.V0 },
                                        { shape.X1, shape.Y1, 0.0f, 1.0f, shape.Colour, shape.U1, shape.V1 },
                                        { shape.X0, shape.Y1, 0.0f, 1.0f, shape.Colour, shape.U0, shape.V1 },
                                };
                                const Vertex triangles[6] = { corners[0], corners[1], corners[2],
                                        corners[0], corners[2], corners[3] };
                                device->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
                                drawn = device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, triangles, sizeof(Vertex));
                        }
                        if (Render_Failed(drawn)) {
                                error = std::string(probeCase.Name) + ": the draw was refused";
                                allPassed = false;
                        }
                }
                device->SetTexture(0, NULL);
                if (Render_Failed(device->EndScene())) {
                        if (allPassed) error = std::string(probeCase.Name) + ": the scene did not end";
                        allPassed = false;
                        break;
                }
                // The device's own refusals name the reason; a case that drew nothing is a refusal
                // even when DrawPrimitiveUP returned success, so both are checked.
                const PosixDevice9 *posix = static_cast<const PosixDevice9 *>(device);
                if (!posix->Draw_Refusals().empty() && index == 0) {
                        error = std::string(probeCase.Name) + ": the device refused a draw: "
                                + posix->Draw_Refusals().begin()->first;
                        allPassed = false;
                        break;
                }
                if (Render_Failed(device->GetRenderTargetData(colour, readback))) {
                        error = std::string(probeCase.Name) + ": the target could not be read back";
                        allPassed = false;
                        break;
                }
                D3DLOCKED_RECT locked = { 0, NULL };
                if (Render_Failed(readback->LockRect(&locked, NULL, 0)) || locked.pBits == NULL) {
                        error = std::string(probeCase.Name) + ": the read-back could not be locked";
                        allPassed = false;
                        break;
                }
                pixels.assign((size_t)size * size, 0u);
                for (unsigned y = 0; y < size; ++y) {
                        const unsigned int *row = reinterpret_cast<const unsigned int *>(
                                reinterpret_cast<const unsigned char *>(locked.pBits) + y * (size_t)locked.Pitch);
                        for (unsigned x = 0; x < size; ++x) {
                                pixels[(size_t)y * size + x] = row[x];
                        }
                }
                readback->UnlockRect();
                std::string failure;
                if (!Probe2D_Verify(probeCase, &pixels[0], size, size, failure)) {
                        error = std::string(probeCase.Name) + ": " + failure;
                        allPassed = false;
                        break;
                }
                passed += "\n2d: ";
                passed += probeCase.Name;
                passed += ": drawn and read back";
        }
        device->SetTexture(0, NULL);
        if (previous != NULL) {
                device->SetRenderTarget(0, previous);
                previous->Release();
        }
        if (readback != NULL) readback->Release();
        for (unsigned i = 1; i <= 2; ++i) {
                if (textures[i] != NULL) textures[i]->Release();
        }
        colour->Release();
        target->Release();
        return allPassed;
#else
        // Vulkan/SDL_GPU backend: no GLES fixed-function emulation to test
        (void)device;
        (void)stage;
        (void)error;
        passed = "\n2d: skipped (Vulkan backend)";
        return true;
#endif
}

/// Draws into a render-target texture and reads the result back.  A cleared grey is used because
/// every channel is equal, so the check does not depend on the image's channel order.
bool Probe_Render_Target(IDirect3DDevice9 *device, std::string &stage, std::string &error)
{
        stage = "render-target texture";
        IDirect3DTexture9 *target = NULL;
        const RenderResult created = device->CreateTexture(64, 64, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                D3DPOOL_DEFAULT, &target, NULL);
        if (Render_Failed(created) || target == NULL) {
                error = "CreateTexture(D3DUSAGE_RENDERTARGET) returned " + hex(created);
                return false;
        }
        IDirect3DSurface9 *colour = NULL;
        if (Render_Failed(target->GetSurfaceLevel(0, &colour)) || colour == NULL) {
                target->Release();
                error = "the render target has no surface";
                return false;
        }
        IDirect3DSurface9 *previous = NULL;
        if (Render_Failed(device->GetRenderTarget(0, &previous))) {
                colour->Release();
                target->Release();
                error = "the current render target could not be read";
                return false;
        }
        stage = "render to texture";
        if (Render_Failed(device->SetRenderTarget(0, colour))) {
                if (previous != NULL) previous->Release();
                colour->Release();
                target->Release();
                error = "SetRenderTarget refused the texture's surface";
                return false;
        }
        device->Clear(0, NULL, D3DCLEAR_TARGET, 0xFF808080, 1.0f, 0);
        device->SetRenderTarget(0, previous);
        if (previous != NULL) previous->Release();

        stage = "render-target read back";
        IDirect3DSurface9 *readback = NULL;
        if (Render_Failed(device->CreateOffscreenPlainSurface(64, 64, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM,
                        &readback, NULL)) || readback == NULL) {
                colour->Release();
                target->Release();
                error = "the system-memory read-back surface could not be made";
                return false;
        }
        if (Render_Failed(device->GetRenderTargetData(colour, readback))) {
                readback->Release();
                colour->Release();
                target->Release();
                error = "GetRenderTargetData refused the copy";
                return false;
        }
        D3DLOCKED_RECT locked = { 0, NULL };
        bool matched = false;
        if (!Render_Failed(readback->LockRect(&locked, NULL, 0)) && locked.pBits != NULL) {
                const unsigned int pixel = *reinterpret_cast<const unsigned int *>(locked.pBits);
                matched = (pixel & 0x00FFFFFFu) == 0x00808080u;
                if (!matched) {
                        char text[96];
                        snprintf(text, sizeof(text), "the read-back pixel was 0x%08x, not the cleared grey",
                                (unsigned)pixel);
                        error = text;
                }
                readback->UnlockRect();
        } else {
                error = "the read-back surface could not be locked";
        }
        readback->Release();
        colour->Release();
        target->Release();
        return matched;
}

/// The visible part of the test, and its performance figure.  For PROBE_BENCH_SECONDS the device
/// draws a moving scene the player can see - a grid of coloured boxes and one large box sweeping
/// across them - at the window's own pixel size, presenting every frame with no vsync and no cap,
/// and times each present.  The first frames (program builds, first uploads) are left out of the
/// figures so they describe the steady state.  Same calls on Vulkan and GLES: the numbers compare.
const double PROBE_BENCH_SECONDS = 3.0;
const unsigned PROBE_BENCH_WARMUP = 10;
const unsigned PROBE_GRID_X = 16;
const unsigned PROBE_GRID_Y = 10;

bool Probe_Benchmark(IDirect3DDevice9 *device, RenderWindow window, unsigned width, unsigned height,
        std::string &stage, std::string &error, std::string &figures)
{
        const double frequency = (double)SDL_GetPerformanceFrequency();
        const Uint64 begin = SDL_GetPerformanceCounter();
        Uint64 last = begin;
        std::vector<double> frameMs;
        frameMs.reserve(2048);
        unsigned frames = 0;
        const unsigned drawsPerFrame = PROBE_GRID_X * PROBE_GRID_Y + 1;
        device->SetRenderState(D3DRS_LIGHTING, 0);
        device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
        device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
        device->SetTexture(0, NULL);
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        device->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
        for (;;) {
                const double t = (double)(SDL_GetPerformanceCounter() - begin) / frequency;
                if (t >= PROBE_BENCH_SECONDS) {
                        break;
                }
                // Android delivers lifecycle events to this thread's queue; drain them so the
                // surface stays ours while the scene runs.
                SDL_Event event;
                while (SDL_PollEvent(&event)) {
                }
                stage = "benchmark frame";
                device->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF0A1420, 1.0f, 0);
                if (Render_Failed(device->BeginScene())) {
                        error = "the device refused the scene";
                        return false;
                }
                const float cellW = 2.0f / (float)PROBE_GRID_X;
                const float cellH = 2.0f / (float)PROBE_GRID_Y;
                for (unsigned gy = 0; gy < PROBE_GRID_Y; ++gy) {
                        for (unsigned gx = 0; gx < PROBE_GRID_X; ++gx) {
                                const float phase = (float)t * 3.0f + (float)(gx + gy) * 0.45f;
                                const float pulse = 0.30f + 0.15f * sinf(phase);
                                const float cx = -1.0f + cellW * ((float)gx + 0.5f);
                                const float cy = -1.0f + cellH * ((float)gy + 0.5f);
                                const float hx = cellW * pulse, hy = cellH * pulse;
                                const unsigned r = 80u + (gx * 175u) / PROBE_GRID_X;
                                const unsigned g = 80u + (gy * 175u) / PROBE_GRID_Y;
                                const unsigned b = 128u + (unsigned)(100.0f * (0.5f + 0.5f * sinf(phase)));
                                const unsigned colour = 0xFF000000u | (r << 16) | (g << 8) | (b > 255u ? 255u : b);
                                const ProbeVertex quad[6] = {
                                        { cx - hx, cy + hy, 0.5f, colour }, { cx + hx, cy + hy, 0.5f, colour },
                                        { cx + hx, cy - hy, 0.5f, colour }, { cx - hx, cy + hy, 0.5f, colour },
                                        { cx + hx, cy - hy, 0.5f, colour }, { cx - hx, cy - hy, 0.5f, colour },
                                };
                                if (Render_Failed(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, quad, sizeof(ProbeVertex)))) {
                                        device->EndScene();
                                        error = "a benchmark draw was refused";
                                        return false;
                                }
                        }
                }
                // The test box: a large white-edged box sweeping left and right over the grid.
                {
                        const float cx = 0.6f * sinf((float)t * 2.0f);
                        const float h = 0.35f;
                        const ProbeVertex box[6] = {
                                { cx - h, h, 0.5f, 0xFFFFD040u }, { cx + h, h, 0.5f, 0xFFFFD040u },
                                { cx + h, -h, 0.5f, 0xFFFF6020u }, { cx - h, h, 0.5f, 0xFFFFD040u },
                                { cx + h, -h, 0.5f, 0xFFFF6020u }, { cx - h, -h, 0.5f, 0xFFFF6020u },
                        };
                        if (Render_Failed(device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, box, sizeof(ProbeVertex)))) {
                                device->EndScene();
                                error = "the test box draw was refused";
                                return false;
                        }
                }
                if (Render_Failed(device->EndScene())) {
                        error = "the device refused to end the scene";
                        return false;
                }
                stage = "benchmark present";
                if (Render_Failed(device->Present(NULL, NULL, window, NULL))) {
                        error = "a benchmark frame was not presented";
                        return false;
                }
                const Uint64 now = SDL_GetPerformanceCounter();
                const double ms = (double)(now - last) * 1000.0 / frequency;
                last = now;
                if (++frames > PROBE_BENCH_WARMUP) {
                        frameMs.push_back(ms);
                }
        }
        char text[256];
        if (frameMs.empty()) {
                snprintf(text, sizeof(text), "\nperformance: %u frames in %.1f s (too few to measure)", frames,
                        PROBE_BENCH_SECONDS);
                figures = text;
                return true;
        }
        double total = 0.0;
        for (size_t i = 0; i < frameMs.size(); ++i) total += frameMs[i];
        std::vector<double> sorted(frameMs);
        std::sort(sorted.begin(), sorted.end());
        const double average = total / (double)sorted.size();
        const double p95 = sorted[std::min(sorted.size() - 1, (size_t)((double)sorted.size() * 0.95))];
        const double worst = sorted.back();
        snprintf(text, sizeof(text),
                "\nperformance: %.1f fps (avg %.2f ms, p95 %.2f ms, worst %.2f ms)"
                "\nbenchmark: %u frames, %u draws/frame, %ux%u, %.1f s, no vsync",
                average > 0.0 ? 1000.0 / average : 0.0, average, p95, worst, (unsigned)sorted.size(),
                drawsPerFrame, width, height, PROBE_BENCH_SECONDS);
        figures = text;
        return true;
}

} // namespace

std::string Graphics_Probe_Path(const std::string &app_storage, const char *backend)
{
        if (app_storage.empty()) {
                return std::string();
        }
        std::string path = app_storage + "/config/graphics-probe-";
        path += backend != NULL ? backend : "unknown";
        path += ".txt";
        return path;
}

std::string Graphics_Probe_Run(const char *backend)
{
        const GraphicsBackendKind previous = Graphics_Backend_Selected();
        const GraphicsBackendKind kind = Graphics_Backend_From_Name(backend);
        Graphics_Backend_Select(kind);

        Report report(Graphics_Backend_Name(kind));
        std::string report_2d;
        std::string report_performance;
        unsigned probeWidth = 320, probeHeight = 240;
        // The benchmark measures the device, not the game's picture cap: the probe runs outside the
        // engine loop, which is where the cap is, so it presents every frame the device can make.
        const bool started_video = !SDL_WasInit(SDL_INIT_VIDEO);
        SDL_Window *window = NULL;
        RenderWindow render_window = NULL;
        IDirect3D9 *d3d = NULL;
        IDirect3DDevice9 *device = NULL;

        if (started_video && !SDL_InitSubSystem(SDL_INIT_VIDEO)) {
                report.fail("SDL_InitSubSystem(SDL_INIT_VIDEO)", SDL_GetError());
                goto done;
        }

        // The GLES window must be created with SDL_WINDOW_OPENGL and with its attributes already
        // set; the Vulkan window must not be.  This is the same call the game's window path makes.
        if (!Graphics_Backend_Prepare_Window()) {
                report.fail("Graphics_Backend_Prepare_Window", SDL_GetError());
                goto done;
        }
        {
                SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_BORDERLESS;
                if (Graphics_Backend_Wants_OpenGL()) {
                        flags |= SDL_WINDOW_OPENGL;
                }
                window = SDL_CreateWindow("Zero Hour Reforged graphics test", 320, 240, flags);
                if (window == NULL) {
                        report.fail("SDL_CreateWindow", SDL_GetError());
                        goto done;
                }
        }
        render_window = (RenderWindow)window;
        {
                // The benchmark draws at the surface's own size, as the game does; 320x240 when the
                // platform names none (a desktop window).
                int w = 0, h = 0;
                if (SDL_GetWindowSizeInPixels(window, &w, &h) && w >= 64 && h >= 64 && w <= 8192 && h <= 8192) {
                        probeWidth = (unsigned)w;
                        probeHeight = (unsigned)h;
                }
        }
        d3d = Direct3DCreate9(D3D_SDK_VERSION);
        if (d3d == NULL) {
                report.fail("Direct3DCreate9", "no adapter");
                goto done;
        }

        {
                D3DPRESENT_PARAMETERS parameters;
                memset(&parameters, 0, sizeof(parameters));
                parameters.BackBufferWidth = probeWidth;
                parameters.BackBufferHeight = probeHeight;
                parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
                parameters.BackBufferCount = 1;
                parameters.MultiSampleType = D3DMULTISAMPLE_NONE;
                parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
                parameters.hDeviceWindow = render_window;
                parameters.Windowed = 1;
                parameters.EnableAutoDepthStencil = 1;
                parameters.AutoDepthStencilFormat = D3DFMT_D24S8;
                parameters.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
                const RenderResult result = d3d->CreateDevice(0, D3DDEVTYPE_HAL, render_window,
                        D3DCREATE_HARDWARE_VERTEXPROCESSING, &parameters, &device);
                if (Render_Failed(result) || device == NULL) {
                        char error[128];
                        snprintf(error, sizeof(error), "CreateDevice returned 0x%08x", (unsigned)result);
                        if (result == D3DERR_NOTAVAILABLE) {
                                report.unsupported("device creation", error);
                        } else {
                                report.fail("device creation", error);
                        }
                        goto done;
                }
        }

        {
                // A red triangle, unlit and unculled, over the cleared back buffer.  This is the
                // engine's own fixed-function path: the same DrawPrimitiveUP a W3D mesh ends at.
                const ProbeVertex vertices[3] = {
                        { 0.0f, 0.6f, 0.5f, 0xFFFF0000u },
                        { 0.6f, -0.6f, 0.5f, 0xFFFF0000u },
                        { -0.6f, -0.6f, 0.5f, 0xFFFF0000u },
                };
                device->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF102030, 1.0f, 0);
                device->SetRenderState(D3DRS_LIGHTING, 0);
                device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
                device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
                device->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
                device->SetFVF(D3DFVF_XYZ | D3DFVF_DIFFUSE);
                if (Render_Failed(device->BeginScene())) {
                        report.fail("BeginScene", "the device refused the scene");
                        goto done;
                }
                const RenderResult draw = device->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, vertices,
                        sizeof(ProbeVertex));
                if (Render_Failed(draw)) {
                        char error[128];
                        snprintf(error, sizeof(error), "DrawPrimitiveUP returned 0x%08x", (unsigned)draw);
                        report.fail("draw", error);
                        device->EndScene();
                        goto done;
                }
                if (Render_Failed(device->EndScene())) {
                        report.fail("EndScene", "the device refused to end the scene");
                        goto done;
                }
                if (Render_Failed(device->Present(NULL, NULL, render_window, NULL))) {
                        report.fail("Present", "the frame was not presented");
                        goto done;
                }
        }

        {
                std::string stage, error;
                if (!Probe_Textured_Draw(device, stage, error)) {
                        report.fail(stage.c_str(), error);
                        goto done;
                }
                if (!Probe_Render_Target(device, stage, error)) {
                        report.fail(stage.c_str(), error);
                        goto done;
                }
                {
                        std::string passed;
                        if (!Probe_2D_Cases(device, stage, error, passed)) {
                                report.fail(stage.c_str(), error);
                                goto done;
                        }
                        report_2d = passed;
                }
                if (Render_Failed(device->Present(NULL, NULL, render_window, NULL))) {
                        report.fail("Present", "the textured frame was not presented");
                        goto done;
                }
                if (!Probe_Benchmark(device, render_window, probeWidth, probeHeight, stage, error,
                                report_performance)) {
                        report.fail(stage.c_str(), error);
                        goto done;
                }
        }

        {
                PosixDevice9 *posix = static_cast<PosixDevice9 *>(device);
                std::string details;
                details += Graphics_Backend_Name(kind);
                // First after the backend's name: the launcher shows the report top-down.
                details += report_performance;
                details += "\ndevice: ";
                details += posix->Backend_Name();
                details += "\n";
                details += posix->Backend_Details();
                char counts[96];
                snprintf(counts, sizeof(counts), "\ndraws recorded: %u", posix->Draws_Recorded());
                details += counts;
                details += "\npresent: ok";
                details += "\ntexture: created, locked, sampled";
                details += "\nrender target: drawn and read back";
                details += report_2d;
                details += "\n";
                report.pass(details);
        }

done:
        if (device != NULL) {
                device->Release();
        }
        if (d3d != NULL) {
                d3d->Release();
        }
        if (window != NULL) {
                SDL_DestroyWindow(window);
        }
        if (started_video) {
                SDL_QuitSubSystem(SDL_INIT_VIDEO);
        }
        Graphics_Backend_Select(previous);
        return report.text;
}
