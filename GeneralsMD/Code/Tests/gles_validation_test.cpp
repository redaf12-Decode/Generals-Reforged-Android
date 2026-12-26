// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// Reproducible GLES validation scenes.
//
// This test does not claim that a phone drew a correct picture.  It drives the shipping GLES
// decision code - the fixed-function GLSL generators, the state cache and the resource mirror - over
// the twelve scenes RAW 5 names, and it builds deterministic software reference images for the
// 2D scenes (main menu, options, text and command bar) so a composition change is visible here.
// The device-only checks are listed in docs/android-port/GLES-RENDERING-VALIDATION.md.

#include "GlesDiagnostics.h"
#include "GlesMilestones.h"
#include "GlesProbe2D.h"
#include "GlesPrimitiveOrder.h"
#include "GlesProgramText.h"
#include "GlesResources.h"
#include "GlesState.h"
#include "GlesTexture.h"
#include "GlesViewport.h"
#include "SdlDevice/Common/SdlPresentFit.h"

#include "Platform/D3D9Posix.h"
#include "PosixResources9.h"
#include "ffshader.h"
#include "ffvertex.h"

#include <limits>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

static unsigned g_checks = 0;
static unsigned g_failures = 0;
static const char *g_outputDir = NULL;

static void check(bool condition, const char *what)
{
        ++g_checks;
        if (!condition) {
                ++g_failures;
                printf("FAIL: %s\n", what);
        }
}

// --- recording GLES ------------------------------------------------------------------------------
static unsigned g_texUploads = 0;
static unsigned g_texDeletes = 0;
static GLenum g_nextError = GL_NO_ERROR;
static bool g_failNextTexImage = false;
static const GLenum kFramebufferIncomplete = 0x8CD6;   // kFramebufferIncomplete
static GLenum g_nextFramebufferStatus = GL_FRAMEBUFFER_COMPLETE;
static GLenum g_lastDepthInternal = 0;
static GLenum g_lastDepthAttachment = 0;
static GLsizei g_lastDepthWidth = 0;
static GLsizei g_lastDepthHeight = 0;
static GLuint g_lastDepthRenderbuffer = 0;
static unsigned g_renderbuffersGenerated = 0;
static unsigned g_renderbuffersDeleted = 0;
static unsigned g_framebuffersDeleted = 0;
static unsigned char g_readback[16 * 16 * 4];

static void Stub_Any() {}
static void Stub_GenTextures(GLsizei count, GLuint *names)
{
        static GLuint next = 100;
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = next++;
        }
}
static void Stub_GenFramebuffers(GLsizei count, GLuint *names)
{
        static GLuint next = 200;
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = next++;
        }
}
static void Stub_GenRenderbuffers(GLsizei count, GLuint *names)
{
        static GLuint next = 300;
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = next++;
                ++g_renderbuffersGenerated;
        }
}
static void Stub_DeleteRenderbuffers(GLsizei count, const GLuint *)
{
        g_renderbuffersDeleted += (unsigned)count;
}
static void Stub_DeleteFramebuffers(GLsizei count, const GLuint *)
{
        g_framebuffersDeleted += (unsigned)count;
}
static void Stub_TexImage2D(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)
{
        ++g_texUploads;
        if (g_failNextTexImage) {
                g_nextError = GL_INVALID_ENUM;
                g_failNextTexImage = false;
        }
}
static void Stub_CompressedTexImage2D(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *)
{
        ++g_texUploads;
}
static void Stub_DeleteTextures(GLsizei count, const GLuint *)
{
        g_texDeletes += (unsigned)count;
}
static GLenum Stub_CheckFramebufferStatus(GLenum) { return g_nextFramebufferStatus; }
static GLenum Stub_GetError()
{
        const GLenum error = g_nextError;
        g_nextError = GL_NO_ERROR;
        return error;
}
static const GLubyte *Stub_GetString(GLenum) { return (const GLubyte *)""; }
static void Stub_RenderbufferStorage(GLenum target, GLenum internal, GLsizei width, GLsizei height)
{
        if (target == GL_RENDERBUFFER) {
                g_lastDepthInternal = internal;
                g_lastDepthWidth = width;
                g_lastDepthHeight = height;
        }
}
static void Stub_FramebufferRenderbuffer(GLenum, GLenum attachment, GLenum, GLuint renderbuffer)
{
        g_lastDepthAttachment = attachment;
        g_lastDepthRenderbuffer = renderbuffer;
}
static void Stub_ReadPixels(GLint, GLint, GLsizei width, GLsizei height, GLenum, GLenum, void *pixels)
{
        const size_t bytes = (size_t)width * height * 4;
        if (bytes <= sizeof(g_readback)) {
                memcpy(pixels, g_readback, bytes);
        }
}

static GlesApi Make_Api()
{
        GlesApi api;
        void (**slots)() = reinterpret_cast<void (**)()>(&api);
        for (size_t i = 0; i < sizeof(GlesApi) / sizeof(void (*)()); ++i) {
                slots[i] = &Stub_Any;
        }
        api.GenTextures = &Stub_GenTextures;
        api.GenFramebuffers = &Stub_GenFramebuffers;
        api.GenRenderbuffers = &Stub_GenRenderbuffers;
        api.TexImage2D = &Stub_TexImage2D;
        api.CompressedTexImage2D = &Stub_CompressedTexImage2D;
        api.DeleteTextures = &Stub_DeleteTextures;
        api.DeleteRenderbuffers = &Stub_DeleteRenderbuffers;
        api.DeleteFramebuffers = &Stub_DeleteFramebuffers;
        api.CheckFramebufferStatus = &Stub_CheckFramebufferStatus;
        api.GetError = &Stub_GetError;
        api.GetString = &Stub_GetString;
        api.ReadPixels = &Stub_ReadPixels;
        api.RenderbufferStorage = &Stub_RenderbufferStorage;
        api.FramebufferRenderbuffer = &Stub_FramebufferRenderbuffer;
        return api;
}

static PosixTexture9 *Make_Texture(unsigned width, unsigned height, D3DFORMAT format = D3DFMT_A8R8G8B8,
        RenderUInt32 usage = 0)
{
        return PosixTexture9::create(width, height, 1, usage, format, D3DPOOL_MANAGED);
}

// --- deterministic 2D reference images -----------------------------------------------------------
static void Paint_Rect(std::vector<unsigned> &picture, int size, int x0, int y0, int x1, int y1,
        unsigned colour)
{
        for (int y = y0 < 0 ? 0 : y0; y < y1 && y < size; ++y) {
                for (int x = x0 < 0 ? 0 : x0; x < x1 && x < size; ++x) {
                        picture[(size_t)y * size + x] = colour;
                }
        }
}

static void Paint_Glyph(std::vector<unsigned> &picture, int size, int left, int top)
{
        for (int y = 0; y < 8; ++y) {
                for (int x = 0; x < 8; ++x) {
                        const unsigned source = Probe2D_Texture_Colour(2, 14 + x, 14 + y);
                        if ((source >> 24) != 0) {
                                Paint_Rect(picture, size, left + x, top + y, left + x + 1, top + y + 1,
                                        source);
                        }
                }
        }
}

static void Check_Picture(const char *name, const std::vector<unsigned> &picture,
        const unsigned *samples, const unsigned *expected, const unsigned *tolerance, unsigned count,
        const char **what)
{
        if (count > 3) {
                check(false, "a reference case may promise at most three samples");
                return;
        }
        Probe2DCase probeCase = {};
        probeCase.Name = name;
        probeCase.Viewport[2] = Probe2D_Target_Size();
        probeCase.Viewport[3] = Probe2D_Target_Size();
        probeCase.SampleCount = count;
        for (unsigned i = 0; i < count; ++i) {
                probeCase.Samples[i].X = (int)(samples[i * 2 + 0]);
                probeCase.Samples[i].Y = (int)(samples[i * 2 + 1]);
                probeCase.Samples[i].Expected = expected[i];
                probeCase.Samples[i].Tolerance = tolerance[i];
                probeCase.Samples[i].What = what[i];
        }
        std::string failure;
        check(Probe2D_Verify(probeCase, &picture[0], Probe2D_Target_Size(), Probe2D_Target_Size(), failure),
                failure.empty() ? name : failure.c_str());
}

static std::vector<unsigned> Make_Menu_Reference()
{
        const int size = (int)Probe2D_Target_Size();
        std::vector<unsigned> picture((size_t)size * size, 0xFF101820u);
        Paint_Rect(picture, size, 6, 6, 58, 58, 0xFF202830u);
        Paint_Rect(picture, size, 6, 6, 58, 16, 0xFF3050A0u);
        Paint_Rect(picture, size, 10, 22, 54, 30, 0xFF4050C0u);
        Paint_Rect(picture, size, 10, 36, 54, 44, 0xFF4050C0u);
        Paint_Glyph(picture, size, 18, 8);
        return picture;
}

static std::vector<unsigned> Make_Options_Reference()
{
        const int size = (int)Probe2D_Target_Size();
        std::vector<unsigned> picture((size_t)size * size, 0xFF101820u);
        Paint_Rect(picture, size, 6, 6, 58, 58, 0xFF202830u);
        Paint_Rect(picture, size, 8, 18, 56, 24, 0xFF303840u);
        Paint_Rect(picture, size, 8, 18, 32, 24, 0xFF30C040u);
        Paint_Rect(picture, size, 8, 32, 14, 38, 0xFF30C040u);
        Paint_Rect(picture, size, 10, 46, 54, 53, 0xFF4050C0u);
        return picture;
}

static std::vector<unsigned> Make_Text_Reference()
{
        const int size = (int)Probe2D_Target_Size();
        std::vector<unsigned> picture((size_t)size * size, 0xFF000000u);
        for (int y = 0; y < 8; ++y) {
                for (int x = 0; x < 8; ++x) {
                        const unsigned source = Probe2D_Texture_Colour(2, 14 + x, 14 + y);
                        if ((source >> 24) != 0) {
                                Paint_Rect(picture, size, 20 + x, 20 + y, 21 + x, 21 + y, source);
                        }
                }
        }
        return picture;
}

static std::vector<unsigned> Make_Command_Bar_Reference()
{
        const int size = (int)Probe2D_Target_Size();
        std::vector<unsigned> picture((size_t)size * size, 0xFF101820u);
        Paint_Rect(picture, size, 0, 48, 64, 64, 0xFF303840u);
        for (int y = 0; y < 8; ++y) {
                for (int x = 0; x < 8; ++x) {
                        Paint_Rect(picture, size, 8 + x, 52 + y, 9 + x, 53 + y,
                                Probe2D_Texture_Colour(1, x, y));
                        Paint_Rect(picture, size, 24 + x, 52 + y, 25 + x, 53 + y,
                                Probe2D_Texture_Colour(1, 32 + x, 32 + y));
                }
        }
        return picture;
}

static void Test_Startup_And_Lifecycle()
{
        GlesMilestones milestones;
        check(milestones.Requests_Count() == 0, "a new session has asked for no draw");
        milestones.Requested();
        GlesMilestone line;
        check(milestones.Once(GlesStage::ContextReady, 1, "context=1", &line),
                "the context-ready stage is recorded once");
        check(milestones.Once(GlesStage::DrawRequested, 1, "fvf=0x252", &line),
                "the first draw request is recorded");
        check(!milestones.Once(GlesStage::DrawRequested, 1, "fvf=0x252", &line),
                "the same stage is not recorded twice");
        milestones.Submitted();
        milestones.Present_Entered();
        milestones.Swap_Returned();
        check(milestones.Requests_Count() == 1, "one request is counted");
        check(milestones.Submitted_Count() == 1, "one submission is counted");
        check(milestones.Swaps_Count() == 1, "one swap is counted");
        check(milestones.Presented(), "only a returned swap says a frame was presented");
        check(milestones.Counters().find("draw requests=1 submitted=1 refused=0") != std::string::npos,
                "the counter text names requests, submissions and refusals");

        unsigned char black[4] = { 0, 0, 0, 255 };
        unsigned char colour[4] = { 255, 0, 0, 255 };
        check(Gles_Count_Non_Black(black, 1, 8) == 0, "an opaque black pixel is black");
        check(Gles_Count_Non_Black(colour, 1, 8) == 1, "a red pixel is not black");

        GlesDiagnosticSnapshot snapshot = {};
        snapshot.Frame = 1;
        snapshot.ContextSerial = 1;
        snapshot.DrawRequests = 3;
        snapshot.DrawSubmissions = 2;
        snapshot.DrawRefusals = 1;
        snapshot.Presents = 1;
        snapshot.Swaps = 1;
        snapshot.BufferUploadFailures = 1;
        snapshot.Viewport[2] = 64;
        snapshot.Viewport[3] = 64;
        const std::string diagnostic = Gles_Diagnostic_Line("startup", snapshot);
        check(diagnostic.find("GLES_DIAGNOSTICS") == 0, "the diagnostic line has its stable prefix");
        check(diagnostic.find("draws=req:3/sub:2/refused:1") != std::string::npos,
                "the diagnostic line carries draw requests, submissions and refusals");
        check(diagnostic.find("buffer_upload_failures=1") != std::string::npos,
                "the diagnostic line carries refused buffer uploads");
        check(diagnostic.find("viewport=0,0,64,64") != std::string::npos,
                "the diagnostic line carries the viewport");
}

static bool Has_Probe_Case(const char *name)
{
        unsigned count = 0;
        const Probe2DCase *cases = Probe2D_Cases(count);
        for (unsigned i = 0; i < count; ++i) {
                if (strcmp(cases[i].Name, name) == 0) {
                        return true;
                }
        }
        return false;
}

static void Test_Main_Menu()
{
        check(Has_Probe_Case("main menu panel"), "the device probe has a main-menu case");
        const std::vector<unsigned> picture = Make_Menu_Reference();
        const unsigned samples[] = { 32, 12, 32, 26, 2, 2 };
        const unsigned expected[] = { 0xFF3050A0u, 0xFF4050C0u, 0xFF101820u };
        const unsigned tolerance[] = { 2, 2, 2 };
        const char *what[] = { "the menu title bar", "a menu button", "the desktop behind the menu" };
        Check_Picture("main menu", picture, samples, expected, tolerance, 3, what);
}

static void Test_Options_Menu()
{
        check(Has_Probe_Case("options menu controls"), "the device probe has an options-menu case");
        const std::vector<unsigned> picture = Make_Options_Reference();
        const unsigned samples[] = { 20, 21, 48, 21, 11, 35 };
        const unsigned expected[] = { 0xFF30C040u, 0xFF303840u, 0xFF30C040u };
        const unsigned tolerance[] = { 2, 2, 2 };
        const char *what[] = { "the slider's filled part", "the slider's empty part",
                "a checked box" };
        Check_Picture("options menu", picture, samples, expected, tolerance, 3, what);
}

static void Test_Text()
{
        const std::vector<unsigned> picture = Make_Text_Reference();
        const unsigned samples[] = { 20, 20, 40, 40 };
        const unsigned expected[] = { 0xFFFFFFFFu, 0xFF000000u };
        const unsigned tolerance[] = { 2, 2 };
        const char *what[] = { "the glyph stroke", "the transparent space beside it" };
        Check_Picture("text", picture, samples, expected, tolerance, 2, what);
}

static void Test_Command_Bar()
{
        check(Has_Probe_Case("command bar and build icons"), "the device probe has a command-bar case");
        const std::vector<unsigned> picture = Make_Command_Bar_Reference();
        const unsigned samples[] = { 10, 54, 26, 54, 2, 54 };
        const unsigned expected[] = { 0xFF00FF00u, 0xFF0000FFu, 0xFF303840u };
        const unsigned tolerance[] = { 2, 2, 2 };
        const char *what[] = { "the first build icon's green corner",
                "the second build icon's blue right half", "the command bar between icons" };
        Check_Picture("command bar", picture, samples, expected, tolerance, 3, what);
}

// --- scene programs -------------------------------------------------------------------------------
struct ValidationScene
{
        const char *Id;
        RenderUInt32 FVF;
        unsigned Stages;
        bool Lighting;
        bool Fog;
        bool Blend;
};

static const ValidationScene kScenes[] = {
        { "startup-and-first-frame", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, false },
        { "main-menu", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, false },
        { "options-menus", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, false },
        { "text-rendering", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, true },
        { "command-bar-and-build-icons", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, true },
        { "unit-models-and-terrain", D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2, 2, true, true, false },
        { "water-and-transparency", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2, 2, false, false, true },
        { "shadows", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, true },
        { "particles-and-explosions", D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2, 2, false, false, true },
        { "render-target-transitions", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, false },
        { "screen-resize-and-orientation", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, false },
        { "background-resume-lifecycle", D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, 1, false, false, false },
};

static void Write_Program(const char *stage, unsigned index, const std::string &text)
{
        if (g_outputDir == NULL) {
                return;
        }
        char path[512];
        snprintf(path, sizeof(path), "%s/scene%02u.%s", g_outputDir, index, stage);
        FILE *file = fopen(path, "wb");
        if (file == NULL) {
                return;
        }
        fwrite(text.data(), 1, text.size(), file);
        fclose(file);
}

static void Generate_Scene_Programs(const ValidationScene &scene, unsigned index, std::string &vertexText,
        std::string &pixelText)
{
        VertexPipelineDescription vertex = {};
        vertex.FVF = scene.FVF;
        vertex.LightingEnabled = scene.Lighting;
        vertex.FogEnabled = scene.Fog;
        if (scene.Fog) {
                vertex.FogVertexMode = D3DFOG_LINEAR;
        }
        vertex.StageCount = scene.Stages;
        for (unsigned stage = 0; stage < scene.Stages; ++stage) {
                vertex.Stages[stage].TextureCoordinateIndex = D3DTSS_TCI_PASSTHRU | stage;
                vertex.Stages[stage].TextureTransformFlags = D3DTTFF_DISABLE;
        }

        CombinerDescription pixel = {};
        pixel.StageCount = scene.Stages;
        pixel.PixelPipeline.FogEnabled = scene.Fog;
        for (unsigned stage = 0; stage < scene.Stages; ++stage) {
                pixel.Stages[stage].TextureBound = true;
                pixel.Stages[stage].ColourOperation = FF_TOP_MODULATE;
                pixel.Stages[stage].AlphaOperation = FF_TOP_MODULATE;
                pixel.Stages[stage].ColourArgument1 = FF_TA_TEXTURE;
                pixel.Stages[stage].AlphaArgument1 = FF_TA_TEXTURE;
                pixel.Stages[stage].ColourArgument2 = FF_TA_DIFFUSE;
                pixel.Stages[stage].AlphaArgument2 = FF_TA_DIFFUSE;
        }

        std::string refusal;
        check(Gles_Fixed_Function_Vertex_GLSL(vertex, vertexText, refusal),
                (std::string("the vertex program for ") + scene.Id + " is generated").c_str());
        check(Gles_Fixed_Function_Pixel_GLSL(pixel, pixelText, refusal),
                (std::string("the pixel program for ") + scene.Id + " is generated").c_str());
        check(!vertexText.empty(), "the vertex program has text");
        check(!pixelText.empty(), "the pixel program has text");
        check(pixelText.find("gl_FragColor") != std::string::npos || pixelText.find("out ") != std::string::npos,
                "the pixel program has a fragment output");
        check(scene.Stages == 1 || (pixelText.find("TexCoord1") != std::string::npos
                || pixelText.find("texcoord1") != std::string::npos || pixelText.find("vTexCoord1") != std::string::npos),
                "a two-stage scene names its second coordinate");
        Write_Program("vert", index, vertexText);
        Write_Program("frag", index, pixelText);
}

static void Test_Scene_Programs()
{
        const unsigned count = (unsigned)(sizeof(kScenes) / sizeof(kScenes[0]));
        check(count == 12, "there are twelve validation scenes");
        for (unsigned i = 0; i < count; ++i) {
                for (unsigned j = i + 1; j < count; ++j) {
                        check(strcmp(kScenes[i].Id, kScenes[j].Id) != 0, "every scene has a unique id");
                }
                std::string vertexText, pixelText;
                Generate_Scene_Programs(kScenes[i], i, vertexText, pixelText);
        }
}

static void Test_Resources_And_Targets()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);

        PosixTexture9 *texture = Make_Texture(16, 16);
        check(texture != NULL, "a 16x16 A8R8G8B8 texture is made");
        if (texture == NULL) {
                return;
        }
        std::string refusal;
        const unsigned before = g_texUploads;
        check(resources.Texture(*texture, refusal) != 0, "the texture resolves to a GL name");
        check(g_texUploads == before + 1, "the texture uploads once");
        check(resources.Texture_Upload_Failures() == 0, "a valid upload does not count as a failure");

        // A texture that fails at glTexImage2D is refused and counted, not sampled as stale unit 0.
        g_failNextTexImage = true;
        PosixTexture9 *bad = Make_Texture(8, 8);
        check(bad != NULL, "a second texture is made");
        if (bad != NULL) {
                const GLuint badName = resources.Texture(*bad, refusal);
                check(badName == 0, "a failed upload returns no GL name");
                check(!refusal.empty(), "a failed upload names its reason");
                check(resources.Texture_Upload_Failures() == 1, "the failed upload is counted");
                bad->Release();
        }

        IDirect3DSurface9 *surface = NULL;
        check(texture->GetSurfaceLevel(0, &surface) == D3D_OK, "the texture has a surface");
        if (surface != NULL) {
                g_nextFramebufferStatus = kFramebufferIncomplete;
                const GLuint failed = resources.Framebuffer(surface, NULL, 16, 16, refusal);
                check(failed == 0, "an incomplete target is refused");
                check(resources.Framebuffer_Failures() == 1, "the incomplete target is counted");
                g_nextFramebufferStatus = GL_FRAMEBUFFER_COMPLETE;
                const GLuint target = resources.Framebuffer(surface, NULL, 16, 16, refusal);
                check(target != 0, "a complete target is returned");
                check(resources.Framebuffer_Checks() >= 2, "every target check is counted");
                if (target != 0) {
                        memset(g_readback, 0x30, sizeof(g_readback));
                        check(resources.Download(surface, refusal), "the drawn target reads back");
                        check(static_cast<PosixSurface9 *>(surface)->image().bytes() != NULL,
                                "the CPU image has storage");
                }
        }
        if (surface != NULL) {
                surface->Release();
        }
        texture->Release();
}

static void Test_Render_Target_Transitions()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixSurface9 *colour = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depthA = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depthB = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(colour != NULL && depthA != NULL && depthB != NULL, "the target resources are made");
        if (colour == NULL || depthA == NULL || depthB == NULL) {
                return;
        }
        std::string refusal;
        const GLuint first = resources.Framebuffer(colour, depthA, 8, 8, refusal);
        const GLuint second = resources.Framebuffer(colour, depthB, 8, 8, refusal);
        check(first != 0 && second != 0, "both targets are complete");
        check(first != second, "a different depth surface makes a different target");
        check(resources.Framebuffer(colour, depthA, 8, 8, refusal) != first,
                "switching back re-makes the target rather than reusing the other depth");

        PosixSurface9 *depthNoStencil = PosixSurface9::createStandalone(8, 8, D3DFMT_D24X8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(depthNoStencil != NULL, "a D24X8 depth surface is made");
        if (depthNoStencil != NULL) {
                check(resources.Framebuffer(colour, depthNoStencil, 8, 8, refusal) != 0,
                        "the D24X8 target is complete");
                check(g_lastDepthInternal == GL_DEPTH_COMPONENT24
                                && g_lastDepthAttachment == GL_DEPTH_ATTACHMENT,
                        "D24X8 attaches depth only, with no stencil");
                PosixSurface9 *depthStencil = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                        D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
                check(depthStencil != NULL, "a D24S8 depth surface is made");
                if (depthStencil != NULL) {
                        check(resources.Framebuffer(colour, depthStencil, 8, 8, refusal) != 0,
                                "the D24S8 target is complete");
                        check(g_lastDepthInternal == GL_DEPTH24_STENCIL8
                                        && g_lastDepthAttachment == GL_DEPTH_STENCIL_ATTACHMENT,
                                "D24S8 attaches packed depth and stencil");
                        depthStencil->Release();
                }
                depthNoStencil->Release();
        }
        // Direct3D 9 lets a depth surface be larger than its render target (SetRenderTarget requires
        // only >=), and the engine relies on it: Set_Render_Target(surface, true) attaches the back
        // buffer's 800x600 depth to the 512x512 shadow and water targets.  GL needs the two sizes to
        // be equal, so the renderbuffer is made at the target size and the surface's own size stops
        // being a constraint.
        PosixSurface9 *depthLarger = PosixSurface9::createStandalone(16, 16, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(depthLarger != NULL, "a larger depth surface is made");
        if (depthLarger != NULL) {
                bool createdLarger = false;
                check(resources.Framebuffer(colour, depthLarger, 8, 8, refusal, &createdLarger) != 0,
                        "a depth surface larger than the target is attached, as Direct3D 9 allows");
                check(createdLarger, "the first target at this size creates the renderbuffer");
                check(g_lastDepthWidth == 8 && g_lastDepthHeight == 8,
                        "the renderbuffer is made at the target size, not at the surface's size");
                check(g_lastDepthInternal == GL_DEPTH24_STENCIL8
                                && g_lastDepthAttachment == GL_DEPTH_STENCIL_ATTACHMENT,
                        "the larger surface keeps its format and its stencil");
                depthLarger->Release();
        }
        colour->Release();
        depthA->Release();
        depthB->Release();
        resources.Collect_Dead();
}

static void Test_Shared_Depth_Identity()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        g_renderbuffersGenerated = 0;
        g_renderbuffersDeleted = 0;
        g_lastDepthRenderbuffer = 0;
        PosixSurface9 *colourA = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *colourB = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depth = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(colourA != NULL && colourB != NULL && depth != NULL, "the shared depth resources are made");
        if (colourA == NULL || colourB == NULL || depth == NULL) {
                return;
        }
        std::string refusal;
        bool createdA = false;
        const GLuint targetA = resources.Framebuffer(colourA, depth, 8, 8, refusal, &createdA);
        const GLuint renderbufferA = g_lastDepthRenderbuffer;
        check(targetA != 0 && createdA, "the first target creates the depth renderbuffer");
        check(resources.Take_Depth_Clear(colourA), "the new shared depth is cleared once");
        check(!resources.Take_Depth_Clear(colourA), "the target's clear request is consumed");
        const unsigned generatedAfterA = g_renderbuffersGenerated;
        bool createdB = true;
        const GLuint targetB = resources.Framebuffer(colourB, depth, 8, 8, refusal, &createdB);
        const GLuint renderbufferB = g_lastDepthRenderbuffer;
        check(targetB != 0 && targetB != targetA, "the second color target gets its own framebuffer");
        check(!createdB, "the second color target does not create a second depth renderbuffer");
        check(renderbufferB == renderbufferA, "both framebuffers attach the same GLES depth renderbuffer");
        check(g_renderbuffersGenerated == generatedAfterA,
                "the shared depth surface allocates exactly one renderbuffer");
        check(resources.Depth_Resource_Count() == 1, "the registry holds one depth resource");

        colourA->Release();
        resources.Collect_Dead();
        check(resources.Depth_Resource_Count() == 1, "releasing the first color target keeps shared depth");
        check(g_renderbuffersDeleted == 0, "releasing one target does not delete the shared depth");
        check(resources.Framebuffer(colourB, depth, 8, 8, refusal) == targetB,
                "the surviving target still reuses its framebuffer and shared depth");

        depth->Release();
        resources.Collect_Dead();
        check(resources.Depth_Resource_Count() == 0, "releasing the depth surface retires its resource");
        check(g_renderbuffersDeleted == 1, "the shared depth is deleted exactly once");
        colourB->Release();
        resources.Collect_Dead();
        check(g_renderbuffersDeleted == 1, "the later color release does not double-delete depth");
}

static void Test_Borrowed_Depth()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        g_renderbuffersGenerated = 0;
        g_renderbuffersDeleted = 0;
        g_lastDepthRenderbuffer = 0;
        PosixSurface9 *colour = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depth = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(colour != NULL && depth != NULL, "the borrowed depth resources are made");
        if (colour == NULL || depth == NULL) {
                return;
        }
        std::string refusal;
        bool created = true;
        const GLuint external = 900;
        const GLuint target = resources.Framebuffer(colour, depth, 8, 8, refusal, &created, external, false);
        check(target != 0 && !created, "an explicitly borrowed depth does not allocate a renderbuffer");
        check(g_lastDepthRenderbuffer == external, "the borrowed renderbuffer is attached unchanged");
        check(resources.Depth_Resource_Count() == 0, "a borrowed depth is not entered in the owned registry");
        check(!resources.Take_Depth_Clear(colour), "a borrowed depth has no registry clear request");
        colour->Release();
        resources.Collect_Dead();
        check(g_renderbuffersDeleted == 0, "deleting a target never deletes a borrowed renderbuffer");
        depth->Release();
        resources.Collect_Dead();
}

static void Test_Borrowed_Depth_Retired_With_Owner()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        g_renderbuffersGenerated = 0;
        g_renderbuffersDeleted = 0;
        g_framebuffersDeleted = 0;
        g_lastDepthRenderbuffer = 0;
        g_nextFramebufferStatus = GL_FRAMEBUFFER_COMPLETE;
        PosixSurface9 *colourA = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *colourB = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depth = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(colourA != NULL && colourB != NULL && depth != NULL,
                "the borrowed-depth retirement resources are made");
        if (colourA == NULL || colourB == NULL || depth == NULL) {
                return;
        }
        std::string refusal;
        bool created = true;
        const GLuint ownerTarget = resources.Framebuffer(colourA, depth, 8, 8, refusal, &created);
        const GLuint ownedDepth = g_lastDepthRenderbuffer;
        check(ownerTarget != 0 && created, "the owner target creates a depth renderbuffer");
        const GLuint borrowedTarget = resources.Framebuffer(colourB, depth, 8, 8, refusal, NULL,
                ownedDepth, false);
        check(borrowedTarget != 0, "the second target borrows the owner's renderbuffer");

        colourA->Release();
        resources.Collect_Dead();
        check(g_renderbuffersDeleted == 1,
                "the last owner retires the renderbuffer once the borrowing target is gone");
        check(g_framebuffersDeleted == 2,
                "retiring the depth also retires the framebuffer that borrowed it");

        // The surface is still alive.  A new target must allocate fresh storage rather than reuse
        // an FBO that names a deleted renderbuffer.
        const GLuint rebuilt = resources.Framebuffer(colourB, depth, 8, 8, refusal);
        check(rebuilt != 0, "a target can be rebuilt after its borrowed depth was retired");
        check(g_lastDepthRenderbuffer != ownedDepth, "the rebuilt target has a new depth renderbuffer");

        colourB->Release();
        depth->Release();
        resources.Collect_Dead();
}

static void Test_Depth_Size_Key()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        g_renderbuffersGenerated = 0;
        g_renderbuffersDeleted = 0;
        PosixSurface9 *bigColour = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *smallColour = PosixSurface9::createStandalone(4, 4, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depth = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(bigColour != NULL && smallColour != NULL && depth != NULL, "the size-key resources are made");
        if (bigColour == NULL || smallColour == NULL || depth == NULL) {
                return;
        }
        std::string refusal;
        bool createdBig = false;
        const GLuint big = resources.Framebuffer(bigColour, depth, 8, 8, refusal, &createdBig);
        const GLuint bigDepth = g_lastDepthRenderbuffer;
        check(big != 0 && createdBig, "the 8x8 target is complete and creates its depth");
        bool createdSmall = true;
        const GLuint small = resources.Framebuffer(smallColour, depth, 4, 4, refusal, &createdSmall);
        const GLuint smallDepth = g_lastDepthRenderbuffer;
        check(small != 0 && small != big, "the 4x4 target is complete with its own framebuffer");
        check(createdSmall, "a second target size creates its own renderbuffer");
        check(smallDepth != bigDepth, "two target sizes never share one depth renderbuffer");
        check(g_lastDepthWidth == 4 && g_lastDepthHeight == 4, "the 4x4 renderbuffer is 4x4");
        check(resources.Depth_Resource_Count() == 2, "one depth resource per target size");
        check(resources.Depth_Created_Count() == 2 && resources.Depth_Reused_Count() == 0,
                "both renderbuffers were created, none reused yet");

        // Returning to the first size reuses its renderbuffer: the key is the size, not the order.
        const unsigned generated = g_renderbuffersGenerated;
        bool createdAgain = true;
        check(resources.Framebuffer(bigColour, depth, 8, 8, refusal, &createdAgain) == big,
                "the 8x8 target is still cached");
        check(!createdAgain && g_renderbuffersGenerated == generated,
                "no third renderbuffer is allocated for a size that already exists");

        // A different colour target at the same size shares the renderbuffer.
        PosixSurface9 *secondBig = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(secondBig != NULL, "a second 8x8 colour target is made");
        if (secondBig != NULL) {
                bool createdSecond = true;
                check(resources.Framebuffer(secondBig, depth, 8, 8, refusal, &createdSecond) != 0,
                        "a second 8x8 target is complete");
                check(!createdSecond && g_lastDepthRenderbuffer == bigDepth,
                        "the same size shares the same renderbuffer");
                check(resources.Depth_Reused_Count() == 1, "the shared renderbuffer is counted as reused");
                secondBig->Release();
                resources.Collect_Dead();
        }
        check(resources.Depth_Resource_Count() == 2, "releasing one 8x8 target keeps both sizes' depth");

        // A renderbuffer lives while a target references it.  The last 8x8 target goes first, so the
        // 4x4 storage must survive it and only go with its own target.
        bigColour->Release();
        resources.Collect_Dead();
        check(resources.Depth_Resource_Count() == 1, "the 4x4 target's depth outlives the 8x8 target");
        smallColour->Release();
        resources.Collect_Dead();
        check(resources.Depth_Resource_Count() == 0, "the last target retires the last depth");
        check(g_renderbuffersDeleted == 2, "each size's renderbuffer is deleted exactly once");
        depth->Release();
        resources.Collect_Dead();
        check(g_renderbuffersDeleted == 2, "the depth surface's own release deletes nothing twice");
}

static void Test_Depth_Clear_Per_Size()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixSurface9 *bigColour = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *smallColour = PosixSurface9::createStandalone(4, 4, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depth = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(bigColour != NULL && smallColour != NULL && depth != NULL, "the clear resources are made");
        if (bigColour == NULL || smallColour == NULL || depth == NULL) {
                return;
        }
        std::string refusal;
        bool createdBig = false;
        check(resources.Framebuffer(bigColour, depth, 8, 8, refusal, &createdBig) != 0 && createdBig,
                "the 8x8 target creates its depth");
        check(resources.Take_Depth_Clear(bigColour), "the 8x8 target's new depth is cleared once");
        check(!resources.Take_Depth_Clear(bigColour), "the 8x8 clear request is consumed");

        bool createdSmall = false;
        check(resources.Framebuffer(smallColour, depth, 4, 4, refusal, &createdSmall) != 0 && createdSmall,
                "the 4x4 target creates its own depth");
        check(resources.Take_Depth_Clear(smallColour), "the 4x4 target's new depth is cleared once");
        check(!resources.Take_Depth_Clear(smallColour), "the 4x4 clear request is consumed");
        // Building a second size must not re-arm the first: a shared depth is cleared when it is
        // made, never on every target switch.
        check(!resources.Take_Depth_Clear(bigColour), "the other size's clear was not re-armed");

        bigColour->Release();
        smallColour->Release();
        depth->Release();
        resources.Collect_Dead();
}

static void Test_Color_Only_Target()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixSurface9 *colour = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(colour != NULL, "the colour-only target is made");
        if (colour == NULL) {
                return;
        }
        std::string refusal;
        g_lastDepthRenderbuffer = 0xffffu;
        const GLuint target = resources.Framebuffer(colour, NULL, 8, 8, refusal);
        check(target != 0, "a colour-only target is complete");
        check(g_lastDepthRenderbuffer == 0xffffu, "a colour-only target attaches no depth renderbuffer");
        check(!resources.Take_Depth_Clear(colour), "a colour-only target has no depth to clear");
        check(resources.Depth_Resource_Count() == 0, "a colour-only target makes no depth resource");
        colour->Release();
        resources.Collect_Dead();
}

static void Test_Depth_Surface_Lifetime()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        g_renderbuffersGenerated = 0;
        g_renderbuffersDeleted = 0;
        PosixSurface9 *colour = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depth = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(colour != NULL && depth != NULL, "the lifetime resources are made");
        if (colour == NULL || depth == NULL) {
                return;
        }
        std::string refusal;
        bool created = false;
        const GLuint first = resources.Framebuffer(colour, depth, 8, 8, refusal, &created);
        const GLuint firstDepth = g_lastDepthRenderbuffer;
        check(first != 0 && created, "the target creates its depth");
        check(resources.Depth_Resource_Count() == 1, "one depth resource is live");

        depth->Release();
        resources.Collect_Dead();
        check(resources.Depth_Resource_Count() == 0, "the destroyed surface retires its renderbuffer");
        check(g_renderbuffersDeleted == 1, "the renderbuffer is deleted exactly once");

        // A new surface must not inherit the dead one's storage, even if the allocator reuses the
        // address: the key carries the surface's lifetime.
        PosixSurface9 *fresh = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(fresh != NULL, "a replacement depth surface is made");
        if (fresh != NULL) {
                bool createdFresh = false;
                check(resources.Framebuffer(colour, fresh, 8, 8, refusal, &createdFresh) != 0,
                        "the colour target can attach the new surface");
                check(createdFresh && g_lastDepthRenderbuffer != firstDepth,
                        "the new surface gets a new renderbuffer, not the dead one's");
                fresh->Release();
        }
        colour->Release();
        resources.Collect_Dead();
        check(g_renderbuffersDeleted == 2, "the replacement renderbuffer is deleted once");
}

static void Test_Unsupported_Depth_Format()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixSurface9 *colour = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        PosixSurface9 *depth = PosixSurface9::createStandalone(8, 8, D3DFMT_D32,
                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
        check(colour != NULL && depth != NULL, "the unsupported-format resources are made");
        if (colour != NULL && depth != NULL) {
                std::string refusal;
                check(resources.Framebuffer(colour, depth, 8, 8, refusal) == 0,
                        "an unsupported depth format is refused");
                check(!refusal.empty(), "the unsupported format names its reason");
                check(resources.Depth_Resource_Count() == 0, "no renderbuffer is made for a refused format");
        }
        if (depth != NULL) depth->Release();
        if (colour != NULL) colour->Release();
        resources.Collect_Dead();
}

static void Test_Flat_Primitive_Order()
{
        std::string refusal;
        std::vector<unsigned> order;
        const auto same = [](const std::vector<unsigned> &actual, const std::vector<unsigned> &wanted, const char *what) {
                check(actual == wanted, what);
        };

        GLenum mode = 0;
        check(GlesPrimitiveOrder::GL_Mode(D3DPT_POINTLIST, mode) && mode == GL_POINTS,
                "a point list becomes GL_POINTS");
        check(GlesPrimitiveOrder::GL_Mode(D3DPT_LINELIST, mode) && mode == GL_LINES,
                "a line list becomes GL_LINES");
        check(GlesPrimitiveOrder::GL_Mode(D3DPT_LINESTRIP, mode) && mode == GL_LINE_STRIP,
                "a line strip becomes GL_LINE_STRIP");
        check(GlesPrimitiveOrder::GL_Mode(D3DPT_TRIANGLELIST, mode) && mode == GL_TRIANGLES,
                "a triangle list becomes GL_TRIANGLES");
        check(GlesPrimitiveOrder::GL_Mode(D3DPT_TRIANGLESTRIP, mode) && mode == GL_TRIANGLE_STRIP,
                "a triangle strip becomes GL_TRIANGLE_STRIP");
        check(GlesPrimitiveOrder::GL_Mode(D3DPT_TRIANGLEFAN, mode) && mode == GL_TRIANGLE_FAN,
                "a triangle fan becomes GL_TRIANGLE_FAN");
        check(!GlesPrimitiveOrder::GL_Mode(99, mode), "an unknown primitive has no GLES mode");

        check(GlesPrimitiveOrder::Rewrite(D3DPT_TRIANGLELIST, 2, 0, NULL, order, refusal), "a triangle list rewrites");
        same(order, { 2, 1, 0, 5, 4, 3 }, "a triangle list provokes its first vertex after the rewrite");

        check(GlesPrimitiveOrder::Rewrite(D3DPT_TRIANGLESTRIP, 2, 0, NULL, order, refusal), "a strip rewrites");
        same(order, { 2, 1, 0, 3, 1, 2 }, "a strip keeps GL's alternating winding while moving the provoking vertex");

        check(GlesPrimitiveOrder::Rewrite(D3DPT_TRIANGLEFAN, 2, 0, NULL, order, refusal), "a fan rewrites");
        same(order, { 0, 2, 1, 0, 3, 2 }, "a fan provokes the first non-spoke vertex, as D3D9 does");

        check(GlesPrimitiveOrder::Rewrite(D3DPT_LINELIST, 1, 0, NULL, order, refusal), "a line list rewrites");
        same(order, { 1, 0 }, "a line list provokes its first endpoint");
        check(GlesPrimitiveOrder::Rewrite(D3DPT_LINESTRIP, 2, 0, NULL, order, refusal), "a line strip rewrites");
        same(order, { 1, 0, 2, 1 }, "each line-strip segment provokes its own first vertex");
        check(GlesPrimitiveOrder::Rewrite(D3DPT_POINTLIST, 2, 0, NULL, order, refusal), "a point list rewrites");
        same(order, { 0, 1 }, "a point has no second vertex to disagree with");

        check(GlesPrimitiveOrder::Rewrite(D3DPT_TRIANGLELIST, 1, 5, NULL, order, refusal), "a base vertex is applied");
        same(order, { 7, 6, 5 }, "a non-indexed draw starts its rewritten list at StartVertex");
        const unsigned source[6] = { 10, 11, 12, 20, 21, 22 };
        check(GlesPrimitiveOrder::Rewrite(D3DPT_TRIANGLELIST, 2, 0, source, order, refusal), "an indexed draw rewrites");
        same(order, { 12, 11, 10, 22, 21, 20 }, "an indexed draw keeps its original vertex values");

        check(!GlesPrimitiveOrder::Rewrite(99, 1, 0, NULL, order, refusal), "an unknown primitive is refused");
        check(!refusal.empty(), "the refusal names the primitive problem");

        bool valid = true;
        const unsigned maxUnsigned = std::numeric_limits<unsigned>::max();
        check(GlesPrimitiveOrder::Vertex_Count(D3DPT_LINELIST, maxUnsigned, valid) == 0 && !valid,
                "an overflowing line-list vertex count is refused");
        check(GlesPrimitiveOrder::Vertex_Count(D3DPT_TRIANGLELIST, maxUnsigned, valid) == 0 && !valid,
                "an overflowing triangle-list vertex count is refused");
        check(GlesPrimitiveOrder::Output_Count(D3DPT_LINELIST, maxUnsigned) == 0,
                "an overflowing line-list output count is refused");
        check(GlesPrimitiveOrder::Output_Count(D3DPT_TRIANGLELIST, maxUnsigned) == 0,
                "an overflowing triangle-list output count is refused");
        check(!GlesPrimitiveOrder::Rewrite(D3DPT_TRIANGLELIST, maxUnsigned, 0, NULL, order, refusal),
                "a huge flat-shaded primitive count is refused before allocation");
        check(!GlesPrimitiveOrder::Rewrite(D3DPT_LINELIST, 1, maxUnsigned, NULL, order, refusal),
                "a flat-shaded start vertex that overflows is refused");
        check(GlesPrimitiveOrder::Rewrite(D3DPT_TRIANGLELIST, 0, 0, NULL, order, refusal) && order.empty(),
                "a zero flat-shaded primitive count is a no-op");
}

static void Test_Target_Geometry()
{
        const GlesRect letterbox = Gles_Fit_Rect(1920, 1080, 2390, 1077);
        check(letterbox.Width == 1914 && letterbox.Height == 1077,
                "a 1920x1080 frame fits inside a 2390x1077 drawable without stretching");
        check(letterbox.X == 238 && letterbox.Y == 0,
                "the fitted frame is centred, so the side bars are equal");
        const GlesRect full = Gles_Scale_Rect(GlesRect(0, 0, 1920, 1080), 1920, 1080, letterbox);
        check(full.X == letterbox.X && full.Y == letterbox.Y
                        && full.Width == letterbox.Width && full.Height == letterbox.Height,
                "the full logical viewport maps to the entire letterboxed placement");
        const GlesRect fbo = Gles_Scale_Rect(GlesRect(0, 0, 512, 512), 512, 512,
                GlesRect(0, 0, 512, 512));
        check(fbo.X == 0 && fbo.Y == 0 && fbo.Width == 512 && fbo.Height == 512,
                "a framebuffer target maps the logical viewport one to one");
        const GlesRect flipped = Gles_Flip_Rect_Y(GlesRect(10, 20, 30, 40), 100);
        check(flipped.X == 10 && flipped.Y == 40 && flipped.Width == 30 && flipped.Height == 40,
                "the top-left rectangle flips to the GL bottom-left origin");
        const GlesRect empty = Gles_Fit_Rect(0, 1080, 2390, 1077);
        check(empty.empty(), "a zero-sized frame has no placement rather than a divide by zero");
}

static void Test_Present_Fit()
{
        // The SDL_GPU renderer's present keeps the frame's shape, as the GLES one does.  This is the
        // reported case: 800x600 out of the launcher on a 2400x1080 phone is a 4:3 picture with bars
        // beside it, not a 4:3 picture stretched over a 20:9 panel.
        const SdlPresentRect tall = Sdl_Present_Fit_Rect(800, 600, 2400, 1080, true);
        check(tall.Width == 1440 && tall.Height == 1080 && tall.X == 480 && tall.Y == 0,
                "a 800x600 frame on a 2400x1080 panel is pillarboxed at its own 4:3");
        const SdlPresentRect wide = Sdl_Present_Fit_Rect(1920, 1080, 2400, 1080, true);
        check(wide.Width == 1920 && wide.Height == 1080 && wide.X == 240 && wide.Y == 0,
                "a 16:9 frame on a 20:9 panel keeps 16:9");
        const SdlPresentRect shorter = Sdl_Present_Fit_Rect(1920, 1200, 1920, 1080, true);
        check(shorter.Width == 1728 && shorter.Height == 1080 && shorter.X == 96 && shorter.Y == 0,
                "a 16:10 frame on a 1080-high panel is letterboxed by width");
        const SdlPresentRect exact = Sdl_Present_Fit_Rect(800, 600, 800, 600, true);
        check(exact.Width == 800 && exact.Height == 600 && exact.X == 0 && exact.Y == 0,
                "a frame that is the target's size is shown one to one, with no bars");
        const SdlPresentRect emptyFrame = Sdl_Present_Fit_Rect(0, 600, 2400, 1080, true);
        const SdlPresentRect emptyTarget = Sdl_Present_Fit_Rect(800, 600, 0, 0, true);
        check(emptyFrame.empty() && emptyTarget.empty(),
                "an empty frame or target has no placement rather than a divide by zero");

        // The launcher's other choice (Options.ini's FullscreenScaling = 0): the same frame covers
        // the whole panel, which is the stretched picture the player asked for.
        const SdlPresentRect stretched = Sdl_Present_Fit_Rect(800, 600, 2400, 1080, false);
        check(stretched.X == 0 && stretched.Y == 0 && stretched.Width == 2400 && stretched.Height == 1080,
                "with stretch asked for, an 800x600 frame covers the whole 2400x1080 panel");
        const SdlPresentRect stretchedExact = Sdl_Present_Fit_Rect(800, 600, 800, 600, false);
        check(stretchedExact.Width == 800 && stretchedExact.Height == 600,
                "a frame that is already the target's size is unchanged by either choice");
        const SdlPresentRect stretchedEmpty = Sdl_Present_Fit_Rect(0, 600, 2400, 1080, false);
        check(stretchedEmpty.empty(), "a stretch still has no pixels for an empty frame");

        // The pointer and the fingers come in through the same rectangle, or a touch on the menu
        // would land where the picture is not.
        float fx = 0.0f, fy = 0.0f;
        Sdl_Present_Window_To_Frame(1200.0f, 540.0f, 2400, 1080, 800, 600, true, fx, fy);
        check(fx == 400.0f && fy == 300.0f, "a window point lands on the frame's own pixel, bars and all");
        Sdl_Present_Window_To_Frame(100.0f, 540.0f, 2400, 1080, 800, 600, true, fx, fy);
        check(fx == 0.0f && fy == 300.0f, "a touch in the bar beside the frame is the frame's left edge");
        Sdl_Present_Window_To_Frame(480.0f, 0.0f, 2400, 1080, 800, 600, true, fx, fy);
        check(fx == 0.0f && fy == 0.0f, "the frame's top left corner is the game's origin");
        // Stretched, the panel is the picture: the same touch is the same game pixel whether it is the
        // point that used to be in a bar or the centre, and the menu under the finger is the one hit.
        Sdl_Present_Window_To_Frame(100.0f, 540.0f, 2400, 1080, 800, 600, false, fx, fy);
        check(fabsf(fx - 33.3333f) < 0.01f && fy == 300.0f,
                "stretched, a touch in the old bar is a third of the way across the frame");
        Sdl_Present_Window_To_Frame(1200.0f, 540.0f, 2400, 1080, 800, 600, false, fx, fy);
        check(fx == 400.0f && fy == 300.0f, "stretched, the panel's centre is still the frame's centre");
        Sdl_Present_Window_To_Frame(2399.0f, 1079.0f, 2400, 1080, 800, 600, false, fx, fy);
        check(fx == 799.0f && fy == 599.0f,
                "stretched, the panel's far corner is the frame's last pixel, as the bars rule clamps it");
        // One rule for both renderers: the same inputs must give the same pixels, or the same
        // launcher size would show two pictures depending on the backend the player picked.
        const unsigned int sizes[][4] = {
                { 800, 600, 2400, 1080 }, { 1920, 1080, 2390, 1077 }, { 1280, 1024, 2640, 1200 },
                { 640, 480, 1080, 2400 }, { 2400, 1080, 2400, 1080 }, { 1366, 768, 1200, 2640 },
        };
        for (unsigned int i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
                const SdlPresentRect sdlFit = Sdl_Present_Fit_Rect(sizes[i][0], sizes[i][1],
                        sizes[i][2], sizes[i][3], true);
                const GlesRect glesFit = Gles_Fit_Rect(sizes[i][0], sizes[i][1], sizes[i][2], sizes[i][3]);
                check((int)sdlFit.X == glesFit.X && (int)sdlFit.Y == glesFit.Y
                                && (int)sdlFit.Width == glesFit.Width && (int)sdlFit.Height == glesFit.Height,
                        "the SDL_GPU present and the GLES present fit a frame identically");
        }
}

static void Test_Resize_And_Scissor()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        state.Reset();
        state.Viewport(0, 0, 2390, 1077);
        const unsigned landscape = state.State_Changes();
        state.Viewport(0, 0, 1077, 2390);
        check(state.State_Changes() > landscape, "a changed viewport reaches the driver");
        state.ScissorTest(true);
        state.Scissor(0, 0, 1077, 2390);
        const unsigned before = state.State_Changes();
        state.Scissor(0, 0, 1077, 2390);
        check(state.State_Changes() == before, "an unchanged scissor is suppressed");
        state.ScissorTest(false);
        state.Viewport(0, 0, 2640, 1200);
        check(state.Viewport_Width() == 2640 && state.Viewport_Height() == 1200,
                "the state cache records the logical viewport it was given");
}

static void Test_Background_Resume()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);
        PosixTexture9 *texture = Make_Texture(8, 8);
        check(texture != NULL, "a texture is made before the lifecycle change");
        if (texture == NULL) {
                return;
        }
        std::string refusal;
        check(resources.Texture(*texture, refusal) != 0, "the texture uploads before the lifecycle change");
        state.Reset();
        resources.Release_All();
        const unsigned uploads = resources.Textures_Uploaded();
        check(resources.Texture(*texture, refusal) != 0, "the texture is re-uploaded after a context reset");
        check(resources.Textures_Uploaded() > uploads, "the upload counter moves after the reset");
        const unsigned changesAfterReset = state.State_Changes();
        state.Viewport(0, 0, 1077, 2390);
        check(state.State_Changes() > changesAfterReset, "the state cache accepts state after Reset");
        texture->Release();
        resources.Collect_Dead();
}

int main(int argc, char **argv)
{
        g_outputDir = argc > 1 ? argv[1] : NULL;
        Test_Startup_And_Lifecycle();
        Test_Main_Menu();
        Test_Options_Menu();
        Test_Text();
        Test_Command_Bar();
        Test_Scene_Programs();
        Test_Resources_And_Targets();
        Test_Render_Target_Transitions();
        Test_Shared_Depth_Identity();
        Test_Depth_Size_Key();
        Test_Depth_Clear_Per_Size();
        Test_Color_Only_Target();
        Test_Depth_Surface_Lifetime();
        Test_Borrowed_Depth();
        Test_Borrowed_Depth_Retired_With_Owner();
        Test_Unsupported_Depth_Format();
        Test_Target_Geometry();
        Test_Present_Fit();
        Test_Flat_Primitive_Order();
        Test_Resize_And_Scissor();
        Test_Background_Resume();

        if (g_failures == 0) {
                printf("OK %u checks passed across 12 GLES validation scenes\n", g_checks);
                return 0;
        }
        printf("%u of %u checks failed\n", g_failures, g_checks);
        return 1;
}
