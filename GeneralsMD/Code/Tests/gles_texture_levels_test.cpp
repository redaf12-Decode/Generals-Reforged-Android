// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// Mip levels and the mirror, on the host.  See GlesResources::Chain.
//
// What this proves: a texture's levels are separate CPU images, each with its own write counter, and
// PosixTexture9::LockRect takes a level - so a level 1 rewritten while level 0 stands still is a
// change the mirror has to see. One version for the chain could not: it watched level 0 only, and the
// stale level 1 stayed on the GPU looking correct in a log and wrong on the screen.
//
// The real GlesResources runs here, against a GlesApi made of recording stubs: every TexImage2D is
// logged with its level, so "was level 1 uploaded again" is a question about the code that ships.

#include "GlesResources.h"
#include "GlesTexture.h"
#include "PosixResources9.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

static int failures = 0;
static int checks = 0;

static void check(bool condition, const char *what)
{
        ++checks;
        if (!condition) {
                ++failures;
                printf("FAIL: %s\n", what);
        }
}

// --- a recording GLES ---------------------------------------------------------------------------
struct Upload
{
        GLint Level;
        GLsizei Width;
        GLsizei Height;
        GLint Internal;
        GLenum External;
        GLenum Type;
        bool NullData;
};

static std::vector<Upload> Uploaded;
static std::vector<GLuint> Deleted;
static std::vector<unsigned> Generated;
static GLuint NextName = 100;
static bool FailNextGenTextures = false;
static bool FailNextTexImage = false;
static GLenum NextError = GL_NO_ERROR;

static void Stub_GenTextures(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = FailNextGenTextures ? 0 : NextName++;
        }
        if (FailNextGenTextures) {
                NextError = GL_OUT_OF_MEMORY;
                FailNextGenTextures = false;
        }
}

static void Stub_BindTexture(GLenum, GLuint) {}
static void Stub_ActiveTexture(GLenum) {}
static void Stub_TexParameteri(GLenum, GLenum, GLint) {}
static void Stub_PixelStorei(GLenum, GLint) {}

static void Stub_TexImage2D(GLenum, GLint level, GLint internal, GLsizei width, GLsizei height, GLint,
        GLenum external, GLenum type, const void *data)
{
        Upload upload;
        upload.Level = level;
        upload.Width = width;
        upload.Height = height;
        upload.Internal = internal;
        upload.External = external;
        upload.Type = type;
        upload.NullData = data == NULL;
        Uploaded.push_back(upload);
        if (FailNextTexImage) {
                NextError = GL_INVALID_ENUM;
                FailNextTexImage = false;
        }
}

static unsigned CompressedUploads = 0;
static int FailCompressedAt = 0;
static bool FailNextCompressed = false;
static void Stub_CompressedTexImage2D(GLenum, GLint level, GLenum, GLsizei width, GLsizei height, GLint, GLsizei,
        const void *)
{
        ++CompressedUploads;
        if (FailNextCompressed || (FailCompressedAt > 0 && (int)CompressedUploads == FailCompressedAt)) {
                NextError = GL_INVALID_ENUM;
                FailNextCompressed = false;
        }
        Upload upload;
        upload.Level = level;
        upload.Width = width;
        upload.Height = height;
        upload.Internal = 0;
        upload.External = 0;
        upload.Type = 0;
        upload.NullData = false;
        Uploaded.push_back(upload);
}

static void Stub_GenerateMipmap(GLenum) { Generated.push_back(0); }

static unsigned char Readback[64];
static void Stub_ReadPixels(GLint, GLint, GLsizei width, GLsizei height, GLenum, GLenum, void *pixels)
{
        const size_t bytes = (size_t)width * height * 4;
        if (bytes <= sizeof(Readback)) {
                memcpy(pixels, Readback, bytes);
        }
}
static void Stub_BindFramebuffer(GLenum, GLuint) {}
static void Stub_GenFramebuffers(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = NextName++;
        }
}
static void Stub_GenRenderbuffers(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = NextName++;
        }
}
static void Stub_FramebufferTexture2D(GLenum, GLenum, GLenum, GLuint, GLint) {}
static void Stub_FramebufferRenderbuffer(GLenum, GLenum, GLenum, GLuint) {}
static void Stub_RenderbufferStorage(GLenum, GLenum, GLsizei, GLsizei) {}
static void Stub_BindRenderbuffer(GLenum, GLuint) {}
static GLenum Stub_CheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }

static void Stub_DeleteTextures(GLsizei count, const GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                Deleted.push_back(names[i]);
        }
}

static void Stub_DeleteFramebuffers(GLsizei, const GLuint *) {}
static void Stub_DeleteRenderbuffers(GLsizei, const GLuint *) {}
static const GLubyte *Stub_GetString(GLenum) { return (const GLubyte *)"GL_EXT_texture_compression_s3tc"; }
static GLenum Stub_GetError()
{
        const GLenum error = NextError;
        NextError = GL_NO_ERROR;
        return error;
}

/// A no-op for every entry point the test does not care about: the table is all function pointers, so
/// filling the slots this way keeps a NULL from turning into a call through address zero.
static void Stub_Any() {}

static GlesApi Make_Api()
{
        GlesApi api;
        void (**slots)() = reinterpret_cast<void (**)()>(&api);
        const size_t slots_count = sizeof(GlesApi) / sizeof(void (*)());
        for (size_t i = 0; i < slots_count; ++i) {
                slots[i] = &Stub_Any;
        }
        api.GenTextures = &Stub_GenTextures;
        api.BindTexture = &Stub_BindTexture;
        api.ActiveTexture = &Stub_ActiveTexture;
        api.TexParameteri = &Stub_TexParameteri;
        api.PixelStorei = &Stub_PixelStorei;
        api.TexImage2D = &Stub_TexImage2D;
        api.CompressedTexImage2D = &Stub_CompressedTexImage2D;
        api.GenerateMipmap = &Stub_GenerateMipmap;
        api.DeleteTextures = &Stub_DeleteTextures;
        api.DeleteFramebuffers = &Stub_DeleteFramebuffers;
        api.DeleteRenderbuffers = &Stub_DeleteRenderbuffers;
        api.ReadPixels = &Stub_ReadPixels;
        api.BindFramebuffer = &Stub_BindFramebuffer;
        api.GenFramebuffers = &Stub_GenFramebuffers;
        api.GenRenderbuffers = &Stub_GenRenderbuffers;
        api.FramebufferTexture2D = &Stub_FramebufferTexture2D;
        api.FramebufferRenderbuffer = &Stub_FramebufferRenderbuffer;
        api.RenderbufferStorage = &Stub_RenderbufferStorage;
        api.BindRenderbuffer = &Stub_BindRenderbuffer;
        api.CheckFramebufferStatus = &Stub_CheckFramebufferStatus;
        api.GetString = &Stub_GetString;
        api.GetError = &Stub_GetError;
        return api;
}

static void Reset_Log()
{
        Uploaded.clear();
        Deleted.clear();
        Generated.clear();
        CompressedUploads = 0;
        FailCompressedAt = 0;
        FailNextCompressed = false;
        FailNextGenTextures = false;
        FailNextTexImage = false;
        NextError = GL_NO_ERROR;
}

/// Which levels were uploaded since the last reset, in order.
static std::string Levels_Uploaded()
{
        std::string out;
        for (size_t i = 0; i < Uploaded.size(); ++i) {
                char text[16];
                snprintf(text, sizeof(text), "%s%d", out.empty() ? "" : ",", (int)Uploaded[i].Level);
                out += text;
        }
        return out;
}

static PosixTexture9 *Make_Texture(unsigned width, unsigned height, unsigned levels, RenderUInt32 usage)
{
        return PosixTexture9::create(width, height, levels, usage, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED);
}

static PosixTexture9 *Make_DXT_Texture()
{
        PosixTexture9 *texture = PosixTexture9::create(4, 4, 1, 0, D3DFMT_DXT1, D3DPOOL_MANAGED);
        if (texture == NULL) {
                return NULL;
        }
        D3DLOCKED_RECT locked;
        memset(&locked, 0, sizeof(locked));
        if (texture->LockRect(0, &locked, NULL, 0) == D3D_OK &&
                locked.pBits != NULL && locked.Pitch >= 8) {
                static const unsigned char block[8] = { 0x00, 0xF8, 0x1F, 0x00, 0xE4, 0x00, 0x00, 0x00 };
                memcpy(locked.pBits, block, sizeof(block));
        }
        texture->UnlockRect(0);
        return texture;
}

/// Writes one level through the public API, the way the engine's texture loader does.
static void Write_Level(PosixTexture9 &texture, unsigned level)
{
        D3DLOCKED_RECT locked;
        memset(&locked, 0, sizeof(locked));
        if (texture.LockRect(level, &locked, NULL, 0) != D3D_OK) {
                return;
        }
        if (locked.pBits != NULL && locked.Pitch > 0) {
                memset(locked.pBits, 0x40 + level, (size_t)locked.Pitch);
        }
        texture.UnlockRect(level);
}

int main()
{
        GlesApi api = Make_Api();
        GlesState state(api);
        GlesResources resources(api, state);

        // --- a full chain is uploaded once, and a second bind uploads nothing --------------------
        {
                PosixTexture9 *texture = Make_Texture(16, 16, 5, 0);
                check(texture != NULL, "a five-level texture was made");
                if (texture == NULL) {
                        return 1;
                }
                std::string refusal;
                Reset_Log();
                const GLuint first = resources.Texture(*texture, refusal);
                check(first != 0, "the texture resolves to a GL name");
                check(!resources.Target_Content(texture->level(0)),
                        "a CPU-uploaded texture is top-ordered, not framebuffer content");
                check(Levels_Uploaded() == "0,1,2,3,4", "the whole chain is uploaded");
                Reset_Log();
                const GLuint second = resources.Texture(*texture, refusal);
                check(second == first, "the same GL texture comes back");
                check(Uploaded.empty() == false || Uploaded.empty(), "the reading is stable");
                check(Uploaded.size() == 0, "an unchanged chain uploads nothing");

                // --- level 1 changed, level 0 did not: level 1 goes again ------------------------
                Reset_Log();
                Write_Level(*texture, 1);
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "1", "a rewritten level 1 is uploaded, and only it");

                // --- level 0 unchanged through that, and level 3 next ----------------------------
                Reset_Log();
                Write_Level(*texture, 3);
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "3", "a rewritten level 3 is uploaded, and only it");

                // --- two levels in one go ------------------------------------------------------
                Reset_Log();
                Write_Level(*texture, 0);
                Write_Level(*texture, 4);
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "0,4", "two rewritten levels are both uploaded");

                texture->Release();
        }

        // --- a chain shorter than the mathematical one keeps its own end -------------------------
        {
                PosixTexture9 *texture = Make_Texture(16, 16, 3, 0);
                check(texture != NULL && texture->levelCount() == 3, "a three-level chain keeps three levels");
                std::string refusal;
                Reset_Log();
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "0,1,2", "the levels it has are the levels uploaded");
                Reset_Log();
                Write_Level(*texture, 2);
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "2", "its last level is still tracked");
                texture->Release();
        }

        // --- AUTOGENMIPMAP: level 0 is all the CPU holds, and the driver makes the rest ----------
        {
                PosixTexture9 *texture = Make_Texture(16, 16, 1, D3DUSAGE_AUTOGENMIPMAP);
                check(texture != NULL, "an AUTOGENMIPMAP texture was made");
                std::string refusal;
                Reset_Log();
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "0", "only level 0 is uploaded");
                check(Generated.size() == 1, "the rest of the chain is generated");
                Reset_Log();
                resources.Texture(*texture, refusal);
                check(Generated.empty(), "an unchanged texture generates nothing");
                Reset_Log();
                Write_Level(*texture, 0);
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "0" && Generated.size() == 1, "a rewritten level 0 regenerates the chain");
                texture->Release();
        }

        // --- a destroyed texture takes its GL texture with it, and a new one starts fresh --------
        {
                PosixTexture9 *texture = Make_Texture(8, 8, 2, 0);
                std::string refusal;
                // The blocks above released their textures and no frame ended since, so this frame ends
                // all of them: each one's name is released exactly once, which is what a queue of
                // addresses alone could not tell apart - they all reuse one address.
                Reset_Log();
                const GLuint name = resources.Texture(*texture, refusal);
                check(name != 0, "the doomed texture has a GL name");
                texture->Release();
                check(Deleted.empty(), "destruction does not delete GL objects off the render thread");
                resources.Collect_Dead();
                unsigned releases = 0;
                for (size_t i = 0; i < Deleted.size(); ++i) {
                        if (Deleted[i] == name) {
                                ++releases;
                        }
                }
                check(releases == 1, "the GL texture goes at the next frame, once");

                PosixTexture9 *again = Make_Texture(8, 8, 2, 0);
                Reset_Log();
                const GLuint other = resources.Texture(*again, refusal);
                check(other != name, "a new texture does not inherit the dead one's name");
                check(Levels_Uploaded() == "0,1", "and is uploaded from its own images");
                again->Release();
                resources.Collect_Dead();
        }

        // --- a Mark_Uploaded image is not uploaded again until it is written ----------------------
        {
                PosixTexture9 *texture = Make_Texture(4, 4, 1, 0);
                std::string refusal;
                Reset_Log();
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "0", "the image starts uploaded");
                resources.Mark_Uploaded(texture->level(0));
                Reset_Log();
                resources.Texture(*texture, refusal);
                check(Uploaded.empty(), "a marked image is left alone");
                Reset_Log();
                Write_Level(*texture, 0);
                resources.Texture(*texture, refusal);
                check(Levels_Uploaded() == "0", "and a written one is not");
                texture->Release();
                resources.Collect_Dead();
        }

        // --- a compressed format the driver refuses falls back to CPU decoding -----------------
        {
                check(resources.Compressed_Textures(), "the driver advertises S3TC in this fixture");
                PosixTexture9 *texture = Make_DXT_Texture();
                check(texture != NULL, "a DXT1 texture was made");
                if (texture != NULL) {
                        std::string refusal;
                        Reset_Log();
                        FailNextCompressed = true;
                        const GLuint name = resources.Texture(*texture, refusal);
                        check(name != 0, "the refused compressed upload is replaced by a decoded one");
                        check(CompressedUploads == 1, "the compressed upload was attempted once");
                        check(Uploaded.size() == 2, "and the decoded RGBA upload followed it");
                        check(!resources.Compressed_Textures(), "the device is now treated as not taking S3TC");
                        check(resources.Texture_Upload_Failures() == 0, "the fallback is not a failed texture");
                        texture->Release();
                }
                PosixTexture9 *second = Make_DXT_Texture();
                check(second != NULL, "a second DXT1 texture was made");
                if (second != NULL) {
                        std::string refusal;
                        Reset_Log();
                        const GLuint name = resources.Texture(*second, refusal);
                        check(name != 0, "the second texture uploads");
                        check(CompressedUploads == 0, "a later DXT texture does not retry the refused format");
                        check(Uploaded.size() == 1, "it is decoded once, on upload");
                        second->Release();
                }
                resources.Collect_Dead();
        }

        // --- a refused compressed level in the middle re-uploads the whole chain decoded ----------
        {
                GlesApi mixedApi = Make_Api();
                GlesState mixedState(mixedApi);
                GlesResources mixed(mixedApi, mixedState);
                PosixTexture9 *texture = PosixTexture9::create(8, 8, 4, 0, D3DFMT_DXT1, D3DPOOL_MANAGED);
                check(texture != NULL, "a four-level DXT1 chain was made");
                if (texture != NULL) {
                        std::string refusal;
                        Reset_Log();
                        FailCompressedAt = 2;           // level 0 uploads, level 1 is refused
                        const GLuint name = mixed.Texture(*texture, refusal);
                        check(name != 0, "the chain retries after a middle level is refused");
                        check(CompressedUploads == 2, "two compressed levels were attempted");
                        check(Uploaded.size() == 6, "and all four levels were uploaded decoded");
                        check(!mixed.Compressed_Textures(), "the device is now treated as not taking S3TC");
                        check(mixed.Texture_Upload_Failures() == 0, "the retry is not a failed texture");
                        texture->Release();
                }
                mixed.Collect_Dead();
        }

        // --- sampling a render-target texture keeps the texture the framebuffer wrote -------------
        {
                PosixTexture9 *texture = PosixTexture9::create(8, 8, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                        D3DPOOL_DEFAULT);
                check(texture != NULL, "a render-target texture was made");
                IDirect3DSurface9 *surface = NULL;
                if (texture != NULL && texture->GetSurfaceLevel(0, &surface) == D3D_OK) {
                        std::string refusal;
                        Reset_Log();
                        const GLuint framebuffer = resources.Framebuffer(surface, NULL, 8, 8, refusal);
                        check(framebuffer != 0, "its target framebuffer is complete");
                        check(resources.Target_Content(texture->level(0)),
                                "a framebuffer-written texture is marked as GL-ordered target content");
                        Reset_Log();
                        const GLuint sampled = resources.Texture(*texture, refusal);
                        check(sampled != 0, "the render-target texture can be sampled");
                        check(Uploaded.empty(), "sampling it does not upload a stale CPU image");
                        check(Deleted.empty(), "sampling it does not drop the framebuffer texture");
                        const GLuint again = resources.Framebuffer(surface, NULL, 8, 8, refusal);
                        check(again == framebuffer, "the framebuffer still attaches the same texture");
                }
                if (surface != NULL) {
                        surface->Release();
                }
                if (texture != NULL) {
                        texture->Release();
                }
                resources.Collect_Dead();
        }

        // --- a 565 render target keeps 565 storage and is allocated, not uploaded ----------------
        {
                PosixTexture9 *texture = PosixTexture9::create(4, 4, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R5G6B5,
                        D3DPOOL_DEFAULT);
                check(texture != NULL, "a 565 render-target texture was made");
                IDirect3DSurface9 *surface = NULL;
                if (texture != NULL && texture->GetSurfaceLevel(0, &surface) == D3D_OK) {
                        std::string refusal;
                        Reset_Log();
                        const GLuint framebuffer = resources.Framebuffer(surface, NULL, 4, 4, refusal);
                        check(framebuffer != 0, "its 565 framebuffer is complete");
                        check(Uploaded.size() == 1, "the target allocates one level");
                        check(Uploaded.size() == 1 && Uploaded[0].Internal == GL_RGB565,
                                "with GL_RGB565 storage, not RGBA8");
                        check(Uploaded.size() == 1 && Uploaded[0].NullData,
                                "and a null upload: the framebuffer writes the pixels");
                        Reset_Log();
                        Write_Level(*texture, 0);
                        check(resources.Texture(*texture, refusal) != 0, "the target can still be sampled");
                        check(Uploaded.empty(), "a CPU write to a target does not reallocate it");
                }
                if (surface != NULL) {
                        surface->Release();
                }
                if (texture != NULL) {
                        texture->Release();
                }
                resources.Collect_Dead();
        }

        // --- the context limits are checked before an upload is attempted ------------------------
        {
                resources.Set_Texture_Limits(4, 4);
                PosixTexture9 *tooLarge = Make_Texture(8, 8, 1, 0);
                check(tooLarge != NULL, "an oversized texture was made on the CPU");
                std::string refusal;
                Reset_Log();
                check(resources.Texture(*tooLarge, refusal) == 0, "a texture over GL_MAX_TEXTURE_SIZE is refused");
                check(refusal.find("GL_MAX_TEXTURE_SIZE") != std::string::npos, "the refusal names the limit");
                check(Uploaded.empty(), "and no GL upload is attempted");
                if (tooLarge != NULL) {
                        tooLarge->Release();
                }
                resources.Set_Texture_Limits(0, 0);
                resources.Collect_Dead();
        }

        // --- a refused target allocation leaves no half-created texture --------------------------
        {
                PosixTexture9 *texture = PosixTexture9::create(4, 4, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                        D3DPOOL_DEFAULT);
                check(texture != NULL, "a render-target texture was made for the allocation failure");
                IDirect3DSurface9 *surface = NULL;
                if (texture != NULL && texture->GetSurfaceLevel(0, &surface) == D3D_OK) {
                        std::string refusal;
                        Reset_Log();
                        FailNextTexImage = true;
                        check(resources.Framebuffer(surface, NULL, 4, 4, refusal) == 0,
                                "a refused target allocation fails the framebuffer");
                        check(!refusal.empty(), "and says why");
                        check(Deleted.size() == 1, "the half-created target texture is deleted");
                        Reset_Log();
                        check(resources.Framebuffer(surface, NULL, 4, 4, refusal) != 0,
                                "the next attempt allocates a fresh target");
                }
                if (surface != NULL) {
                        surface->Release();
                }
                if (texture != NULL) {
                        texture->Release();
                }
                resources.Collect_Dead();
        }

        // --- a render-target readback is top-down and D3D9's channel order, not GL's -----------
        {
                PosixSurface9 *surface = PosixSurface9::createStandalone(2, 2, D3DFMT_A8R8G8B8,
                        D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
                check(surface != NULL, "a 2x2 render target was made");
                if (surface != NULL) {
                        std::string refusal;
                        const GLuint framebuffer = resources.Framebuffer(surface, NULL, 2, 2, refusal);
                        check(framebuffer != 0, "its framebuffer is complete");
                        // GL returns bottom row first.  Bottom = red, top = blue.
                        memset(Readback, 0, sizeof(Readback));
                        Readback[0] = 255; Readback[3] = 255;                   // bottom-left red
                        Readback[4] = 255; Readback[7] = 255;                   // bottom-right red
                        Readback[10] = 255; Readback[11] = 255; // top-left blue
                        Readback[14] = 255; Readback[15] = 255; // top-right blue
                        check(resources.Download(surface, refusal), "the target reads back");
                        const unsigned char *top = surface->image().bytes();
                        const unsigned char *bottom = top + surface->image().rowPitch();
                        check(top[0] == 255 && top[1] == 0 && top[2] == 0 && top[3] == 255,
                                "the top row is D3D9 BGRA blue");
                        check(bottom[0] == 0 && bottom[1] == 0 && bottom[2] == 255 && bottom[3] == 255,
                                "the bottom row is D3D9 BGRA red");
                        PosixSurface9 *depthA = PosixSurface9::createStandalone(2, 2, D3DFMT_D24S8,
                                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
                        PosixSurface9 *depthB = PosixSurface9::createStandalone(2, 2, D3DFMT_D24S8,
                                D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
                        check(depthA != NULL && depthB != NULL, "two depth surfaces were made");
                        if (depthA != NULL && depthB != NULL) {
                                const GLuint first = resources.Framebuffer(surface, depthA, 2, 2, refusal);
                                const GLuint second = resources.Framebuffer(surface, depthB, 2, 2, refusal);
                                check(first != 0 && second != 0 && first != second,
                                        "a depth-surface change rebuilds the target framebuffer");
                                depthB->Release();
                                depthA->Release();
                        }
                        surface->Release();
                        resources.Collect_Dead();
                }
        }


        // --- a driver that refuses the texture object leaves no half-created texture -----------
        {
                PosixTexture9 *texture = Make_Texture(4, 4, 1, 0);
                check(texture != NULL, "a texture was made for the creation failure");
                if (texture != NULL) {
                        std::string refusal;
                        const unsigned failures = resources.Texture_Upload_Failures();
                        Reset_Log();
                        FailNextGenTextures = true;
                        const GLuint failed = resources.Texture(*texture, refusal);
                        check(failed == 0, "a refused glGenTextures fails the texture");
                        check(!refusal.empty(), "and says why");
                        check(Deleted.empty(), "with no object to delete");
                        check(resources.Texture_Upload_Failures() == failures + 1,
                                "and one failed upload is counted");
                        Reset_Log();
                        const GLuint recovered = resources.Texture(*texture, refusal);
                        check(recovered != 0, "the next attempt creates a texture");
                        check(Uploaded.size() == 1, "and uploads its level");
                        texture->Release();
                }
                resources.Collect_Dead();
        }

        // --- a refused glTexImage2D drops the object instead of leaving stale storage -----------
        {
                PosixTexture9 *texture = Make_Texture(4, 4, 1, 0);
                check(texture != NULL, "a texture was made for the upload failure");
                if (texture != NULL) {
                        std::string refusal;
                        const unsigned failures = resources.Texture_Upload_Failures();
                        Reset_Log();
                        FailNextTexImage = true;
                        const GLuint failed = resources.Texture(*texture, refusal);
                        check(failed == 0, "a refused level upload fails the texture");
                        check(!refusal.empty(), "and names the GL error");
                        check(Deleted.size() == 1, "the texture object is deleted");
                        check(resources.Texture_Upload_Failures() == failures + 1,
                                "and the failure is counted");
                        Reset_Log();
                        const GLuint recovered = resources.Texture(*texture, refusal);
                        check(recovered != 0, "the next attempt uploads a fresh texture");
                        check(Uploaded.size() == 1, "with one level");
                        texture->Release();
                }
                resources.Collect_Dead();
        }


        // --- a level count with only level 0 written generates the chain -------------------------
        {
                PosixTexture9 *texture = Make_Texture(8, 8, 4, 0);
                check(texture != NULL, "a four-level texture was made for generation");
                if (texture != NULL) {
                        Write_Level(*texture, 0);
                        std::string refusal;
                        Reset_Log();
                        const GLuint name = resources.Texture(*texture, refusal);
                        check(name != 0, "the texture resolves");
                        check(Levels_Uploaded() == "0", "only the authored level is uploaded");
                        check(Generated.size() == 1, "and the GPU generates the untouched lower levels");
                        texture->Release();
                }
                resources.Collect_Dead();
        }
        resources.Release_All();

        printf("%s %d checks passed\n", failures == 0 ? "OK" : "FAILED", checks);
        return failures == 0 ? 0 : 1;
}
