// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The D3D9 texture formats and mip chains as GLES storage.  See GlesTexture.h.

#include "GlesTexture.h"

#include "PosixImage.h"

#include <exception>
#include <limits>
#include <stdio.h>
#include <string.h>

namespace {

/// The five-bit and six-bit expansions D3D9's own conversion uses: replicate the high bits, not a
/// scale, so 0x1F is 255 and 0x00 is 0.
unsigned char expand5(unsigned value)
{
        return (unsigned char)((value << 3) | (value >> 2));
}

unsigned char expand6(unsigned value)
{
        return (unsigned char)((value << 2) | (value >> 4));
}

unsigned short read16(const unsigned char *source)
{
        return (unsigned short)(source[0] | (source[1] << 8));
}

/// One 32-bit RGB565 colour block entry, DXT's own expansion (the 5/5/5 low bit is replicated).
void expand565(unsigned short value, unsigned char *rgba)
{
        rgba[0] = expand5((value >> 11) & 0x1F);
        rgba[1] = expand6((value >> 5) & 0x3F);
        rgba[2] = expand5(value & 0x1F);
        rgba[3] = 255;
}

/// The four colours a DXT1/2/3/4/5 colour block names, in the order its 2-bit indices select.
/// `three_colour` is DXT1's c0 <= c1 mode, where index 3 is transparent black.
void block_colours(unsigned short first, unsigned short second, bool three_colour, unsigned char colours[4][4])
{
        expand565(first, colours[0]);
        expand565(second, colours[1]);
        if (three_colour) {
                for (unsigned channel = 0; channel < 3; ++channel) {
                        colours[2][channel] = (unsigned char)((colours[0][channel] + colours[1][channel]) / 2);
                }
                colours[2][3] = 255;
                colours[3][0] = colours[3][1] = colours[3][2] = colours[3][3] = 0;
                return;
        }
        for (unsigned channel = 0; channel < 3; ++channel) {
                colours[2][channel] = (unsigned char)((2 * colours[0][channel] + colours[1][channel]) / 3);
                colours[3][channel] = (unsigned char)((colours[0][channel] + 2 * colours[1][channel]) / 3);
        }
        colours[2][3] = colours[3][3] = 255;
}

/// DXT3's explicit four-bit alpha, one nibble per texel in the block's first eight bytes.
unsigned char nibble_alpha(const unsigned char *alpha, unsigned texel)
{
        const unsigned char packed = alpha[texel / 2];
        const unsigned value = (texel & 1) != 0 ? (packed >> 4) : (packed & 0x0F);
        return (unsigned char)(value * 17);
}

/// DXT5's interpolated alpha: two endpoints and six bytes of three-bit indices.
unsigned char interpolated_alpha(const unsigned char *alpha, unsigned texel)
{
        const unsigned first = alpha[0];
        const unsigned second = alpha[1];
        unsigned char table[8];
        table[0] = (unsigned char)first;
        table[1] = (unsigned char)second;
        if (first > second) {
                table[2] = (unsigned char)((6 * first + second) / 7);
                table[3] = (unsigned char)((5 * first + 2 * second) / 7);
                table[4] = (unsigned char)((4 * first + 3 * second) / 7);
                table[5] = (unsigned char)((3 * first + 4 * second) / 7);
                table[6] = (unsigned char)((2 * first + 5 * second) / 7);
                table[7] = (unsigned char)((first + 6 * second) / 7);
        } else {
                table[2] = (unsigned char)((4 * first + second) / 5);
                table[3] = (unsigned char)((3 * first + 2 * second) / 5);
                table[4] = (unsigned char)((2 * first + 3 * second) / 5);
                table[5] = (unsigned char)((first + 4 * second) / 5);
                table[6] = 0;
                table[7] = 255;
        }
        // Six bytes hold four texels of three bits each per byte pair: a 48-bit little-endian value.
        // Read the whole index field before extracting, so the last texel does not read past the block.
        uint64_t bits = 0;
        for (unsigned index = 0; index < 6; ++index) {
                bits |= (uint64_t)alpha[2 + index] << (8 * index);
        }
        return table[(unsigned)((bits >> (texel * 3)) & 0x07)];
}

} // namespace

bool Gles_Texture_Storage_Of(D3DFORMAT format, bool s3tc, Gles_Texture_Storage &storage, std::string &refusal)
{
        storage = Gles_Texture_Storage();
        switch (format) {
        case D3DFMT_A8R8G8B8:
        case D3DFMT_X8R8G8B8:
                storage.Internal = GL_RGBA8;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_BYTE;
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_BLUE;
                storage.Swizzle_Channels[1] = GL_GREEN;
                storage.Swizzle_Channels[2] = GL_RED;
                storage.Swizzle_Channels[3] = format == D3DFMT_A8R8G8B8 ? GL_ALPHA : GL_ONE;
                return true;
        case D3DFMT_A8B8G8R8:
                storage.Internal = GL_RGBA8;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_BYTE;
                return true;
        case D3DFMT_X8B8G8R8:
                storage.Internal = GL_RGBA8;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_BYTE;
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_RED;
                storage.Swizzle_Channels[1] = GL_GREEN;
                storage.Swizzle_Channels[2] = GL_BLUE;
                storage.Swizzle_Channels[3] = GL_ONE;
                return true;
        case D3DFMT_R8G8B8:
                storage.Internal = GL_RGBA8;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_BYTE;
                storage.ExpandRGB888 = true;
                return true;
        case D3DFMT_A4R4G4B4:
        case D3DFMT_X4R4G4B4:
                storage.Internal = GL_RGBA4;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_SHORT_4_4_4_4;
                // D3D's word is A R G B in its high-to-low nibbles; GL's 4_4_4_4 word is R G B A.
                // Reading the D3D word as GL therefore puts A in R, R in G, G in B and B in A.
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_GREEN;
                storage.Swizzle_Channels[1] = GL_BLUE;
                storage.Swizzle_Channels[2] = GL_ALPHA;
                storage.Swizzle_Channels[3] = format == D3DFMT_A4R4G4B4 ? GL_RED : GL_ONE;
                return true;
        case D3DFMT_A1R5G5B5:
        case D3DFMT_X1R5G5B5:
                storage.Internal = GL_RGB5_A1;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_SHORT_5_5_5_1;
                // Repacked into GL's component order, so red is already red: no sampler swizzle.
                storage.Repack = true;
                storage.OpaqueAlpha = format == D3DFMT_X1R5G5B5;
                return true;
        case D3DFMT_R5G6B5:
                // D3D9's bit order is GL's own here, so no swizzle.
                storage.Internal = GL_RGB565;
                storage.External = GL_RGB;
                storage.Type = GL_UNSIGNED_SHORT_5_6_5;
                return true;
        case D3DFMT_A8:
                // D3D9 samples an A8 texture as (0, 0, 0, a); GL's R8 samples (r, 0, 0, 1).
                storage.Internal = GL_R8;
                storage.External = GL_RED;
                storage.Type = GL_UNSIGNED_BYTE;
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_ZERO;
                storage.Swizzle_Channels[1] = GL_ZERO;
                storage.Swizzle_Channels[2] = GL_ZERO;
                storage.Swizzle_Channels[3] = GL_RED;
                return true;
        case D3DFMT_L8:
                // And an L8 one as (l, l, l, 1), which is what the shroud and the cloud layers are.
                storage.Internal = GL_R8;
                storage.External = GL_RED;
                storage.Type = GL_UNSIGNED_BYTE;
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_RED;
                storage.Swizzle_Channels[1] = GL_RED;
                storage.Swizzle_Channels[2] = GL_RED;
                storage.Swizzle_Channels[3] = GL_ONE;
                return true;
        case D3DFMT_A8L8:
                storage.Internal = GL_RG8;
                storage.External = GL_RG;
                storage.Type = GL_UNSIGNED_BYTE;
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_RED;
                storage.Swizzle_Channels[1] = GL_RED;
                storage.Swizzle_Channels[2] = GL_RED;
                storage.Swizzle_Channels[3] = GL_GREEN;
                return true;
        case D3DFMT_DXT1:
        case D3DFMT_DXT2:
        case D3DFMT_DXT3:
        case D3DFMT_DXT4:
        case D3DFMT_DXT5:
                if (!s3tc) {
                        // The driver has no compressed textures: the same blocks, laid out as RGBA8 by
                        // the CPU, which reproduces the decode D3D9 does in the sampler.
                        storage.Internal = GL_RGBA8;
                        storage.External = GL_RGBA;
                        storage.Type = GL_UNSIGNED_BYTE;
                        storage.Decode = true;
                        return true;
                }
                storage.Compressed = true;
                storage.Internal = (format == D3DFMT_DXT1)
                        ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
                        : ((format == D3DFMT_DXT2 || format == D3DFMT_DXT3)
                                ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
                                : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT);
                return true;
        default: {
                char reason[128];
                snprintf(reason, sizeof(reason), "a texture format the GLES backend does not store (D3DFMT 0x%08x)",
                        (unsigned)format);
                refusal = reason;
                return false;
        }
        }
}

bool Gles_Target_Storage_Of(D3DFORMAT format, Gles_Texture_Storage &storage, std::string &refusal)
{
        storage = Gles_Texture_Storage();
        switch (format) {
        case D3DFMT_A8R8G8B8:
        case D3DFMT_A8B8G8R8:
                storage.Internal = GL_RGBA8;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_BYTE;
                return true;
        case D3DFMT_X8R8G8B8:
        case D3DFMT_X8B8G8R8:
                storage.Internal = GL_RGBA8;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_BYTE;
                // An X format has no alpha.  A framebuffer's shader output would otherwise store
                // its alpha in the RGBA8 attachment; sampling that target must read alpha 1, as
                // D3D9's X8R8G8B8 does.
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_RED;
                storage.Swizzle_Channels[1] = GL_GREEN;
                storage.Swizzle_Channels[2] = GL_BLUE;
                storage.Swizzle_Channels[3] = GL_ONE;
                return true;
        case D3DFMT_R5G6B5:
                storage.Internal = GL_RGB565;
                storage.External = GL_RGB;
                storage.Type = GL_UNSIGNED_SHORT_5_6_5;
                return true;
        case D3DFMT_A1R5G5B5:
                storage.Internal = GL_RGB5_A1;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_SHORT_5_5_5_1;
                return true;
        case D3DFMT_X1R5G5B5:
                storage.Internal = GL_RGB5_A1;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_SHORT_5_5_5_1;
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_RED;
                storage.Swizzle_Channels[1] = GL_GREEN;
                storage.Swizzle_Channels[2] = GL_BLUE;
                storage.Swizzle_Channels[3] = GL_ONE;
                return true;
        case D3DFMT_A4R4G4B4:
                storage.Internal = GL_RGBA4;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_SHORT_4_4_4_4;
                return true;
        case D3DFMT_X4R4G4B4:
                storage.Internal = GL_RGBA4;
                storage.External = GL_RGBA;
                storage.Type = GL_UNSIGNED_SHORT_4_4_4_4;
                storage.Swizzle = true;
                storage.Swizzle_Channels[0] = GL_RED;
                storage.Swizzle_Channels[1] = GL_GREEN;
                storage.Swizzle_Channels[2] = GL_BLUE;
                storage.Swizzle_Channels[3] = GL_ONE;
                return true;
        default: {
                char reason[128];
                snprintf(reason, sizeof(reason),
                        "a render-target format the GLES backend does not store (D3DFMT 0x%08x)",
                        (unsigned)format);
                refusal = reason;
                return false;
        }
        }
}

bool Gles_Texture_Format_Supported(D3DFORMAT format)
{
        Gles_Texture_Storage storage;
        std::string refusal;
        return Gles_Texture_Storage_Of(format, true, storage, refusal);
}

bool Gles_Target_Format_Supported(D3DFORMAT format)
{
        Gles_Texture_Storage storage;
        std::string refusal;
        return Gles_Target_Storage_Of(format, storage, refusal);
}

bool Gles_Texture_Row_Plan_Of(D3DFORMAT format, unsigned width, unsigned height, unsigned sourcePitch,
        size_t sourceBytes, Gles_Texture_Row_Plan &plan, std::string &refusal)
{
        plan = Gles_Texture_Row_Plan();
        PosixFormatLayout layout;
        if (!posixFormatLayout(format, &layout)) {
                refusal = "a texture level whose format has no block layout";
                return false;
        }
        if (width == 0 || height == 0) {
                refusal = "a texture level with a zero dimension";
                return false;
        }
        const uint64_t blocksAcross = ((uint64_t)width + layout.blockWidth - 1) / layout.blockWidth;
        const uint64_t blocksDown = ((uint64_t)height + layout.blockHeight - 1) / layout.blockHeight;
        const uint64_t rowBytes = blocksAcross * layout.bytesPerBlock;
        const uint64_t rows = blocksDown;
        if (rowBytes == 0 || rowBytes > 0xFFFFFFFFu || rows > 0xFFFFFFFFu) {
                refusal = "a texture row or row count that does not fit GLsizei";
                return false;
        }
        if (rowBytes > std::numeric_limits<size_t>::max() / rows) {
                refusal = "a texture level whose packed size overflows";
                return false;
        }
        const uint64_t tightBytes = rowBytes * rows;
        const uint64_t pitch = sourcePitch == 0 ? rowBytes : sourcePitch;
        if (pitch < rowBytes) {
                refusal = "a texture source pitch smaller than its packed row";
                return false;
        }
        const uint64_t required = (rows - 1) * pitch + rowBytes;
        if (required < rowBytes || required > std::numeric_limits<size_t>::max()) {
                refusal = "a texture source size that overflows";
                return false;
        }
        if (sourceBytes != 0 && sourceBytes < (size_t)required) {
                refusal = "a texture source shorter than its last row";
                return false;
        }
        plan.Width = width;
        plan.Height = height;
        plan.BlockWidth = layout.blockWidth;
        plan.BlockHeight = layout.blockHeight;
        plan.BytesPerBlock = layout.bytesPerBlock;
        plan.RowBytes = (unsigned)rowBytes;
        plan.Rows = (unsigned)rows;
        plan.SourcePitch = (unsigned)pitch;
        plan.TightBytes = (size_t)tightBytes;
        plan.RequiredSourceBytes = (size_t)required;
        plan.Padded = pitch != rowBytes;
        return true;
}

bool Gles_Texture_Pack_Rows(const unsigned char *source, const Gles_Texture_Row_Plan &plan,
        std::vector<unsigned char> &packed, std::string &refusal)
{
        packed.clear();
        if (!plan.Padded) {
                return true;
        }
        if (source == NULL || plan.RowBytes == 0 || plan.Rows == 0) {
                refusal = "a padded texture level with no source rows";
                return false;
        }
        try {
                packed.resize(plan.TightBytes);
        } catch (const std::exception &) {
                refusal = "a padded texture level that cannot be packed";
                return false;
        }
        for (unsigned row = 0; row < plan.Rows; ++row) {
                memcpy(&packed[(size_t)row * plan.RowBytes], source + (size_t)row * plan.SourcePitch,
                        plan.RowBytes);
        }
        return true;
}

bool Gles_Texture_Expand_RGB888(const unsigned char *source, const Gles_Texture_Row_Plan &plan,
        std::vector<unsigned char> &rgba, std::string &refusal)
{
        rgba.clear();
        if (source == NULL || plan.Width == 0 || plan.Height == 0 || plan.BytesPerBlock != 3) {
                refusal = "a 24-bit texture level with no pixels";
                return false;
        }
        size_t pixels = 0;
        if ((size_t)plan.Width > std::numeric_limits<size_t>::max() / plan.Height) {
                refusal = "a 24-bit texture level whose pixel count overflows";
                return false;
        }
        pixels = (size_t)plan.Width * plan.Height;
        if (pixels > std::numeric_limits<size_t>::max() / 4) {
                refusal = "a 24-bit texture level whose RGBA size overflows";
                return false;
        }
        try {
                rgba.resize(pixels * 4);
        } catch (const std::exception &) {
                refusal = "a 24-bit texture level that cannot be expanded";
                return false;
        }
        for (unsigned y = 0; y < plan.Height; ++y) {
                const unsigned char *row = source + (size_t)y * plan.SourcePitch;
                unsigned char *out = &rgba[(size_t)y * plan.Width * 4];
                for (unsigned x = 0; x < plan.Width; ++x) {
                        out[x * 4 + 0] = row[x * 3 + 0];
                        out[x * 4 + 1] = row[x * 3 + 1];
                        out[x * 4 + 2] = row[x * 3 + 2];
                        out[x * 4 + 3] = 255;
                }
        }
        return true;
}

Gles_Mip_Plan Gles_Mip_Plan_Of(unsigned levels, unsigned width, unsigned height, bool autogen)
{
        Gles_Mip_Plan plan;
        if (levels == 0) {
                levels = 1;
        }
        unsigned complete = 1;
        for (unsigned size = width > height ? width : height; size > 1; size >>= 1) {
                ++complete;
        }
        if (autogen) {
                // D3DUSAGE_AUTOGENMIPMAP holds level 0 on the CPU and lets the device make the rest;
                // an explicit level count on such a texture cannot name images that exist.
                levels = 1;
        } else if (levels > complete) {
                // D3D9 clamps a level count to the chain the dimensions can hold; MAX_LEVEL past the
                // last real level makes a mipmapped texture incomplete in GLES.
                levels = complete;
        }
        plan.Uploaded = levels;
        plan.Generate = autogen;
        // A level count shorter than the size's own chain is what D3D9 clamps its mip filter to; GLES
        // completes the same way when MAX_LEVEL names the end of what it was given.
        plan.MaxLevel = autogen ? complete - 1 : levels - 1;
        plan.Filtered = plan.MaxLevel > 0;
        return plan;
}

bool Gles_Texture_Decode_DXT(D3DFORMAT format, const unsigned char *blocks, unsigned width, unsigned height,
        std::vector<unsigned char> &rgba, size_t sourceBytes)
{
        if (blocks == NULL || width == 0 || height == 0) {
                return false;
        }
        const bool dxt1 = format == D3DFMT_DXT1;
        const bool explicit_alpha = format == D3DFMT_DXT3 || format == D3DFMT_DXT2;
        if (!dxt1 && !explicit_alpha && format != D3DFMT_DXT4 && format != D3DFMT_DXT5) {
                return false;
        }
        const unsigned blockBytes = dxt1 ? 8 : 16;
        const unsigned blocksWide = (width + 3) / 4;
        const unsigned blocksHigh = (height + 3) / 4;
        const size_t required = (size_t)blocksWide * blocksHigh * blockBytes;
        if (sourceBytes != 0 && sourceBytes < required) {
                return false;
        }
        try {
                rgba.assign((size_t)width * height * 4, 0);
        } catch (const std::exception &) {
                return false;
        }
        for (unsigned blockRow = 0; blockRow < blocksHigh; ++blockRow) {
                for (unsigned blockColumn = 0; blockColumn < blocksWide; ++blockColumn) {
                        const unsigned char *block = blocks + ((size_t)blockRow * blocksWide + blockColumn) * blockBytes;
                        const unsigned char *colourBlock = dxt1 ? block : block + 8;
                        const unsigned char *alphaBlock = dxt1 ? NULL : block;
                        const unsigned short first = read16(colourBlock);
                        const unsigned short second = read16(colourBlock + 2);
                        // DXT1's three-colour (punch-through alpha) mode is the one where c0 <= c1; the
                        // formats that carry alpha always use the four-colour mode.
                        const bool three_colour = dxt1 && first <= second;
                        unsigned char colours[4][4];
                        block_colours(first, second, three_colour, colours);
                        const unsigned char *indices = colourBlock + 4;
                        for (unsigned texel = 0; texel < 16; ++texel) {
                                const unsigned x = blockColumn * 4 + (texel & 3);
                                const unsigned y = blockRow * 4 + (texel >> 2);
                                if (x >= width || y >= height) {
                                        continue;
                                }
                                const unsigned index = (indices[texel / 4] >> ((texel & 3) * 2)) & 0x03;
                                unsigned char *out = &rgba[((size_t)y * width + x) * 4];
                                out[0] = colours[index][0];
                                out[1] = colours[index][1];
                                out[2] = colours[index][2];
                                out[3] = colours[index][3];
                                if (alphaBlock != NULL) {
                                        out[3] = explicit_alpha ? nibble_alpha(alphaBlock, texel)
                                                : interpolated_alpha(alphaBlock, texel);
                                }
                        }
                }
        }
        return true;
}

bool Gles_Extensions_Contain(const char *list, const char *name)
{
        if (list == NULL || name == NULL || *name == '\0') {
                return false;
        }
        const size_t length = strlen(name);
        const char *at = list;
        while (*at != '\0') {
                while (*at == ' ') {
                        ++at;
                }
                const char *end = at;
                while (*end != '\0' && *end != ' ') {
                        ++end;
                }
                if ((size_t)(end - at) == length && strncmp(at, name, length) == 0) {
                        return true;
                }
                at = end;
        }
        return false;
}

unsigned short Gles_Texture_Repack_A1R5G5B5(unsigned short word)
{
        const unsigned short alpha = (word >> 15) & 0x1;
        const unsigned short red = (word >> 10) & 0x1F;
        const unsigned short green = (word >> 5) & 0x1F;
        const unsigned short blue = word & 0x1F;
        // GL_UNSIGNED_SHORT_5_5_5_1 is R15-11, G10-6, B5-1, A0: red in the most significant bits,
        // alpha in the least.  (1_5_5_5_REV is the opposite order, A15-15, R14-10, G9-5, B4-0.)  The
        // D3D word is A15, R14-10, G9-5, B4-0, so every field moves one bit toward the top and alpha
        // moves to bit 0.  Packing it the other way round (A high) makes GL read alpha as red, red as
        // green and blue as alpha, which is the red/green grid on the 16-bit terrain atlas.
        return (unsigned short)((red << 11) | (green << 6) | (blue << 1) | alpha);
}
