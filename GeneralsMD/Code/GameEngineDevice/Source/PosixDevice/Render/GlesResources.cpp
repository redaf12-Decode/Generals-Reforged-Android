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

GlesResources *GlesResources::Live = NULL;

GlesResources::GlesResources(GlesApi &api, GlesState &state) :
        Api(api),
        State(state),
        S3TC(compressed_textures(api)),
        Uploads(0),
        UploadedBytes(0),
        UploadedBufferBytes(0)
{
        // Only one library lives at a time, as with SdlResourceMirrors; a backend that installed its
        // own hook keeps it, and this one then relies on Collect_Dead alone.
        Live = this;
        if (posixResourceDestroyed == NULL) {
                posixResourceDestroyed = &GlesResources::Owner_Destroyed;
        }
}

GlesResources::~GlesResources()
{
        Release_All();
        if (posixResourceDestroyed == &GlesResources::Owner_Destroyed) {
                posixResourceDestroyed = NULL;
        }
        Live = NULL;
}

void GlesResources::Owner_Destroyed(const void *resource)
{
        // No GL here: this runs on whichever thread dropped the resource.
        GlesResources *live = Live;
        if (live == NULL) {
                return;
        }
        std::lock_guard<std::mutex> guard(live->DeadLock);
        live->Dead.push_back(resource);
}

void GlesResources::Release_All()
{
        for (std::map<const PosixImage *, TextureEntry>::iterator it = Textures.begin(); it != Textures.end(); ++it) {
                if (it->second.Texture != 0) {
                        Api.DeleteTextures(1, &it->second.Texture);
                        State.ForgetTexture(it->second.Texture);
                }
        }
        Textures.clear();
        Owners.clear();
        {
                std::lock_guard<std::mutex> guard(DeadLock);
                Dead.clear();
        }
        for (std::map<const PosixBufferStorage *, BufferEntry>::iterator it = Buffers.begin(); it != Buffers.end(); ++it) {
                if (it->second.Buffer != 0) {
                        Api.DeleteBuffers(1, &it->second.Buffer);
                        State.ForgetBuffer(it->second.Buffer);
                }
        }
        Buffers.clear();
        for (std::map<IDirect3DSurface9 *, TargetEntry>::iterator it = Targets.begin(); it != Targets.end(); ++it) {
                if (it->second.Framebuffer != 0) {
                        Api.DeleteFramebuffers(1, &it->second.Framebuffer);
                        State.ForgetFramebuffer(it->second.Framebuffer);
                }
                if (it->second.DepthRenderbuffer != 0) Api.DeleteRenderbuffers(1, &it->second.DepthRenderbuffer);
        }
        Targets.clear();
        for (std::map<const PosixImage *, GLuint>::iterator it = BlitTargets.begin(); it != BlitTargets.end(); ++it) {
                if (it->second != 0) {
                        Api.DeleteFramebuffers(1, &it->second);
                        State.ForgetFramebuffer(it->second);
                }
        }
        BlitTargets.clear();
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

void GlesResources::Upload_Level(PosixImage &image, unsigned level, const Gles_Texture_Storage &storage)
{
        const GLsizei width = (GLsizei)image.width();
        const GLsizei height = (GLsizei)image.height();
        if (storage.Compressed) {
                Api.CompressedTexImage2D(GL_TEXTURE_2D, (GLint)level, storage.Internal, width, height, 0,
                        (GLsizei)image.size(), image.bytes());
                return;
        }
        if (!storage.Decode) {
                Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, (GLint)storage.Internal, width, height, 0,
                        storage.External, storage.Type, image.bytes());
                return;
        }
        // A compressed format on a driver without S3TC: the blocks are decoded to the RGBA8 they name,
        // which is the image D3D9's sampler would have produced.
        std::vector<unsigned char> rgba;
        if (!Gles_Texture_Decode_DXT(image.format(), image.bytes(), image.width(), image.height(), rgba)) {
                return;
        }
        Api.TexImage2D(GL_TEXTURE_2D, (GLint)level, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                &rgba[0]);
}

GLuint GlesResources::Chain(PosixTexture9 *texture, PosixImage &first, std::string &refusal)
{
        Gles_Texture_Storage storage;
        if (!Gles_Texture_Storage_Of(first.format(), S3TC, storage, refusal)) {
                return 0;
        }
        const unsigned levels = texture != NULL ? texture->levelCount() : 1;
        const bool autogen = texture != NULL && (texture->usage() & D3DUSAGE_AUTOGENMIPMAP) != 0;
        const Gles_Mip_Plan plan = Gles_Mip_Plan_Of(levels, first.width(), first.height(), autogen);

        TextureEntry &entry = Textures[&first];
        const bool fresh = entry.Texture == 0;
        // A texture that was destroyed and another made at the same address is a different chain: the
        // per-level snapshots of the old one describe a different set of images.
        const bool replaced = !fresh && entry.Owner != (const void *)texture;
        const bool reshaped = !fresh && (entry.Levels != plan.Uploaded || entry.MaxLevel != plan.MaxLevel);
        if (fresh || replaced || reshaped) {
                if (fresh) {
                        Api.GenTextures(1, &entry.Texture);
                        // The entry is a new one: no snapshot may match what the texture holds now.
                        entry.LevelVersions.clear();
                }
                entry.Levels = plan.Uploaded;
                entry.MaxLevel = plan.MaxLevel;
                entry.Owner = texture;
                if (texture != NULL) {
                        Owners[texture] = &first;
                }
                State.BindTexture2D(0, entry.Texture);
                State.TextureParameters(0, entry.Texture, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
                // The swizzle and the chain's end are object state, set when the object is made: a
                // format cannot change under a texture, so neither can its swizzle.
                Apply_Swizzle(entry.Texture, storage);
                // The end of the chain is what makes a mipmapped min filter complete, and a chain that
                // stops at level 0 says so here rather than sampling black through an incomplete one.
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)plan.MaxLevel);
                entry.LevelVersions.assign(plan.Uploaded, ~0u);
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
                Upload_Level(image, level, storage);
                bytes += (unsigned)image.size();
                entry.LevelVersions[level] = image.version();
        }
        if (plan.Generate && Api.GenerateMipmap != NULL) {
                Api.GenerateMipmap(GL_TEXTURE_2D);
        }
        ++Uploads;
        UploadedBytes += bytes;
        return entry.Texture;
}

GLuint GlesResources::Texture(PosixImage &image, std::string &refusal)
{
        return Chain(NULL, image, refusal);
}

GLuint GlesResources::Texture(PosixTexture9 &texture, std::string &refusal)
{
        if (texture.levelCount() == 0) {
                refusal = "a texture with no levels";
                return 0;
        }
        return Chain(&texture, texture.level(0), refusal);
}

GLuint GlesResources::Buffer(PosixBufferStorage &storage, GLenum target)
{
        BufferEntry &entry = Buffers[&storage];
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

GLuint GlesResources::Blit_Target(PosixImage &image, std::string &refusal)
{
        GLuint &framebuffer = BlitTargets[&image];
        if (framebuffer != 0) {
                return framebuffer;
        }
        const GLuint texture = Texture(image, refusal);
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
        TargetEntry &entry = Targets[colour];
        const bool needDepth = depth != NULL;
        const bool depthChanged = needDepth && entry.DepthSurface != depth;
        if (entry.Framebuffer != 0 && entry.Width == width && entry.Height == height && !depthChanged) {
                return entry.Framebuffer;
        }
        // A size or depth change re-makes the framebuffer.  The colour attachment is the image's own
        // GL texture, so a render target that is later sampled reads exactly what was drawn.
        if (entry.Framebuffer != 0) {
                Api.DeleteFramebuffers(1, &entry.Framebuffer);
                State.ForgetFramebuffer(entry.Framebuffer);
                entry.Framebuffer = 0;
        }
        if (entry.DepthRenderbuffer != 0) {
                Api.DeleteRenderbuffers(1, &entry.DepthRenderbuffer);
                entry.DepthRenderbuffer = 0;
        }

        PosixSurface9 *surface = static_cast<PosixSurface9 *>(colour);
        const GLuint colourTexture = Texture(surface->image(), refusal);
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
                PosixSurface9 *depthSurface = static_cast<PosixSurface9 *>(depth);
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
                Api.DeleteFramebuffers(1, &entry.Framebuffer);
                State.ForgetFramebuffer(entry.Framebuffer);
                if (entry.DepthRenderbuffer != 0) Api.DeleteRenderbuffers(1, &entry.DepthRenderbuffer);
                entry.Framebuffer = entry.DepthRenderbuffer = 0;
                return 0;
        }
        entry.Width = width;
        entry.Height = height;
        entry.DepthSurface = needDepth ? depth : NULL;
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

void GlesResources::Collect_Dead()
{
        std::vector<const void *> dead;
        {
                std::lock_guard<std::mutex> guard(DeadLock);
                dead.swap(Dead);
        }
        for (size_t i = 0; i < dead.size(); ++i) {
                std::map<const void *, const PosixImage *>::iterator owner = Owners.find(dead[i]);
                if (owner == Owners.end()) {
                        continue;
                }
                std::map<const PosixImage *, TextureEntry>::iterator it = Textures.find(owner->second);
                if (it != Textures.end()) {
                        if (it->second.Texture != 0) {
                                Api.DeleteTextures(1, &it->second.Texture);
                                State.ForgetTexture(it->second.Texture);
                        }
                        Textures.erase(it);
                }
                Owners.erase(owner);
                // Blit targets are keyed by the same image, which dies with its texture.
                std::map<const PosixImage *, GLuint>::iterator blit = BlitTargets.find(owner->second);
                if (blit != BlitTargets.end()) {
                        Api.DeleteFramebuffers(1, &blit->second);
                        State.ForgetFramebuffer(blit->second);
                        BlitTargets.erase(blit);
                }
        }
}
