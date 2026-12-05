// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// A resource's GPU copy, released when the CPU resource that owned it is destroyed.  See
// GlesResources::Resource_Destroyed and PosixResource_Listen.
//
// What this proves: the notification the POSIX layer sends carries the address *and* the lifetime the
// resource had from construction to destruction, and every record is keyed on both.  A queue of bare
// addresses did not work, because the allocator hands the same address out again: a texture destroyed
// between two frames and a new one made in its place were the same pointer, so the frame's collection
// either leaked the dead one's GL name or deleted the live one's.  Both failures are silent in a log
// and one of them is a wrong picture on the screen.
//
// The real GlesResources and PosixResources9 run here against a GlesApi of recording stubs, so the
// question "which GL names did the frame release" is asked of the code that ships.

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
static std::vector<GLuint> DeletedTextures;
static std::vector<GLuint> DeletedBuffers;
static std::vector<GLuint> DeletedFramebuffers;
static std::vector<GLuint> DeletedRenderbuffers;
static std::vector<GLuint> GeneratedTextures;
static std::vector<GLuint> GeneratedBuffers;
static GLuint NextTextureName = 1000;
static GLuint NextBufferName = 5000;
static GLuint NextFramebufferName = 7000;
static GLuint NextRenderbufferName = 9000;

static void Stub_Any() {}

static void Stub_GenTextures(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = NextTextureName++;
                GeneratedTextures.push_back(names[i]);
        }
}

static void Stub_DeleteTextures(GLsizei count, const GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                DeletedTextures.push_back(names[i]);
        }
}

static void Stub_GenBuffers(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = NextBufferName++;
                GeneratedBuffers.push_back(names[i]);
        }
}

static void Stub_DeleteBuffers(GLsizei count, const GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                DeletedBuffers.push_back(names[i]);
        }
}

static void Stub_GenFramebuffers(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = NextFramebufferName++;
        }
}

static void Stub_GenRenderbuffers(GLsizei count, GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                names[i] = NextRenderbufferName++;
        }
}

static void Stub_DeleteFramebuffers(GLsizei count, const GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                DeletedFramebuffers.push_back(names[i]);
        }
}

static void Stub_DeleteRenderbuffers(GLsizei count, const GLuint *names)
{
        for (GLsizei i = 0; i < count; ++i) {
                DeletedRenderbuffers.push_back(names[i]);
        }
}

static GLenum Stub_CheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }
static const GLubyte *Stub_GetString(GLenum) { return (const GLubyte *)"GL_OES_texture_compression_astc"; }
static GLenum Stub_GetError() { return GL_NO_ERROR; }

static GlesApi Make_Api()
{
        GlesApi api;
        void (**slots)() = reinterpret_cast<void (**)()>(&api);
        const size_t slots_count = sizeof(GlesApi) / sizeof(void (*)());
        for (size_t i = 0; i < slots_count; ++i) {
                slots[i] = &Stub_Any;
        }
        api.GenTextures = &Stub_GenTextures;
        api.DeleteTextures = &Stub_DeleteTextures;
        api.GenBuffers = &Stub_GenBuffers;
        api.DeleteBuffers = &Stub_DeleteBuffers;
        api.GenFramebuffers = &Stub_GenFramebuffers;
        api.GenRenderbuffers = &Stub_GenRenderbuffers;
        api.DeleteFramebuffers = &Stub_DeleteFramebuffers;
        api.DeleteRenderbuffers = &Stub_DeleteRenderbuffers;
        api.CheckFramebufferStatus = &Stub_CheckFramebufferStatus;
        api.GetString = &Stub_GetString;
        api.GetError = &Stub_GetError;
        return api;
}

static void Reset_Log()
{
        DeletedTextures.clear();
        DeletedBuffers.clear();
        DeletedFramebuffers.clear();
        DeletedRenderbuffers.clear();
        GeneratedTextures.clear();
        GeneratedBuffers.clear();
}

static unsigned Count_Of(const std::vector<GLuint> &names, GLuint name)
{
        unsigned count = 0;
        for (size_t i = 0; i < names.size(); ++i) {
                if (names[i] == name) {
                        ++count;
                }
        }
        return count;
}

static PosixTexture9 *Make_Texture(unsigned width, unsigned height, unsigned levels)
{
        return PosixTexture9::create(width, height, levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED);
}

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

        // --- the address is handed out again, and the new resource keeps its own GL name ----------
        {
                PosixTexture9 *first = Make_Texture(8, 8, 1);
                Write_Level(*first, 0);
                std::string refusal;
                Reset_Log();
                const GLuint deadName = resources.Texture(*first, refusal);
                check(deadName != 0, "the first texture has a GL name");

                // The texture is dropped between two frames and the allocator reuses its address for the
                // texture the next frame makes - exactly what made a queue of addresses ambiguous.
                const void *deadAddress = (const void *)first;
                first->Release();

                PosixTexture9 *second = Make_Texture(8, 8, 1);
                check((const void *)second == deadAddress, "the allocator reused the dead texture's address");
                Write_Level(*second, 0);
                const GLuint liveName = resources.Texture(*second, refusal);
                check(liveName != 0 && liveName != deadName, "the new texture has its own GL name");

                resources.Collect_Dead();
                check(Count_Of(DeletedTextures, deadName) == 1, "the dead texture's GL name is released once");
                check(Count_Of(DeletedTextures, liveName) == 0,
                        "the live texture at the same address is not released");

                // The live texture still resolves to the same name: its record survived the collection.
                check(resources.Texture(*second, refusal) == liveName, "the live texture still holds its name");
                second->Release();
                resources.Collect_Dead();
                check(Count_Of(DeletedTextures, liveName) == 1, "and is released when it dies in turn");
        }

        // --- several deaths between two frames release every name, each once ----------------------
        {
                std::vector<PosixTexture9 *> textures;
                std::vector<GLuint> names;
                std::string refusal;
                Reset_Log();
                for (unsigned i = 0; i < 3; ++i) {
                        PosixTexture9 *texture = Make_Texture(4, 4, 1);
                        Write_Level(*texture, 0);
                        textures.push_back(texture);
                        names.push_back(resources.Texture(*texture, refusal));
                }
                for (unsigned i = 0; i < textures.size(); ++i) {
                        textures[i]->Release();
                }
                resources.Collect_Dead();
                for (unsigned i = 0; i < names.size(); ++i) {
                        check(Count_Of(DeletedTextures, names[i]) == 1, "each dead texture's name is released once");
                }
        }

        // --- a resource that was never uploaded has nothing to release ---------------------------
        {
                PosixTexture9 *texture = Make_Texture(4, 4, 1);
                Reset_Log();
                texture->Release();
                resources.Collect_Dead();
                check(DeletedTextures.empty(), "a texture no draw ever used releases no GL name");
        }

        // --- a vertex buffer's GL name follows its lifetime too ---------------------------------
        {
                std::string refusal;
                PosixVertexBuffer9 *first = PosixVertexBuffer9::create(64, 0, 0, D3DPOOL_MANAGED);
                check(first != NULL, "a vertex buffer was made");
                Reset_Log();
                const void *deadAddress = (const void *)first;
                const GLuint deadName = resources.Buffer(first->storage(), GL_ARRAY_BUFFER,
                        Gles_Owner(deadAddress, first->lifetime()));
                check(deadName != 0, "the buffer has a GL name");
                first->Release();

                PosixVertexBuffer9 *second = PosixVertexBuffer9::create(64, 0, 0, D3DPOOL_MANAGED);
                check((const void *)second == deadAddress, "the allocator reused the dead buffer's address");
                const GLuint liveName = resources.Buffer(second->storage(), GL_ARRAY_BUFFER,
                        Gles_Owner((const void *)second, second->lifetime()));
                check(liveName != 0 && liveName != deadName, "the new buffer has its own GL name");

                resources.Collect_Dead();
                check(Count_Of(DeletedBuffers, deadName) == 1, "the dead buffer's GL name is released once");
                check(Count_Of(DeletedBuffers, liveName) == 0, "the live buffer at the same address is kept");

                second->Release();
                resources.Collect_Dead();
                check(Count_Of(DeletedBuffers, liveName) == 1, "and is released when it dies");
        }

        // --- a shared depth renderbuffer lives until its last target is released -------------------
        {
                PosixSurface9 *colourA = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                        D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
                PosixSurface9 *colourB = PosixSurface9::createStandalone(8, 8, D3DFMT_A8R8G8B8,
                        D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
                PosixSurface9 *depth = PosixSurface9::createStandalone(8, 8, D3DFMT_D24S8,
                        D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, D3DMULTISAMPLE_NONE, 0);
                check(colourA != NULL && colourB != NULL && depth != NULL, "two targets and one depth were made");
                if (colourA != NULL && colourB != NULL && depth != NULL) {
                        std::string refusal;
                        Reset_Log();
                        check(resources.Framebuffer(colourA, depth, 8, 8, refusal) != 0,
                                "the first target attaches the depth");
                        check(resources.Framebuffer(colourB, depth, 8, 8, refusal) != 0,
                                "the second target shares it");
                        check(DeletedRenderbuffers.empty(), "no depth renderbuffer is deleted while two targets hold it");
                        colourA->Release();
                        resources.Collect_Dead();
                        check(DeletedRenderbuffers.empty(),
                                "releasing one target leaves the shared depth alive");
                        colourB->Release();
                        resources.Collect_Dead();
                        check(DeletedRenderbuffers.size() == 1,
                                "the last target release deletes the depth renderbuffer once");
                        check(DeletedFramebuffers.size() == 2, "and both framebuffers are deleted");
                }
                if (depth != NULL) {
                        depth->Release();
                }
                resources.Collect_Dead();
        }

        // --- an unregistered cache is never called back ------------------------------------------
        {
                PosixTexture9 *texture = Make_Texture(4, 4, 1);
                Write_Level(*texture, 0);
                std::string refusal;
                {
                        GlesResources other(api, state);
                        check(other.Texture(*texture, refusal) != 0, "a second cache has its own record");
                }       // unregistered here, and with it the record of the name it made
                Reset_Log();
                // The drop below has no listener: it must not reach the maps of a cache that is gone,
                // which is what the unregistration waiting for a delivery in flight guarantees.
                texture->Release();
                resources.Collect_Dead();
                check(DeletedTextures.empty(), "a drop nobody listened for releases nothing");
        }

        printf("%s %d checks passed\n", failures == 0 ? "OK" : "FAILED", checks);
        return failures == 0 ? 0 : 1;
}
