// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Host tests for the D3D9 texture formats and mip chains as GLES storage.
**
** Three things here are invisible on a device except as a wrong picture, so they are read instead of
** looked at:
**
**   - the channel order.  GLES 3.0 has no BGRA upload format, so an A8R8G8B8 image goes up as RGBA and
**     the sampler's swizzle has to put the channels back.  Without it the game draws with red and blue
**     exchanged - nothing is refused, nothing is black, and it is wrong.
**
**   - the formats the device's capability table says it has and the uploader did not: L8 (the shroud
**     and the cloud layers), A8L8 and DXT2/DXT4.  Those were refused at upload, so the draw sampled no
**     texture at all.
**
**   - the mip chain.  A min filter of GL_LINEAR_MIPMAP_LINEAR on a texture with one level is an
**     incomplete texture in GLES, which samples as black.  D3D9 clamps the filter to the levels it has
**     instead, and the plan below is that clamp.
*/

#include "GlesTexture.h"

#include "Platform/D3D9Posix.h"

#include <stdio.h>
#include <string.h>

#include <vector>

namespace {

unsigned g_failures = 0;
unsigned g_checks = 0;

void expect(bool condition, const char *what)
{
        ++g_checks;
        if (!condition) {
                ++g_failures;
                printf("FAIL %s\n", what);
        }
}

void expect_channel(GLint actual, GLint wanted, const char *what)
{
        expect(actual == wanted, what);
        if (actual != wanted) {
                printf("      got 0x%x, wanted 0x%x\n", (unsigned)actual, (unsigned)wanted);
        }
}

/// Decode a GL_UNSIGNED_SHORT_5_5_5_1 word with the GL ES 3.2 field positions (R15-11, G10-6, B5-1,
/// A0), independently of how the repack is written.
void expect_repack(unsigned short d3d, unsigned red, unsigned green, unsigned blue, unsigned alpha,
        const char *what)
{
        const unsigned short word = Gles_Texture_Repack_A1R5G5B5(d3d);
        const unsigned gotRed = (word >> 11) & 0x1Fu;
        const unsigned gotGreen = (word >> 6) & 0x1Fu;
        const unsigned gotBlue = (word >> 1) & 0x1Fu;
        const unsigned gotAlpha = word & 0x1u;
        expect(gotRed == red && gotGreen == green && gotBlue == blue && gotAlpha == alpha, what);
        if (gotRed != red || gotGreen != green || gotBlue != blue || gotAlpha != alpha) {
                printf("      got R%u G%u B%u A%u, wanted R%u G%u B%u A%u\n",
                        gotRed, gotGreen, gotBlue, gotAlpha, red, green, blue, alpha);
        }
}

void test_the_channel_order_is_d3d9_s()
{
        Gles_Texture_Storage storage;
        std::string refusal;

        expect(Gles_Texture_Storage_Of(D3DFMT_A8R8G8B8, true, storage, refusal), "A8R8G8B8 is stored");
        expect(storage.Internal == GL_RGBA8, "as RGBA8");
        expect(storage.External == GL_RGBA, "uploaded as RGBA, GLES's own four-channel format");
        expect(!storage.Compressed && !storage.Decode, "with no conversion");
        expect(storage.Swizzle, "and a swizzle");
        expect_channel(storage.Swizzle_Channels[0], GL_BLUE, "red reads the byte D3D9 calls blue");
        expect_channel(storage.Swizzle_Channels[1], GL_GREEN, "green is green");
        expect_channel(storage.Swizzle_Channels[2], GL_RED, "blue reads the byte D3D9 calls red");
        expect_channel(storage.Swizzle_Channels[3], GL_ALPHA, "alpha is alpha");

        expect(Gles_Texture_Storage_Of(D3DFMT_X8R8G8B8, true, storage, refusal), "X8R8G8B8 is stored");
        expect_channel(storage.Swizzle_Channels[3], GL_ONE, "X8R8G8B8 reads alpha as 1, not as its spare byte");

        expect(Gles_Texture_Storage_Of(D3DFMT_A4R4G4B4, true, storage, refusal), "A4R4G4B4 is stored");
        expect(storage.Internal == GL_RGBA4, "as RGBA4");
        expect(storage.Type == GL_UNSIGNED_SHORT_4_4_4_4, "from the core 4-4-4-4 packing");
        expect_channel(storage.Swizzle_Channels[0], GL_GREEN, "whose red is D3D9's red in GL's second field");
        expect_channel(storage.Swizzle_Channels[1], GL_BLUE, "and whose green is GL's third field");
        expect_channel(storage.Swizzle_Channels[2], GL_ALPHA, "and whose blue is GL's fourth field");
        expect_channel(storage.Swizzle_Channels[3], GL_RED, "and whose alpha is GL's first field");

        expect(Gles_Texture_Storage_Of(D3DFMT_A1R5G5B5, true, storage, refusal), "A1R5G5B5 is stored");
        expect(storage.Internal == GL_RGB5_A1, "as RGB5_A1");
        expect(storage.Type == GL_UNSIGNED_SHORT_5_5_5_1, "from the core 5-5-5-1 packing");
        expect(storage.Repack, "after moving the fields from D3D's A1R5G5B5 order");
        expect(!storage.Swizzle, "and no sampler swizzle: the repack already made red red");

        expect(Gles_Texture_Repack_A1R5G5B5((unsigned short)((1u << 15) | (0x1Fu << 10) | (0u << 5) | 0u))
                == (unsigned short)((0x1Fu << 11) | (0u << 6) | (0u << 1) | 1u),
                "A1R5G5B5 red and alpha move to GL's 5-5-5-1 fields (R high, A low)");

        // Decode with GL ES 3.2's own bit positions (R15-11, G10-6, B5-1, A0), never with the
        // implementation's: a test written from the implementation passes a swapped order.
        expect_repack(0xFC00u, 31, 0, 0, 1, "A1R5G5B5 pure red stays red");
        expect_repack(0x83E0u, 0, 31, 0, 1, "A1R5G5B5 pure green stays green");
        expect_repack(0x801Fu, 0, 0, 31, 1, "A1R5G5B5 pure blue stays blue");
        expect_repack(0x7C00u, 31, 0, 0, 0, "A1R5G5B5 red with alpha 0 keeps alpha 0");
        expect_repack(0x8000u, 0, 0, 0, 1, "A1R5G5B5 alpha lands in GL's bit 0");
        expect_repack(0x8000u | (12u << 5), 0, 12, 0, 1, "the atlas's dark green is not halved or shifted");

        expect(Gles_Texture_Storage_Of(D3DFMT_R5G6B5, true, storage, refusal), "R5G6B5 is stored");
        expect(storage.Internal == GL_RGB565, "as RGB565");
        expect(!storage.Swizzle, "whose D3D9 bit order is GL's own: no swizzle");
}

void test_the_luminance_formats_are_not_refused()
{
        Gles_Texture_Storage storage;
        std::string refusal;

        // D3D9 samples L8 as (l, l, l, 1): the shroud, the cloud layers and the water's noise.
        expect(Gles_Texture_Storage_Of(D3DFMT_L8, true, storage, refusal), "L8 is stored");
        expect(storage.Internal == GL_R8 && storage.External == GL_RED, "as R8");
        expect_channel(storage.Swizzle_Channels[0], GL_RED, "red reads the luminance");
        expect_channel(storage.Swizzle_Channels[1], GL_RED, "and so does green");
        expect_channel(storage.Swizzle_Channels[2], GL_RED, "and blue");
        expect_channel(storage.Swizzle_Channels[3], GL_ONE, "with alpha 1");

        // D3D9 samples A8 as (0, 0, 0, a), not as red.
        expect(Gles_Texture_Storage_Of(D3DFMT_A8, true, storage, refusal), "A8 is stored");
        expect(storage.Internal == GL_R8, "as R8");
        expect_channel(storage.Swizzle_Channels[0], GL_ZERO, "with no colour");
        expect_channel(storage.Swizzle_Channels[3], GL_RED, "and its alpha in the alpha channel");

        expect(Gles_Texture_Storage_Of(D3DFMT_A8L8, true, storage, refusal), "A8L8 is stored");
        expect(storage.Internal == GL_RG8 && storage.External == GL_RG, "as RG8");
        expect_channel(storage.Swizzle_Channels[2], GL_RED, "luminance in all three colours");
        expect_channel(storage.Swizzle_Channels[3], GL_GREEN, "and the second byte as alpha");
}

void test_the_compressed_formats()
{
        Gles_Texture_Storage storage;
        std::string refusal;

        expect(Gles_Texture_Storage_Of(D3DFMT_DXT1, true, storage, refusal), "DXT1 takes S3TC");
        expect(storage.Compressed, "as a compressed upload");
        expect(storage.Internal == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, "in the RGBA DXT1 format, which has the punch-through alpha");

        expect(Gles_Texture_Storage_Of(D3DFMT_DXT2, true, storage, refusal), "DXT2 is stored");
        Gles_Texture_Storage dxt3;
        expect(Gles_Texture_Storage_Of(D3DFMT_DXT3, true, dxt3, refusal), "DXT3 is stored");
        expect(storage.Internal == dxt3.Internal, "as DXT3: the blocks are the same, only the alpha was premultiplied");

        expect(Gles_Texture_Storage_Of(D3DFMT_DXT4, true, storage, refusal), "DXT4 is stored");
        Gles_Texture_Storage dxt5;
        expect(Gles_Texture_Storage_Of(D3DFMT_DXT5, true, dxt5, refusal), "DXT5 is stored");
        expect(storage.Internal == dxt5.Internal, "as DXT5, likewise");

        // A driver without S3TC gets the same image decoded on the CPU, never a refusal and never a
        // different format.
        expect(Gles_Texture_Storage_Of(D3DFMT_DXT5, false, storage, refusal), "DXT5 without S3TC is still stored");
        expect(!storage.Compressed, "not as a compressed upload");
        expect(storage.Decode, "but decoded first");
        expect(storage.Internal == GL_RGBA8, "into RGBA8");

        expect(!Gles_Texture_Storage_Of(D3DFMT_V8U8, true, storage, refusal), "a bump format is refused");
        expect(refusal.find("0x00000000") != std::string::npos || refusal.find("D3DFMT") != std::string::npos,
                "with the format named in the reason");
}

void test_the_mip_plan()
{
        // A chain the loader did not make: D3D9 clamps its mip filter to level 0, and so does this.
        Gles_Mip_Plan plan = Gles_Mip_Plan_Of(1, 256, 256, false);
        expect(plan.Uploaded == 1, "one level uploaded");
        expect(plan.MaxLevel == 0, "and the chain ends there");
        expect(!plan.Filtered, "so a mip filter is not asked for");
        expect(!plan.Generate, "and nothing is generated");

        plan = Gles_Mip_Plan_Of(9, 256, 256, false);
        expect(plan.MaxLevel == 8, "a full 256x256 chain ends at level 8");
        expect(plan.Filtered, "and filters with mips");

        plan = Gles_Mip_Plan_Of(3, 256, 256, false);
        expect(plan.MaxLevel == 2, "a shorter chain ends at its last level");
        expect(plan.Filtered, "and still filters with mips within it");

        plan = Gles_Mip_Plan_Of(1, 256, 256, true);
        expect(plan.Generate, "D3DUSAGE_AUTOGENMIPMAP asks the device for the chain");
        expect(plan.MaxLevel == 8, "which ends where the size says");
        expect(plan.Filtered, "and filters with mips");

        plan = Gles_Mip_Plan_Of(1, 128, 64, false);
        expect(plan.MaxLevel == 0, "a one-level texture is one level whatever its size");
        plan = Gles_Mip_Plan_Of(8, 128, 64, false);
        expect(plan.MaxLevel == 7, "the longer side names the end of the chain");

        plan = Gles_Mip_Plan_Of(0, 16, 16, false);
        expect(plan.Uploaded == 1, "a level count of zero is the one level every texture has");
        plan = Gles_Mip_Plan_Of(20, 16, 16, false);
        expect(plan.Uploaded == 5 && plan.MaxLevel == 4,
                "a level count past the dimensions' chain is clamped to the chain");
        plan = Gles_Mip_Plan_Of(4, 16, 16, true);
        expect(plan.Uploaded == 1 && plan.MaxLevel == 4,
                "an autogen texture uploads level 0 and generates the rest");
}

void put16(unsigned char *destination, unsigned value)
{
        destination[0] = (unsigned char)(value & 0xFF);
        destination[1] = (unsigned char)((value >> 8) & 0xFF);
}

void test_the_dxt_decoder()
{
        // One 4x4 block: red, blue, and the two colours DXT1 mixes between them.
        unsigned char block[16];
        memset(block, 0, sizeof(block));
        put16(block + 0, 0xF800);       // RGB565 red
        put16(block + 2, 0x001F);       // RGB565 blue
        block[4] = 0xE4;                // indices 0, 1, 2, 3 for the four texels of the first row
        std::vector<unsigned char> rgba;
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT1, block, 4, 4, rgba), "a DXT1 block decodes");
        expect(rgba.size() == 4 * 4 * 4, "to 4x4 RGBA8");
        expect(rgba[0] == 255 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 255, "texel 0 is the first colour");
        expect(rgba[4] == 0 && rgba[5] == 0 && rgba[6] == 255 && rgba[7] == 255, "texel 1 is the second");
        expect(rgba[8] == 170 && rgba[9] == 0 && rgba[10] == 85, "texel 2 is two thirds of the first colour");
        expect(rgba[12] == 85 && rgba[13] == 0 && rgba[14] == 170, "texel 3 is one third");
        expect(rgba[16] == 255 && rgba[17] == 0, "the row after it reads its own indices");

        // The three-colour mode: c0 <= c1 makes index 3 transparent black.
        put16(block + 0, 0x001F);
        put16(block + 2, 0xF800);
        block[4] = 0xE4;
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT1, block, 4, 4, rgba), "a punch-through DXT1 block decodes");
        expect(rgba[12] == 0 && rgba[13] == 0 && rgba[14] == 0 && rgba[15] == 0, "and index 3 is transparent");
        expect(rgba[8] != 0 && rgba[15] == 0, "while index 2 is the average colour");

        // DXT3: four bits of alpha per texel, 0x0 and 0xF.
        unsigned char dxt3[16];
        memset(dxt3, 0, sizeof(dxt3));
        dxt3[0] = 0xF0;                 // texel 0 alpha 0, texel 1 alpha 15
        put16(dxt3 + 8, 0xFFFF);        // white
        put16(dxt3 + 10, 0x0000);
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT3, dxt3, 4, 4, rgba), "a DXT3 block decodes");
        expect(rgba[0] == 255 && rgba[1] == 255 && rgba[2] == 255 && rgba[3] == 0, "texel 0 is white and clear");
        expect(rgba[7] == 255, "texel 1 is white and opaque");

        // DXT5, first mode (a0 > a1): the six interpolated alphas.
        unsigned char dxt5[16];
        memset(dxt5, 0, sizeof(dxt5));
        dxt5[0] = 255;
        dxt5[1] = 0;
        dxt5[2] = 6;                    // texel 0 index 6, texel 1 index 0
        dxt5[3] = 255;
        dxt5[4] = 255;
        put16(dxt5 + 8, 0xFFFF);
        put16(dxt5 + 10, 0x0000);
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT5, dxt5, 4, 4, rgba), "a DXT5 block decodes");
        expect(rgba[3] == 72, "index 6 of the seven-step ramp is two sevenths of 255");
        expect(rgba[7] == 255, "and index 0 is the first endpoint");

        // Second mode (a0 <= a1): the last two entries are 0 and 255.
        dxt5[0] = 0;
        dxt5[1] = 255;
        dxt5[2] = (unsigned char)(6 | (7 << 3));   // texel 0 index 6, texel 1 index 7
        dxt5[3] = 0;
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT5, dxt5, 4, 4, rgba), "the second alpha mode decodes");
        expect(rgba[3] == 0, "where index 6 is transparent");
        expect(rgba[7] == 255, "and index 7 is opaque");

        // The last texel's index starts at bit 45 of the 48-bit alpha field: an extractor that
        // reads a byte pair past the block can still see a stale byte here, so pin the exact value.
        memset(dxt5, 0, sizeof(dxt5));
        dxt5[0] = 255;
        dxt5[1] = 0;
        dxt5[7] = (unsigned char)(7 << 5);        // texel 15 index 7, in the block's last byte
        put16(dxt5 + 8, 0xFFFF);
        put16(dxt5 + 10, 0x0000);
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT5, dxt5, 4, 4, rgba), "the last texel's alpha index decodes");
        expect(rgba[15 * 4 + 3] == 36, "texel 15 index 7 is one seventh of the alpha ramp");

        // DXT3's last texel is the high nibble of the block's eighth byte.
        memset(dxt3, 0, sizeof(dxt3));
        dxt3[7] = 0xF0;                 // texel 14 alpha 0, texel 15 alpha 15
        put16(dxt3 + 8, 0xFFFF);
        put16(dxt3 + 10, 0x0000);
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT3, dxt3, 4, 4, rgba), "a DXT3 block's last alpha nibble decodes");
        expect(rgba[14 * 4 + 3] == 0 && rgba[15 * 4 + 3] == 255,
                "texel 15 reads the high nibble and texel 14 the low nibble");

        // A truncated block image is rejected before the decoder reads past its end.
        expect(!Gles_Texture_Decode_DXT(D3DFMT_DXT1, block, 4, 4, rgba, 7),
                "a DXT1 image shorter than one block is refused");
        expect(!Gles_Texture_Decode_DXT(D3DFMT_DXT5, dxt5, 4, 4, rgba, 15),
                "a DXT5 image shorter than one block is refused");
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT5, dxt5, 4, 4, rgba, 16),
                "a complete DXT5 block is accepted");

        // A size that is not a multiple of four: the blocks past the edge must not be written.
        unsigned char wide[16];
        memset(wide, 0x01, sizeof(wide));
        expect(Gles_Texture_Decode_DXT(D3DFMT_DXT1, wide, 5, 3, rgba), "a 5x3 image decodes");
        expect(rgba.size() == 5 * 3 * 4, "into exactly its own pixels");

        expect(!Gles_Texture_Decode_DXT(D3DFMT_A8R8G8B8, wide, 4, 4, rgba), "an uncompressed format is not decoded as blocks");
}


void test_the_additional_d3d9_formats()
{
        Gles_Texture_Storage storage;
        std::string refusal;

        expect(Gles_Texture_Storage_Of(D3DFMT_A8B8G8R8, true, storage, refusal), "A8B8G8R8 is stored");
        expect(storage.Internal == GL_RGBA8 && storage.External == GL_RGBA, "as direct RGBA8");
        expect(!storage.Swizzle && !storage.Repack && !storage.ExpandRGB888, "with no conversion");

        expect(Gles_Texture_Storage_Of(D3DFMT_X8B8G8R8, true, storage, refusal), "X8B8G8R8 is stored");
        expect(storage.Internal == GL_RGBA8 && storage.External == GL_RGBA, "as direct RGBA8");
        expect(storage.Swizzle && storage.Swizzle_Channels[3] == GL_ONE, "and ignores its spare alpha byte");

        expect(Gles_Texture_Storage_Of(D3DFMT_R8G8B8, true, storage, refusal), "R8G8B8 is stored");
        expect(storage.Internal == GL_RGBA8 && storage.External == GL_RGBA, "after expansion to RGBA8");
        expect(storage.ExpandRGB888 && !storage.Swizzle, "with a CPU expansion and no sampler swizzle");

        expect(Gles_Texture_Storage_Of(D3DFMT_X1R5G5B5, true, storage, refusal), "X1R5G5B5 is stored");
        expect(storage.Internal == GL_RGB5_A1 && storage.Repack, "repacked into GL's 5-5-5-1 order");
        expect(storage.OpaqueAlpha, "with its unused alpha bit forced opaque");

        expect(Gles_Texture_Storage_Of(D3DFMT_X4R4G4B4, true, storage, refusal), "X4R4G4B4 is stored");
        expect(storage.Internal == GL_RGBA4 && storage.Swizzle, "as a swizzled RGBA4");
        expect(storage.Swizzle_Channels[3] == GL_ONE, "with alpha 1, not its spare nibble");
}

void test_the_row_plan()
{
        Gles_Texture_Row_Plan plan;
        std::string refusal;

        expect(Gles_Texture_Row_Plan_Of(D3DFMT_A8R8G8B8, 4, 4, 16, 64, plan, refusal),
                "a tightly packed RGBA level is accepted");
        expect(plan.RowBytes == 16 && plan.Rows == 4 && plan.TightBytes == 64,
                "with four 16-byte rows");
        expect(!plan.Padded && plan.SourcePitch == 16, "and no padding to remove");

        expect(Gles_Texture_Row_Plan_Of(D3DFMT_A8R8G8B8, 4, 4, 20, 80, plan, refusal),
                "a padded RGBA level is accepted");
        expect(plan.Padded && plan.RowBytes == 16 && plan.RequiredSourceBytes == 76,
                "and its last row is measured without the trailing padding");
        expect(Gles_Texture_Row_Plan_Of(D3DFMT_A8R8G8B8, 4, 4, 20, 90, plan, refusal),
                "trailing bytes after a padded last row are allowed");
        expect(!Gles_Texture_Row_Plan_Of(D3DFMT_A8R8G8B8, 4, 4, 20, 75, plan, refusal),
                "a source shorter than its last row is refused");
        expect(!Gles_Texture_Row_Plan_Of(D3DFMT_A8R8G8B8, 4, 4, 12, 48, plan, refusal),
                "a pitch smaller than the packed row is refused");
        expect(!Gles_Texture_Row_Plan_Of(D3DFMT_A8R8G8B8, 0, 4, 0, 0, plan, refusal),
                "a zero width is refused");
        expect(!Gles_Texture_Row_Plan_Of(D3DFMT_A8R8G8B8, 0xFFFFFFFFu, 1, 0, 0, plan, refusal),
                "a row that does not fit GLsizei is refused");

        expect(Gles_Texture_Row_Plan_Of(D3DFMT_DXT1, 5, 3, 16, 16, plan, refusal),
                "a 5x3 DXT1 level has two blocks across and one down");
        expect(plan.RowBytes == 16 && plan.Rows == 1 && plan.TightBytes == 16,
                "which is one 16-byte block row");
        expect(!Gles_Texture_Row_Plan_Of(D3DFMT_DXT1, 5, 3, 16, 15, plan, refusal),
                "a truncated compressed row is refused");

        // A 2x2 RGBA level with two bytes of padding after each row.
        unsigned char source[20];
        for (unsigned i = 0; i < sizeof(source); ++i) {
                source[i] = (unsigned char)i;
        }
        expect(Gles_Texture_Row_Plan_Of(D3DFMT_A8R8G8B8, 2, 2, 12, 20, plan, refusal),
                "a padded 2x2 level is accepted");
        std::vector<unsigned char> packed;
        expect(Gles_Texture_Pack_Rows(source, plan, packed, refusal), "its rows pack");
        expect(packed.size() == 16, "into sixteen bytes");
        expect(packed[0] == 0 && packed[7] == 7 && packed[8] == 12 && packed[15] == 19,
                "with each row's padding left behind");

        // R8G8B8 expands to RGBA8 and fills alpha 255, including from a padded source.
        unsigned char rgb[16] = { 1, 2, 3, 4, 5, 6, 0xEE, 0xEE, 7, 8, 9, 10, 11, 12, 0xEE, 0xEE };
        expect(Gles_Texture_Row_Plan_Of(D3DFMT_R8G8B8, 2, 2, 8, sizeof(rgb), plan, refusal),
                "a padded 24-bit level is accepted");
        std::vector<unsigned char> rgba;
        expect(Gles_Texture_Expand_RGB888(rgb, plan, rgba, refusal), "and expands");
        expect(rgba.size() == 16, "to four RGBA pixels");
        expect(rgba[0] == 1 && rgba[1] == 2 && rgba[2] == 3 && rgba[3] == 255, "with alpha 255");
        expect(rgba[8] == 7 && rgba[11] == 255, "and the second row reads after its padding");
}

void test_the_mip_plan_for_non_power_of_two_sizes()
{
        Gles_Mip_Plan plan = Gles_Mip_Plan_Of(6, 7, 5, false);
        expect(plan.Uploaded == 3 && plan.MaxLevel == 2, "a 7x5 chain clamps to three levels");
        expect(plan.Filtered, "and still uses a mip filter");
        plan = Gles_Mip_Plan_Of(2, 1, 1, true);
        expect(plan.Generate && plan.MaxLevel == 0 && !plan.Filtered,
                "a 1x1 autogen texture has nothing to generate");
}

void test_the_render_target_storage_is_shader_rgba()
{
        Gles_Texture_Storage storage;
        std::string refusal;

        expect(Gles_Target_Storage_Of(D3DFMT_A8R8G8B8, storage, refusal), "A8R8G8B8 is a target");
        expect(storage.Internal == GL_RGBA8 && storage.External == GL_RGBA,
                "whose shader RGBA is stored as RGBA8");
        expect(!storage.Swizzle && !storage.Repack && !storage.Compressed,
                "with no upload swizzle or repack: the framebuffer wrote logical RGBA");

        expect(Gles_Target_Storage_Of(D3DFMT_X8R8G8B8, storage, refusal), "X8R8G8B8 is a target");
        expect(storage.Internal == GL_RGBA8 && storage.Swizzle
                        && storage.Swizzle_Channels[0] == GL_RED
                        && storage.Swizzle_Channels[1] == GL_GREEN
                        && storage.Swizzle_Channels[2] == GL_BLUE
                        && storage.Swizzle_Channels[3] == GL_ONE,
                "an X8 target samples alpha 1 even when its shader wrote a spare alpha");
        expect(Gles_Target_Storage_Of(D3DFMT_X8B8G8R8, storage, refusal),
                "X8B8G8R8 is a target");
        expect(storage.Swizzle && storage.Swizzle_Channels[3] == GL_ONE,
                "and it also reads alpha 1, not the framebuffer's unused channel");

        expect(Gles_Target_Storage_Of(D3DFMT_R5G6B5, storage, refusal), "R5G6B5 is a target");
        expect(storage.Internal == GL_RGB565, "and keeps its 565 channel widths");
        expect(!storage.Swizzle, "with no swizzle");

        expect(Gles_Target_Storage_Of(D3DFMT_A1R5G5B5, storage, refusal), "A1R5G5B5 is a target");
        expect(storage.Internal == GL_RGB5_A1 && !storage.Repack,
                "whose shader RGBA is stored as RGB5_A1 without the upload repack");

        expect(Gles_Target_Storage_Of(D3DFMT_A4R4G4B4, storage, refusal), "A4R4G4B4 is a target");
        expect(storage.Internal == GL_RGBA4 && !storage.Swizzle,
                "whose shader RGBA is stored as RGBA4 without the upload swizzle");
        expect(Gles_Target_Storage_Of(D3DFMT_X4R4G4B4, storage, refusal), "X4R4G4B4 is a target");
        expect(storage.Internal == GL_RGBA4 && storage.Swizzle
                        && storage.Swizzle_Channels[3] == GL_ONE,
                "and its X variant reads alpha 1");
        expect(Gles_Target_Storage_Of(D3DFMT_X1R5G5B5, storage, refusal), "X1R5G5B5 is a target");
        expect(storage.Internal == GL_RGB5_A1 && storage.Swizzle
                        && storage.Swizzle_Channels[3] == GL_ONE,
                "and its X variant reads alpha 1");

        expect(!Gles_Target_Storage_Of(D3DFMT_DXT1, storage, refusal),
                "a compressed format is not a colour attachment");
        expect(!refusal.empty(), "and the refusal says why");
        expect(!Gles_Target_Storage_Of(D3DFMT_L8, storage, refusal),
                "an eight-bit luminance format is not a colour attachment either");
}

void test_the_capability_predicates_match_storage()
{
        const D3DFORMAT textures[] = {
                D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_A8B8G8R8, D3DFMT_X8B8G8R8, D3DFMT_R8G8B8,
                D3DFMT_R5G6B5, D3DFMT_A1R5G5B5, D3DFMT_X1R5G5B5, D3DFMT_A4R4G4B4, D3DFMT_X4R4G4B4,
                D3DFMT_L8, D3DFMT_A8, D3DFMT_A8L8,
                D3DFMT_DXT1, D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5,
        };
        for (unsigned i = 0; i < sizeof(textures) / sizeof(textures[0]); ++i) {
                char what[160];
                Gles_Texture_Storage with_s3tc;
                Gles_Texture_Storage without_s3tc;
                std::string refusal;
                snprintf(what, sizeof(what), "texture format 0x%08x is supported", (unsigned)textures[i]);
                expect(Gles_Texture_Format_Supported(textures[i]), what);
                snprintf(what, sizeof(what), "texture format 0x%08x is stored with S3TC", (unsigned)textures[i]);
                expect(Gles_Texture_Storage_Of(textures[i], true, with_s3tc, refusal), what);
                snprintf(what, sizeof(what), "texture format 0x%08x is stored without S3TC", (unsigned)textures[i]);
                expect(Gles_Texture_Storage_Of(textures[i], false, without_s3tc, refusal), what);
        }

        const D3DFORMAT targets[] = {
                D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_A8B8G8R8, D3DFMT_X8B8G8R8,
                D3DFMT_R5G6B5, D3DFMT_A1R5G5B5, D3DFMT_X1R5G5B5, D3DFMT_A4R4G4B4, D3DFMT_X4R4G4B4,
        };
        for (unsigned i = 0; i < sizeof(targets) / sizeof(targets[0]); ++i) {
                char what[160];
                Gles_Texture_Storage storage;
                std::string refusal;
                snprintf(what, sizeof(what), "render-target format 0x%08x is supported", (unsigned)targets[i]);
                expect(Gles_Target_Format_Supported(targets[i]), what);
                snprintf(what, sizeof(what), "render-target format 0x%08x has storage", (unsigned)targets[i]);
                expect(Gles_Target_Storage_Of(targets[i], storage, refusal), what);
        }

        expect(!Gles_Texture_Format_Supported(D3DFMT_UNKNOWN), "an unknown texture format is not supported");
        expect(!Gles_Texture_Format_Supported(D3DFMT_P8), "a palette texture is not supported");
        expect(!Gles_Texture_Format_Supported(D3DFMT_V8U8), "a bump texture is not supported");
        expect(!Gles_Target_Format_Supported(D3DFMT_L8), "L8 is not a colour target");
        expect(!Gles_Target_Format_Supported(D3DFMT_DXT1), "a compressed texture is not a colour target");
        expect(!Gles_Target_Format_Supported(D3DFMT_R8G8B8), "24-bit RGB is not a colour target");
        expect(!Gles_Target_Format_Supported(D3DFMT_D16), "a depth format is not a colour target");
}

void test_the_extension_list()
{
        const char *list = "GL_EXT_texture_compression_s3tc GL_OES_texture_3D GL_EXT_texture_filter_anisotropic";
        expect(Gles_Extensions_Contain(list, "GL_EXT_texture_compression_s3tc"), "the first name is found");
        expect(Gles_Extensions_Contain(list, "GL_OES_texture_3D"), "a middle name is found");
        expect(Gles_Extensions_Contain(list, "GL_EXT_texture_filter_anisotropic"), "the last name is found");
        expect(!Gles_Extensions_Contain(list, "GL_EXT_texture_compression_astc_ldr"), "a name that is not there is not found");
        expect(!Gles_Extensions_Contain(list, "GL_EXT_texture_compression_s3t"), "and neither is a prefix of one");
        expect(!Gles_Extensions_Contain(list, "GL_EXT_texture_compression_s3tc2"), "nor one of its extensions");
        expect(!Gles_Extensions_Contain("", "GL_EXT_texture_compression_s3tc"), "an empty list has nothing");
        expect(!Gles_Extensions_Contain(NULL, "GL_EXT_texture_compression_s3tc"), "and neither has no list");
}

} // namespace

int main()
{
        test_the_channel_order_is_d3d9_s();
        test_the_luminance_formats_are_not_refused();
        test_the_compressed_formats();
        test_the_mip_plan();
        test_the_additional_d3d9_formats();
        test_the_row_plan();
        test_the_mip_plan_for_non_power_of_two_sizes();
        test_the_dxt_decoder();
        test_the_render_target_storage_is_shader_rgba();
        test_the_capability_predicates_match_storage();
        test_the_extension_list();

        if (g_failures != 0) {
                printf("FAIL %u of %u checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u checks passed\n", g_checks);
        return 0;
}
