// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The launcher's graphics test.  See GraphicsProbe.h.

#include "GraphicsProbe.h"

#include "GraphicsBackend.h"
#include "PosixDevice9.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <string.h>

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
        Graphics_Backend_Prepare_Window();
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
        d3d = Direct3DCreate9(D3D_SDK_VERSION);
        if (d3d == NULL) {
                report.fail("Direct3DCreate9", "no adapter");
                goto done;
        }

        {
                D3DPRESENT_PARAMETERS parameters;
                memset(&parameters, 0, sizeof(parameters));
                parameters.BackBufferWidth = 320;
                parameters.BackBufferHeight = 240;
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
                device->SetRenderState(D3DRS_LIGHTING, FALSE);
                device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
                device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
                device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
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
                PosixDevice9 *posix = static_cast<PosixDevice9 *>(device);
                std::string details;
                details += Graphics_Backend_Name(kind);
                details += "\ndevice: ";
                details += posix->Backend_Name();
                details += "\n";
                details += posix->Backend_Details();
                char counts[96];
                snprintf(counts, sizeof(counts), "\ndraws recorded: %u", posix->Draws_Recorded());
                details += counts;
                details += "\npresent: ok\n";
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
