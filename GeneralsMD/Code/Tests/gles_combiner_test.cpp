// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The fixed-function combiner as GLSL ES text, checked without a compiler.
**
** D3D9's texture-stage operations have exact meanings that are easy to translate subtly wrong:
** MODULATE2X doubles, ADDSIGNED biases by -0.5, DOTPRODUCT3 remaps both operands from [0,1] to
** [-1,1] before the dot, BLENDDIFFUSEALPHA blends by the vertex alpha.  This test generates one
** stage per operation and reads the expression back, so a change to the translation is visible
** without a phone and without glslang.
*/

#include "GlesProgramText.h"
#include "Platform/D3D9Posix.h"
#include "ffshader.h"
#include "ffvertex.h"

#include <stdio.h>
#include <string.h>
#include <string>

namespace {

unsigned g_checks = 0;
unsigned g_failures = 0;

void expect(bool value, const char *what)
{
        ++g_checks;
        if (!value) {
                ++g_failures;
                printf("FAIL %s\n", what);
        }
}

bool contains(const std::string &text, const char *needle)
{
        return text.find(needle) != std::string::npos;
}

/// Zeroes a description through a void pointer; the structures carry default member initialisers.
void clear(void *memory, size_t bytes)
{
        memset(memory, 0, bytes);
}

bool pixel(FixedFunctionValue colourOp, FixedFunctionValue argument1, FixedFunctionValue argument2,
        FixedFunctionValue alphaOp, std::string &text)
{
        CombinerDescription description;
        clear(&description, sizeof(description));
        description.StageCount = 1;
        description.Stages[0].ColourOperation = colourOp;
        description.Stages[0].ColourArgument0 = D3DTA_CURRENT;
        description.Stages[0].ColourArgument1 = argument1;
        description.Stages[0].ColourArgument2 = argument2;
        description.Stages[0].AlphaOperation = alphaOp;
        description.Stages[0].AlphaArgument0 = D3DTA_TEXTURE;
        description.Stages[0].AlphaArgument1 = D3DTA_DIFFUSE;
        description.Stages[0].AlphaArgument2 = D3DTA_CURRENT;
        description.Stages[0].TextureBound = true;
        description.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_PASSTHRU;
        std::string refusal;
        return Gles_Fixed_Function_Pixel_GLSL(description, text, refusal);
}

void test_colour_operations()
{
        std::string text;
        expect(pixel(D3DTOP_MODULATE2X, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "* 2.0"),
                "MODULATE2X doubles the product");
        expect(pixel(D3DTOP_MODULATE4X, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "* 4.0"),
                "MODULATE4X quadruples the product");
        expect(pixel(D3DTOP_ADDSIGNED, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "- 0.5"),
                "ADDSIGNED biases the sum by -0.5");
        expect(pixel(D3DTOP_ADDSIGNED2X, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "- 0.5") && contains(text, "* 2.0"),
                "ADDSIGNED2X biases then doubles");
        expect(pixel(D3DTOP_SUBTRACT, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, " - "),
                "SUBTRACT subtracts argument 2 from argument 1");
        expect(pixel(D3DTOP_DOTPRODUCT3, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "* 2.0 - 1.0") && contains(text, "dot("),
                "DOTPRODUCT3 remaps both operands to [-1,1] before the dot");
        expect(pixel(D3DTOP_BLENDDIFFUSEALPHA, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "mix(") && contains(text, "vDiffuse.a"),
                "BLENDDIFFUSEALPHA blends by the vertex alpha");
        expect(pixel(D3DTOP_BLENDTEXTUREALPHA, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "mix(") && contains(text, "stageTex.a"),
                "BLENDTEXTUREALPHA blends by the texture alpha");
        expect(pixel(D3DTOP_SELECTARG1, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "stageC1.rgb"),
                "SELECTARG1 takes argument 1");
        expect(pixel(D3DTOP_SELECTARG2, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "stageC2.rgb"),
                "SELECTARG2 takes argument 2");
}

void test_arguments()
{
        std::string text;
        expect(pixel(D3DTOP_MODULATE, D3DTA_TEXTURE | D3DTA_COMPLEMENT, D3DTA_DIFFUSE, D3DTOP_MODULATE, text)
                        && contains(text, "vec4(1.0) -"),
                "D3DTA_COMPLEMENT inverts the argument");
        expect(pixel(D3DTOP_MODULATE, D3DTA_DIFFUSE | D3DTA_ALPHAREPLICATE, D3DTA_TEXTURE, D3DTOP_MODULATE, text)
                        && contains(text, "vec4(("),
                "D3DTA_ALPHAREPLICATE replicates the alpha");
        expect(pixel(D3DTOP_MODULATE, D3DTA_TFACTOR, D3DTA_TEXTURE, D3DTOP_MODULATE, text)
                        && contains(text, "TextureFactor"),
                "D3DTA_TFACTOR reads the texture factor");
        expect(pixel(D3DTOP_MODULATE, D3DTA_SPECULAR, D3DTA_TEXTURE, D3DTOP_MODULATE, text)
                        && contains(text, "vSpecular"),
                "D3DTA_SPECULAR reads the vertex specular");
}

void test_alpha_operations()
{
        std::string text;
        expect(pixel(D3DTOP_MODULATE, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_ADDSIGNED, text)
                        && contains(text, "- 0.5"),
                "the alpha half translates ADDSIGNED too");
        expect(pixel(D3DTOP_MODULATE, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_SELECTARG2, text)
                        && contains(text, "stageA2"),
                "the alpha half translates SELECTARG2");
}

void test_refusals()
{
        std::string text;
        expect(!pixel((FixedFunctionValue)0x7fffffffu, D3DTA_TEXTURE, D3DTA_DIFFUSE, D3DTOP_MODULATE, text),
                "an unknown colour operation is refused");
        expect(!pixel(D3DTOP_MODULATE, D3DTA_TEXTURE, D3DTA_DIFFUSE, (FixedFunctionValue)0x7fffffffu, text),
                "an unknown alpha operation is refused");
}

void test_vertex_diffuse_swizzle()
{
        VertexPipelineDescription description;
        clear(&description, sizeof(description));
        description.FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | (1u << D3DFVF_TEXCOUNT_SHIFT);
        description.StageCount = 1;
        description.Stages[0].TextureCoordinateIndex = 0;
        description.Stages[0].TextureTransformFlags = D3DTTFF_DISABLE;
        std::string text;
        std::string refusal;
        const bool generated = Gles_Fixed_Function_Vertex_GLSL(description, text, refusal);
        expect(generated && contains(text, "aDiffuse.zyxw"),
                "the vertex diffuse swizzles D3DCOLOR's B,G,R,A back to R,G,B,A");
        expect(generated && contains(text, "layout(location = 2) in vec4 aDiffuse"),
                "the diffuse attribute is declared at location 2");
}

} // namespace

int main()
{
        test_colour_operations();
        test_arguments();
        test_alpha_operations();
        test_refusals();
        test_vertex_diffuse_swizzle();

        if (g_failures != 0) {
                printf("FAIL %u of %u combiner checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u combiner checks passed\n", g_checks);
        return 0;
}
