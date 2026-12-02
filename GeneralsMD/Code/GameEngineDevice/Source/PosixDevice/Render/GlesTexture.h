// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The D3D9 texture formats and mip chains as GLES storage.
**
** Every rule here is a decision about bytes - which GL internal format holds a D3D9 format, how its
** channels are laid out, how many levels of a chain the device is given, and how a DXT block becomes
** RGBA when the driver has no S3TC.  None of it touches a GL context, so all of it is host-tested
** (gles_texture_test.cpp) instead of being discovered on a phone.
**
** The channel order is the part that is easy to get wrong and impossible to notice: GLES 3.0 has no
** BGRA upload format (it is an extension), so an A8R8G8B8 image is uploaded as RGBA - which puts D3D9's
** blue in red - and the sampler's swizzle puts it back.  Getting it wrong is a red/blue swapped game,
** not a black one, so nothing crashes and nothing is refused: the swizzle is what makes it right.
*/

#pragma once

#ifndef GLESTEXTURE_H
#define GLESTEXTURE_H

#include "GlesApi.h"
#include "Platform/D3D9Posix.h"

#include <string>
#include <vector>

/// The GL storage for one D3D9 texture format.
struct Gles_Texture_Storage
{
        GLenum Internal;                ///< the internal format: GL_RGBA8, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, ...
        GLenum External;                ///< the client format of an uncompressed upload
        GLenum Type;                    ///< the client type of an uncompressed upload
        bool Compressed;                ///< uploaded through glCompressedTexImage2D
        bool Decode;                    ///< the CPU writes RGBA8 first: a DXT format on a driver without S3TC
        bool Repack;                    ///< the CPU rewrites the 16-bit words into GL's component order
        bool Swizzle;                   ///< the sampler reads its channels through Swizzle_Channels
        GLint Swizzle_Channels[4];      ///< red, green, blue, alpha: which uploaded channel each reads

        Gles_Texture_Storage()
                : Internal(0), External(0), Type(0), Compressed(false), Decode(false), Repack(false),
                        Swizzle(false)
        {
                for (unsigned channel = 0; channel < 4; ++channel) {
                        Swizzle_Channels[channel] = 0;
                }
        }
};

/// The storage for `format`, with `s3tc` the driver's answer about compressed textures.  False with the
/// reason for a format this backend cannot hold at all.
bool Gles_Texture_Storage_Of(D3DFORMAT format, bool s3tc, Gles_Texture_Storage &storage, std::string &refusal);

/// A mip chain as D3D9 and GLES each count it.
struct Gles_Mip_Plan
{
        unsigned Uploaded;      ///< levels the image chain holds, and the upload writes
        unsigned MaxLevel;      ///< GL_TEXTURE_MAX_LEVEL for it
        bool Generate;          ///< the device makes the rest (D3DUSAGE_AUTOGENMIPMAP)
        bool Filtered;          ///< a mipmapped min filter is valid: the chain reaches past level 0
};

/// D3D9 clamps a mip filter to the levels a texture has; GLES needs the chain to be complete instead.
/// A one-level texture is therefore filtered without mips, exactly as D3D9 draws it.
Gles_Mip_Plan Gles_Mip_Plan_Of(unsigned levels, unsigned width, unsigned height, bool autogen);

/// Decodes a DXT1/2/3/4/5 image (blocks of 8 or 16 bytes, rows of blocks) into RGBA8 rows of
/// `width` x `height`.  D3D9's DXT2/DXT4 are DXT3/DXT5 whose alpha was authored premultiplied: the
/// blocks decode identically, which is why they share a GL format.  A non-zero `sourceBytes` makes
/// the decoder reject a truncated block image instead of reading past its end.
bool Gles_Texture_Decode_DXT(D3DFORMAT format, const unsigned char *blocks, unsigned width, unsigned height,
        std::vector<unsigned char> &rgba, size_t sourceBytes = 0);

/// A D3DFMT_A1R5G5B5 word (A15, R14-10, G9-5, B4-0) in GL_UNSIGNED_SHORT_5_5_5_1 order
/// (R15-11, G10-6, B5-1, A0).  GLES has no 1_5_5_5_REV upload type, and the bit fields do not line up.
unsigned short Gles_Texture_Repack_A1R5G5B5(unsigned short word);

/// Whether `name` is one of the extensions in `list` (GL's space-separated list).
bool Gles_Extensions_Contain(const char *list, const char *name);

#endif // GLESTEXTURE_H
