// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The GLES binding policy: which D3D9 formats are stored, which are refused on purpose, and how the
** channels of the packed 16-bit formats are laid out.
**
** The expectations here are derived from the OpenGL ES packed-type definitions and from D3D9's own
** format layouts, not read back out of the table under test.  For GL_UNSIGNED_SHORT_4_4_4_4 the
** first (most significant) four bits are red; D3D9's A4R4G4B4 puts alpha there.  Reading a D3D word
** as a GL word therefore yields (A, R, G, B) in (R, G, B, A) slots, and the swizzle that puts the
** game's channels back is (GREEN, BLUE, ALPHA, RED).  A test that simply copied the implementation's
** swizzle would agree with it even when both were wrong.
*/

#include "GlesState.h"
#include "GlesTexture.h"

#include <stdio.h>
#include <string.h>

namespace {

unsigned g_failures = 0;
unsigned g_checks = 0;

void expect(bool value, const char *what)
{
        ++g_checks;
        if (!value) {
                ++g_failures;
                printf("FAIL %s\n", what);
        }
}

void expect_channels(const Gles_Texture_Storage &storage, GLint r, GLint g, GLint b, GLint a,
        const char *what)
{
        ++g_checks;
        if (!storage.Swizzle || storage.Swizzle_Channels[0] != r || storage.Swizzle_Channels[1] != g
                || storage.Swizzle_Channels[2] != b || storage.Swizzle_Channels[3] != a) {
                ++g_failures;
                printf("FAIL %s: swizzle is {%d,%d,%d,%d}, wanted {%d,%d,%d,%d}\n", what,
                        storage.Swizzle_Channels[0], storage.Swizzle_Channels[1],
                        storage.Swizzle_Channels[2], storage.Swizzle_Channels[3], r, g, b, a);
        }
}

void test_depth_formats()
{
        unsigned bits = 0;
        bool stencil = false;
        expect(Gles_Depth_Format_Bits(D3DFMT_D16, bits, stencil) && bits == 16 && !stencil,
                "D16 is 16 bits, no stencil");
        expect(Gles_Depth_Format_Bits(D3DFMT_D16_LOCKABLE, bits, stencil) && bits == 16 && !stencil,
                "D16_LOCKABLE is the same 16-bit storage");
        expect(Gles_Depth_Format_Bits(D3DFMT_D24X8, bits, stencil) && bits == 24 && !stencil,
                "D24X8 is 24 bits, no stencil");
        expect(Gles_Depth_Format_Bits(D3DFMT_D24S8, bits, stencil) && bits == 24 && stencil,
                "D24S8 is 24 bits with stencil");
        // Refused on purpose: the engine negotiates D24S8 first (Find_Z_Mode), and GLES has no exact
        // integer-32 or 4-bit-stencil storage.  Pinned so the refusal cannot become a silent convert.
        expect(!Gles_Depth_Format_Bits(D3DFMT_D32, bits, stencil), "D32 is refused, not converted");
        expect(!Gles_Depth_Format_Bits(D3DFMT_D24X4S4, bits, stencil), "D24X4S4 is refused");
        expect(!Gles_Depth_Format_Bits(D3DFMT_D15S1, bits, stencil), "D15S1 is refused");
        expect(!Gles_Depth_Format_Bits(D3DFMT_A8R8G8B8, bits, stencil), "a colour format is not depth");
}

void test_bump_formats_are_refused()
{
        // PosixD3D9Caps.cpp promises no bump formats so the engine never builds a bump path on GLES;
        // a V8U8 texture nobody can decode correctly (signed sampling plus D3DTSS_BUMPENVMAT) must
        // stay refused rather than be uploaded with the wrong sign.
        const D3DFORMAT bump[] = { D3DFMT_V8U8, D3DFMT_L6V5U5, D3DFMT_X8L8V8U8, D3DFMT_Q8W8V8U8 };
        for (unsigned i = 0; i < sizeof(bump) / sizeof(bump[0]); ++i) {
                Gles_Texture_Storage storage;
                std::string refusal;
                expect(!Gles_Texture_Storage_Of(bump[i], true, storage, refusal) && !refusal.empty(),
                        "a bump format is refused with a reason");
                expect(!Gles_Texture_Format_Supported(bump[i]),
                        "a bump format is not advertised to the engine");
        }
}

void test_packed_channel_layouts()
{
        Gles_Texture_Storage storage;

        // A8R8G8B8 in memory (little-endian) is B,G,R,A; GL_RGBA reads it as (B,G,R,A).
        std::string refusal;
        expect(Gles_Texture_Storage_Of(D3DFMT_A8R8G8B8, true, storage, refusal)
                        && storage.Internal == GL_RGBA8 && storage.External == GL_RGBA,
                "A8R8G8B8 is uploaded as RGBA8 (GLES has no BGRA upload)");
        expect_channels(storage, GL_BLUE, GL_GREEN, GL_RED, GL_ALPHA, "A8R8G8B8 channel order");
        expect(Gles_Texture_Storage_Of(D3DFMT_X8R8G8B8, true, storage, refusal),
                "X8R8G8B8 is stored");
        expect_channels(storage, GL_BLUE, GL_GREEN, GL_RED, GL_ONE, "X8R8G8B8 forces alpha opaque");

        // A8B8G8R8's memory is already R,G,B,A, so GL_RGBA reads it directly.
        expect(Gles_Texture_Storage_Of(D3DFMT_A8B8G8R8, true, storage, refusal) && !storage.Swizzle,
                "A8B8G8R8 needs no swizzle");
        expect(Gles_Texture_Storage_Of(D3DFMT_X8B8G8R8, true, storage, refusal), "X8B8G8R8 is stored");
        expect_channels(storage, GL_RED, GL_GREEN, GL_BLUE, GL_ONE, "X8B8G8R8 forces alpha opaque");

        // A4R4G4B4's word is (A,R,G,B) high-to-low; GL's 4_4_4_4 word is (R,G,B,A) high-to-low.
        expect(Gles_Texture_Storage_Of(D3DFMT_A4R4G4B4, true, storage, refusal)
                        && storage.Internal == GL_RGBA4 && storage.Type == GL_UNSIGNED_SHORT_4_4_4_4,
                "A4R4G4B4 is a 4_4_4_4 word");
        expect_channels(storage, GL_GREEN, GL_BLUE, GL_ALPHA, GL_RED, "A4R4G4B4 channel order");

        // A1R5G5B5 is repacked into GL's bit order, so it needs no sampler swizzle.
        expect(Gles_Texture_Storage_Of(D3DFMT_A1R5G5B5, true, storage, refusal) && storage.Repack
                        && !storage.OpaqueAlpha && !storage.Swizzle,
                "A1R5G5B5 is repacked into GL's 5_5_5_1 order");
        expect(Gles_Texture_Storage_Of(D3DFMT_X1R5G5B5, true, storage, refusal) && storage.Repack
                        && storage.OpaqueAlpha,
                "X1R5G5B5 is repacked and its unused alpha forced opaque");

        // R5G6B5 has the same bit order in both APIs, so no swizzle.
        expect(Gles_Texture_Storage_Of(D3DFMT_R5G6B5, true, storage, refusal)
                        && storage.Internal == GL_RGB565 && !storage.Swizzle,
                "R5G6B5 needs no swizzle");

        // Luminance and alpha formats are expanded to the channels D3D9's sampler returns.
        expect(Gles_Texture_Storage_Of(D3DFMT_L8, true, storage, refusal), "L8 is stored");
        expect_channels(storage, GL_RED, GL_RED, GL_RED, GL_ONE, "L8 is (l,l,l,1)");
        expect(Gles_Texture_Storage_Of(D3DFMT_A8, true, storage, refusal), "A8 is stored");
        expect_channels(storage, GL_ZERO, GL_ZERO, GL_ZERO, GL_RED, "A8 is (0,0,0,a)");
        expect(Gles_Texture_Storage_Of(D3DFMT_A8L8, true, storage, refusal), "A8L8 is stored");
        expect_channels(storage, GL_RED, GL_RED, GL_RED, GL_GREEN, "A8L8 is (l,l,l,a)");
}

void test_supported_agrees_with_storage()
{
        const D3DFORMAT known[] = { D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_A4R4G4B4,
                D3DFMT_A1R5G5B5, D3DFMT_R5G6B5, D3DFMT_L8, D3DFMT_A8, D3DFMT_A8L8, D3DFMT_DXT1,
                D3DFMT_DXT5 };
        for (unsigned i = 0; i < sizeof(known) / sizeof(known[0]); ++i) {
                Gles_Texture_Storage storage;
                std::string refusal;
                const bool stored = Gles_Texture_Storage_Of(known[i], true, storage, refusal);
                expect(stored && Gles_Texture_Format_Supported(known[i]),
                        "a stored format is also advertised");
        }
}

} // namespace

int main()
{
        test_depth_formats();
        test_bump_formats_are_refused();
        test_packed_channel_layouts();
        test_supported_agrees_with_storage();

        if (g_failures != 0) {
                printf("FAIL %u of %u binding-policy checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u binding-policy checks passed\n", g_checks);
        return 0;
}
