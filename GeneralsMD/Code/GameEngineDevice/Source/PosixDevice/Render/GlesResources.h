// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The GL objects behind the D3D9 resources.
**
** PosixResources9 holds every texture, surface and buffer in memory and counts its writes
** (PosixImage::version, PosixBufferStorage::version).  This class mirrors those CPU images to GL
** textures and buffers, re-uploading only when the version moved, and keeps one framebuffer per
** render-target surface.  It is the GLES counterpart of SdlResourceMirror and shares nothing with it
** but the CPU resources themselves.
**
** A format GLES cannot store is a refusal with its reason, never a silent conversion; the caller
** refuses the draw.  Nothing here is called without a current GL context.
*/

#pragma once

#ifndef GLESRESOURCES_H
#define GLESRESOURCES_H

#include "GlesApi.h"
#include "GlesState.h"
#include "GlesTexture.h"
#include "Platform/D3D9Posix.h"

#include <map>
#include <mutex>
#include <stdint.h>
#include <string>
#include <vector>

class PosixImage;
class PosixTexture9;
class PosixBufferStorage;
class PosixSurface9;
class IDirect3DSurface9;

class GlesResources
{
public:
        /// `state` is the device's one state cache: the uploads bind through it so the cache always
        /// knows which texture, buffer and framebuffer are current.
        GlesResources(GlesApi &api, GlesState &state);
        ~GlesResources();

        /// The GL texture for a 2D image (a texture level or a standalone surface's pixels), re-uploaded
        /// when the image's version changed.  0 with the reason for a format GLES cannot store.
        GLuint Texture(PosixImage &image, std::string &refusal);

        /// The GL texture for a D3D9 texture's whole mip chain: every level it holds is uploaded, and the
        /// chain is made complete the way D3D9 makes it (AUTOGENMIPMAP, or the levels the loader gave).
        GLuint Texture(PosixTexture9 &texture, std::string &refusal);

        /// Whether the driver takes compressed textures at all.  A format it does not take is decoded on
        /// the CPU to RGBA8, which is the same image, never a different one.
        bool Compressed_Textures() const { return S3TC; }

        /// The GL buffer for a vertex or index buffer's storage, re-uploaded when the version changed.
        /// `target` is GL_ARRAY_BUFFER or GL_ELEMENT_ARRAY_BUFFER.
        GLuint Buffer(PosixBufferStorage &storage, GLenum target);

        /// Records that a draw has been issued that reads `storage`.  Until the next upload, a change
        /// to it has to re-specify the store instead of writing into it.
        void Mark_Referenced(PosixBufferStorage &storage);

        /// The framebuffer drawing into `colour` (and `depth` when given), made on first use and
        /// re-made when the surface size changed.  0 with the reason for an incomplete framebuffer.
        GLuint Framebuffer(IDirect3DSurface9 *colour, IDirect3DSurface9 *depth, unsigned width, unsigned height,
                std::string &refusal);

        /// Reads `surface`'s GL pixels back into its CPU image (GetRenderTargetData).  False with the
        /// reason when the surface has no GL texture or the read failed.
        bool Download(IDirect3DSurface9 *surface, std::string &refusal);

        /// Reads the default framebuffer (the window's back buffer) into `pixels` as BGRA rows of
        /// `width` x `height`.  Used by the graphics probe and GetFrontBufferData.
        bool Read_Default_Framebuffer(unsigned width, unsigned height, std::vector<unsigned char> &pixels);

        /// A framebuffer whose only attachment is `image`'s GL texture, for blitting into it.  Kept
        /// apart from Framebuffer() so a colour-only target never disturbs a draw target's depth
        /// attachment.  0 with the reason for a format or an incomplete framebuffer.
        GLuint Blit_Target(PosixImage &image, std::string &refusal);

        /// Says the GL texture of `image` already holds what the CPU image holds, so the next bind
        /// does not upload it again.  Used after a GPU-side blit wrote the GL texture and the CPU copy
        /// was updated to match it.
        void Mark_Uploaded(PosixImage &image);

        /// Drops entries whose CPU owner was destroyed.  Called at the start of a frame, on the thread
        /// that owns the context: a texture can die on any thread, so the destructor only records it
        /// (posixResourceDestroyed) and the GL texture goes here, where deleting is legal.
        void Collect_Dead();
        void Release_All();

        unsigned Textures_Uploaded() const { return Uploads; }
        unsigned Texture_Bytes_Uploaded() const { return UploadedBytes; }
        unsigned Buffer_Bytes_Uploaded() const { return UploadedBufferBytes; }

private:
        /// One GL texture and the version of every level it was last uploaded from.  A texture's
        /// levels are separate images with separate write counters (PosixTexture9::LockRect takes a
        /// level), so one version for the chain would miss a level 1 written while level 0 stood still.
        struct TextureEntry
        {
                GLuint Texture;
                /// Levels the last upload wrote, and the GL_TEXTURE_MAX_LEVEL set for it: a chain that
                /// grew or shrank re-uploads whole, because the per-level snapshots no longer line up.
                unsigned Levels;
                unsigned MaxLevel;
                /// The texture the entry belongs to, NULL for a bare image (a surface's pixels).
                const void *Owner;
                std::vector<uint32_t> LevelVersions;
        };
        struct BufferEntry
        {
                GLuint Buffer;
                uint32_t Version;
                unsigned Length;
                /// A draw issued this buffer since its last upload.  GL leaves the result undefined
                /// when a store is written while pending commands read it, so a modified buffer that
                /// has been drawn from is re-specified whole (glBufferData orphans the old store and
                /// the issue dithers out) rather than written into with glBufferSubData.
                bool Referenced;
        };
        struct TargetEntry
        {
                GLuint Framebuffer;
                GLuint DepthRenderbuffer;
                unsigned Width;
                unsigned Height;
                const IDirect3DSurface9 *DepthSurface;  // the D3D9 surface the depth was made for
        };

        GlesApi &Api;
        GlesState &State;
        std::map<const PosixImage *, TextureEntry> Textures;
        /// Which texture an entry belongs to, so a destroyed texture can be found by its own pointer.
        std::map<const void *, const PosixImage *> Owners;
        /// Textures destroyed since the last frame, drained by Collect_Dead on the render thread.
        std::vector<const void *> Dead;
        std::mutex DeadLock;
        std::map<const PosixBufferStorage *, BufferEntry> Buffers;
        std::map<IDirect3DSurface9 *, TargetEntry> Targets;
        std::map<const PosixImage *, GLuint> BlitTargets;
        /// Writes one level of a chain into the bound texture.
        void Upload_Level(PosixImage &image, unsigned level, const Gles_Texture_Storage &storage);
        /// The sampler swizzle that gives the D3D9 channel order back to a format GLES stores differently.
        void Apply_Swizzle(GLuint texture, const Gles_Texture_Storage &storage);
        /// The shared upload of a level and, for a texture, the levels after it.
        GLuint Chain(PosixTexture9 *texture, PosixImage &first, std::string &refusal);
        /// posixResourceDestroyed while this library is the live one: records a dead owner, no GL calls.
        static void Owner_Destroyed(const void *resource);
        static GlesResources *Live;

        bool S3TC;
        unsigned Uploads;
        unsigned UploadedBytes;
        unsigned UploadedBufferBytes;

};

#endif // GLESRESOURCES_H
