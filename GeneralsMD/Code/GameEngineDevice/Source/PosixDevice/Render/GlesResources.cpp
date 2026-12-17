// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GL objects behind the D3D9 resources.  See GlesResources.h.

#include "GlesResources.h"

#include "PosixImage.h"
#include "PosixPixelCodec.h"
#include "PosixResources9.h"

#include <exception>
#include <limits>
#include <set>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

bool rgba_byte_count(unsigned width, unsigned height, size_t &bytes)
{
        if (width == 0 || height == 0) {
                bytes = 0;
                return true;
        }
        if ((size_t)width > std::numeric_limits<size_t>::max() / height) {
                return false;
        }
        const size_t pixels = (size_t)width * height;
        if (pixels > std::numeric_limits<size_t>::max() / 4) {
                return false;
        }
        bytes = pixels * 4;
        return true;
}

/// Writes the RGBA8 pixels GL returned into a D3D9 image: GL rows are bottom-up, D3D9 rows are
/// top-down, and the format's own encoder restores its channel order and bit packing.
bool write_readback(PosixImage &image, const std::vector<unsigned char> &rgba, std::string &refusal)
{
        size_t expected = 0;
        if (image.width() == 0 || image.height() == 0 || image.bytes() == NULL
                || !rgba_byte_count(image.width(), image.height(), expected) || rgba.size() < expected) {
                refusal = "the render-target readback has no image to fill";
                return false;
        }
        if (!posixCanEncode(image.format())) {
                refusal = "the render-target format cannot be encoded for a CPU readback";
                return false;
        }
        const size_t sourcePitch = (size_t)image.width() * 4;
        for (unsigned y = 0; y < image.height(); ++y) {
                const unsigned char *source = &rgba[(size_t)(image.height() - 1 - y) * sourcePitch];
                unsigned char *destination = image.bytes() + (size_t)y * image.rowPitch();
                for (unsigned x = 0; x < image.width(); ++x) {
                        PosixColor colour;
                        colour.r = (float)source[x * 4 + 0] / 255.0f;
                        colour.g = (float)source[x * 4 + 1] / 255.0f;
                        colour.b = (float)source[x * 4 + 2] / 255.0f;
                        colour.a = (float)source[x * 4 + 3] / 255.0f;
                        if (!posixEncodePixel(image.format(), colour, destination + (size_t)x * image.layout().bytesPerBlock)) {
                                refusal = "the render-target format cannot be encoded for a CPU readback";
                                return false;
                        }
                }
        }
        image.markWritten();
        return true;
}

/// The driver's extension list, or an empty string when it cannot be read.
const char *extension_list(const GlesApi &api)
{
        const GLubyte *extensions = api.GetString != NULL ? api.GetString(GL_EXTENSIONS) : NULL;
        return extensions != NULL ? (const char *)extensions : "";
}

/// The driver's answer about S3TC.  Both the entry point and the extension have to be there: a driver
/// that exports glCompressedTexImage2D but not the format extension rejects the upload.
bool compressed_textures(const GlesApi &api)
{
        return api.CompressedTexImage2D != NULL
                && Gles_Extensions_Contain(extension_list(api), "GL_EXT_texture_compression_s3tc");
}

bool anisotropic_textures(const GlesApi &api)
{
        return Gles_Extensions_Contain(extension_list(api), "GL_EXT_texture_filter_anisotropic");
}

/// The depth/stencil formats the POSIX device advertises.  A format outside this list is refused,
/// never converted to a different storage format: D3D9 callers must know the surface they asked for
/// is unavailable.  The accepted formats and their bit counts come from Gles_Depth_Format_Bits, so
/// the caps answer and this storage answer cannot drift apart.
bool depth_storage_format(D3DFORMAT format, GLenum &internalFormat, bool &stencil, std::string &refusal)
{
        unsigned depthBits = 0;
        if (!Gles_Depth_Format_Bits((RenderUInt32)format, depthBits, stencil)) {
                char why[96];
                snprintf(why, sizeof(why), "unsupported GLES depth format 0x%x", (unsigned)format);
                refusal = why;
                return false;
        }
        if (depthBits == 16) {
                internalFormat = GL_DEPTH_COMPONENT16;
        } else if (stencil) {
                internalFormat = GL_DEPTH24_STENCIL8;
        } else {
                internalFormat = GL_DEPTH_COMPONENT24;
        }
        return true;
}

/// The identity of a D3D9 surface object, including the lifetime that makes a recycled address a
/// different resource.  This is the depth registry key; dimensions and format are validated
/// separately and are never part of the identity.
Gles_Owner surface_identity(PosixSurface9 *surface)
{
        if (surface == NULL) {
                return Gles_Owner();
        }
        return Gles_Owner(dynamic_cast<const void *>(surface), surface->lifetime());
}

} // namespace

Gles_Owner Gles_Owner_Of(PosixSurface9 *surface)
{
        if (surface == NULL) {
                return Gles_Owner();
        }
        IDirect3DBaseTexture9 *container = surface->container();
        if (container != NULL) {
                // A level surface's GPU objects belong to its texture: the level surface is not announced on
                // its own, so the texture's notification is the one that releases them.
                return Gles_Owner(dynamic_cast<const void *>(container), surface->containerLifetime());
        }
        return Gles_Owner(dynamic_cast<const void *>(surface), surface->lifetime());
}

bool Gles_Depth_Key::operator==(const Gles_Depth_Key &other) const
{
        return Surface == other.Surface && Width == other.Width && Height == other.Height
                && Format == other.Format && Stencil == other.Stencil;
}

bool Gles_Depth_Key::operator<(const Gles_Depth_Key &other) const
{
        if (Surface != other.Surface) {
                return Surface < other.Surface;
        }
        if (Width != other.Width) {
                return Width < other.Width;
        }
        if (Height != other.Height) {
                return Height < other.Height;
        }
        if (Format != other.Format) {
                return Format < other.Format;
        }
        return (Stencil ? 1 : 0) < (other.Stencil ? 1 : 0);
}

Gles_Depth_Key Gles_Depth_Key_Of(IDirect3DSurface9 *depth, unsigned width, unsigned height)
{
        Gles_Depth_Key key;
        if (depth == NULL) {
                return key;
        }
        PosixSurface9 *surface = static_cast<PosixSurface9 *>(depth);
        key.Surface = surface_identity(surface);
        key.Width = width;
        key.Height = height;
        key.Format = surface->image().format();
        GLenum internalFormat = 0;
        std::string ignored;
        // An unsupported format still makes a key; Depth_Renderbuffer refuses it by name.  Stencil
        // stays false in that case, which is what the format does not promise.
        depth_storage_format(key.Format, internalFormat, key.Stencil, ignored);
        return key;
}

bool GlesResources::Size_Multiply(size_t left, size_t right, size_t &result, std::string &refusal)
{
        if (left != 0 && right > std::numeric_limits<size_t>::max() / left) {
                refusal = "buffer size arithmetic overflow";
                return false;
        }
        result = left * right;
        return true;
}

bool GlesResources::Size_To_GLsizeiptr(size_t bytes, GLsizeiptr &result, std::string &refusal)
{
        if (bytes > (size_t)std::numeric_limits<GLsizeiptr>::max()) {
                refusal = "buffer size exceeds the GLsizeiptr limit";
                return false;
        }
        result = (GLsizeiptr)bytes;
        return true;
}

bool GlesResources::Size_To_GLsizei(size_t value, GLsizei &result, std::string &refusal)
{
        if (value > (size_t)std::numeric_limits<GLsizei>::max()) {
                refusal = "count exceeds the GLsizei limit";
                return false;
        }
        result = (GLsizei)value;
        return true;
}

bool GlesResources::Upload_Log_Enabled()
{
        static const bool enabled = getenv("ZH_GLES_GPU_ERRORS") != NULL
                || getenv("ZH_GLES_DIAGNOSTICS") != NULL;
        return enabled;
}

namespace {

// glGetError is a query against the command stream, not a register read: on a tiled driver it can
// wait for the work already queued.  A frame issues a constant block, a vertex buffer and an index
// buffer per draw, so checking every upload serialises the CPU against the GPU thousands of times
// per frame - which is what the device capture's per-draw cost was.  The first few uploads are
// checked because a format, size or alignment the driver refuses fails on the first one; after that
// the check is opt-in with ZH_GLES_UPLOAD_ERRORS, the trade the device's per-draw check already
// makes.  512 uploads is roughly the first hundred draws: long enough for a bad stride or format
// that only appears once a level is on screen to be named.
unsigned Upload_Checks_Done = 0;
const unsigned UPLOAD_ERROR_CHECKS = 512;

bool Check_Upload_Errors()
{
        static const bool all_uploads = getenv("ZH_GLES_UPLOAD_ERRORS") != NULL;
        return all_uploads || GlesResources::Upload_Log_Enabled()
                || Upload_Checks_Done < UPLOAD_ERROR_CHECKS;
}

} // namespace

bool GlesResources::Drain_Gpu_Errors(GlesApi &api, const char *operation)
{
        if (api.GetError == NULL || !Check_Upload_Errors()) {
                return false;
        }
        GLenum error = api.GetError();
        if (error == GL_NO_ERROR) {
                return false;
        }
        if (Upload_Log_Enabled()) {
                fprintf(stderr, "GlesResources: discarded stale GL error 0x%04x before %s\n",
                        (unsigned)error, operation != NULL ? operation : "upload");
        }
        for (unsigned drain = 0; drain < 16 && (error = api.GetError()) != GL_NO_ERROR; ++drain) {
        }
        return true;
}

bool GlesResources::Upload_Error(GlesApi &api, const char *operation, std::string &refusal)
{
        if (api.GetError == NULL) {
                return false;
        }
        const bool check = Check_Upload_Errors();
        if (Upload_Checks_Done < UPLOAD_ERROR_CHECKS) {
                ++Upload_Checks_Done;
        }
        if (!check) {
                return false;
        }
        const GLenum error = api.GetError();
        if (error == GL_NO_ERROR) {
                return false;
        }
        char text[160];
        snprintf(text, sizeof(text), "a %s failed (GL error 0x%04x)",
                operation != NULL ? operation : "buffer upload", (unsigned)error);
        refusal = text;
        for (unsigned drain = 0; drain < 16 && api.GetError() != GL_NO_ERROR; ++drain) {
        }
        return true;
}

bool GlesResources::Upload_Errors_Checked()
{
        return Check_Upload_Errors();
}

GlesResources::GlesResources(GlesApi &api, GlesState &state) :
        Api(api),
        State(state),
        Dropped(0),
        S3TC(compressed_textures(api)),
        Anisotropic(anisotropic_textures(api)),
        MaxAnisotropy(1),
        BorderClamp(false),
        MaxTextureSize(0),
        MaxRenderbufferSize(0),
        Uploads(0),
        UploadedBytes(0),
        UploadedBufferBytes(0),
        BufferFailures(0),
        UploadFailures(0),
        FramebufferCheckCount(0),
        FramebufferFailureCount(0),
        DepthCreated(0),
        DepthReused(0),
        DepthLines(0)
{
        // The POSIX layer calls this back on whatever thread drops the last reference to a resource.  The
        // registry is a list, not one slot, so installing this listener cannot disable the SDL mirror's
        // hook and neither can uninstalling it.
        PosixResource_Listen(this);
}

GlesResources::~GlesResources()
{
        // Unregistering waits for a delivery in flight, so nothing can arrive after the maps are gone.
        PosixResource_Unlisten(this);
        Release_All();
}

void GlesResources::Refresh_Extensions()
{
        S3TC = compressed_textures(Api);
        Anisotropic = anisotropic_textures(Api);
        // The extension string alone is not the capability: until Set_Capabilities names the
        // driver's real maximum, anisotropy is not used.
        MaxAnisotropy = 1;
        BorderClamp = false;
}

void GlesResources::Set_Capabilities(bool s3tc, bool anisotropic, GLint maxAnisotropy, bool borderClamp,
        unsigned maxTextureSize, unsigned maxRenderbufferSize)
{
        S3TC = s3tc;
        Anisotropic = anisotropic;
        MaxAnisotropy = (anisotropic && maxAnisotropy > 1) ? maxAnisotropy : 1;
        BorderClamp = borderClamp;
        Set_Texture_Limits(maxTextureSize, maxRenderbufferSize);
}

void GlesResources::Set_Texture_Limits(unsigned maxTextureSize, unsigned maxRenderbufferSize)
{
        MaxTextureSize = maxTextureSize;
        MaxRenderbufferSize = maxRenderbufferSize;
}

bool GlesResources::Texture_Size_Allowed(unsigned width, unsigned height, std::string &refusal) const
{
        if (MaxTextureSize != 0 && (width > MaxTextureSize || height > MaxTextureSize)) {
                char why[160];
                snprintf(why, sizeof(why), "a %ux%u texture exceeds GL_MAX_TEXTURE_SIZE %u", width, height,
                        MaxTextureSize);
                refusal = why;
                return false;
        }
        return true;
}

bool GlesResources::Target_Size_Allowed(unsigned width, unsigned height, std::string &refusal) const
{
        if (!Texture_Size_Allowed(width, height, refusal)) {
                return false;
        }
        if (MaxRenderbufferSize != 0 && (width > MaxRenderbufferSize || height > MaxRenderbufferSize)) {
                char why[160];
                snprintf(why, sizeof(why), "a %ux%u target exceeds GL_MAX_RENDERBUFFER_SIZE %u", width, height,
                        MaxRenderbufferSize);
                refusal = why;
                return false;
        }
        return true;
}

void GlesResources::Resource_Destroyed(const void *identity, D3DRESOURCETYPE type, PosixResourceLifetime lifetime)
{
        // No GL here: this runs on whichever thread dropped the resource.  The address alone would not be
        // enough - the allocator hands it out again - so the lifetime the object had from construction to
        // now travels with it, and a record can only ever match the resource that actually died.
        std::lock_guard<std::mutex> guard(DeadLock);
        if (Dead.size() >= MAXIMUM_DEFERRED) {
                // A queue this full means nothing is draining it; the GL names stay until Release_All.
                ++Dropped;
                return;
        }
        Notice notice;
        notice.Owner = Gles_Owner(identity, lifetime);
        notice.Type = type;
        Dead.push_back(notice);
}

GLuint GlesResources::Chain(PosixTexture9 *texture, const Gles_Owner &owner, PosixImage &first, std::string &refusal,
        bool target)
{
        if (first.width() == 0 || first.height() == 0 || first.bytes() == NULL) {
                refusal = "a texture with no pixels";
                return 0;
        }
        if (texture != NULL && texture->levelCount() == 0) {
                refusal = "a texture with no levels";
                return 0;
        }
        Gles_Texture_Storage storage;
        if (target) {
                // A shader writes logical RGBA into a framebuffer texture, so the D3D9 upload swizzle
                // and repack do not apply.  The target's channel widths still decide its GL storage:
                // a 565 target must not silently become RGBA8, and a 4444 target must stay 4444.
                if (!Gles_Target_Storage_Of(first.format(), storage, refusal)) {
                        return 0;
                }
                if (!Target_Size_Allowed(first.width(), first.height(), refusal)) {
                        ++UploadFailures;
                        return 0;
                }
        } else {
                if (!Gles_Texture_Storage_Of(first.format(), S3TC, storage, refusal)) {
                        return 0;
                }
                if (!Texture_Size_Allowed(first.width(), first.height(), refusal)) {
                        ++UploadFailures;
                        return 0;
                }
        }
        const unsigned levels = texture != NULL ? texture->levelCount() : 1;
        const bool autogen = texture != NULL && (texture->usage() & D3DUSAGE_AUTOGENMIPMAP) != 0;
        Gles_Mip_Plan plan = Gles_Mip_Plan_Of(levels, first.width(), first.height(), autogen);
        if (!autogen && !target && !storage.Compressed && plan.Uploaded > 1 && texture != NULL
                && texture->level(0).version() != 0) {
                // Some engine textures are made with a level count but only level 0 is written.  Their
                // lower CPU levels are still the zero-filled allocation, and uploading those makes the
                // GPU sample transparent black as soon as the texture minifies.  If every lower level
                // is untouched, let the GPU make the chain from the one level that exists.  If any
                // lower level was authored, keep the authored chain instead of replacing it.
                bool authoredLower = false;
                bool untouchedLower = false;
                for (unsigned level = 1; level < plan.Uploaded; ++level) {
                        if (texture->level(level).version() == 0) {
                                untouchedLower = true;
                        } else {
                                authoredLower = true;
                        }
                }
                if (untouchedLower && !authoredLower) {
                        plan = Gles_Mip_Plan_Of(1, first.width(), first.height(), true);
                }
        }
        if (plan.Generate && storage.Compressed) {
                // glGenerateMipmap on S3TC storage is not part of the core ES 3.1 contract; refusing
                // is better than a black or half-generated chain on a driver that ignores it.
                refusal = "mipmap generation for a compressed texture is not supported";
                ++UploadFailures;
                return 0;
        }

        // A GL texture left behind by a resource that died at this address is a different texture: its
        // owner's lifetime says so, and it goes now, on this thread, before anything is uploaded into it.
        // A framebuffer texture is also the same texture when it is later sampled: its bytes are shader
        // RGBA, not an uploaded D3D9 BGRA image, so sampling must not drop it and upload the stale CPU copy.
        std::map<const PosixImage *, TextureEntry>::iterator found = Textures.find(&first);
        if (found != Textures.end() && found->second.Texture != 0
                && (found->second.Owner != owner || (target && !found->second.Target))) {
                Drop_Image(&first);
                found = Textures.end();
        }
        const bool fresh = found == Textures.end() || found->second.Texture == 0;
        TextureEntry &entry = Textures[&first];
        if (!fresh && entry.Target) {
                // A render-target texture keeps the GL object the framebuffer wrote, and its CPU image
                // is not the source of truth.  Returning it here - for a later target bind as well as
                // for sampling - is what prevents a readback-updated CPU copy from reallocating the
                // texture and wiping the pixels the framebuffer wrote.
                return entry.Texture;
        }
        if (!fresh && (entry.Levels != plan.Uploaded || entry.MaxLevel != plan.MaxLevel)) {
                // The chain changed shape: the per-level snapshots no longer describe what is there.
                try {
                        entry.LevelVersions.assign(plan.Uploaded, ~0u);
                } catch (const std::exception &) {
                        refusal = "a texture chain that cannot track its levels";
                        return 0;
                }
                entry.Levels = plan.Uploaded;
                entry.MaxLevel = plan.MaxLevel;
                State.BindTexture2D(0, entry.Texture);
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)plan.MaxLevel);
        }
        if (fresh) {
                if (entry.Texture == 0) {
                        Drain_Gpu_Errors(Api, "texture creation");
                        Api.GenTextures(1, &entry.Texture);
                        if (entry.Texture == 0 || Upload_Error(Api, "texture creation", refusal)) {
                                if (refusal.empty()) {
                                        refusal = "the driver did not create a texture object";
                                }
                                ++UploadFailures;
                                Drop_Image(&first);
                                return 0;
                        }
                }
                entry.Owner = owner;
                entry.Levels = plan.Uploaded;
                entry.MaxLevel = plan.MaxLevel;
                entry.Target = target;
                try {
                        entry.LevelVersions.assign(plan.Uploaded, ~0u);
                } catch (const std::exception &) {
                        refusal = "a texture chain that cannot track its levels";
                        ++UploadFailures;
                        Drop_Image(&first);
                        return 0;
                }
                if (owner.Valid()) {
                        Owners.insert(std::make_pair(owner.Identity, &first));
                }
                State.BindTexture2D(0, entry.Texture);
                State.Texture_Object_Parameters(entry.Texture, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
                // The swizzle and the chain's end are object state, set when the object is made: a
                // format cannot change under a texture, so neither can its swizzle.
                Apply_Swizzle(entry.Texture, storage);
                // The end of the chain is what makes a mipmapped min filter complete, and a chain that
                // stops at level 0 says so here rather than sampling black through an incomplete one.
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)plan.MaxLevel);
        }

        if (target) {
                // A target texture is storage, not an upload: the framebuffer writes it.  Allocating it
                // with a null pointer is deliberate; uploading the CPU image would put stale bytes
                // into a target that has never been drawn into.
                GLsizei width = 0, height = 0;
                if (!Size_To_GLsizei(first.width(), width, refusal)
                        || !Size_To_GLsizei(first.height(), height, refusal)) {
                        ++UploadFailures;
                        Drop_Image(&first);
                        return 0;
                }
                State.BindTexture2D(0, entry.Texture);
                State.PixelStore(GL_UNPACK_ALIGNMENT, 1);
                Drain_Gpu_Errors(Api, "render-target texture allocation");
                Api.TexImage2D(GL_TEXTURE_2D, 0, (GLint)storage.Internal, width, height, 0, storage.External,
                        storage.Type, NULL);
                // Read only inside the check window: outside it nothing has drained an earlier call's
                // error, and a stale one read here would fail an allocation the driver accepted.
                const GLenum error = Check_Upload_Errors() && Api.GetError != NULL
                        ? Api.GetError() : GL_NO_ERROR;
                if (error != GL_NO_ERROR) {
                        char why[160];
                        snprintf(why, sizeof(why), "the render-target allocation failed (GL error 0x%04x)",
                                (unsigned)error);
                        refusal = why;
                        static bool said = false;
                        if (!said) {
                                said = true;
                                fprintf(stderr, "GlesResources: render-target allocation failed %ux%u "
                                        "format=0x%x internal=0x%x: %s\n", first.width(), first.height(),
                                        (unsigned)first.format(), (unsigned)storage.Internal, refusal.c_str());
                        }
                        ++UploadFailures;
                        Drop_Image(&first);
                        return 0;
                }
                entry.LevelVersions[0] = first.version();
                ++Uploads;
                return entry.Texture;
        }

        // Level by level, because each level is its own image with its own write counter: a level 1
        // written through LockRect(1) leaves level 0's version alone, and the chain is stale anyway.
        unsigned changed = 0;
        for (unsigned level = 0; level < plan.Uploaded; ++level) {
                PosixImage &image = texture != NULL ? texture->level(level) : first;
                if (level < entry.LevelVersions.size() && entry.LevelVersions[level] == image.version()) {
                        continue;
                }
                ++changed;
        }
        if (changed == 0) {
                return entry.Texture;
        }

        State.BindTexture2D(0, entry.Texture);
        State.PixelStore(GL_UNPACK_ALIGNMENT, 1);
        uint64_t bytes = 0;
        for (unsigned level = 0; level < plan.Uploaded; ++level) {
                PosixImage &image = texture != NULL ? texture->level(level) : first;
                if (level < entry.LevelVersions.size() && entry.LevelVersions[level] == image.version()) {
                        continue;
                }
                if (!Upload_Level(image, level, storage, refusal)) {
                        if (storage.Compressed && !S3TC) {
                                // The first refused compressed level leaves the texture with no valid
                                // storage contract.  Drop it and upload the whole chain decoded, so one
                                // texture never mixes compressed and RGBA levels.
                                Drop_Image(&first);
                                refusal.clear();
                                return Chain(texture, owner, first, refusal, target);
                        }
                        if (Upload_Log_Enabled()) {
                                fprintf(stderr, "GlesResources: texture upload failed level=%u %ux%u "
                                        "format=0x%x pitch=%u bytes=%zu: %s\n", level, image.width(),
                                        image.height(), (unsigned)image.format(), image.rowPitch(),
                                        image.size(), refusal.c_str());
                        }
                        ++UploadFailures;
                        Drop_Image(&first);
                        return 0;
                }
                if (image.size() > UINT64_MAX - bytes) {
                        refusal = "a texture chain whose uploaded byte count overflows";
                        ++UploadFailures;
                        Drop_Image(&first);
                        return 0;
                }
                bytes += image.size();
                entry.LevelVersions[level] = image.version();
                // Every level is registered under its owner, because a level surface used as a render
                // target has a GL texture of its own that the texture's destruction has to find.
                if (owner.Valid() && level > 0) {
                        Owners.insert(std::make_pair(owner.Identity, &image));
                }
        }
        if (plan.Generate) {
                if (Api.GenerateMipmap == NULL) {
                        refusal = "a mip chain the device cannot generate";
                        ++UploadFailures;
                        Drop_Image(&first);
                        return 0;
                }
                Drain_Gpu_Errors(Api, "mipmap generation");
                Api.GenerateMipmap(GL_TEXTURE_2D);
                if (Api.GetError != NULL && Check_Upload_Errors()) {
                        const GLenum error = Api.GetError();
                        if (error != GL_NO_ERROR) {
                                char why[96];
                                snprintf(why, sizeof(why), "mipmap generation failed (GL error 0x%04x)",
                                        (unsigned)error);
                                refusal = why;
                                ++UploadFailures;
                                Drop_Image(&first);
                                return 0;
                        }
                }
        }
        ++Uploads;
        if (bytes > (uint64_t)std::numeric_limits<unsigned>::max() - UploadedBytes) {
                UploadedBytes = std::numeric_limits<unsigned>::max();
        } else {
                UploadedBytes += (unsigned)bytes;
        }
        return entry.Texture;
}

void GlesResources::Apply_Swizzle(GLuint texture, const Gles_Texture_Storage &storage)
{
        if (!storage.Swizzle) {
                return;
        }
        State.BindTexture2D(0, texture);
        // Per texture object and set once, so it goes straight to the driver: the state cache keys the
        // four sampler parameters that change per draw, and the swizzle is not one of them.
        Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, storage.Swizzle_Channels[0]);
        Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, storage.Swizzle_Channels[1]);
        Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, storage.Swizzle_Channels[2]);
        Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, storage.Swizzle_Channels[3]);
}

bool GlesResources::Upload_Level(PosixImage &image, unsigned level, const Gles_Texture_Storage &storage,
        std::string &refusal)
{
        GLsizei width = 0;
        GLsizei height = 0;
        if (!Size_To_GLsizei(image.width(), width, refusal)
                || !Size_To_GLsizei(image.height(), height, refusal)) {
                return false;
        }
        Gles_Texture_Row_Plan plan;
        if (!Gles_Texture_Row_Plan_Of(image.format(), image.width(), image.height(), image.rowPitch(),
                        image.size(), plan, refusal)) {
                return false;
        }
        const size_t expected = plan.Padded ? plan.RequiredSourceBytes : plan.TightBytes;
        const bool sizeFits = plan.Padded ? image.size() >= expected : image.size() == expected;
        if (!sizeFits) {
                char why[160];
                snprintf(why, sizeof(why), "a texture level is %zu bytes, but its %ux%u rows need %s%zu",
                        image.size(), image.width(), image.height(), plan.Padded ? "at least " : "", expected);
                refusal = why;
                return false;
        }
        const auto fail = [&](const char *what) {
                // A refused upload is rare and is always the reason a draw is refused, so the detail
                // that names the format is logged once per distinct failure, not only under the
                // upload-log switch the per-upload checks use.
                static std::set<std::string> said;
                char line[320];
                snprintf(line, sizeof(line), "%s level=%u %ux%u format=0x%x internal=0x%x "
                        "external=0x%x type=0x%x pitch=%u tight=%u bytes=%zu compressed=%d: %s",
                        what != NULL ? what : "texture upload", level, image.width(), image.height(),
                        (unsigned)image.format(), (unsigned)storage.Internal, (unsigned)storage.External,
                        (unsigned)storage.Type, plan.SourcePitch, plan.RowBytes, image.size(),
                        storage.Compressed ? 1 : 0, refusal.c_str());
                if (said.insert(line).second) {
                        fprintf(stderr, "GlesResources: %s\n", line);
                }
                return false;
        };
        const auto take_error = [&](const char *what) -> bool {
                // Only the uploads inside the check window are read.  Outside it nothing drains the
                // errors an earlier call may have left, so a read here could refuse a texture the
                // driver accepted: the same window the pre-upload drain uses, widened by
                // ZH_GLES_UPLOAD_ERRORS.
                if (Api.GetError == NULL || !Check_Upload_Errors()) {
                        return false;
                }
                const GLenum error = Api.GetError();
                if (error == GL_NO_ERROR) {
                        return false;
                }
                char text[160];
                snprintf(text, sizeof(text), "a %s upload failed at level %u (GL error 0x%04x)",
                        what, level, (unsigned)error);
                refusal = text;
                for (unsigned drain = 0; drain < 16 && Api.GetError() != GL_NO_ERROR; ++drain) {
                }
                return true;
        };

        if (storage.Repack) {
                size_t texels = 0;
                if (!Size_Multiply(image.width(), image.height(), texels, refusal)
                        || texels > (size_t)std::numeric_limits<GLsizei>::max()) {
                        if (refusal.empty()) refusal = "a repacked texture level that is too large";
                        return fail("repacked texture");
                }
                std::vector<unsigned short> words;
                try {
                        words.resize(texels);
                } catch (const std::exception &) {
                        refusal = "a repacked texture level that cannot be allocated";
                        return fail("repacked texture");
                }
                const unsigned char *source = image.bytes();
                for (GLsizei y = 0; y < height; ++y) {
                        const unsigned char *row = source + (size_t)y * plan.SourcePitch;
                        for (GLsizei x = 0; x < width; ++x) {
                                unsigned short word;
                                memcpy(&word, row + (size_t)x * 2, sizeof(word));
                                word = Gles_Texture_Repack_A1R5G5B5(word);
                                if (storage.OpaqueAlpha) {
                                        // GL_UNSIGNED_SHORT_5_5_5_1 puts alpha in bit 0, not bit 15 (which
                                        // is red's high bit): an X1R5G5B5 texture must not brighten red.
                                        word = (unsigned short)(word | 0x0001u);
                                }
                                words[(size_t)y * width + x] = word;
                        }
                }
                Drain_Gpu_Errors(Api, "repacked texture");
                Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, (GLint)storage.Internal, width, height, 0,
                        storage.External, storage.Type, &words[0]);
                if (take_error("repacked texture")) {
                        return fail("repacked texture");
                }
                return true;
        }

        if (storage.ExpandRGB888) {
                std::vector<unsigned char> rgba;
                if (!Gles_Texture_Expand_RGB888(image.bytes(), plan, rgba, refusal)) {
                        return fail("24-bit texture");
                }
                Drain_Gpu_Errors(Api, "24-bit texture");
                Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA8, width, height, 0, GL_RGBA,
                        GL_UNSIGNED_BYTE, &rgba[0]);
                if (take_error("24-bit texture")) {
                        return fail("24-bit texture");
                }
                return true;
        }

        const unsigned char *source = image.bytes();
        std::vector<unsigned char> packed;
        if (plan.Padded) {
                if (!Gles_Texture_Pack_Rows(image.bytes(), plan, packed, refusal)) {
                        return fail("padded texture");
                }
                source = packed.empty() ? image.bytes() : &packed[0];
        }

        if (storage.Compressed && S3TC) {
                GLsizei compressedBytes = 0;
                if (!Size_To_GLsizei(plan.TightBytes, compressedBytes, refusal)) {
                        return fail("compressed texture");
                }
                Drain_Gpu_Errors(Api, "compressed texture");
                Api.CompressedTexImage2D(GL_TEXTURE_2D, (GLint)level, storage.Internal, width, height, 0,
                        compressedBytes, source);
                if (!take_error("compressed texture")) {
                        return true;
                }
                // The extension advertised the format but the driver refused this upload.  The whole
                // chain has to be re-uploaded: a GL texture may not mix a compressed level with a
                // decoded RGBA level, so the caller drops this texture and retries it decoded.
                S3TC = false;
                static bool fallbackLogged = false;
                if (!fallbackLogged) {
                        fprintf(stderr, "GlesResources: compressed texture upload was refused; "
                                "decoding DXT images on the CPU\n");
                        fallbackLogged = true;
                }
                return false;
        }

        if (!storage.Decode && !storage.Compressed) {
                Drain_Gpu_Errors(Api, "texture");
                Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, (GLint)storage.Internal, width, height, 0,
                        storage.External, storage.Type, source);
                if (take_error("texture")) {
                        return fail("texture");
                }
                return true;
        }

        // A compressed format on a driver without S3TC, or one whose compressed upload the driver just
        // refused: the blocks are decoded to the RGBA8 they name, which is the image D3D9's sampler
        // would have produced.
        std::vector<unsigned char> rgba;
        if (!Gles_Texture_Decode_DXT(image.format(), source, image.width(), image.height(), rgba,
                        plan.TightBytes)) {
                refusal = "a compressed texture whose blocks could not be decoded";
                return fail("decoded texture");
        }
        Drain_Gpu_Errors(Api, "decoded texture");
        Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                &rgba[0]);
        if (take_error("decoded texture")) {
                return fail("decoded texture");
        }
        return true;
}

GLuint GlesResources::Texture(PosixImage &image, const Gles_Owner &owner, std::string &refusal, bool target)
{
        return Chain(NULL, owner, image, refusal, target);
}

GLuint GlesResources::Texture(PosixTexture9 &texture, std::string &refusal)
{
        if (texture.levelCount() == 0) {
                refusal = "a texture with no levels";
                return 0;
        }
        // The texture is the owner of every level's GL name, and its destruction is the notification that
        // releases them: a level surface is never announced on its own.
        return Chain(&texture, Gles_Owner(dynamic_cast<const void *>(&texture), texture.lifetime()), texture.level(0),
                refusal, false);
}

GLuint GlesResources::Buffer(PosixBufferStorage &storage, GLenum target, const Gles_Owner &owner,
        GLenum usage)
{
        // A storage member at this address may belong to a buffer object that has died: its GL name is
        // the dead object's and must not be adopted.  The lifetime says whose it is, so it goes now.
        std::map<const PosixBufferStorage *, BufferEntry>::iterator found = Buffers.find(&storage);
        if (found != Buffers.end() && found->second.Owner != owner) {
                GLuint stale = found->second.Buffer;
                Buffers.erase(found);
                if (stale != 0) {
                        Api.DeleteBuffers(1, &stale);
                        State.ForgetBuffer(stale);
                }
        }
        BufferEntry &entry = Buffers[&storage];
        entry.Owner = owner;
        const unsigned length = storage.length();
        std::string refusal;
        GLsizeiptr glLength = 0;
        if (!Size_To_GLsizeiptr(length, glLength, refusal)) {
                if (Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesResources: buffer upload refused: %s "
                                "(target=0x%x length=%u)\n", refusal.c_str(), (unsigned)target, length);
                }
                ++BufferFailures;
                return 0;
        }
        if (entry.Buffer == 0) {
                Drain_Gpu_Errors(Api, "buffer creation");
                Api.GenBuffers(1, &entry.Buffer);
                if (entry.Buffer == 0) {
                        Buffers.erase(&storage);
                        ++BufferFailures;
                        if (Upload_Log_Enabled()) {
                                fprintf(stderr, "GlesResources: the driver did not create a %u-byte "
                                        "buffer (target=0x%x)\n", length, (unsigned)target);
                        }
                        return 0;
                }
                entry.Version = ~0u;
                entry.Length = 0;
                entry.Referenced = false;
                entry.Usage = usage != 0 ? usage : GL_DYNAMIC_DRAW;
        } else if (entry.Usage == 0) {
                entry.Usage = usage != 0 ? usage : GL_DYNAMIC_DRAW;
        }
        const bool resized = entry.Length != length;
        if (!resized && entry.Version == storage.version()) {
                return entry.Buffer;
        }
        const unsigned begin = storage.dirtyBegin();
        const unsigned end = storage.dirtyEnd();
        const bool whole = resized || storage.discarded() || begin >= end || end > length;
        // A dynamic buffer whose writer rewrote the same bytes (a per-frame transform or a
        // re-issued particle batch) needs no GL store.  Static buffers keep no shadow: their CPU
        // image is large and their version only moves when the content really changed.
        const bool trackContents = entry.Usage != GL_STATIC_DRAW;
        if (!resized && trackContents && entry.Version != ~0u
                && entry.Shadow.size() == length && entry.Version != storage.version()) {
                const unsigned compareBegin = whole ? 0 : begin;
                const unsigned compareEnd = whole ? length : end;
                if (compareBegin <= compareEnd && compareEnd <= length
                        && (compareEnd == compareBegin
                                || memcmp(&entry.Shadow[compareBegin], storage.bytes() + compareBegin,
                                                compareEnd - compareBegin) == 0)) {
                        entry.Version = storage.version();
                        storage.clear_dirty();
                        return entry.Buffer;
                }
        }
        GLsizeiptr glCount = glLength;
        GLintptr glBegin = 0;
        if (!whole) {
                if (!Size_To_GLsizeiptr(end - begin, glCount, refusal)
                        || (uint64_t)begin > (uint64_t)std::numeric_limits<GLintptr>::max()) {
                        if (refusal.empty()) refusal = "buffer offset exceeds the GLintptr limit";
                        if (Upload_Log_Enabled()) {
                                fprintf(stderr, "GlesResources: buffer update refused: %s "
                                        "(target=0x%x offset=%u size=%u)\n", refusal.c_str(),
                                        (unsigned)target, begin, end - begin);
                        }
                        ++BufferFailures;
                        return 0;
                }
                glBegin = (GLintptr)begin;
        }
        State.BindBuffer(target, entry.Buffer);
        Drain_Gpu_Errors(Api, "buffer upload");
        unsigned uploadedBytes = length;
        if (whole) {
                // A new store, or one the writer did not keep: the whole buffer in one call.
                Api.BufferData(target, glLength, length != 0 ? storage.bytes() : NULL, entry.Usage);
        } else if (entry.Referenced && !storage.nooverwrite()) {
                // A draw may still be reading the old store, so a new one avoids a GPU/CPU sync.
                // It cannot be filled only in the dirty range: that would leave every untouched
                // byte of the new store undefined, which is missing geometry.  The CPU shadow has
                // the complete image, so re-specify it whole.  A NOOVERWRITE lock promises its
                // dirty range is not the part the draw reads, so that case stays an in-place update.
                Api.BufferData(target, glLength, storage.bytes(), entry.Usage);
        } else {
                uploadedBytes = end - begin;
                Api.BufferSubData(target, glBegin, glCount, storage.bytes() + begin);
        }
        if (Upload_Error(Api, "buffer upload", refusal)) {
                // A failed store is not a usable buffer.  Drop the name so a later draw cannot sample
                // whatever the driver left behind under it; the next bind rebuilds it.
                const GLuint failed = entry.Buffer;
                Buffers.erase(&storage);
                if (failed != 0) {
                        Api.DeleteBuffers(1, &failed);
                        State.ForgetBuffer(failed);
                }
                ++BufferFailures;
                if (Upload_Log_Enabled()) {
                        fprintf(stderr, "GlesResources: %s (buffer=%u target=0x%x length=%u)\n",
                                refusal.c_str(), failed, (unsigned)target, length);
                }
                return 0;
        }
        entry.Version = storage.version();
        entry.Length = length;
        entry.Referenced = false;
        if (trackContents) {
                if (whole) {
                        if (length != 0) {
                                entry.Shadow.assign(storage.bytes(), storage.bytes() + length);
                        } else {
                                entry.Shadow.clear();
                        }
                } else {
                        if (entry.Shadow.size() != length) {
                                entry.Shadow.assign(storage.bytes(), storage.bytes() + length);
                        }
                        memcpy(&entry.Shadow[begin], storage.bytes() + begin, end - begin);
                }
        }
        storage.clear_dirty();
        UploadedBufferBytes += uploadedBytes;

        return entry.Buffer;
}

bool GlesResources::Buffer_Vertex_Range(unsigned bufferLength, unsigned streamOffset, unsigned stride,
        unsigned firstVertex, unsigned vertexCount, BufferRange &range, std::string &refusal) const
{
        range = BufferRange();
        if (stride == 0) {
                refusal = "a vertex stream with no stride";
                return false;
        }
        const uint64_t base = (uint64_t)streamOffset + (uint64_t)firstVertex * stride;
        if ((uint64_t)streamOffset > bufferLength
                || (firstVertex > 0
                        && (uint64_t)stride > (UINT64_MAX - (uint64_t)streamOffset) / firstVertex)) {
                refusal = "a vertex range past its buffer";
                return false;
        }
        const uint64_t end = base + (uint64_t)vertexCount * stride;
        if (base > bufferLength || end > bufferLength || end < base) {
                char why[128];
                snprintf(why, sizeof(why), "a vertex range past its buffer (offset %u, first %u, count %u, length %u)",
                        streamOffset, firstVertex, vertexCount, bufferLength);
                refusal = why;
                return false;
        }
        range.Begin = (size_t)base;
        range.End = (size_t)end;
        return true;
}

bool GlesResources::Buffer_Index_Range(unsigned bufferLength, unsigned indexSize, unsigned startIndex,
        unsigned indexCount, BufferRange &range, std::string &refusal) const
{
        range = BufferRange();
        if (indexSize != 2 && indexSize != 4) {
                refusal = "an index buffer with an unsupported element size";
                return false;
        }
        const uint64_t begin = (uint64_t)startIndex * indexSize;
        const uint64_t end = begin + (uint64_t)indexCount * indexSize;
        if (begin > bufferLength || end > bufferLength || end < begin) {
                char why[128];
                snprintf(why, sizeof(why), "an index range past its buffer (start %u, count %u, length %u)",
                        startIndex, indexCount, bufferLength);
                refusal = why;
                return false;
        }
        range.Begin = (size_t)begin;
        range.End = (size_t)end;
        return true;
}

void GlesResources::Mark_Referenced(PosixBufferStorage &storage)
{
        std::map<const PosixBufferStorage *, BufferEntry>::iterator it = Buffers.find(&storage);
        if (it != Buffers.end()) {
                it->second.Referenced = true;
        }
}

GLuint GlesResources::Blit_Target(PosixImage &image, const Gles_Owner &owner, std::string &refusal)
{
        GLuint &framebuffer = BlitTargets[&image];
        if (framebuffer != 0) {
                // The framebuffer attaches the texture this image had: if the image belongs to a resource
                // that has died, that is a different texture's attachment and a different picture.
                std::map<const PosixImage *, TextureEntry>::iterator entry = Textures.find(&image);
                if (entry != Textures.end() && entry->second.Owner == owner) {
                        return framebuffer;
                }
                Delete_Framebuffer(framebuffer);
        }
        const GLuint texture = Texture(image, owner, refusal, true);
        if (texture == 0) {
                if (refusal.empty()) refusal = "a render-target format GLES cannot store";
                return 0;
        }
        Api.GenFramebuffers(1, &framebuffer);
        if (framebuffer == 0) {
                refusal = "the driver did not allocate a blit framebuffer";
                return 0;
        }
        State.BindFramebuffer(framebuffer);
        Api.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        const GLenum status = Api.CheckFramebufferStatus(GL_FRAMEBUFFER);
        State.BindFramebuffer(0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
                char why[64];
                snprintf(why, sizeof(why), "the blit framebuffer is incomplete (0x%x)", status);
                refusal = why;
                Api.DeleteFramebuffers(1, &framebuffer);
                State.ForgetFramebuffer(framebuffer);
                framebuffer = 0;
        }
        return framebuffer;
}

void GlesResources::Depth_Line(const std::string &line)
{
        ++DepthLines;
        // A target that fails and is rebuilt on every draw would otherwise print once per draw.  The
        // first lines of a session name every transition; after that one in 256 still gets through,
        // and the number dropped is reported with the session totals.
        if (DepthLines <= 24 || (DepthLines % 256) == 0) {
                fprintf(stderr, "%s\n", line.c_str());
        }
}

GLuint GlesResources::Depth_Renderbuffer(IDirect3DSurface9 *depth, unsigned width, unsigned height,
        std::string &refusal, bool *created, Gles_Depth_Key &key, Gles_Owner &owner, bool &stencil)
{
        if (created != NULL) {
                *created = false;
        }
        if (depth == NULL) {
                refusal = "a depth renderbuffer was requested with no depth surface";
                return 0;
        }
        if (!Target_Size_Allowed(width, height, refusal)) {
                return 0;
        }
        PosixSurface9 *surface = static_cast<PosixSurface9 *>(depth);
        const PosixImage &image = surface->image();
        GLenum internalFormat = 0;
        bool hasStencil = false;
        if (!depth_storage_format(image.format(), internalFormat, hasStencil, refusal)) {
                return 0;
        }
        // The D3D9 surface's own size is not part of the storage decision: Direct3D 9 lets a depth
        // surface be larger than its render target, and GL cannot attach a larger renderbuffer, so
        // the renderbuffer is made at the target size.  The size *is* part of the identity, because
        // two targets of different sizes cannot share one renderbuffer.
        key = Gles_Depth_Key_Of(depth, width, height);
        owner = Gles_Owner_Of(surface);
        if (!key.Valid()) {
                refusal = "the depth surface has no stable identity";
                return 0;
        }
        std::map<Gles_Depth_Key, DepthEntry>::iterator existing = Depths.find(key);
        if (existing != Depths.end()) {
                DepthEntry &entry = existing->second;
                if (!entry.OwnerAlive) {
                        refusal = "the depth surface that owned this renderbuffer has been destroyed";
                        return 0;
                }
                ++entry.References;
                ++DepthReused;
                key = entry.Key;
                owner = entry.Owner;
                stencil = entry.Stencil;
                char line[640];
                snprintf(line, sizeof(line),
                        "GlesResources: depth surface %p lifetime=%llu reuses renderbuffer %u: target %ux%u "
                        "depth-surface-image %ux%u format=0x%x stencil=%d refs=%u",
                        key.Surface.Identity, (unsigned long long)key.Surface.Lifetime, entry.Renderbuffer,
                        width, height, image.width(), image.height(), (unsigned)entry.Format,
                        entry.Stencil ? 1 : 0, entry.References);
                Depth_Line(line);
                return entry.Renderbuffer;
        }

        GLuint renderbuffer = 0;
        Drain_Gpu_Errors(Api, "depth renderbuffer creation");
        Api.GenRenderbuffers(1, &renderbuffer);
        if (renderbuffer == 0 || Upload_Error(Api, "depth renderbuffer creation", refusal)) {
                if (renderbuffer != 0) {
                        Api.DeleteRenderbuffers(1, &renderbuffer);
                }
                if (refusal.empty()) {
                        char why[320];
                        snprintf(why, sizeof(why),
                                "the driver did not allocate a %ux%u depth renderbuffer for depth surface %p "
                                "lifetime=%llu (image %ux%u format=0x%x stencil=%d)", width, height,
                                key.Surface.Identity, (unsigned long long)key.Surface.Lifetime, image.width(),
                                image.height(), (unsigned)image.format(), hasStencil ? 1 : 0);
                        refusal = why;
                }
                return 0;
        }
        Api.BindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
        Drain_Gpu_Errors(Api, "depth renderbuffer storage");
        Api.RenderbufferStorage(GL_RENDERBUFFER, internalFormat, (GLsizei)width, (GLsizei)height);
        if (Upload_Error(Api, "depth renderbuffer storage", refusal)) {
                Api.DeleteRenderbuffers(1, &renderbuffer);
                return 0;
        }
        DepthEntry entry;
        entry.Renderbuffer = renderbuffer;
        entry.Width = width;
        entry.Height = height;
        entry.Format = image.format();
        entry.InternalFormat = internalFormat;
        entry.Stencil = hasStencil;
        entry.OwnerAlive = true;
        entry.NeedsClear = true;
        entry.References = 1;
        entry.Key = key;
        entry.Owner = owner;
        try {
                Depths.insert(std::make_pair(key, entry));
        } catch (const std::exception &) {
                refusal = "a depth renderbuffer registry entry that cannot be allocated";
                Api.DeleteRenderbuffers(1, &renderbuffer);
                return 0;
        }
        ++DepthCreated;
        stencil = hasStencil;
        if (created != NULL) {
                *created = true;
        }
        char line[640];
        snprintf(line, sizeof(line),
                "GlesResources: depth surface %p lifetime=%llu made renderbuffer %u: target %ux%u "
                "depth-surface-image %ux%u format=0x%x stencil=%d refs=1",
                key.Surface.Identity, (unsigned long long)key.Surface.Lifetime, renderbuffer, width, height,
                image.width(), image.height(), (unsigned)image.format(), hasStencil ? 1 : 0);
        Depth_Line(line);
        return renderbuffer;
}

void GlesResources::Release_Depth(const Gles_Depth_Key &key)
{
        std::map<Gles_Depth_Key, DepthEntry>::iterator it = Depths.find(key);
        if (it == Depths.end()) {
                return;
        }
        DepthEntry &entry = it->second;
        if (entry.References > 1) {
                --entry.References;
                char line[256];
                snprintf(line, sizeof(line),
                        "GlesResources: depth renderbuffer %u released; %u reference(s) remain",
                        entry.Renderbuffer, entry.References);
                Depth_Line(line);
                return;
        }
        const GLuint name = entry.Renderbuffer;
        // A target may have borrowed this renderbuffer without taking a reference.  Its FBO still
        // names the renderbuffer, so it must be retired before the name is deleted or reused.
        Forget_Targets_With_Depth(name);
        Depths.erase(it);
        Api.DeleteRenderbuffers(1, &name);
        char line[256];
        snprintf(line, sizeof(line), "GlesResources: depth renderbuffer %u deleted with its last reference",
                name);
        Depth_Line(line);
}

bool GlesResources::Depth_Resource_Alive(const Gles_Depth_Key &key) const
{
        std::map<Gles_Depth_Key, DepthEntry>::const_iterator it = Depths.find(key);
        return it != Depths.end() && it->second.OwnerAlive;
}

bool GlesResources::Depth_Storage_Size(const Gles_Depth_Key &key, unsigned &width, unsigned &height) const
{
        std::map<Gles_Depth_Key, DepthEntry>::const_iterator it = Depths.find(key);
        if (it == Depths.end() || it->second.Renderbuffer == 0) {
                return false;
        }
        width = it->second.Width;
        height = it->second.Height;
        return true;
}

bool GlesResources::Take_Depth_Clear(IDirect3DSurface9 *colour)
{
        std::map<IDirect3DSurface9 *, TargetEntry>::iterator it = Targets.find(colour);
        if (it == Targets.end() || !it->second.DepthNeedsClear) {
                return false;
        }
        it->second.DepthNeedsClear = false;
        if (!it->second.DepthKey.Valid()) {
                return false;
        }
        std::map<Gles_Depth_Key, DepthEntry>::iterator depth = Depths.find(it->second.DepthKey);
        if (depth == Depths.end() || !depth->second.NeedsClear) {
                return false;
        }
        depth->second.NeedsClear = false;
        return true;
}

bool GlesResources::Take_Depth_Clear_Key(const Gles_Depth_Key &key)
{
        std::map<Gles_Depth_Key, DepthEntry>::iterator it = Depths.find(key);
        if (it == Depths.end() || !it->second.NeedsClear) {
                return false;
        }
        it->second.NeedsClear = false;
        return true;
}

void GlesResources::Delete_Target(TargetEntry &entry)
{
        Delete_Framebuffer(entry.Framebuffer);
        if (entry.DepthKey.Valid()) {
                Release_Depth(entry.DepthKey);
        }
        entry.DepthRenderbuffer = 0;
        entry.BorrowedDepth = 0;
        entry.Width = 0;
        entry.Height = 0;
        entry.DepthSurface = NULL;
        entry.DepthKey = Gles_Depth_Key();
        entry.DepthFormat = D3DFMT_UNKNOWN;
        entry.DepthNeedsClear = false;
        entry.ColourImage = NULL;
        entry.ColourOwner = Gles_Owner();
        entry.DepthOwner = Gles_Owner();
}

void GlesResources::Delete_Depth(DepthEntry &entry)
{
        // Borrowed targets are not reference-counted.  Retire every FBO that still names this
        // renderbuffer before deleting the name; otherwise a later draw samples an incomplete FBO.
        Forget_Targets_With_Depth(entry.Renderbuffer);
        Delete_Renderbuffer(entry.Renderbuffer);
        entry.References = 0;
}

GLuint GlesResources::Framebuffer(IDirect3DSurface9 *colour, IDirect3DSurface9 *depth, unsigned width, unsigned height,
        std::string &refusal, bool *depthCreated, GLuint borrowDepth, bool borrowStencil)
{
        if (depthCreated != NULL) {
                *depthCreated = false;
        }
        if (colour == NULL || width == 0 || height == 0) {
                refusal = "a render target with no surface or no pixels";
                return 0;
        }
        if (!Target_Size_Allowed(width, height, refusal)) {
                return 0;
        }
        PosixSurface9 *surface = static_cast<PosixSurface9 *>(colour);
        PosixSurface9 *depthSurface = depth != NULL ? static_cast<PosixSurface9 *>(depth) : NULL;
        // Who owns a surface's GL objects: the texture it is a level of, or the surface itself when it
        // stands alone - the pair its destruction notification will carry.
        const Gles_Owner colourOwner = Gles_Owner_Of(surface);
        Gles_Owner depthOwner = Gles_Owner_Of(depthSurface);
        if (surface->image().width() != width || surface->image().height() != height) {
                // A colour attachment at a different size than the framebuffer is incomplete on
                // every conformant driver; refuse it here instead of drawing into a half-made target.
                char why[256];
                snprintf(why, sizeof(why),
                        "the render-target image is %ux%u but the target is %ux%u; GL requires them equal",
                        surface->image().width(), surface->image().height(), width, height);
                refusal = why;
                return 0;
        }
        const bool needDepth = depth != NULL;
        const D3DFORMAT depthFormat = needDepth ? depthSurface->image().format() : D3DFMT_UNKNOWN;
        // The depth registry key is the D3D9 surface object, its lifetime and the target size the
        // renderbuffer is made for.  Two colour targets of the same size that name the same surface
        // share one renderbuffer; a target of another size gets its own, because GL requires the
        // depth attachment to match the colour attachment exactly.
        Gles_Depth_Key depthKey = (needDepth && borrowDepth == 0)
                ? Gles_Depth_Key_Of(depthSurface, width, height) : Gles_Depth_Key();
        TargetEntry &entry = Targets[colour];
        // A target that previously had depth and now has none must rebuild too; otherwise the old
        // depth attachment stays and a "depth-less" target silently keeps testing against it.
        // The owner and the image address matter as much as the pointer: an allocator can hand the
        // same address to a new surface after the old one died, and the cached FBO still names the
        // old texture or depth renderbuffer.
        const bool colourChanged = entry.ColourImage != &surface->image() || entry.ColourOwner != colourOwner;
        const bool depthChanged = entry.DepthSurface != (needDepth ? depth : NULL)
                || entry.DepthOwner != (needDepth ? depthOwner : Gles_Owner())
                || entry.DepthKey != depthKey
                || entry.DepthFormat != depthFormat
                || entry.BorrowedDepth != (needDepth ? borrowDepth : 0);
        const bool depthMissing = needDepth && borrowDepth == 0 && !Depth_Resource_Alive(depthKey);
        if (entry.Framebuffer != 0 && entry.Width == width && entry.Height == height
                && !colourChanged && !depthChanged && !depthMissing) {
                // Keep the one-shot clear request in step with the shared resource: another target
                // may have cleared it since this target was built.
                if (entry.DepthKey.Valid()) {
                        std::map<Gles_Depth_Key, DepthEntry>::const_iterator depth = Depths.find(entry.DepthKey);
                        entry.DepthNeedsClear = depth != Depths.end() && depth->second.NeedsClear;
                } else {
                        entry.DepthNeedsClear = false;
                }
                return entry.Framebuffer;
        }
        if (entry.Framebuffer != 0) {
                fprintf(stderr, "GlesResources: rebuilding %ux%u target (colourChanged=%d depthChanged=%d)\n",
                        width, height, colourChanged ? 1 : 0, depthChanged ? 1 : 0);
        }

        // Acquire the depth resource before deleting the old target.  If the same surface is being
        // reattached, this increments the reference and the old target's release leaves it at one;
        // the depth pixels are not discarded just because the colour attachment changed.
        GLuint newDepth = 0;
        bool newStencil = false;
        bool acquiredOwned = false;
        bool depthCreatedHere = false;
        bool depthEntryNeedsClear = false;
        if (needDepth) {
                if (borrowDepth != 0) {
                        if (depthSurface == NULL
                                || depthSurface->image().width() != width
                                || depthSurface->image().height() != height) {
                                char why[256];
                                snprintf(why, sizeof(why),
                                        "a borrowed depth surface of %ux%u cannot be attached to a %ux%u target",
                                        depthSurface != NULL ? depthSurface->image().width() : 0,
                                        depthSurface != NULL ? depthSurface->image().height() : 0,
                                        width, height);
                                refusal = why;
                                return 0;
                        }
                        newDepth = borrowDepth;
                        newStencil = borrowStencil;
                } else {
                        newDepth = Depth_Renderbuffer(depth, width, height, refusal, &depthCreatedHere, depthKey,
                                depthOwner, newStencil);
                        if (depthCreated != NULL) {
                                *depthCreated = depthCreatedHere;
                        }
                        if (newDepth == 0) {
                                return 0;
                        }
                        std::map<Gles_Depth_Key, DepthEntry>::const_iterator depthEntry = Depths.find(depthKey);
                        depthEntryNeedsClear = depthEntry != Depths.end() && depthEntry->second.NeedsClear;
                        acquiredOwned = true;
                }
        }

        Delete_Target(entry);
        const GLuint colourTexture = Texture(surface->image(), colourOwner, refusal, true);
        if (colourTexture == 0) {
                if (refusal.empty()) refusal = "a render-target format GLES cannot store";
                if (acquiredOwned) {
                        Release_Depth(depthKey);
                }
                return 0;
        }

        Api.GenFramebuffers(1, &entry.Framebuffer);
        if (entry.Framebuffer == 0) {
                refusal = "the driver did not allocate a framebuffer";
                if (acquiredOwned) {
                        Release_Depth(depthKey);
                }
                return 0;
        }

        State.BindFramebuffer(entry.Framebuffer);
        Api.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colourTexture, 0);
        entry.DepthKey = acquiredOwned ? depthKey : Gles_Depth_Key();
        entry.BorrowedDepth = needDepth && !acquiredOwned ? borrowDepth : 0;
        entry.DepthRenderbuffer = needDepth ? newDepth : 0;
        entry.DepthOwner = needDepth ? depthOwner : Gles_Owner();
        entry.DepthSurface = needDepth ? depth : NULL;
        entry.DepthFormat = needDepth ? depthFormat : D3DFMT_UNKNOWN;
        entry.DepthNeedsClear = acquiredOwned && (depthCreatedHere || depthEntryNeedsClear);
        if (needDepth) {
                Api.FramebufferRenderbuffer(GL_FRAMEBUFFER, newStencil ? GL_DEPTH_STENCIL_ATTACHMENT
                        : GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, newDepth);
        }
        const GLenum status = Api.CheckFramebufferStatus(GL_FRAMEBUFFER);
        ++FramebufferCheckCount;

        State.BindFramebuffer(0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
                ++FramebufferFailureCount;
                // Name everything that decides the answer, so a refusal on a phone can be acted on
                // without a second capture: both sizes, the depth storage, who owns it and whether
                // this build created it.
                char why[768];
                snprintf(why, sizeof(why),
                        "the framebuffer is incomplete (0x%x): target %ux%u colour-image %ux%u depth=%u "
                        "depth-storage %ux%u format=0x%x stencil=%d depth-surface %p lifetime=%llu "
                        "image %ux%u, depth %s",
                        status, width, height, surface->image().width(), surface->image().height(),
                        needDepth ? newDepth : 0, needDepth ? width : 0, needDepth ? height : 0,
                        (unsigned)depthFormat, newStencil ? 1 : 0,
                        needDepth ? depthOwner.Identity : NULL,
                        needDepth ? (unsigned long long)depthOwner.Lifetime : 0ULL,
                        needDepth ? depthSurface->image().width() : 0,
                        needDepth ? depthSurface->image().height() : 0,
                        !needDepth ? "none" : (acquiredOwned ? (depthCreatedHere ? "created" : "reused")
                                : "borrowed"));
                refusal = why;
                Delete_Target(entry);
                return 0;
        }
        entry.Width = width;
        entry.Height = height;
        entry.ColourImage = &surface->image();
        entry.ColourOwner = colourOwner;
        // A completeness success is as useful as a failure: it names the attachments and dimensions
        // the draw will actually use, once per target rebuild.
        unsigned references = 0;
        if (acquiredOwned) {
                std::map<Gles_Depth_Key, DepthEntry>::const_iterator depthEntry = Depths.find(depthKey);
                if (depthEntry != Depths.end()) {
                        references = depthEntry->second.References;
                }
        }
        char line[768];
        snprintf(line, sizeof(line),
                "GlesResources: framebuffer %u complete %ux%u colour=%u depth=%u%s%s refs=%u "
                "depth-surface %p lifetime=%llu image %ux%u depth-storage %ux%u format=0x%x depth %s",
                entry.Framebuffer, width, height, colourTexture, needDepth ? newDepth : 0,
                needDepth ? (newStencil ? " with-stencil" : " depth-only") : " colour-only",
                acquiredOwned ? " shared-depth" : (needDepth ? " borrowed-depth" : ""), references,
                needDepth ? depthOwner.Identity : NULL,
                needDepth ? (unsigned long long)depthOwner.Lifetime : 0ULL,
                needDepth ? depthSurface->image().width() : 0,
                needDepth ? depthSurface->image().height() : 0, width, height, (unsigned)depthFormat,
                !needDepth ? "none" : (acquiredOwned ? (depthCreatedHere ? "created" : "reused")
                        : "borrowed"));
        fprintf(stderr, "%s\n", line);

        return entry.Framebuffer;
}

void GlesResources::Forget_Targets_With_Depth(GLuint depth)
{
        if (depth == 0) {
                return;
        }
        for (std::map<IDirect3DSurface9 *, TargetEntry>::iterator it = Targets.begin(); it != Targets.end(); ) {
                if (it->second.BorrowedDepth == depth) {
                        Delete_Target(it->second);
                        Targets.erase(it++);
                } else {
                        ++it;
                }
        }
}

bool GlesResources::Download(IDirect3DSurface9 *surface, std::string &refusal)
{
        if (surface == NULL) {
                refusal = "no surface to read back";
                return false;
        }
        PosixSurface9 *posix = static_cast<PosixSurface9 *>(surface);
        PosixImage &image = posix->image();
        std::map<IDirect3DSurface9 *, TargetEntry>::iterator it = Targets.find(surface);
        if (it == Targets.end() || it->second.Framebuffer == 0) {
                refusal = "the surface was never drawn into";
                return false;
        }
        if (!Read_Framebuffer_Into_Image(it->second.Framebuffer, image, image.width(), image.height(), refusal)) {
                return false;
        }
        Mark_Uploaded(image);
        return true;
}

bool GlesResources::Upload_Target(IDirect3DSurface9 *surface, unsigned x, unsigned y, unsigned width,
        unsigned height, std::string &refusal)
{
        if (surface == NULL || width == 0 || height == 0) {
                refusal = "a target upload with no surface or no pixels";
                return false;
        }
        PosixSurface9 *posix = static_cast<PosixSurface9 *>(surface);
        PosixImage &image = posix->image();
        if (image.bytes() == NULL || x > image.width() || y > image.height()
                || width > image.width() - x || height > image.height() - y) {
                refusal = "a target upload region outside the surface image";
                return false;
        }
        Gles_Texture_Storage storage;
        if (!Gles_Target_Storage_Of(image.format(), storage, refusal)) {
                return false;
        }
        if (!posixCanDecode(image.format())) {
                refusal = "a target format that cannot be decoded for an upload";
                return false;
        }
        size_t bytes = 0;
        if (!rgba_byte_count(width, height, bytes)) {
                refusal = "a target upload size that overflows";
                return false;
        }
        std::vector<unsigned char> rgba;
        try {
                rgba.resize(bytes);
        } catch (const std::exception &) {
                refusal = "no memory for the target upload";
                return false;
        }
        const unsigned blockBytes = image.layout().bytesPerBlock;
        for (unsigned row = 0; row < height; ++row) {
                const unsigned char *source = image.bytes()
                        + (size_t)(y + row) * image.rowPitch() + (size_t)x * blockBytes;
                unsigned char *destination = &rgba[(size_t)row * width * 4];
                for (unsigned column = 0; column < width; ++column) {
                        PosixColor colour;
                        if (!posixDecodeBlock(image.format(), source + (size_t)column * blockBytes,
                                &colour)) {
                                refusal = "a target pixel that cannot be decoded for an upload";
                                return false;
                        }
                        destination[column * 4 + 0] = (unsigned char)(colour.r * 255.0f + 0.5f);
                        destination[column * 4 + 1] = (unsigned char)(colour.g * 255.0f + 0.5f);
                        destination[column * 4 + 2] = (unsigned char)(colour.b * 255.0f + 0.5f);
                        destination[column * 4 + 3] = (unsigned char)(colour.a * 255.0f + 0.5f);
                }
        }
        const GLuint texture = Texture(image, Gles_Owner_Of(posix), refusal, true);
        if (texture == 0) {
                return false;
        }
        State.BindTexture2D(0, texture);
        State.PixelStore(GL_UNPACK_ALIGNMENT, 1);
        Drain_Gpu_Errors(Api, "target sub-image upload");
        Api.TexSubImage2D(GL_TEXTURE_2D, 0, (GLint)x, (GLint)y, (GLsizei)width, (GLsizei)height,
                GL_RGBA, GL_UNSIGNED_BYTE, &rgba[0]);
        if (Upload_Error(Api, "target sub-image upload", refusal)) {
                return false;
        }
        Mark_Uploaded(image);
        ++Uploads;
        return true;
}

bool GlesResources::Read_Framebuffer_Into_Image(GLuint framebuffer, PosixImage &image, unsigned width,
        unsigned height, std::string &refusal)
{
        if (width == 0 || height == 0 || width > image.width() || height > image.height()
                || image.bytes() == NULL) {
                refusal = "a readback destination has no pixels for the requested region";
                return false;
        }
        size_t readbackBytes = 0;
        if (!rgba_byte_count(width, height, readbackBytes)) {
                refusal = "a render-target readback size overflows";
                return false;
        }
        std::vector<unsigned char> rgba;
        try {
                rgba.resize(readbackBytes);
        } catch (const std::exception &) {
                refusal = "no memory for the render-target readback";
                return false;
        }
        State.BindFramebuffer(framebuffer);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        Drain_Gpu_Errors(Api, "render-target readback");
        Api.ReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, &rgba[0]);
        if (Api.GetError != NULL && Check_Upload_Errors()) {
                const GLenum error = Api.GetError();
                if (error != GL_NO_ERROR) {
                        char why[96];
                        snprintf(why, sizeof(why), "a render-target readback failed (GL error 0x%04x)", (unsigned)error);
                        refusal = why;
                        State.BindFramebuffer(0);
                        return false;
                }
        }
        State.BindFramebuffer(0);
        if (width == image.width() && height == image.height()) {
                return write_readback(image, rgba, refusal);
        }
        PosixImage region;
        if (!region.create(image.format(), width, height, 1)) {
                refusal = "no memory for the render-target readback";
                return false;
        }
        if (!write_readback(region, rgba, refusal)) {
                return false;
        }
        for (unsigned y = 0; y < height; ++y) {
                memcpy(image.bytes() + (size_t)y * image.rowPitch(), region.bytes() + (size_t)y * region.rowPitch(),
                        width * image.layout().bytesPerBlock);
        }
        image.markWritten();
        return true;
}

bool GlesResources::Read_Default_Framebuffer(unsigned width, unsigned height, std::vector<unsigned char> &pixels)
{
        if (width == 0 || height == 0) {
                return false;
        }
        size_t readbackBytes = 0;
        if (!rgba_byte_count(width, height, readbackBytes)) {
                return false;
        }
        std::vector<unsigned char> rgba;
        try {
                rgba.resize(readbackBytes);
                pixels.resize(readbackBytes);
        } catch (const std::exception &) {
                return false;
        }
        State.BindFramebuffer(0);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        Api.ReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, &rgba[0]);
        for (unsigned y = 0; y < height; ++y) {
                const unsigned char *source = &rgba[(size_t)(height - 1 - y) * width * 4];
                unsigned char *destination = &pixels[(size_t)y * width * 4];
                for (unsigned x = 0; x < width; ++x) {
                        destination[x * 4 + 0] = source[x * 4 + 2];
                        destination[x * 4 + 1] = source[x * 4 + 1];
                        destination[x * 4 + 2] = source[x * 4 + 0];
                        destination[x * 4 + 3] = source[x * 4 + 3];
                }
        }
        return true;
}

bool GlesResources::Read_Default_Into_Image(PosixImage &image, unsigned width, unsigned height, std::string &refusal)
{
        return Read_Framebuffer_Into_Image(0, image, width, height, refusal);
}

bool GlesResources::Read_Default_Scaled_Into_Image(PosixImage &image, unsigned sourceWidth,
        unsigned sourceHeight, std::string &refusal)
{
        if (sourceWidth == 0 || sourceHeight == 0 || image.width() == 0 || image.height() == 0
                || image.bytes() == NULL) {
                refusal = "a scaled readback has no pixels";
                return false;
        }
        size_t sourceBytes = 0;
        size_t scaledBytes = 0;
        if (!rgba_byte_count(sourceWidth, sourceHeight, sourceBytes)
                || !rgba_byte_count(image.width(), image.height(), scaledBytes)) {
                refusal = "a scaled readback size overflows";
                return false;
        }
        std::vector<unsigned char> source;
        std::vector<unsigned char> scaled;
        try {
                source.resize(sourceBytes);
                scaled.resize(scaledBytes);
        } catch (const std::exception &) {
                refusal = "no memory for the scaled readback";
                return false;
        }
        State.BindFramebuffer(0);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        Drain_Gpu_Errors(Api, "scaled readback");
        Api.ReadPixels(0, 0, (GLsizei)sourceWidth, (GLsizei)sourceHeight, GL_RGBA, GL_UNSIGNED_BYTE,
                &source[0]);
        if (Api.GetError != NULL && Check_Upload_Errors()) {
                const GLenum error = Api.GetError();
                if (error != GL_NO_ERROR) {
                        char why[96];
                        snprintf(why, sizeof(why), "a scaled readback failed (GL error 0x%04x)", (unsigned)error);
                        refusal = why;
                        State.BindFramebuffer(0);
                        return false;
                }
        }
        State.BindFramebuffer(0);
        // Nearest sample, in GL's bottom-up order: write_readback does the one Y flip.
        const size_t sourcePitch = (size_t)sourceWidth * 4;
        const size_t scaledPitch = (size_t)image.width() * 4;
        for (unsigned y = 0; y < image.height(); ++y) {
                const unsigned sourceY = (unsigned)((unsigned long long)y * sourceHeight / image.height());
                const unsigned char *row = &source[(size_t)sourceY * sourcePitch];
                unsigned char *destination = &scaled[(size_t)y * scaledPitch];
                for (unsigned x = 0; x < image.width(); ++x) {
                        const unsigned sourceX = (unsigned)((unsigned long long)x * sourceWidth / image.width());
                        memcpy(destination + (size_t)x * 4, row + (size_t)sourceX * 4, 4);
                }
        }
        return write_readback(image, scaled, refusal);
}

void GlesResources::Mark_Uploaded(PosixImage &image)
{
        // The entry is keyed by the chain's first level, which is the image a GPU-side write leaves
        // holding what the GPU has.  A level with no entry has no GL texture to mark, and the next
        // bind uploads it, which is the same answer.
        std::map<const PosixImage *, TextureEntry>::iterator it = Textures.find(&image);
        if (it == Textures.end()) {
                return;
        }
        TextureEntry &entry = it->second;
        if (entry.LevelVersions.size() < 1) {
                entry.LevelVersions.assign(1, ~0u);
        }
        entry.LevelVersions[0] = image.version();
}

void GlesResources::Delete_Framebuffer(GLuint &framebuffer)
{
        if (framebuffer == 0) {
                return;
        }
        const GLuint name = framebuffer;
        framebuffer = 0;                        // the record no longer names it, whether or not the call fails
        Api.DeleteFramebuffers(1, &name);
        State.ForgetFramebuffer(name);
}

void GlesResources::Delete_Renderbuffer(GLuint &renderbuffer)
{
        if (renderbuffer == 0) {
                return;
        }
        const GLuint name = renderbuffer;
        renderbuffer = 0;
        Api.DeleteRenderbuffers(1, &name);
}

void GlesResources::Drop_Image(const PosixImage *image)
{
        if (image == NULL) {
                return;
        }
        std::map<const PosixImage *, TextureEntry>::iterator it = Textures.find(image);
        if (it != Textures.end()) {
                // The name and the owner are read before the record is erased: an iterator into a map
                // that just lost the node it points at is not a way to learn either of them.
                GLuint name = it->second.Texture;
                const Gles_Owner owner = it->second.Owner;
                it->second.Texture = 0;
                Textures.erase(it);
                if (owner.Valid()) {
                        std::pair<std::multimap<const void *, const PosixImage *>::iterator,
                                std::multimap<const void *, const PosixImage *>::iterator> range =
                                Owners.equal_range(owner.Identity);
                        for (std::multimap<const void *, const PosixImage *>::iterator o = range.first;
                                o != range.second;) {
                                if (o->second == image) {
                                        o = Owners.erase(o);
                                } else {
                                        ++o;
                                }
                        }
                }
                if (name != 0) {
                        Api.DeleteTextures(1, &name);
                        State.ForgetTexture(name);
                }
        }
        // A blit target is keyed by the image and dies with its texture.
        std::map<const PosixImage *, GLuint>::iterator blit = BlitTargets.find(image);
        if (blit != BlitTargets.end()) {
                GLuint name = blit->second;
                BlitTargets.erase(blit);
                Delete_Framebuffer(name);
        }
        // A draw target whose colour attachment is this image cannot outlive it.
        std::map<IDirect3DSurface9 *, TargetEntry>::iterator target = Targets.begin();
        while (target != Targets.end()) {
                if (target->second.ColourImage == image) {
                        Delete_Target(target->second);
                        target = Targets.erase(target);
                } else {
                        ++target;
                }
        }
}

void GlesResources::Release_Everything()
{
        while (!Textures.empty()) {
                Drop_Image(Textures.begin()->first);
        }
        std::map<IDirect3DSurface9 *, TargetEntry>::iterator target = Targets.begin();
        while (target != Targets.end()) {
                Delete_Target(target->second);
                target = Targets.erase(target);
        }
        std::map<Gles_Depth_Key, DepthEntry>::iterator depth = Depths.begin();
        while (depth != Depths.end()) {
                Delete_Depth(depth->second);
                depth = Depths.erase(depth);
        }
        while (!BlitTargets.empty()) {
                GLuint name = BlitTargets.begin()->second;
                BlitTargets.erase(BlitTargets.begin());
                Delete_Framebuffer(name);
        }
        std::map<const PosixBufferStorage *, BufferEntry>::iterator buffer = Buffers.begin();
        while (buffer != Buffers.end()) {
                GLuint name = buffer->second.Buffer;
                buffer->second.Buffer = 0;
                buffer = Buffers.erase(buffer);
                if (name != 0) {
                        Api.DeleteBuffers(1, &name);
                        State.ForgetBuffer(name);
                }
        }
        Owners.clear();
}

void GlesResources::Collect_Dead()
{
        std::vector<Notice> dead;
        {
                std::lock_guard<std::mutex> guard(DeadLock);
                dead.swap(Dead);
        }
        for (size_t i = 0; i < dead.size(); ++i) {
                const Gles_Owner &owner = dead[i].Owner;
                if (!owner.Valid()) {
                        continue;
                }
                // Every image registered under this identity whose record names this exact lifetime: a
                // resource allocated at the same address afterwards has another lifetime and is left alone.
                std::vector<const PosixImage *> images;
                std::pair<std::multimap<const void *, const PosixImage *>::iterator,
                        std::multimap<const void *, const PosixImage *>::iterator> range =
                        Owners.equal_range(owner.Identity);
                for (std::multimap<const void *, const PosixImage *>::iterator o = range.first; o != range.second;
                        ++o) {
                        std::map<const PosixImage *, TextureEntry>::const_iterator entry = Textures.find(o->second);
                        if (entry != Textures.end() && entry->second.Owner == owner) {
                                images.push_back(o->second);
                        }
                }
                for (size_t j = 0; j < images.size(); ++j) {
                        Drop_Image(images[j]);
                }
                // Draw targets whose colour or depth attachment came from this resource: the surface
                // pointer they were keyed by is dead and cannot be looked up.
                std::map<IDirect3DSurface9 *, TargetEntry>::iterator target = Targets.begin();
                while (target != Targets.end()) {
                        if (target->second.ColourOwner == owner || target->second.DepthOwner == owner) {
                                Delete_Target(target->second);
                                target = Targets.erase(target);
                        } else {
                                ++target;
                        }
                }
                // The surface itself is gone.  Targets that attached its depth were removed above;
                // a back-buffer target can still hold the last reference, so mark the resource dead
                // and let that release delete it.  Never leave a live record that a later target can
                // attach to after its D3D9 owner died.
                for (std::map<Gles_Depth_Key, DepthEntry>::iterator depth = Depths.begin();
                        depth != Depths.end(); ) {
                        if (depth->second.Owner == owner) {
                                depth->second.OwnerAlive = false;
                                if (depth->second.References == 0) {
                                        Delete_Depth(depth->second);
                                        depth = Depths.erase(depth);
                                        continue;
                                }
                        }
                        ++depth;
                }
                std::map<const PosixBufferStorage *, BufferEntry>::iterator buffer = Buffers.begin();
                while (buffer != Buffers.end()) {
                        if (buffer->second.Owner == owner) {
                                GLuint name = buffer->second.Buffer;
                                buffer->second.Buffer = 0;
                                if (name != 0) {
                                        Api.DeleteBuffers(1, &name);
                                        State.ForgetBuffer(name);
                                }
                                buffer = Buffers.erase(buffer);
                        } else {
                                ++buffer;
                        }
                }
        }
        unsigned dropped = 0;
        {
                std::lock_guard<std::mutex> guard(DeadLock);
                dropped = Dropped;
                Dropped = 0;
        }
        if (dropped != 0) {
                fprintf(stderr, "GlesResources: %u resource notifications were dropped; their GL names stay until"
                        " the context is released\n", dropped);
        }
}

void GlesResources::Release_All()
{
        Release_Everything();
        std::lock_guard<std::mutex> guard(DeadLock);
        // A new context has no objects: the notifications describe names from the old one and must not be
        // drained against the new context's records.
        Dead.clear();
        Dropped = 0;
}
