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

GlesResources::GlesResources(GlesApi &api) :
        Api(api),
        Uploads(0)
{
}

GlesResources::~GlesResources()
{
        Release_All();
}

void GlesResources::Release_All()
{
        for (std::map<const PosixImage *, TextureEntry>::iterator it = Textures.begin(); it != Textures.end(); ++it) {
                if (it->second.Texture != 0) Api.DeleteTextures(1, &it->second.Texture);
        }
        Textures.clear();
        for (std::map<const PosixBufferStorage *, BufferEntry>::iterator it = Buffers.begin(); it != Buffers.end(); ++it) {
                if (it->second.Buffer != 0) Api.DeleteBuffers(1, &it->second.Buffer);
        }
        Buffers.clear();
        for (std::map<IDirect3DSurface9 *, TargetEntry>::iterator it = Targets.begin(); it != Targets.end(); ++it) {
                if (it->second.Framebuffer != 0) Api.DeleteFramebuffers(1, &it->second.Framebuffer);
                if (it->second.DepthRenderbuffer != 0) Api.DeleteRenderbuffers(1, &it->second.DepthRenderbuffer);
        }
        Targets.clear();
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
                Api.BindTexture(GL_TEXTURE_2D, entry.Texture);
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
                Api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
                entry.Version = ~0u;
        }
        if (entry.Version != image.version()) {
                Api.BindTexture(GL_TEXTURE_2D, entry.Texture);
                Api.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
                if (compressed) {
                        Api.CompressedTexImage2D(GL_TEXTURE_2D, 0, internal, (GLsizei)image.width(),
                                (GLsizei)image.height(), 0, (GLsizei)image.size(), image.bytes());
                } else {
                        Api.TexImage2D(GL_TEXTURE_2D, 0, (GLint)internal, (GLsizei)image.width(), (GLsizei)image.height(),
                                0, external, type, image.bytes());
                }
                entry.Version = image.version();
                ++Uploads;
        }
        return entry.Texture;
}

GLuint GlesResources::Buffer(PosixBufferStorage &storage, GLenum target)
{
        BufferEntry &entry = Buffers[&storage];
        if (entry.Buffer == 0) {
                Api.GenBuffers(1, &entry.Buffer);
                entry.Version = ~0u;
                entry.Length = 0;
        }
        if (entry.Version != storage.version() || entry.Length != storage.length()) {
                Api.BindBuffer(target, entry.Buffer);
                Api.BufferData(target, (GLsizeiptr)storage.length(), storage.bytes(), GL_DYNAMIC_DRAW);
                entry.Version = storage.version();
                entry.Length = storage.length();
        }
        return entry.Buffer;
}

GLuint GlesResources::Framebuffer(IDirect3DSurface9 *colour, IDirect3DSurface9 *depth, unsigned width, unsigned height,
        std::string &refusal)
{
        if (colour == NULL) {
                return 0;
        }
        TargetEntry &entry = Targets[colour];
        const bool needDepth = depth != NULL;
        const bool depthChanged = needDepth && entry.DepthSurface != reinterpret_cast<GLuint>(depth);
        if (entry.Framebuffer != 0 && entry.Width == width && entry.Height == height && !depthChanged) {
                return entry.Framebuffer;
        }
        // A size or depth change re-makes the framebuffer.  The colour attachment is the image's own
        // GL texture, so a render target that is later sampled reads exactly what was drawn.
        if (entry.Framebuffer != 0) {
                Api.DeleteFramebuffers(1, &entry.Framebuffer);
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
        Api.BindFramebuffer(GL_FRAMEBUFFER, entry.Framebuffer);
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
        Api.BindFramebuffer(GL_FRAMEBUFFER, 0);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
                char why[64];
                snprintf(why, sizeof(why), "the framebuffer is incomplete (0x%x)", status);
                refusal = why;
                Api.DeleteFramebuffers(1, &entry.Framebuffer);
                if (entry.DepthRenderbuffer != 0) Api.DeleteRenderbuffers(1, &entry.DepthRenderbuffer);
                entry.Framebuffer = entry.DepthRenderbuffer = 0;
                return 0;
        }
        entry.Width = width;
        entry.Height = height;
        entry.DepthSurface = needDepth ? reinterpret_cast<GLuint>(depth) : 0;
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
        Api.BindFramebuffer(GL_FRAMEBUFFER, it->second.Framebuffer);
        Api.PixelStorei(GL_PACK_ALIGNMENT, 1);
        Api.ReadPixels(0, 0, (GLsizei)image.width(), (GLsizei)image.height(), external, type, image.bytes());
        Api.BindFramebuffer(GL_FRAMEBUFFER, 0);
        image.markWritten();
        return true;
}

bool GlesResources::Read_Default_Framebuffer(unsigned width, unsigned height, std::vector<unsigned char> &pixels)
{
        if (width == 0 || height == 0) {
                return false;
        }
        pixels.resize((size_t)width * height * 4);
        Api.BindFramebuffer(GL_FRAMEBUFFER, 0);
        Api.PixelStorei(GL_PACK_ALIGNMENT, 1);
        Api.ReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_BGRA, GL_UNSIGNED_BYTE, &pixels[0]);
        return true;
}

void GlesResources::Collect_Dead()
{
        // The CPU resources are the owners; a mirror whose owner was destroyed is dropped by the
        // device when the resource is released, not guessed at here.
}
