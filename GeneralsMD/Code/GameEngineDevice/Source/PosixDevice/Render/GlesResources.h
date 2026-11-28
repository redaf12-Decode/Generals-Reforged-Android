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
#include "Platform/D3D9Posix.h"

#include <map>
#include <stdint.h>
#include <string>
#include <vector>

class PosixImage;
class PosixBufferStorage;
class PosixSurface9;
class IDirect3DSurface9;

class GlesResources
{
public:
        explicit GlesResources(GlesApi &api);
        ~GlesResources();

        /// The GL texture for a 2D image (a texture level or a standalone surface's pixels), re-uploaded
        /// when the image's version changed.  0 with the reason for a format GLES cannot store.
        GLuint Texture(PosixImage &image, std::string &refusal);

        /// The GL buffer for a vertex or index buffer's storage, re-uploaded when the version changed.
        /// `target` is GL_ARRAY_BUFFER or GL_ELEMENT_ARRAY_BUFFER.
        GLuint Buffer(PosixBufferStorage &storage, GLenum target);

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

        /// Drops entries whose CPU owner was destroyed.  Called at the start of a frame.
        void Collect_Dead();
        void Release_All();

        unsigned Textures_Uploaded() const { return Uploads; }

private:
        struct TextureEntry
        {
                GLuint Texture;
                uint32_t Version;
        };
        struct BufferEntry
        {
                GLuint Buffer;
                uint32_t Version;
                unsigned Length;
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
        std::map<const PosixImage *, TextureEntry> Textures;
        std::map<const PosixBufferStorage *, BufferEntry> Buffers;
        std::map<IDirect3DSurface9 *, TargetEntry> Targets;
        unsigned Uploads;
};

/// D3DFORMAT to the GLES storage for a texture or surface: false with the reason for a format GLES
/// cannot hold.  Exposed for its test.
bool Gles_Format(D3DFORMAT format, GLenum &internal, GLenum &external, GLenum &type, bool &compressed,
        std::string &refusal);

#endif // GLESRESOURCES_H
