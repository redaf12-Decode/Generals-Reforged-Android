// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GL objects behind the D3D9 resources.  See GlesResources.h.

#include "GlesResources.h"

#include "PosixImage.h"
#include "PosixResources9.h"

#include <stdio.h>
#include <string.h>

namespace {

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
        UploadedBufferBytes(0)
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
        std::map<const PosixImage *, TextureEntry>::iterator found = Textures.find(&first);
        if (found != Textures.end() && found->second.Texture != 0
                && (found->second.Owner != owner || found->second.Target != target)) {
                Drop_Image(&first);
                found = Textures.end();
        }
        const bool fresh = found == Textures.end() || found->second.Texture == 0;
        TextureEntry &entry = Textures[&first];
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
        if (plan.Generate && Api.GenerateMipmap != NULL) {
                Api.GenerateMipmap(GL_TEXTURE_2D);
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
                const unsigned rowPitch = image.rowPitch() != 0 ? image.rowPitch() : (unsigned)width * 2;
                const unsigned char *source = image.bytes();
                std::vector<unsigned short> words((size_t)width * height);
                for (GLsizei y = 0; y < height; ++y) {
                        const unsigned char *row = source + (size_t)y * rowPitch;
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
        if (storage.Compressed) {
                Api.CompressedTexImage2D(GL_TEXTURE_2D, (GLint)level, storage.Internal, width, height, 0,
                        (GLsizei)image.size(), image.bytes());
                return !take_error("compressed texture");
        }
        if (!storage.Decode) {
                Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, (GLint)storage.Internal, width, height, 0,
                        storage.External, storage.Type, image.bytes());
                return !take_error("texture");
        }
        // A compressed format on a driver without S3TC: the blocks are decoded to the RGBA8 they name,
        // which is the image D3D9's sampler would have produced.
        std::vector<unsigned char> rgba;
        if (!Gles_Texture_Decode_DXT(image.format(), image.bytes(), image.width(), image.height(), rgba)) {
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

GLuint GlesResources::Buffer(PosixBufferStorage &storage, GLenum target, const Gles_Owner &owner)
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
                Api.BufferData(target, (GLsizeiptr)length, length != 0 ? storage.bytes() : NULL, GL_DYNAMIC_DRAW);
                UploadedBufferBytes += length;
        } else if (entry.Referenced) {
                // A draw may still be reading the old store: a new one takes the old one's place and
                // only the bytes that changed are sent.
                Api.BufferData(target, (GLsizeiptr)length, NULL, GL_DYNAMIC_DRAW);
                Api.BufferSubData(target, (GLintptr)begin, (GLsizeiptr)(end - begin), storage.bytes() + begin);
                UploadedBufferBytes += end - begin;
        } else {
                Api.BufferSubData(target, (GLintptr)begin, (GLsizeiptr)(end - begin), storage.bytes() + begin);
                UploadedBufferBytes += end - begin;
        }
        entry.Version = storage.version();
        entry.Length = length;
        entry.Referenced = false;
        storage.clear_dirty();
        return entry.Buffer;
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
        std::string &refusal)
{
        if (colour == NULL) {
                return 0;
        }
        PosixSurface9 *surface = static_cast<PosixSurface9 *>(colour);
        PosixSurface9 *depthSurface = depth != NULL ? static_cast<PosixSurface9 *>(depth) : NULL;
        // Who owns a surface's GL objects: the texture it is a level of, or the surface itself when it
        // stands alone - the pair its destruction notification will carry.
        const Gles_Owner colourOwner = Gles_Owner_Of(surface);
        const Gles_Owner depthOwner = Gles_Owner_Of(depthSurface);
        TargetEntry &entry = Targets[colour];
        const bool needDepth = depth != NULL;
        // A target that previously had depth and now has none must rebuild too; otherwise the old
        // depth attachment stays and a "depth-less" target silently keeps testing against it.
        const bool depthChanged = entry.DepthSurface != (needDepth ? depth : NULL);
        if (entry.Framebuffer != 0 && entry.Width == width && entry.Height == height && !depthChanged) {
                return entry.Framebuffer;
        }
        // A size or depth change re-makes the framebuffer.  Each name is captured before its record goes,
        // so nothing is read through an iterator that was just erased.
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
        if (needDepth) {
                Api.GenRenderbuffers(1, &entry.DepthRenderbuffer);
                Api.BindRenderbuffer(GL_RENDERBUFFER, entry.DepthRenderbuffer);
                const bool stencil = depthSurface->image().format() == D3DFMT_D24S8
                        || depthSurface->image().format() == D3DFMT_D24X8;
                Api.RenderbufferStorage(GL_RENDERBUFFER, stencil ? GL_DEPTH24_STENCIL8 : GL_DEPTH_COMPONENT24,
                        (GLsizei)width, (GLsizei)height);
                Api.FramebufferRenderbuffer(GL_FRAMEBUFFER, stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT,
                        GL_RENDERBUFFER, entry.DepthRenderbuffer);
        }
        const GLenum status = Api.CheckFramebufferStatus(GL_FRAMEBUFFER);
        State.BindFramebuffer(0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
                char why[64];
                snprintf(why, sizeof(why), "the framebuffer is incomplete (0x%x)", status);
                refusal = why;
                Delete_Framebuffer(entry.Framebuffer);
                Delete_Renderbuffer(entry.DepthRenderbuffer);
                return 0;
        }
        entry.Width = width;
        entry.Height = height;
        entry.DepthSurface = needDepth ? depth : NULL;
        entry.ColourImage = &surface->image();
        entry.ColourOwner = colourOwner;
        entry.DepthOwner = needDepth ? depthOwner : Gles_Owner();
        return entry.Framebuffer;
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
        Gles_Texture_Storage storage;
        if (!Gles_Texture_Storage_Of(image.format(), S3TC, storage, refusal) || storage.Compressed
                || storage.Decode) {
                if (refusal.empty()) refusal = "a compressed surface cannot be read back";
                return false;
        }
        State.BindFramebuffer(it->second.Framebuffer);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        // The bytes read back are the bytes that were uploaded - a channel swizzle is a sampler state,
        // not a change of storage - so a surface's CPU image keeps D3D9's own layout.
        Api.ReadPixels(0, 0, (GLsizei)image.width(), (GLsizei)image.height(), storage.External, storage.Type,
                image.bytes());
        State.BindFramebuffer(0);
        // Both copies now hold the same pixels, so the texture needs no upload of what it already is.
        image.markWritten();
        Mark_Uploaded(image);
        return true;
}

bool GlesResources::Read_Default_Framebuffer(unsigned width, unsigned height, std::vector<unsigned char> &pixels)
{
        if (width == 0 || height == 0) {
                return false;
        }
        pixels.resize((size_t)width * height * 4);
        State.BindFramebuffer(0);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        Api.ReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_BGRA, GL_UNSIGNED_BYTE, &pixels[0]);
        return true;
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
