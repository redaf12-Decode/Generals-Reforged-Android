// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The GL objects behind the D3D9 resources.  See GlesResources.h.

#include "GlesResources.h"

#include "PosixImage.h"
#include "PosixResources9.h"

#include <stdio.h>
#include <string.h>

bool Gles_Format(D3DFORMAT format, GLenum &internal, GLenum &external, GLenum &type, bool &compressed,
        std::string &refusal)
{
        compressed = false;
        switch (format) {
        case D3DFMT_A8R8G8B8:
        case D3DFMT_X8R8G8B8:
                internal = GL_RGBA8;
                external = GL_BGRA;
                type = GL_UNSIGNED_BYTE;
                return true;
        case D3DFMT_A4R4G4B4:
                internal = GL_RGBA4;
                external = GL_BGRA;
                type = GL_UNSIGNED_SHORT_4_4_4_4_REV;
                return true;
        case D3DFMT_A1R5G5B5:
                internal = GL_RGB5_A1;
                external = GL_BGRA;
                type = GL_UNSIGNED_SHORT_1_5_5_5_REV;
                return true;
        case D3DFMT_R5G6B5:
                internal = GL_RGB565;
                external = GL_RGB;
                type = GL_UNSIGNED_SHORT_5_6_5;
                return true;
        case D3DFMT_A8:
                internal = GL_R8;
                external = GL_RED;
                type = GL_UNSIGNED_BYTE;
                return true;
        case D3DFMT_DXT1:
                internal = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
                compressed = true;
                return true;
        case D3DFMT_DXT3:
                internal = GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
                compressed = true;
                return true;
        case D3DFMT_DXT5:
                internal = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
                compressed = true;
                return true;
        default:
                refusal = "a texture format the GLES backend does not store";
                return false;
        }
}

GlesResources::GlesResources(GlesApi &api, GlesState &state) :
        Api(api),
        State(state),
        Uploads(0),
        UploadedBytes(0),
        UploadedBufferBytes(0)
{
}

GlesResources::~GlesResources()
{
        Release_All();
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

GLuint GlesResources::Texture(PosixImage &image, std::string &refusal)
{
        GLenum internal = 0, external = 0, type = 0;
        bool compressed = false;
        if (!Gles_Format(image.format(), internal, external, type, compressed, refusal)) {
                return 0;
        }
        TextureEntry &entry = Textures[&image];
        if (entry.Texture == 0) {
                Api.GenTextures(1, &entry.Texture);
                State.BindTexture2D(0, entry.Texture);
                State.TextureParameters(0, entry.Texture, GL_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT);
                entry.Version = ~0u;
        }
        if (entry.Version != image.version()) {
                State.BindTexture2D(0, entry.Texture);
                State.PixelStore(GL_UNPACK_ALIGNMENT, 1);
                if (compressed) {
                        Api.CompressedTexImage2D(GL_TEXTURE_2D, 0, internal, (GLsizei)image.width(),
                                (GLsizei)image.height(), 0, (GLsizei)image.size(), image.bytes());
                } else {
                        Api.TexImage2D(GL_TEXTURE_2D, 0, (GLint)internal, (GLsizei)image.width(), (GLsizei)image.height(),
                                0, external, type, image.bytes());
                }
                entry.Version = image.version();
                ++Uploads;
                UploadedBytes += image.size();
        }
        return entry.Texture;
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
        GLenum internal = 0, external = 0, type = 0;
        bool compressed = false;
        if (!Gles_Format(image.format(), internal, external, type, compressed, refusal) || compressed) {
                if (refusal.empty()) refusal = "a compressed surface cannot be read back";
                return false;
        }
        State.BindFramebuffer(it->second.Framebuffer);
        State.PixelStore(GL_PACK_ALIGNMENT, 1);
        Api.ReadPixels(0, 0, (GLsizei)image.width(), (GLsizei)image.height(), external, type, image.bytes());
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
        TextureEntry &entry = Textures[&image];
        entry.Version = image.version();
}

void GlesResources::Collect_Dead()
{
        // The CPU resources are the owners; a mirror whose owner was destroyed is dropped by the
        // device when the resource is released, not guessed at here.
}
