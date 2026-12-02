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
#include "PosixResources9.h"           // PosixResourceListener, PosixResourceLifetime

#include <map>
#include <mutex>
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

class PosixImage;
class PosixTexture9;
class PosixBufferStorage;
class PosixSurface9;
class IDirect3DSurface9;

/// Who owns a GPU object: the POSIX object's complete address and the number it was given at
/// construction.  A destruction notification names exactly this pair, so a record whose owner died can
/// never be mistaken for a newer resource the allocator put at the same address, and a record for a newer
/// resource can never be deleted by an older notification.
struct Gles_Owner
{
        const void *Identity;
        PosixResourceLifetime Lifetime;

        Gles_Owner() : Identity(NULL), Lifetime(0) {}
        Gles_Owner(const void *identity, PosixResourceLifetime lifetime) : Identity(identity), Lifetime(lifetime) {}
        /// A GPU object with no owner (an image the renderer made for itself) is only released by
        /// Release_All: no destruction notification will ever name it.
        bool Valid() const { return Identity != NULL && Lifetime != 0; }
        bool operator==(const Gles_Owner &other) const
        {
                return Identity == other.Identity && Lifetime == other.Lifetime;
        }
        bool operator!=(const Gles_Owner &other) const { return !(*this == other); }
};

/// The owner a surface's GPU objects belong to: the texture it is a level of, or the surface itself when it
/// stands alone - exactly the pair the surface's destruction notification carries.
Gles_Owner Gles_Owner_Of(PosixSurface9 *surface);

class GlesResources : private PosixResourceListener
{
public:
        /// `state` is the device's one state cache: the uploads bind through it so the cache always
        /// knows which texture, buffer and framebuffer are current.
        GlesResources(GlesApi &api, GlesState &state);
        ~GlesResources();

        /// The GL texture for a 2D image (a texture level or a standalone surface's pixels), re-uploaded
        /// when the image's version changed.  0 with the reason for a format GLES cannot store.
        /// `owner` says whose image it is: its notification, or Release_All, is what releases the GL name.
        GLuint Texture(PosixImage &image, const Gles_Owner &owner, std::string &refusal, bool target = false);

        /// The GL texture for a D3D9 texture's whole mip chain: every level it holds is uploaded, and the
        /// chain is made complete the way D3D9 makes it (AUTOGENMIPMAP, or the levels the loader gave).
        GLuint Texture(PosixTexture9 &texture, std::string &refusal);

        /// Whether the driver takes compressed textures at all.  A format it does not take is decoded on
        /// the CPU to RGBA8, which is the same image, never a different one.
        bool Compressed_Textures() const { return S3TC; }

        /// The GL buffer for a vertex or index buffer's storage, re-uploaded when the version changed.
        /// `target` is GL_ARRAY_BUFFER or GL_ELEMENT_ARRAY_BUFFER, and `owner` is the D3D9 buffer object
        /// (not its storage member, which is a different address in the same object).  `usage` is the
        /// GL usage hint chosen from the D3D9 usage flags; it is used for the initial store and every
        /// orphaned store.  0 means the driver refused the upload.
        GLuint Buffer(PosixBufferStorage &storage, GLenum target, const Gles_Owner &owner,
                GLenum usage = GL_DYNAMIC_DRAW);

        /// A byte range of a bound vertex/index buffer, validated before a draw names it.
        struct BufferRange
        {
                size_t Begin;
                size_t End;
                BufferRange() : Begin(0), End(0) {}
        };

        /// False with the reason when a non-indexed draw would read past `bufferLength`, when the
        /// stream offset is out of range, or when the arithmetic would overflow.  `firstVertex` is
        /// relative to the stream's base offset; `vertexCount` is the number of vertices the draw reads.
        bool Buffer_Vertex_Range(unsigned bufferLength, unsigned streamOffset, unsigned stride,
                unsigned firstVertex, unsigned vertexCount, BufferRange &range, std::string &refusal) const;

        /// False with the reason when an indexed draw would read past the index buffer, or when
        /// `indexSize` is not 2 or 4.  `startIndex` is in index elements.
        bool Buffer_Index_Range(unsigned bufferLength, unsigned indexSize, unsigned startIndex,
                unsigned indexCount, BufferRange &range, std::string &refusal) const;

        /// Records that a draw has been issued that reads `storage`.  Until the next upload, a change
        /// to it has to re-specify the store instead of writing into it.
        void Mark_Referenced(PosixBufferStorage &storage);

        /// The framebuffer drawing into `colour` (and `depth` when given), made on first use and
        /// re-made when the surface size, attachment owner or depth surface changed.  0 with the reason
        /// for an incomplete framebuffer.  `depthCreated` (optional) says a new private depth
        /// renderbuffer was made, so the device can clear it before the first draw.
        GLuint Framebuffer(IDirect3DSurface9 *colour, IDirect3DSurface9 *depth, unsigned width, unsigned height,
                std::string &refusal, bool *depthCreated = NULL, GLuint borrowDepth = 0,
                bool borrowStencil = false);
        /// Drops every draw target that borrows the given renderbuffer.  Called before the back
        /// buffer's depth is destroyed so a custom target never keeps a deleted attachment.
        void Forget_Targets_With_Depth(GLuint depth);

        /// Reads `surface`'s GL pixels back into its CPU image (GetRenderTargetData).  False with the
        /// reason when the surface has no GL texture or the read failed.
        bool Download(IDirect3DSurface9 *surface, std::string &refusal);

        /// Reads a framebuffer's `width` x `height` top-left pixels into `image` in its D3D9 format
        /// and top-down row order.  `framebuffer` 0 is the default framebuffer.  This is the one
        /// readback used by GetRenderTargetData, GetFrontBufferData and the graphics probe.
        bool Read_Framebuffer_Into_Image(GLuint framebuffer, PosixImage &image, unsigned width,
                unsigned height, std::string &refusal);

        /// Reads the default framebuffer (the window's back buffer) into `pixels` as BGRA rows of
        /// `width` x `height`, top row first.  Used by the graphics probe.
        bool Read_Default_Framebuffer(unsigned width, unsigned height, std::vector<unsigned char> &pixels);

        /// Reads the default framebuffer's `width` x `height` top-left region into `image` in its own
        /// D3D9 format and top-down row order.  Used by GetFrontBufferData.  False with the reason.
        bool Read_Default_Into_Image(PosixImage &image, unsigned width, unsigned height, std::string &refusal);

        /// A framebuffer whose only attachment is `image`'s GL texture, for blitting into it.  Kept
        /// apart from Framebuffer() so a colour-only target never disturbs a draw target's depth
        /// attachment.  0 with the reason for a format or an incomplete framebuffer.
        GLuint Blit_Target(PosixImage &image, const Gles_Owner &owner, std::string &refusal);

        /// Says the GL texture of `image` already holds what the CPU image holds, so the next bind
        /// does not upload it again.  Used after a GPU-side blit wrote the GL texture and the CPU copy
        /// was updated to match it.
        void Mark_Uploaded(PosixImage &image);

        /// Releases every GL object whose CPU owner was destroyed.  Called at the start of a frame, on the
        /// thread that owns the context: a resource can die on any thread, so the destructor only records
        /// the notification (Resource_Destroyed) and the GL names go here, where deleting them is legal.
        /// Each name is deleted exactly once, and each state-cache record of it is forgotten.
        void Collect_Dead();
        /// Releases every GL object this library owns.  The context is still current when it runs, and the
        /// caches are told about each name before it goes.
        void Release_All();

        unsigned Textures_Uploaded() const { return Uploads; }
        unsigned Texture_Bytes_Uploaded() const { return UploadedBytes; }
        unsigned Buffer_Bytes_Uploaded() const { return UploadedBufferBytes; }
        /// Buffer uploads the driver refused, and whose GL names were dropped rather than sampled.
        unsigned Buffer_Failures() const { return BufferFailures; }
        /// Texture uploads that failed and the chains they dropped.  Exposed to the diagnostic
        /// recorder; the per-level reason is logged when it happens.
        unsigned Texture_Upload_Failures() const { return UploadFailures; }
        /// Framebuffer completeness checks made and rejected.  A rejected target is never used.
        unsigned Framebuffer_Checks() const { return FramebufferCheckCount; }
        unsigned Framebuffer_Failures() const { return FramebufferFailureCount; }

private:
        /// One GL texture and the version of every level it was last uploaded from.  A texture's
        /// levels are separate images with separate write counters (PosixTexture9::LockRect takes a
        /// level), so one version for the chain would miss a level 1 written while level 0 stood still.
        struct TextureEntry
        {
                GLuint Texture;
                /// Whose image this is, and the lifetime that makes it that resource and no other.
                Gles_Owner Owner;
                /// Levels the last upload wrote, and the GL_TEXTURE_MAX_LEVEL set for it: a chain that
                /// grew or shrank re-uploads whole, because the per-level snapshots no longer line up.
                unsigned Levels;
                unsigned MaxLevel;
                /// The image is a framebuffer texture: its storage is shader RGBA, not an uploaded D3D9 word.
                bool Target;
                std::vector<uint32_t> LevelVersions;
        };
        struct BufferEntry
        {
                BufferEntry() : Buffer(0), Owner(), Version(~0u), Length(0), Usage(GL_DYNAMIC_DRAW), Referenced(false) {}
                GLuint Buffer;
                Gles_Owner Owner;
                uint32_t Version;
                unsigned Length;
                /// The store's usage hint, chosen once from the D3D9 buffer's usage flags.
                GLenum Usage;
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
                /// A depth renderbuffer owned by another target (the back buffer), not deleted here.
                GLuint BorrowedDepth;
                unsigned Width;
                unsigned Height;
                const IDirect3DSurface9 *DepthSurface;  // the D3D9 surface the depth was made for
                /// The colour image the framebuffer attaches, and who owns each attachment: a texture's
                /// level surface is not announced on its own, so its texture's notification has to find
                /// this framebuffer by the owner, not by a surface pointer that dies with it.
                const PosixImage *ColourImage;
                Gles_Owner ColourOwner;
                Gles_Owner DepthOwner;
        };

        /// One destruction notification, recorded on the thread that dropped the resource.
        struct Notice
        {
                Gles_Owner Owner;
                D3DRESOURCETYPE Type;
        };

        GlesApi &Api;
        GlesState &State;
        std::map<const PosixImage *, TextureEntry> Textures;
        /// Every image with a GL texture, by owner identity: a texture owns its levels, a standalone
        /// surface its own image.  The lifetime is the entry's own, so an entry left from a dead resource
        /// at the same address is never selected.
        std::multimap<const void *, const PosixImage *> Owners;
        /// The most a frame's notifications can hold.  A queue that overflowed would leak GL names until
        /// Release_All, so the cap is far above a frame's worth and a drop is counted and reported.
        enum { MAXIMUM_DEFERRED = 65536 };
        /// Notifications since the last frame, drained by Collect_Dead on the render thread.
        std::vector<Notice> Dead;
        std::mutex DeadLock;
        /// Releases one image's GL texture, its blit framebuffer, and any draw target whose colour
        /// attachment is that image.  Safe to call for an image with nothing left: it does nothing.
        void Drop_Image(const PosixImage *image);
        /// Releases every GL name this library owns.  Collect_Dead and Release_All both use it.
        void Release_Everything();
        void Delete_Framebuffer(GLuint &framebuffer);
        void Delete_Renderbuffer(GLuint &renderbuffer);
        /// PosixResourceListener: records the notification and nothing more.  Called on the thread that
        /// dropped the resource, without a GL context it may touch.
        virtual void Resource_Destroyed(const void *identity, D3DRESOURCETYPE type,
                PosixResourceLifetime lifetime);
        std::map<const PosixBufferStorage *, BufferEntry> Buffers;
        std::map<IDirect3DSurface9 *, TargetEntry> Targets;
        std::map<const PosixImage *, GLuint> BlitTargets;
        /// Writes one level of a chain into the bound texture.
        bool Upload_Level(PosixImage &image, unsigned level, const Gles_Texture_Storage &storage,
                std::string &refusal);
        /// The sampler swizzle that gives the D3D9 channel order back to a format GLES stores differently.
        void Apply_Swizzle(GLuint texture, const Gles_Texture_Storage &storage);
        /// The shared upload of a level and, for a texture, the levels after it.
        GLuint Chain(PosixTexture9 *texture, const Gles_Owner &owner, PosixImage &first, std::string &refusal,
                bool target);

	unsigned Dropped;
        bool S3TC;
        unsigned Uploads;
        unsigned UploadedBytes;
        unsigned UploadedBufferBytes;
        unsigned BufferFailures;
        unsigned UploadFailures;
        unsigned FramebufferCheckCount;
        unsigned FramebufferFailureCount;

};

#endif // GLESRESOURCES_H
