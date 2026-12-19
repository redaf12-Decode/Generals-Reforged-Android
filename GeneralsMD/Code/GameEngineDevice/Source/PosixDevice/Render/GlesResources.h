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

#include <functional>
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
        /// A stable key for registries: the object address is ordered with std::less, not with the
        /// unspecified relational comparison of unrelated pointers.  Lifetime keeps a recycled
        /// address from being mistaken for the resource that used it before.
        bool operator<(const Gles_Owner &other) const
        {
                if (Identity != other.Identity) {
                        return std::less<const void *>()(Identity, other.Identity);
                }
                return Lifetime < other.Lifetime;
        }
};

/// The owner a surface's GPU objects belong to: the texture it is a level of, or the surface itself when it
/// stands alone - exactly the pair the surface's destruction notification carries.
Gles_Owner Gles_Owner_Of(PosixSurface9 *surface);

/// The identity of one GLES depth renderbuffer.
///
/// GL requires a depth attachment to match its colour attachment exactly, while Direct3D 9 only
/// requires it to be no smaller (IDirect3DDevice9::SetRenderTarget).  The engine relies on the looser
/// rule: Set_Render_Target(surface, true) attaches the back buffer's 800x600 depth to a 512x512
/// render target.  One D3D9 depth surface therefore backs several GLES renderbuffers, one per target
/// size, and the size belongs in the identity.  The format and stencil capability are part of it too,
/// so a key names everything that decides what the storage is.
struct Gles_Depth_Key
{
        /// The D3D9 depth surface object and the lifetime that makes it that surface and no other.
        Gles_Owner Surface;
        unsigned Width;
        unsigned Height;
        D3DFORMAT Format;
        bool Stencil;

        Gles_Depth_Key() : Width(0), Height(0), Format(D3DFMT_UNKNOWN), Stencil(false) {}
        bool Valid() const { return Surface.Valid() && Width != 0 && Height != 0; }
        bool operator==(const Gles_Depth_Key &other) const;
        bool operator!=(const Gles_Depth_Key &other) const { return !(*this == other); }
        bool operator<(const Gles_Depth_Key &other) const;
};

/// The key for `depth` used at a `width` x `height` target.  False keys (no surface) never match.
Gles_Depth_Key Gles_Depth_Key_Of(IDirect3DSurface9 *depth, unsigned width, unsigned height);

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

        /// Whether the GL texture for `image` was written by a framebuffer rather than uploaded from a
        /// CPU image.  A framebuffer's rows are GL-ordered (v=0 at the bottom); a D3D9 texture's are
        /// top-ordered (v=0 at the top), so only a framebuffer-written texture needs its V flipped when
        /// the engine samples it.
        bool Target_Content(const PosixImage &image) const;

        /// Whether the driver takes compressed textures at all.  A format it does not take is decoded on
        /// the CPU to RGBA8, which is the same image, never a different one.
        bool Compressed_Textures() const { return S3TC; }
        /// Whether GL_EXT_texture_filter_anisotropic is usable.  The sampler uses it only when the
        /// extension, the entry point and a maximum greater than one are all present; the D3D9 state
        /// is otherwise reported as unsupported rather than silently ignored.
        bool Anisotropic_Textures() const { return Anisotropic && MaxAnisotropy > 1; }
        /// The largest anisotropy the driver actually accepts.
        GLint Max_Anisotropy() const { return Anisotropic_Textures() ? MaxAnisotropy : 1; }
        /// Whether GL_EXT_texture_border_clamp is usable for a D3D9 border address mode.
        bool Border_Clamp_Textures() const { return BorderClamp; }
        /// Re-reads the extension strings after a context is made current again.  The S3TC answer can
        /// change with a new context, and the anisotropic answer must not outlive it.
        void Refresh_Extensions();
        /// Applies the values the context's capability query read.  The extension-string fallback in
        /// Refresh_Extensions is deliberately weaker: a capability is only claimed here when the
        /// driver lists the format / entry point / limit that makes it usable.
        void Set_Capabilities(bool s3tc, bool anisotropic, GLint maxAnisotropy, bool borderClamp,
                unsigned maxTextureSize, unsigned maxRenderbufferSize);
        /// Limits from GL_MAX_TEXTURE_SIZE and GL_MAX_RENDERBUFFER_SIZE.  Zero means unknown, which
        /// is the host-test state; a real device always supplies both.
        void Set_Texture_Limits(unsigned maxTextureSize, unsigned maxRenderbufferSize);
        /// Checked size checks for the upload paths.  A refusal names the limit and the dimensions.
        bool Texture_Size_Allowed(unsigned width, unsigned height, std::string &refusal) const;
        bool Target_Size_Allowed(unsigned width, unsigned height, std::string &refusal) const;

        /// The GL buffer for a vertex or index buffer's storage, re-uploaded when the version changed.
        /// `target` is GL_ARRAY_BUFFER or GL_ELEMENT_ARRAY_BUFFER, and `owner` is the D3D9 buffer object
        /// (not its storage member, which is a different address in the same object).  `usage` is the
        /// GL usage hint chosen from the D3D9 usage flags; it is used for the initial store and every
        /// orphaned store.  0 means the driver refused the upload.
        GLuint Buffer(PosixBufferStorage &storage, GLenum target, const Gles_Owner &owner,
                GLenum usage = GL_DYNAMIC_DRAW);

        /// Checked upload arithmetic shared by every GPU buffer path.  A failed check leaves `result`
        /// untouched and names the overflow or the GL size limit in `refusal`.
        static bool Size_Multiply(size_t left, size_t right, size_t &result, std::string &refusal);
        static bool Size_To_GLsizeiptr(size_t bytes, GLsizeiptr &result, std::string &refusal);
        static bool Size_To_GLsizei(size_t value, GLsizei &result, std::string &refusal);
        /// Removes errors left by an earlier operation so they are not attributed to this upload.
        /// True when something was discarded; the caller can log it as a stale error, not a failure.
        static bool Drain_Gpu_Errors(GlesApi &api, const char *operation);
        /// True when the operation just issued a GL error; drains the rest and fills `refusal`.
        static bool Upload_Error(GlesApi &api, const char *operation, std::string &refusal);
        /// Upload failure details use the existing diagnostics switches; no successful upload is logged.
        static bool Upload_Log_Enabled();
        /// True while upload error reads are still being made.  A read outside this window could
        /// attribute an earlier call's error to the upload, so every upload-site read is gated by it.
        static bool Upload_Errors_Checked();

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

private:
        bool Write_Unsynchronized(GLenum target, GLintptr offset, GLsizeiptr size, const void *bytes)
        {
                return Map_Write(Api, target, offset, size, bytes);
        }

public:

        /// The framebuffer drawing into `colour` (and `depth` when given), made on first use and
        /// re-made when the surface size, attachment owner or depth surface changed.  0 with the reason
        /// for an incomplete framebuffer.  `depthCreated` (optional) says this call created the shared
        /// depth renderbuffer, so the device can clear it before the first draw.
        GLuint Framebuffer(IDirect3DSurface9 *colour, IDirect3DSurface9 *depth, unsigned width, unsigned height,
                std::string &refusal, bool *depthCreated = NULL, GLuint borrowDepth = 0,
                bool borrowStencil = false);
        /// The GLES depth renderbuffer for a D3D9 depth surface at a target size.  The key is the
        /// surface object's complete identity and lifetime plus the size, format and stencil the
        /// renderbuffer was made for, so the same surface at the same size returns the same
        /// renderbuffer and a different target size gets its own.  `owner` is the lifetime
        /// notification owner (a texture for a level surface), `stencil` says whether the format
        /// carries stencil, and `created` says this call made the renderbuffer.  The D3D9 surface's
        /// own image size is recorded in the log but is not a constraint: it may be larger than the
        /// target, as Direct3D 9 allows.  False with the reason for an unsupported format or a GL
        /// allocation failure.
        GLuint Depth_Renderbuffer(IDirect3DSurface9 *depth, unsigned width, unsigned height,
                std::string &refusal, bool *created, Gles_Depth_Key &key, Gles_Owner &owner, bool &stencil);
        /// Drops one reference to a shared depth renderbuffer.  The GL name is deleted exactly when
        /// the last target (or the back-buffer target) releases it.  Unknown keys are ignored, which
        /// makes release after owner destruction idempotent.
        void Release_Depth(const Gles_Depth_Key &key);
        /// Drops every draw target that borrows the given external renderbuffer.  Used only by the
        /// explicit borrow path, never by a registry-owned depth resource.
        void Forget_Targets_With_Depth(GLuint depth);
        /// Live depth renderbuffers, for diagnostics and the host tests.  One D3D9 depth surface
        /// used at two target sizes is two resources.
        unsigned Depth_Resource_Count() const { return (unsigned)Depths.size(); }
        /// Renderbuffers this library has made, and times it handed out one that already existed.
        unsigned Depth_Created_Count() const { return DepthCreated; }
        unsigned Depth_Reused_Count() const { return DepthReused; }
        /// The size of the storage the registry holds for this key - what the renderbuffer was
        /// allocated with, which is the target's size and not the D3D9 surface's.  False when the
        /// registry holds no live renderbuffer for the key, so a diagnostic can say "none" rather
        /// than infer a size from the target it is drawing into.
        bool Depth_Storage_Size(const Gles_Depth_Key &key, unsigned &width, unsigned &height) const;
        /// False after the D3D9 surface that owned this depth resource was destroyed.  A target must
        /// release and rebuild rather than draw through a resource whose owner is gone.
        bool Depth_Resource_Alive(const Gles_Depth_Key &key) const;
        /// True once when a target's depth was newly allocated and has never been cleared.  The
        /// caller clears the depth, then calls this to consume the flag.  A target first built by a
        /// readback path is cleared when it is later bound for drawing.
        bool Take_Depth_Clear(IDirect3DSurface9 *colour);
        /// The same consumption for the back-buffer target, which has no colour surface key.
        bool Take_Depth_Clear_Key(const Gles_Depth_Key &key);

        /// Reads `surface`'s GL pixels back into its CPU image (GetRenderTargetData).  False with the
        /// reason when the surface has no GL texture or the read failed.
        bool Download(IDirect3DSurface9 *surface, std::string &refusal);

        /// Writes a top-left region of a render target's CPU image into its GL texture
        /// (UpdateSurface's GPU destination).  The D3D9 image is decoded to RGBA8 and uploaded with
        /// glTexSubImage2D; no sampler swizzle is involved because this is shader storage, not a
        /// D3D9 upload.  False with the reason for an unsupported format, an out-of-range region or a
        /// driver upload failure.
        bool Upload_Target(IDirect3DSurface9 *surface, unsigned x, unsigned y, unsigned width,
                unsigned height, std::string &refusal);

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
        /// NOOVERWRITE updates written through an unsynchronized map instead of glBufferSubData.
        unsigned Unsynchronized_Buffer_Writes() const { return UnsynchronizedWrites; }

        /// Copies `bytes` into [offset, offset+size) of the buffer bound to `target` through
        /// glMapBufferRange(GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | `extraFlags`).  The caller
        /// guarantees no queued draw reads that range (D3DLOCK_NOOVERWRITE, or a ring region not yet
        /// handed to a draw).  False, with nothing written, when the driver has no map entry points or
        /// refuses the map; the caller then falls back to glBufferSubData/glBufferData.
        static bool Map_Write(GlesApi &api, GLenum target, GLintptr offset, GLsizeiptr size,
                const void *bytes, GLbitfield extraFlags = GL_MAP_INVALIDATE_RANGE_BIT);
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
                /// The bytes last uploaded for a dynamic buffer.  A lock that rewrites the same
                /// values (a static transform rewritten every frame) would otherwise re-send the
                /// whole store; the comparison turns that into no GL call.  Static buffers keep no
                /// shadow: their CPU image is large and their version only moves on a real edit.
                std::vector<unsigned char> Shadow;
        };
        /// One shared depth renderbuffer.  `Key` names the D3D9 surface object, its lifetime and the
        /// target size it was made for; `Owner` names the object whose destruction notification
        /// releases it (the texture for a level surface).  References counts the draw targets and the
        /// back-buffer target using it.
        struct DepthEntry
        {
                DepthEntry() : Renderbuffer(0), Width(0), Height(0), Format(D3DFMT_UNKNOWN), InternalFormat(0),
                        Stencil(false), OwnerAlive(false), NeedsClear(false), References(0), Key(), Owner() {}
                GLuint Renderbuffer;
                unsigned Width;
                unsigned Height;
                D3DFORMAT Format;
                GLenum InternalFormat;
                bool Stencil;
                bool OwnerAlive;
                bool NeedsClear;
                unsigned References;
                Gles_Depth_Key Key;
                Gles_Owner Owner;
        };
        struct TargetEntry
        {
                TargetEntry() : Framebuffer(0), DepthRenderbuffer(0), BorrowedDepth(0), Width(0), Height(0),
                        DepthSurface(NULL), DepthKey(), DepthFormat(D3DFMT_UNKNOWN), DepthNeedsClear(false),
                        ColourImage(NULL), ColourOwner(), DepthOwner() {}
                GLuint Framebuffer;
                /// A registry-owned depth renderbuffer.  It is not deleted by this target; the
                /// registry deletes it when the last reference goes.
                GLuint DepthRenderbuffer;
                /// An explicitly borrowed renderbuffer (not registry-owned), not deleted here.
                GLuint BorrowedDepth;
                unsigned Width;
                unsigned Height;
                const IDirect3DSurface9 *DepthSurface;  // the D3D9 surface the depth was made for
                Gles_Depth_Key DepthKey;                // the shared depth registry key
                D3DFORMAT DepthFormat;
                bool DepthNeedsClear;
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
        /// Deletes a target's FBO and releases (never deletes directly) its registry depth reference.
        void Delete_Target(TargetEntry &entry);
        /// Deletes one depth registry entry and its GL name.  Only called when its reference count is
        /// zero, or during Release_Everything after every target is gone.
        void Delete_Depth(DepthEntry &entry);
        /// PosixResourceListener: records the notification and nothing more.  Called on the thread that
        /// dropped the resource, without a GL context it may touch.
        virtual void Resource_Destroyed(const void *identity, D3DRESOURCETYPE type,
                PosixResourceLifetime lifetime);
        std::map<const PosixBufferStorage *, BufferEntry> Buffers;
        std::map<IDirect3DSurface9 *, TargetEntry> Targets;
        /// One renderbuffer per (D3D9 depth surface object, lifetime, target size, format, stencil).
        std::map<Gles_Depth_Key, DepthEntry> Depths;
        /// Prints one depth line, rate-limited: a target that keeps being rebuilt must not flood a
        /// phone log, and the count of what was dropped is reported with the session totals.
        void Depth_Line(const std::string &line);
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
        bool Anisotropic;
        GLint MaxAnisotropy;
        bool BorderClamp;
        unsigned MaxTextureSize;
        unsigned MaxRenderbufferSize;
        unsigned Uploads;
        unsigned UploadedBytes;
        unsigned UploadedBufferBytes;
        unsigned BufferFailures;
        unsigned UnsynchronizedWrites;
        unsigned UploadFailures;
        unsigned FramebufferCheckCount;
        unsigned FramebufferFailureCount;
        unsigned DepthCreated;
        unsigned DepthReused;
        unsigned DepthLines;

};

#endif // GLESRESOURCES_H
