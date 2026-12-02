// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GL objects behind the D3D9 resources.  See GlesResources.h.

#include "GlesResources.h"

#include "PosixImage.h"
#include "PosixPixelCodec.h"
#include "PosixResources9.h"

#include <stdio.h>
#include <string.h>

namespace {

/// Writes the RGBA8 pixels GL returned into a D3D9 image: GL rows are bottom-up, D3D9 rows are
/// top-down, and the format's own encoder restores its channel order and bit packing.
bool write_readback(PosixImage &image, const std::vector<unsigned char> &rgba, std::string &refusal)
{
        if (image.width() == 0 || image.height() == 0 || image.bytes() == NULL
                || rgba.size() < (size_t)image.width() * image.height() * 4) {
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

/// The driver's answer about S3TC.  Both the entry point and the extension have to be there: a driver
/// that exports glCompressedTexImage2D but not the format extension rejects the upload.
bool compressed_textures(const GlesApi &api)
{
        if (api.CompressedTexImage2D == NULL) {
                return false;
        }
        const GLubyte *extensions = api.GetString != NULL ? api.GetString(GL_EXTENSIONS) : NULL;
        const char *list = extensions != NULL ? (const char *)extensions : "";
        return Gles_Extensions_Contain(list, "GL_EXT_texture_compression_s3tc");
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

GlesResources::GlesResources(GlesApi &api, GlesState &state) :
        Api(api),
        State(state),
        Dropped(0),
        S3TC(compressed_textures(api)),
        Uploads(0),
        UploadedBytes(0),
        UploadedBufferBytes(0),
        BufferFailures(0),
        UploadFailures(0),
        FramebufferCheckCount(0),
        FramebufferFailureCount(0)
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
        Gles_Texture_Storage storage;
        if (!Gles_Texture_Storage_Of(first.format(), S3TC, storage, refusal)) {
                return 0;
        }
        if (target) {
                // A shader writes logical RGBA into a framebuffer texture.  The swizzle belongs to an
                // uploaded D3D9 image, whose stored bytes are BGRA; applying it here would exchange
                // red and blue every time the result is sampled.
                storage.Swizzle = false;
        }
        const unsigned levels = texture != NULL ? texture->levelCount() : 1;
        const bool autogen = texture != NULL && (texture->usage() & D3DUSAGE_AUTOGENMIPMAP) != 0;
        const Gles_Mip_Plan plan = Gles_Mip_Plan_Of(levels, first.width(), first.height(), autogen);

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
        if (!fresh && entry.Target && !target) {
                // A render-target texture keeps the GL object the framebuffer wrote, and its CPU image
                // is not the source of truth.  Returning it here is what lets the engine sample a
                // render-to-texture result; uploading the CPU image would replace the result with stale
                // bytes and would also apply the upload swizzle to shader RGBA.
                return entry.Texture;
        }
        if (!fresh && (entry.Levels != plan.Uploaded || entry.MaxLevel != plan.MaxLevel)) {
                // The chain changed shape: the per-level snapshots no longer describe what is there.
                entry.LevelVersions.assign(plan.Uploaded, ~0u);
                entry.Levels = plan.Uploaded;
                entry.MaxLevel = plan.MaxLevel;
                State.BindTexture2D(0, entry.Texture);
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)plan.MaxLevel);
        }
        if (fresh) {
                if (entry.Texture == 0) {
                        Api.GenTextures(1, &entry.Texture);
                }
                entry.Owner = owner;
                entry.Levels = plan.Uploaded;
                entry.MaxLevel = plan.MaxLevel;
                entry.Target = target;
                entry.LevelVersions.assign(plan.Uploaded, ~0u);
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
        unsigned bytes = 0;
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
                        ++UploadFailures;
                        Drop_Image(&first);
                        return 0;
                }
                bytes += (unsigned)image.size();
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
                Api.GenerateMipmap(GL_TEXTURE_2D);
                if (Api.GetError != NULL) {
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
        UploadedBytes += bytes;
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
        const GLsizei width = (GLsizei)image.width();
        const GLsizei height = (GLsizei)image.height();
        if (width <= 0 || height <= 0 || image.bytes() == NULL) {
                refusal = "a texture level with no pixels";
                return false;
        }
        // PosixImage rows are tightly packed by block.  A padded row would need a repack or
        // GL_UNPACK_ROW_LENGTH; refusing it is safer than uploading the wrong stride.
        const unsigned blocksAcross = (image.width() + image.layout().blockWidth - 1) / image.layout().blockWidth;
        const unsigned rowPitch = blocksAcross * image.layout().bytesPerBlock;
        if (image.rowPitch() != rowPitch) {
                char why[128];
                snprintf(why, sizeof(why), "a texture level has a %u-byte row pitch, not the packed %u",
                        image.rowPitch(), rowPitch);
                refusal = why;
                return false;
        }
        const auto take_error = [&](const char *what) -> bool {
                if (Api.GetError == NULL) {
                        return false;
                }
                const GLenum error = Api.GetError();
                if (error == GL_NO_ERROR) {
                        return false;
                }
                char text[128];
                snprintf(text, sizeof(text), "a %s upload failed at level %u (GL error 0x%04x)",
                        what, level, (unsigned)error);
                refusal = text;
                for (unsigned drain = 0; drain < 16 && Api.GetError() != GL_NO_ERROR; ++drain) {
                }
                return true;
        };
        if (storage.Repack) {
                const unsigned sourcePitch = image.rowPitch();
                const unsigned char *source = image.bytes();
                std::vector<unsigned short> words((size_t)width * height);
                for (GLsizei y = 0; y < height; ++y) {
                        const unsigned char *row = source + (size_t)y * sourcePitch;
                        for (GLsizei x = 0; x < width; ++x) {
                                unsigned short word;
                                memcpy(&word, row + (size_t)x * 2, sizeof(word));
                                words[(size_t)y * width + x] = Gles_Texture_Repack_A1R5G5B5(word);
                        }
                }
                Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, (GLint)storage.Internal, width, height, 0,
                        storage.External, storage.Type, &words[0]);
                return !take_error("repacked texture");
        }
        if (storage.Compressed && S3TC) {
                Api.CompressedTexImage2D(GL_TEXTURE_2D, (GLint)level, storage.Internal, width, height, 0,
                        (GLsizei)image.size(), image.bytes());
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
                Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, (GLint)storage.Internal, width, height, 0,
                        storage.External, storage.Type, image.bytes());
                return !take_error("texture");
        }
        // A compressed format on a driver without S3TC, or one whose compressed upload the driver just
        // refused: the blocks are decoded to the RGBA8 they name, which is the image D3D9's sampler
        // would have produced.
        std::vector<unsigned char> rgba;
        if (!Gles_Texture_Decode_DXT(image.format(), image.bytes(), image.width(), image.height(), rgba,
                        image.size())) {
                refusal = "a compressed texture whose blocks could not be decoded";
                return false;
        }
        Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                &rgba[0]);
        return !take_error("decoded texture");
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
        if (entry.Buffer == 0) {
                Api.GenBuffers(1, &entry.Buffer);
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
        State.BindBuffer(target, entry.Buffer);
        const unsigned begin = storage.dirtyBegin();
        const unsigned end = storage.dirtyEnd();
        const bool whole = resized || storage.discarded() || begin >= end;
        if (whole) {
                // A new store, or one the writer did not keep: the whole buffer in one call.
                Api.BufferData(target, (GLsizeiptr)length, length != 0 ? storage.bytes() : NULL, entry.Usage);
                UploadedBufferBytes += length;
        } else if (entry.Referenced) {
                // A draw may still be reading the old store, so a new one avoids a GPU/CPU sync.
                // It cannot be filled only in the dirty range: that would leave every untouched
                // byte of the new store undefined, which is missing geometry.  The CPU shadow has
                // the complete image, so re-specify it whole.
                Api.BufferData(target, (GLsizeiptr)length, storage.bytes(), entry.Usage);
                UploadedBufferBytes += length;
        } else {
                Api.BufferSubData(target, (GLintptr)begin, (GLsizeiptr)(end - begin), storage.bytes() + begin);
                UploadedBufferBytes += end - begin;
        }
        if (Api.GetError != NULL && Api.GetError() != GL_NO_ERROR) {
                // A failed store is not a usable buffer.  Drop the name so a later draw cannot sample
                // whatever the driver left behind under it; the next bind rebuilds it.
                const GLuint failed = entry.Buffer;
                Buffers.erase(&storage);
                if (failed != 0) {
                        Api.DeleteBuffers(1, &failed);
                        State.ForgetBuffer(failed);
                }
                ++BufferFailures;
                return 0;
        }
        entry.Version = storage.version();
        entry.Length = length;
        entry.Referenced = false;
        storage.clear_dirty();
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
        PosixSurface9 *surface = static_cast<PosixSurface9 *>(colour);
        PosixSurface9 *depthSurface = depth != NULL ? static_cast<PosixSurface9 *>(depth) : NULL;
        // Who owns a surface's GL objects: the texture it is a level of, or the surface itself when it
        // stands alone - the pair its destruction notification will carry.
        const Gles_Owner colourOwner = Gles_Owner_Of(surface);
        const Gles_Owner depthOwner = Gles_Owner_Of(depthSurface);
        if (surface->image().width() != width || surface->image().height() != height) {
                // A colour attachment at a different size than the framebuffer is incomplete on
                // every conformant driver; refuse it here instead of drawing into a half-made target.
                refusal = "a render-target image whose size differs from the target";
                return 0;
        }
        const bool needDepth = depth != NULL;
        TargetEntry &entry = Targets[colour];
        // A target that previously had depth and now has none must rebuild too; otherwise the old
        // depth attachment stays and a "depth-less" target silently keeps testing against it.
        // The owner and the image address matter as much as the pointer: an allocator can hand the
        // same address to a new surface after the old one died, and the cached FBO still names the
        // old texture or depth renderbuffer.
        const bool colourChanged = entry.ColourImage != &surface->image() || entry.ColourOwner != colourOwner;
        const bool depthChanged = entry.DepthSurface != (needDepth ? depth : NULL)
                || entry.DepthOwner != (needDepth ? depthOwner : Gles_Owner())
                || entry.BorrowedDepth != (needDepth ? borrowDepth : 0);
        if (entry.Framebuffer != 0 && entry.Width == width && entry.Height == height
                && !colourChanged && !depthChanged) {
                return entry.Framebuffer;
        }
        if (entry.Framebuffer != 0) {
                fprintf(stderr, "GlesResources: rebuilding %ux%u target (colourChanged=%d depthChanged=%d)\n",
                        width, height, colourChanged ? 1 : 0, depthChanged ? 1 : 0);
        }
        // A size, attachment or depth change re-makes the framebuffer.  Each name is captured before
        // its record goes, so nothing is read through an iterator that was just erased.
        Delete_Framebuffer(entry.Framebuffer);
        Delete_Renderbuffer(entry.DepthRenderbuffer);

        const GLuint colourTexture = Texture(surface->image(), colourOwner, refusal, true);
        if (colourTexture == 0) {
                if (refusal.empty()) refusal = "a render-target format GLES cannot store";
                return 0;
        }

        Api.GenFramebuffers(1, &entry.Framebuffer);
        State.BindFramebuffer(entry.Framebuffer);
        Api.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colourTexture, 0);
        bool stencil = false;
        if (needDepth) {
                const D3DFORMAT depthFormat = depthSurface->image().format();
                // D24X8 has no stencil.  Attaching a packed depth/stencil buffer for it would let
                // stale stencil state affect a target that D3D9 says has none.  D24X4S4 and D15S1
                // do have stencil.
                stencil = depthFormat == D3DFMT_D24S8 || depthFormat == D3DFMT_D24X4S4
                        || depthFormat == D3DFMT_D15S1;
                if (borrowDepth != 0
                        && (depthSurface->image().width() != width
                                || depthSurface->image().height() != height)) {
                        // A borrowed depth surface must match the target's dimensions; a
                        // mismatched one makes the framebuffer incomplete.  Fall back to a
                        // private depth buffer at the target's size instead.
                        borrowDepth = 0;
                        borrowStencil = false;
                }
                if (borrowDepth != 0) {
                        // The engine passed the back-buffer depth surface.  D3D9 uses that exact
                        // storage; attach the renderbuffer the back buffer already owns instead of
                        // giving the target a private, differently-initialised one.
                        entry.BorrowedDepth = borrowDepth;
                        Api.FramebufferRenderbuffer(GL_FRAMEBUFFER, borrowStencil ? GL_DEPTH_STENCIL_ATTACHMENT
                                : GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, borrowDepth);
                } else {
                        Api.GenRenderbuffers(1, &entry.DepthRenderbuffer);
                        Api.BindRenderbuffer(GL_RENDERBUFFER, entry.DepthRenderbuffer);
                        const GLenum depthInternal = stencil ? GL_DEPTH24_STENCIL8
                                : (depthFormat == D3DFMT_D16 || depthFormat == D3DFMT_D16_LOCKABLE
                                        ? GL_DEPTH_COMPONENT16 : GL_DEPTH_COMPONENT24);
                        Api.RenderbufferStorage(GL_RENDERBUFFER, depthInternal, (GLsizei)width, (GLsizei)height);
                        Api.FramebufferRenderbuffer(GL_FRAMEBUFFER, stencil ? GL_DEPTH_STENCIL_ATTACHMENT
                                : GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, entry.DepthRenderbuffer);
                        if (depthCreated != NULL) {
                                *depthCreated = true;
                        }
                }
                if ((depthSurface->image().width() != width || depthSurface->image().height() != height)
                        && borrowDepth == 0) {
                        fprintf(stderr, "GlesResources: target %ux%u uses a %ux%u depth surface; a private %ux%u depth buffer replaces it\n",
                                width, height, depthSurface->image().width(), depthSurface->image().height(), width, height);
                }
        } else {
                entry.BorrowedDepth = 0;
        }
        const GLenum status = Api.CheckFramebufferStatus(GL_FRAMEBUFFER);
        ++FramebufferCheckCount;
        State.BindFramebuffer(0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
                ++FramebufferFailureCount;
                char why[96];
                snprintf(why, sizeof(why), "the framebuffer is incomplete (0x%x) at %ux%u", status, width, height);
                refusal = why;
                Delete_Framebuffer(entry.Framebuffer);
                Delete_Renderbuffer(entry.DepthRenderbuffer);
                return 0;
        }
        entry.Width = width;
        entry.Height = height;
        entry.DepthSurface = needDepth ? depth : NULL;
        entry.BorrowedDepth = needDepth ? borrowDepth : 0;
        entry.ColourImage = &surface->image();
        entry.ColourOwner = colourOwner;
        entry.DepthOwner = needDepth ? depthOwner : Gles_Owner();
        // A completeness success is as useful as a failure: it names the attachments and dimensions
        // the draw will actually use, once per target rebuild.
        fprintf(stderr, "GlesResources: framebuffer %u complete %ux%u colour=%u depth=%u%s%s\n",
                entry.Framebuffer, width, height, colourTexture,
                needDepth ? (borrowDepth != 0 ? borrowDepth : entry.DepthRenderbuffer) : 0,
                needDepth ? (stencil ? " with-stencil" : " depth-only") : " colour-only",
                depthCreated != NULL && *depthCreated ? " private-depth" : "");
        return entry.Framebuffer;
}

void GlesResources::Forget_Targets_With_Depth(GLuint depth)
{
        if (depth == 0) {
                return;
        }
        for (std::map<IDirect3DSurface9 *, TargetEntry>::iterator it = Targets.begin(); it != Targets.end(); ) {
                if (it->second.BorrowedDepth == depth) {
                        Delete_Framebuffer(it->second.Framebuffer);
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

bool GlesResources::Read_Framebuffer_Into_Image(GLuint framebuffer, PosixImage &image, unsigned width,
        unsigned height, std::string &refusal)
{
        if (width == 0 || height == 0 || width > image.width() || height > image.height()
                || image.bytes() == NULL) {
                refusal = "a readback destination has no pixels for the requested region";
                return false;
        }
        std::vector<unsigned char> rgba((size_t)width * height * 4);
        State.BindFramebuffer(framebuffer);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        Api.ReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, &rgba[0]);
        if (Api.GetError != NULL) {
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
        std::vector<unsigned char> rgba((size_t)width * height * 4);
        State.BindFramebuffer(0);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        Api.ReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, &rgba[0]);
        pixels.resize((size_t)width * height * 4);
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
                        Delete_Framebuffer(target->second.Framebuffer);
                        Delete_Renderbuffer(target->second.DepthRenderbuffer);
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
                Delete_Framebuffer(target->second.Framebuffer);
                Delete_Renderbuffer(target->second.DepthRenderbuffer);
                target = Targets.erase(target);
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
                                Delete_Framebuffer(target->second.Framebuffer);
                                Delete_Renderbuffer(target->second.DepthRenderbuffer);
                                target = Targets.erase(target);
                        } else {
                                ++target;
                        }
                }
                std::map<const PosixBufferStorage *, BufferEntry>::iterator buffer = Buffers.begin();
                while (buffer != Buffers.end()) {
                        if (buffer->second.Owner == owner) {
                                GLuint name = buffer->second.Buffer;
                                buffer->second.Buffer = 0;
                                buffer = Buffers.erase(buffer);
                                if (name != 0) {
                                        Api.DeleteBuffers(1, &name);
                                        State.ForgetBuffer(name);
                                }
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
