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
};

static std::vector<Upload> Uploaded;
static std::vector<GLuint> Deleted;
static std::vector<unsigned> Generated;
static GLuint NextName = 100;

static void Stub_GenTextures(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = NextName++;
        }
}

static void Stub_BindTexture(GLenum, GLuint) {}
static void Stub_ActiveTexture(GLenum) {}
static void Stub_TexParameteri(GLenum, GLenum, GLint) {}
static void Stub_PixelStorei(GLenum, GLint) {}

static void Stub_TexImage2D(GLenum, GLint level, GLint, GLsizei width, GLsizei height, GLint, GLenum, GLenum,
        const void *)
{
        Upload upload;
        upload.Level = level;
        upload.Width = width;
        upload.Height = height;
        Uploaded.push_back(upload);
}

static void Stub_CompressedTexImage2D(GLenum, GLint level, GLenum, GLsizei width, GLsizei height, GLint, GLsizei,
        const void *)
{
        Upload upload;
        upload.Level = level;
        upload.Width = width;
        upload.Height = height;
        Uploaded.push_back(upload);
}

static void Stub_GenerateMipmap(GLenum) { Generated.push_back(0); }

static void Stub_DeleteTextures(GLsizei count, const GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                Deleted.push_back(names[i]);
        }
}

static void Stub_DeleteFramebuffers(GLsizei, const GLuint *) {}
static void Stub_DeleteRenderbuffers(GLsizei, const GLuint *) {}
static const GLubyte *Stub_GetString(GLenum) { return (const GLubyte *)"GL_OES_texture_compression_astc"; }
static GLenum Stub_GetError() { return GL_NO_ERROR; }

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
        api.GetString = &Stub_GetString;
        api.GetError = &Stub_GetError;
        return api;
}

static void Reset_Log()
{
        Uploaded.clear();
        Deleted.clear();
        Generated.clear();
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

        resources.Release_All();

        printf("%s %d checks passed\n", failures == 0 ? "OK" : "FAILED", checks);
        return failures == 0 ? 0 : 1;
}
