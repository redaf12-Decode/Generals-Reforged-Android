// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Host tests for the fixed-function vertex program's texture coordinates.
**
** The generator is a string builder over a VertexPipelineDescription, so the whole of it - every
** generation mode, every coordinate width, every transform - can be generated here and read, with no
** device and no driver in the way.  What is pinned:
**
**   - the padding D3D9 applies to a coordinate before the texture matrix.  A two-component set is
**     (u, v, 1, 0), which is what the engine's own scrolling mappers are written for (their scroll
**     sits in the matrix's third row, mapper.cpp: "According to the docs this should work since its
**     2D"), and a three-component one is (x, y, z, 1).  Padded (u, v, 0, 1) the scroll is multiplied
**     by zero and every scrolling texture stands still - the bug this test was written for, and the
**     same one the reference port fixed for its tank treads.
**
**   - the coordinate widths the FVF declares, not a blanket vec2: a one-float set is a float and a
**     four-float one a vec4, in the input declaration and in the byte offsets alike.
**
**   - the three generated modes D3D9 defines - camera-space position, normal and reflection vector -
**     the missing-set case that reads zeroes, the projected divide, and a refusal for the one mode
**     this backend does not carry (sphere mapping) rather than a silent wrong answer.
**
**   - the text compiles.  With a directory argument the test writes every generated program into it
**     and run_gles_texcoord_test.sh puts each through glslangValidator as GLSL ES 3.10.
*/

#include "GlesProgramText.h"
#include "GlesTexCoord.h"

#include "Platform/D3D9Posix.h"
#include "ffshader.h"
#include "ffvertex.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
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

void expect_text(const std::string &text, const char *needle, const char *what)
{
        ++g_checks;
        if (text.find(needle) == std::string::npos) {
                ++g_failures;
                printf("FAIL %s\n      missing: %s\n", what, needle);
        }
}

void expect_no_text(const std::string &text, const char *needle, const char *what)
{
        ++g_checks;
        if (text.find(needle) != std::string::npos) {
                ++g_failures;
                printf("FAIL %s\n      present: %s\n", what, needle);
        }
}

/// Zeroes a description through a void pointer: the descriptions carry default member initialisers, so
/// gcc's -Wclass-memaccess flags a memset on the object itself, and the point here is exactly to start
/// from the bytes a real description starts from.  Only the fields the test sets are read.
void clear(void *memory, size_t bytes)
{
        memset(memory, 0, bytes);
}

/// An FVF whose position is XYZ, with the given colours and the given coordinate widths, widest first.
RenderUInt32 fvf_of(unsigned sets, const unsigned *widths, bool normal, bool diffuse)
{
        RenderUInt32 fvf = D3DFVF_XYZ;
        if (normal) fvf |= D3DFVF_NORMAL;
        if (diffuse) fvf |= D3DFVF_DIFFUSE;
        fvf |= ((RenderUInt32)sets << D3DFVF_TEXCOUNT_SHIFT);
        for (unsigned set = 0; set < sets; ++set) {
                const unsigned bits = widths[set] == 1 ? 3u : widths[set] == 2 ? 0u : widths[set] == 3 ? 1u : 2u;
                fvf |= bits << (16 + set * 2);
        }
        return fvf;
}

/// A description of `stages` stages, each passing its own set through with no transform.
VertexPipelineDescription vertex_of(RenderUInt32 fvf, unsigned stages)
{
        VertexPipelineDescription description;
        clear(&description, sizeof(description));
        description.FVF = fvf;
        description.StageCount = stages;
        for (unsigned stage = 0; stage < stages; ++stage) {
                description.Stages[stage].TextureCoordinateIndex = stage;
                description.Stages[stage].TextureTransformFlags = D3DTTFF_DISABLE;
        }
        return description;
}

bool vertex_text(const VertexPipelineDescription &description, std::string &text)
{
        std::string refusal;
        if (!Gles_Fixed_Function_Vertex_GLSL(description, text, refusal)) {
                printf("      refused: %s\n", refusal.c_str());
                return false;
        }
        return true;
}

void test_the_rules()
{
        using namespace GlesTexCoord;
        expect(Mode_Of(D3DTSS_TCI_PASSTHRU | 3) == PASSTHROUGH, "set 3 is a passthrough coordinate");
        expect(Mode_Of(D3DTSS_TCI_CAMERASPACEPOSITION | 1) == CAMERA_POSITION, "a camera-space position");
        expect(Mode_Of(D3DTSS_TCI_CAMERASPACENORMAL) == CAMERA_NORMAL, "a camera-space normal");
        expect(Mode_Of(D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR) == CAMERA_REFLECTION, "a reflection vector");
        expect(Mode_Of(D3DTSS_TCI_SPHEREMAP) == UNSUPPORTED, "sphere mapping is not carried");
        expect(Set_Of(D3DTSS_TCI_CAMERASPACEPOSITION | 2) == 2, "the set is the low half of the index");

        expect(Count_Of(D3DTTFF_DISABLE) == 0, "a disabled transform names no components");
        expect(Count_Of(D3DTTFF_COUNT1) == 1, "COUNT1 is one component");
        expect(Count_Of(D3DTTFF_COUNT2) == 2, "COUNT2 is two");
        expect(Count_Of(D3DTTFF_COUNT3 | D3DTTFF_PROJECTED) == 3, "the projected flag is not a count");
        expect(Projected(D3DTTFF_COUNT3 | D3DTTFF_PROJECTED), "COUNT3 | PROJECTED projects");
        expect(!Projected(D3DTTFF_COUNT2), "COUNT2 alone does not");

        // The FVF packs the width as two bits: 0 two floats, 1 three, 2 four, 3 one.
        const unsigned widths[4] = { 2, 3, 4, 1 };
        const RenderUInt32 fvf = fvf_of(4, widths, false, true);
        expect(Set_Count(fvf) == 4, "four coordinate sets");
        expect(Set_Size(fvf, 0) == 2, "the first set is two floats");
        expect(Set_Size(fvf, 1) == 3, "the second is three");
        expect(Set_Size(fvf, 2) == 4, "the third is four");
        expect(Set_Size(fvf, 3) == 1, "the fourth is one");
        expect(Set_Size(fvf, 4) == 0, "a set the format has not got is no set");

        // XYZ (12) + diffuse (4) + the widths, in order.
        expect(Set_Base(fvf) == 16, "the base is the position and the colour");
        expect(Set_Offset(fvf, 0) == 16, "set 0 starts after the colour");
        expect(Set_Offset(fvf, 1) == 24, "set 1 starts two floats after set 0");
        expect(Set_Offset(fvf, 2) == 36, "set 2 starts three floats after set 1");
        expect(Set_Offset(fvf, 3) == 52, "set 3 starts four floats after set 2");
        expect(Stride(fvf) == 56, "the stride is everything the format declares");

        expect(Used(0, 4) == 4, "without a transform every component is the vertex's");
        expect(Used(2, 4) == 2, "COUNT2 takes two of four");
        expect(Used(3, 2) == 2, "a count wider than the set takes what there is");
        expect(strcmp(Tail(1), ", 1.0, 0.0, 0.0") == 0, "one component pads (1, 0, 0)");
        expect(strcmp(Tail(2), ", 1.0, 0.0") == 0, "two components pad (1, 0)");
        expect(strcmp(Tail(3), ", 1.0") == 0, "three components pad (1)");
        expect(strcmp(Tail(4), "") == 0, "four components pad nothing");
        expect(strcmp(Type_Name(1), "float") == 0, "a one-float set is a float");
        expect(strcmp(Type_Name(2), "vec2") == 0, "a two-float set is a vec2");
        expect(strcmp(Type_Name(3), "vec3") == 0, "a three-float set is a vec3");
        expect(strcmp(Type_Name(4), "vec4") == 0, "a four-float set is a vec4");
}

void test_every_width_is_declared_as_the_fvf_says()
{
        const unsigned widths[4] = { 2, 3, 4, 1 };
        const RenderUInt32 fvf = fvf_of(4, widths, false, true);
        std::string text;
        expect(vertex_text(vertex_of(fvf, 4), text), "a four-set format is carried");
        expect_text(text, "layout(location = 4) in vec2 aTexCoord0;", "set 0 is declared vec2");
        expect_text(text, "layout(location = 5) in vec3 aTexCoord1;", "set 1 is declared vec3");
        expect_text(text, "layout(location = 6) in vec4 aTexCoord2;", "set 2 is declared vec4");
        expect_text(text, "layout(location = 7) in float aTexCoord3;", "set 3 is declared float");
        expect_no_text(text, "in vec2 aTexCoord1;", "no set is declared wider or narrower than it is");
}

void test_the_padding_is_the_one_the_texture_matrices_are_written_for()
{
        // A two-float set through a transform: (u, v, 1, 0), the third row's translate reaching it.
        const unsigned two[1] = { 2 };
        VertexPipelineDescription description = vertex_of(fvf_of(1, two, false, true), 1);
        description.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        std::string text;
        expect(vertex_text(description, text), "a transformed two-float set is carried");
        expect_text(text, "vec4 generated0 = vec4(aTexCoord0, 1.0, 0.0);", "a two-float set pads (u, v, 1, 0)");
        expect_no_text(text, "vec4(aTexCoord0, 0.0, 1.0)", "and never (u, v, 0, 1), which leaves every scroll at zero");
        expect_text(text, "generated0 = mul_rows(TextureMatrix[0], generated0);", "the stage matrix is applied");
        expect_text(text, "dot(vec4(rows[0].x, rows[1].x, rows[2].x, rows[3].x), v)",
                "the row-vector product transposes the stored rows");
        expect_no_text(text, "dot(rows[0], v)", "the stored rows are not applied as column vectors");
        expect_no_text(text, "generated0.xy /=", "a transform that is not projected does not divide");

        // Four floats under COUNT2: only the first two are named, and the same padding follows.
        const unsigned four[1] = { 4 };
        description = vertex_of(fvf_of(1, four, false, true), 1);
        description.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        expect(vertex_text(description, text), "a transformed four-float set is carried");
        expect_text(text, "vec4 generated0 = vec4(aTexCoord0.xy, 1.0, 0.0);", "COUNT2 takes two of four and pads (1, 0)");

        // Three floats under COUNT3: (x, y, z, 1).
        const unsigned three[1] = { 3 };
        description = vertex_of(fvf_of(1, three, false, true), 1);
        description.Stages[0].TextureTransformFlags = D3DTTFF_COUNT3;
        expect(vertex_text(description, text), "a transformed three-float set is carried");
        expect_text(text, "vec4 generated0 = vec4(aTexCoord0, 1.0);", "a three-float set pads (x, y, z, 1)");

        // One float under COUNT1: (u, 1, 0, 0).
        const unsigned one[1] = { 1 };
        description = vertex_of(fvf_of(1, one, false, true), 1);
        description.Stages[0].TextureTransformFlags = D3DTTFF_COUNT1;
        expect(vertex_text(description, text), "a transformed one-float set is carried");
        expect_text(text, "vec4 generated0 = vec4(aTexCoord0, 1.0, 0.0, 0.0);", "a one-float set pads (u, 1, 0, 0)");

        // No transform at all: the coordinate is passed through, padded the same way.
        description = vertex_of(fvf_of(1, two, false, true), 1);
        expect(vertex_text(description, text), "an untransformed set is carried");
        expect_text(text, "vec4 generated0 = vec4(aTexCoord0, 1.0, 0.0);", "an untransformed two-float set pads alike");
        expect_text(text, "vTexCoord0 = vec2(generated0.x, mix(generated0.y, 1.0 - generated0.y, GlesStageVFlip[0]));",
                "the stage output is the first two components, with V flipped for a framebuffer-written texture");
}

void test_the_generated_modes()
{
        const unsigned two[2] = { 2, 2 };
        const RenderUInt32 fvf = fvf_of(2, two, true, true);
        std::string text;

        VertexPipelineDescription position = vertex_of(fvf, 1);
        position.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACEPOSITION | 0;
        position.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        expect(vertex_text(position, text), "a camera-space position is carried");
        expect_text(text, "vec3 cameraCoord0 = viewPosition.xyz;", "the position comes from the camera-space vertex");
        expect_text(text, "vec4 generated0 = vec4(cameraCoord0, 1.0);", "a COUNT2 camera coordinate keeps w = 1 so the texture matrix translation applies");
        expect_text(text, "generated0 = mul_rows(TextureMatrix[0], generated0);", "and still goes through the stage matrix");
        expect_no_text(text, "texCoordNormal", "and needs no normal");

        VertexPipelineDescription normal = vertex_of(fvf, 1);
        normal.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACENORMAL | 0;
        normal.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        expect(vertex_text(normal, text), "a camera-space normal is carried");
        expect_text(text, "vec3 texCoordNormal = normalize(mul_rows(NormalTransform, vec4(aNormal, 0.0)).xyz);",
                "the normal is transformed with the row-vector product");
        expect_text(text, "vec4 generated0 = vec4(cameraCoord0, 1.0);", "the coordinate is that normal with w = 1");

        VertexPipelineDescription reflection = normal;
        reflection.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR | 0;
        reflection.LocalViewer = true;
        expect(vertex_text(reflection, text), "a reflection vector is carried");
        expect_text(text, "reflect(normalize(viewPosition.xyz), texCoordNormal)", "with the local viewer the eye is the vertex's");

        reflection.LocalViewer = false;
        expect(vertex_text(reflection, text), "a reflection vector without the local viewer is carried");
        expect_text(text, "reflect(vec3(0.0, 0.0, 1.0), texCoordNormal)",
                "without it -E is D3D9's fixed (0, 0, 1)");

        // A format without normals still draws, from the same (0, 0, 1) the reference D3D9 program uses.
        VertexPipelineDescription nonormal = vertex_of(fvf_of(1, two, false, true), 1);
        nonormal.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACENORMAL | 0;
        expect(vertex_text(nonormal, text), "a normal coordinate on a format without normals is carried");
        expect_text(text, "vec3 texCoordNormal = vec3(0.0, 0.0, 1.0);", "and falls back to (0, 0, 1)");

        // A set the format has not got reads zeroes, as D3D9 does - a shadow quad has a stage and no
        // coordinates in its vertices, and refusing left 202 draws a match out of the picture.
        VertexPipelineDescription missing = vertex_of(fvf_of(1, two, false, true), 2);
        missing.Stages[1].TextureCoordinateIndex = 3;
        expect(vertex_text(missing, text), "a stage naming a set the format has not got is carried");
        expect_text(text, "vec4 generated1 = vec4(0.0, 0.0, 0.0, 1.0);", "and reads zeroes");

        // Sphere mapping is the one mode D3D9 defines and this backend does not carry: refuse it with the
        // mode in the reason rather than generate a wrong coordinate.
        VertexPipelineDescription sphere = vertex_of(fvf, 1);
        sphere.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_SPHEREMAP | 0;
        std::string refusal;
        std::string unused;
        expect(!Gles_Fixed_Function_Vertex_GLSL(sphere, unused, refusal), "sphere mapping is refused");
        expect(refusal.find("0x00040000") != std::string::npos, "and the refusal names the mode");
}

void test_the_projection()
{
        const unsigned two[2] = { 2, 2 };
        VertexPipelineDescription description = vertex_of(fvf_of(2, two, false, true), 1);
        description.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACEPOSITION | 0;
        description.Stages[0].TextureTransformFlags = D3DTTFF_COUNT3 | D3DTTFF_PROJECTED;
        std::string text;
        expect(vertex_text(description, text), "a projected camera-space position is carried");
        expect_text(text, "generated0.xy /= max(generated0.z, 0.0001);", "the projection divides by the third component");
        expect_text(text, "vTexCoord0 = vec2(generated0.x, mix(generated0.y, 1.0 - generated0.y, GlesStageVFlip[0]));",
                "and the stage output follows the divide");

        // The divide is emitted after the matrix, or it would divide the coordinate the matrix has not
        // produced yet.
        const size_t matrix = text.find("mul_rows(TextureMatrix[0]");
        const size_t divide = text.find("generated0.xy /=");
        expect(matrix != std::string::npos && divide != std::string::npos && matrix < divide,
                "the matrix is applied before the divide");
}

/// A framebuffer-written texture is GL-ordered (v=0 at the bottom); the engine's D3D9 coordinates
/// put v=0 at the top.  The vertex program carries the device's per-stage flip so the fixed-function
/// copy, bloom and cross-fade do not present the scene upside down.
void test_render_target_v_flip()
{
        const unsigned two[2] = { 2, 2 };
        VertexPipelineDescription description = vertex_of(fvf_of(2, two, false, true), 2);
        description.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        std::string text;
        expect(vertex_text(description, text), "a two-stage draw is carried");
        expect_text(text, "uniform vec4 GlesStageVFlip;",
                "the vertex program declares the device's per-stage V flip");
        expect_text(text, "vTexCoord0 = vec2(generated0.x, mix(generated0.y, 1.0 - generated0.y, GlesStageVFlip[0]));",
                "stage 0's V is flipped when the device says its texture is framebuffer-written");
        expect_text(text, "vTexCoord1 = vec2(generated1.x, mix(generated1.y, 1.0 - generated1.y, GlesStageVFlip[1]));",
                "stage 1 has its own lane");
        const size_t transform = text.find("generated0 = mul_rows(TextureMatrix[0]");
        const size_t flip = text.find("vTexCoord0 = vec2(");
        expect(transform != std::string::npos && flip != std::string::npos && transform < flip,
                "the flip is applied after the texture transform, so it describes storage, not the transform");
}

/// D3D9's row-vector product, written independently of the generated GLSL.  The generated
/// mul_rows() is checked against this formula below, so a transposed dot product fails here even
/// when the shader still compiles.
void row_vector_product(const float matrix[4][4], const float vector[4], float result[4])
{
        for (unsigned column = 0; column < 4; ++column) {
                result[column] = vector[0] * matrix[0][column] + vector[1] * matrix[1][column]
                        + vector[2] * matrix[2][column] + vector[3] * matrix[3][column];
        }
}

void test_the_clip_space_depth_is_converted()
{
        const unsigned two[2] = { 2, 2 };
        VertexPipelineDescription description = vertex_of(fvf_of(2, two, false, true), 1);
        std::string text;
        expect(vertex_text(description, text), "an ordinary terrain-like draw is carried");
        expect_text(text, "gl_Position.z = gl_Position.z * 2.0 - gl_Position.w;",
                "D3D's [0,1] clip depth becomes GL's [-1,1] clip depth");
        expect_text(text, "return vec4(dot(vec4(rows[0].x, rows[1].x, rows[2].x, rows[3].x), v),",
                "the row-vector product reads the matrix's first column");
        expect_text(text, "dot(vec4(rows[0].w, rows[1].w, rows[2].w, rows[3].w), v));",
                "and its fourth column, not its fourth row");

        // A left-handed D3D projection: near and far map to clip z 0 and w, so the unmodified
        // product puts them at NDC 0 and 1.  After the emitted conversion they must be -1 and 1.
        const float nearPlane = 1.0f, farPlane = 100.0f;
        const float projection[4][4] = {
                { 1.0f, 0.0f, 0.0f, 0.0f },
                { 0.0f, 1.0f, 0.0f, 0.0f },
                { 0.0f, 0.0f, farPlane / (farPlane - nearPlane), 1.0f },
                { 0.0f, 0.0f, -nearPlane * farPlane / (farPlane - nearPlane), 0.0f }
        };
        const float nearPoint[4] = { 0.0f, 0.0f, nearPlane, 1.0f };
        const float farPoint[4] = { 0.0f, 0.0f, farPlane, 1.0f };
        float nearClip[4], farClip[4];
        row_vector_product(projection, nearPoint, nearClip);
        row_vector_product(projection, farPoint, farClip);
        expect(fabsf(nearClip[2]) < 1e-5f && fabsf(nearClip[3] - nearPlane) < 1e-5f,
                "D3D's near plane has clip z zero, not minus w");
        expect(fabsf(farClip[2] - farClip[3]) < 1e-5f, "D3D's far plane has clip z equal to w");
        expect(fabsf((nearClip[2] * 2.0f - nearClip[3]) / nearClip[3] + 1.0f) < 1e-5f,
                "the emitted conversion puts the near plane at GL's -1");
        expect(fabsf((farClip[2] * 2.0f - farClip[3]) / farClip[3] - 1.0f) < 1e-5f,
                "and the far plane at GL's +1");
}

CombinerDescription combiner_of(unsigned stages);
bool pixel_text(const CombinerDescription &description, std::string &text);

void test_terrain_two_pass_texture_state()
{
        // TerrainShader2Stage pass 0: texture * diffuse, alpha disabled.
        CombinerDescription pass0 = combiner_of(1);
        pass0.Stages[0].ColourArgument1 = D3DTA_TEXTURE;
        pass0.Stages[0].ColourArgument2 = D3DTA_DIFFUSE;
        pass0.Stages[0].AlphaOperation = D3DTOP_DISABLE;
        std::string text;
        expect(pixel_text(pass0, text), "the terrain base pass is carried");
        expect_text(text, "current.rgb = clamp((stageC1.rgb * stageC2.rgb), 0.0, 1.0);",
                "the base texture modulates the baked diffuse light");
        expect_text(text, "current.a = clamp(current.a, 0.0, 1.0);",
                "the base pass leaves the diffuse alpha alone");

        // TerrainShader2Stage pass 1: the alpha texture modulates the diffuse alpha, then blends.
        CombinerDescription pass1 = combiner_of(1);
        pass1.Stages[0].ColourArgument1 = D3DTA_TEXTURE;
        pass1.Stages[0].ColourArgument2 = D3DTA_DIFFUSE;
        pass1.Stages[0].AlphaOperation = D3DTOP_MODULATE;
        pass1.Stages[0].AlphaArgument1 = D3DTA_TEXTURE;
        pass1.Stages[0].AlphaArgument2 = D3DTA_CURRENT;
        expect(pixel_text(pass1, text), "the terrain alpha pass is carried");
        expect_text(text, "current.a = clamp((stageA1 * stageA2), 0.0, 1.0);",
                "the alpha texture multiplies the diffuse alpha");

        // Pass 1 reads UV set 1; the vertex generator must carry the set the stage names.
        const unsigned two[2] = { 2, 2 };
        VertexPipelineDescription vertex = vertex_of(fvf_of(2, two, false, true), 1);
        vertex.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_PASSTHRU | 1;
        expect(vertex_text(vertex, text), "a terrain pass reading UV set 1 is carried");
        expect_text(text, "vec4 generated0 = vec4(aTexCoord1, 1.0, 0.0);",
                "the second terrain UV set is read as a two-component coordinate");
        expect_text(text, "vTexCoord0 = vec2(generated0.x, mix(generated0.y, 1.0 - generated0.y, GlesStageVFlip[0]));",
                "and reaches the alpha pass");
}

void test_normalization_and_range_fog()
{
        const unsigned two[1] = { 2 };
        VertexPipelineDescription description = vertex_of(fvf_of(1, two, true, true), 1);
        description.LightingEnabled = true;
        description.NormalizeNormals = false;
        description.FogEnabled = true;
        description.FogVertexMode = D3DFOG_LINEAR;
        description.RangeFog = false;
        std::string text;
        expect(vertex_text(description, text), "a lit fogged draw is carried");
        expect_text(text, "normal = normalize(mul_rows(NormalTransform, vec4(aNormal, 0.0)).xyz);",
                "the lighting normal is normalized like the Vulkan reference");
        expect_text(text, "float fogDepth = viewPosition.z;", "ordinary vertex fog uses D3D9's positive camera-space z");
        expect_no_text(text, "float fogDepth = length(viewPosition.xyz);", "and not the range form");

        description.NormalizeNormals = true;
        expect(vertex_text(description, text), "a normalized lit draw is carried");
        expect_text(text, "normal = normalize(mul_rows(NormalTransform, vec4(aNormal, 0.0)).xyz);",
                "the lighting normal stays normalized with NORMALIZENORMALS on");

        description.RangeFog = true;
        expect(vertex_text(description, text), "a range-fogged draw is carried");
        expect_text(text, "float fogDepth = length(viewPosition.xyz);", "RANGEFOGENABLE uses the distance from the eye");
        expect_no_text(text, "float fogDepth = viewPosition.z;", "and not camera-space z");

        description.LocalViewer = false;
        expect(vertex_text(description, text), "a fixed-eye lit draw is carried");
        expect_text(text, "vec3 eye = vec3(0.0, 0.0, -1.0);", "the non-local viewer is D3D9's fixed (0, 0, -1)");
}

void test_a_pretransformed_draw_is_carried()
{
        VertexPipelineDescription description = vertex_of(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | (1u << D3DFVF_TEXCOUNT_SHIFT), 1);
        description.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        std::string text;
        expect(vertex_text(description, text), "a pretransformed draw with a texture transform is carried");
        expect_text(text, "vec4 generated0 = vec4(aTexCoord0, 1.0, 0.0);", "and its coordinate is padded the same way");
        expect_text(text, "position.xy - ViewportInverse.zw - vec2(0.5)",
                "the viewport origin and the D3D half-pixel are removed before the divide");
        expect_text(text, "(position.z * 2.0 - 1.0) * w", "D3D's [0,1] depth becomes GL clip-space z");

        description.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACENORMAL | 0;
        expect(vertex_text(description, text), "a pretransformed draw with a generated normal is carried");
        expect_text(text, "vec3 texCoordNormal = vec3(0.0, 0.0, 1.0);", "and uses the fallback normal, the attribute being absent");
}

CombinerDescription combiner_of(unsigned stages)
{
        CombinerDescription description;
        clear(&description, sizeof(description));
        description.StageCount = stages;
        for (unsigned stage = 0; stage < stages; ++stage) {
                description.Stages[stage].ColourOperation = D3DTOP_MODULATE;
                description.Stages[stage].ColourArgument1 = D3DTA_TEXTURE;
                description.Stages[stage].ColourArgument2 = D3DTA_CURRENT;
                description.Stages[stage].AlphaOperation = D3DTOP_SELECTARG1;
                description.Stages[stage].AlphaArgument1 = D3DTA_TEXTURE;
                description.Stages[stage].TextureBound = true;
        }
        return description;
}

bool pixel_text(const CombinerDescription &description, std::string &text)
{
        std::string refusal;
        if (!Gles_Fixed_Function_Pixel_GLSL(description, text, refusal)) {
                printf("      refused: %s\n", refusal.c_str());
                return false;
        }
        return true;
}

// The first draw on the Adreno device was FVF 0x252: XYZ, a normal, a diffuse colour and two
// two-float texture-coordinate sets, 44 bytes a vertex.  The offsets are the ones D3D9's FVF order
// names, and a layout that reads the second set at the diffuse colour's bytes draws corrupted menus.
void test_fvf_0x252_layout()
{
        const RenderUInt32 fvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | (2u << D3DFVF_TEXCOUNT_SHIFT);
        expect(fvf == 0x252, "the device's first draw FVF is 0x252");
        expect(GlesTexCoord::Set_Count(fvf) == 2, "it carries two texture-coordinate sets");
        expect(GlesTexCoord::Set_Size(fvf, 0) == 2 && GlesTexCoord::Set_Size(fvf, 1) == 2,
                "both sets are two floats");
        expect(GlesTexCoord::Set_Offset(fvf, 0) == 28,
                "the first set follows XYZ (12), the normal (12) and diffuse (4)");
        expect(GlesTexCoord::Set_Offset(fvf, 1) == 36, "the second set follows the first");
        expect(GlesTexCoord::Stride(fvf) == 44, "the vertex is 44 bytes, as the stream stride says");
}

void test_point_size()
{
        std::string text;
        VertexPipelineDescription points = vertex_of(
                D3DFVF_XYZ | D3DFVF_PSIZE | D3DFVF_DIFFUSE | (1u << D3DFVF_TEXCOUNT_SHIFT), 1);
        expect(vertex_text(points, text), "a point-size vertex is carried");
        expect_text(text, "layout(location = 8) in float aPointSize;", "as its own attribute");
        expect_text(text, "gl_PointSize = clamp(aPointSize, PointSize.y, PointSize.z);",
                "and drives gl_PointSize with the D3D9 size limits");

        VertexPipelineDescription plain = vertex_of(
                D3DFVF_XYZ | D3DFVF_DIFFUSE | (1u << D3DFVF_TEXCOUNT_SHIFT), 1);
        expect(vertex_text(plain, text), "a vertex without a point size is carried");
        expect_no_text(text, "aPointSize", "and has no point-size attribute");
        expect_text(text, "clamp(PointSize.x, PointSize.y, PointSize.z)",
                "and uses the D3DRS_POINTSIZE constant");
}

void test_combiner_operations()
{
        CombinerDescription description = combiner_of(2);
        std::string text;
        expect(pixel_text(description, text), "a two-stage combiner is carried");
        expect_text(text, "current.rgb = clamp(", "every stage clamps its colour result");
        expect_text(text, "current.a = clamp(", "every stage clamps its alpha result");

        // The operations the GLES caps advertise must all be generated, not refused.
        description.Stages[0].ColourOperation = D3DTOP_MODULATEALPHA_ADDCOLOR;
        description.Stages[0].ColourArgument1 = D3DTA_TEXTURE;
        description.Stages[0].ColourArgument2 = D3DTA_CURRENT;
        expect(pixel_text(description, text), "MODULATEALPHA_ADDCOLOR is carried");
        expect_text(text, "stageC1.rgb + stageC1.a * stageC2.rgb", "and uses the D3D9 formula");

        description.Stages[0].ColourOperation = D3DTOP_BLENDTEXTUREALPHAPM;
        expect(pixel_text(description, text), "BLENDTEXTUREALPHAPM is carried");
        expect_text(text, "stageC1.rgb + stageC2.rgb * (1.0 - stageTex.a)", "and is premultiplied");

        description.Stages[0].ColourOperation = D3DTOP_DOTPRODUCT3;
        description.Stages[0].ColourArgument1 = D3DTA_TEXTURE;
        description.Stages[0].ColourArgument2 = D3DTA_CURRENT;
        expect(pixel_text(description, text), "DOTPRODUCT3 is carried");
        expect_text(text, "dot((stageC1).rgb * 2.0 - 1.0, (stageC2).rgb * 2.0 - 1.0)",
                "the operands are remapped to signed values");
        expect_text(text, "clamp(dot((stageC1).rgb", "and the dot is saturated");

        description.Stages[0].ColourOperation = D3DTOP_MULTIPLYADD;
        description.Stages[0].ColourArgument0 = D3DTA_CURRENT;
        description.Stages[0].ColourArgument1 = D3DTA_TEXTURE;
        description.Stages[0].ColourArgument2 = D3DTA_CURRENT;
        expect(pixel_text(description, text), "MULTIPLYADD is carried");
        expect_text(text, "stageC0.rgb + stageC1.rgb * stageC2.rgb", "with x0 + x1*x2, not x2 + x0*x1");

        description.Stages[0].ResultArgument = D3DTA_TEMP;
        expect(pixel_text(description, text), "a stage that writes TEMP is carried");
        expect_text(text, "zhTemp = vec4(", "into the temporary rather than CURRENT");

        description.Stages[0].ResultArgument = D3DTA_CURRENT;
        description.Stages[0].ColourOperation = D3DTOP_MODULATE;
        description.Stages[0].AlphaOperation = D3DTOP_DISABLE;
        expect(pixel_text(description, text), "a disabled alpha operation is carried");
        expect_text(text, "current.a = clamp(current.a, 0.0, 1.0);", "and keeps the previous alpha");

        description.Stages[0].ColourOperation = D3DTOP_DISABLE;
        expect(pixel_text(description, text), "a disabled colour operation is carried");
        expect_text(text, "current.rgb = clamp(current.rgb, 0.0, 1.0);", "and keeps the previous colour");
}

void test_the_complete_fvf_matrix()
{
        const unsigned widths[4] = { 2, 3, 4, 1 };
        const RenderUInt32 positions[2] = { D3DFVF_XYZ, D3DFVF_XYZRHW };
        for (unsigned p = 0; p < 2; ++p) {
                for (unsigned flags = 0; flags < 16; ++flags) {
                        RenderUInt32 fvf = positions[p];
                        if (flags & 1) fvf |= D3DFVF_NORMAL;
                        if (flags & 2) fvf |= D3DFVF_PSIZE;
                        if (flags & 4) fvf |= D3DFVF_DIFFUSE;
                        if (flags & 8) fvf |= D3DFVF_SPECULAR;
                        for (unsigned sets = 0; sets <= 4; ++sets) {
                                RenderUInt32 format = fvf | (sets << D3DFVF_TEXCOUNT_SHIFT);
                                for (unsigned set = 0; set < sets; ++set) {
                                        const unsigned bits = widths[set] == 1 ? 3u : widths[set] == 2 ? 0u
                                                : widths[set] == 3 ? 1u : 2u;
                                        format |= bits << (16 + set * 2);
                                }
                                VertexPipelineDescription description = vertex_of(format, sets);
                                std::string text;
                                expect(vertex_text(description, text), "every XYZ/XYZRHW colour and coordinate combination is carried");
                                if (sets == 0) {
                                        expect_no_text(text, "in vec2 aTexCoord", "a format with no coordinate set declares none");
                                } else {
                                        char declaration[64];
                                        snprintf(declaration, sizeof(declaration), "layout(location = 4) in %s aTexCoord0;",
                                                GlesTexCoord::Type_Name(widths[0]));
                                        expect_text(text, declaration, "the first coordinate set uses its FVF width");
                                }
                                expect(GlesTexCoord::Stride(format) == GlesTexCoord::Set_Offset(format, sets),
                                        "the stride is the end of the last coordinate set");
                        }
                }
        }

        // The position formats the backend does not carry are refused by name, not mislabelled as
        // blend weights.
        const RenderUInt32 unsupported[] = { D3DFVF_XYZB1, D3DFVF_XYZB2, D3DFVF_XYZB3, D3DFVF_XYZB4,
                D3DFVF_XYZB5, D3DFVF_XYZW };
        for (unsigned index = 0; index < sizeof(unsupported) / sizeof(unsupported[0]); ++index) {
                VertexPipelineDescription description = vertex_of(unsupported[index], 1);
                std::string text, refusal;
                expect(!Gles_Fixed_Function_Vertex_GLSL(description, text, refusal),
                        "a position format the backend does not carry is refused");
                expect(refusal.find(unsupported[index] == D3DFVF_XYZW ? "D3DFVF_XYZW" : "blend-weighted") != std::string::npos,
                        "the position refusal names the missing format");
        }
}

void test_the_vertex_limits_are_refused()
{
        const unsigned two[1] = { 2 };
        const RenderUInt32 fvf = fvf_of(1, two, false, true);
        std::string text, refusal;

        VertexPipelineDescription stages = vertex_of(fvf, 4);
        stages.StageCount = MAXIMUM_VERTEX_STAGES + 1;
        expect(!Gles_Fixed_Function_Vertex_GLSL(stages, text, refusal)
                && refusal.find("vertex stages") != std::string::npos, "a fifth vertex stage is refused");

        VertexPipelineDescription lights = vertex_of(fvf, 1);
        lights.LightingEnabled = true;
        lights.LightCount = MAXIMUM_VERTEX_LIGHTS + 1;
        expect(!Gles_Fixed_Function_Vertex_GLSL(lights, text, refusal)
                && refusal.find("lights") != std::string::npos, "a fifth light is refused");

        VertexPipelineDescription sets = vertex_of(
                D3DFVF_XYZ | D3DFVF_DIFFUSE | (5u << D3DFVF_TEXCOUNT_SHIFT), 1);
        expect(!Gles_Fixed_Function_Vertex_GLSL(sets, text, refusal)
                && refusal.find("four texture coordinate sets") != std::string::npos,
                "a fifth coordinate set is refused");

        VertexPipelineDescription badType = vertex_of(fvf, 1);
        badType.LightingEnabled = true;
        badType.LightCount = 1;
        badType.Lights[0].Type = 99;
        expect(!Gles_Fixed_Function_Vertex_GLSL(badType, text, refusal)
                && refusal.find("light type") != std::string::npos, "an unknown light type is refused");

        VertexPipelineDescription badFog = vertex_of(fvf, 1);
        badFog.FogEnabled = true;
        badFog.FogVertexMode = 99;
        expect(!Gles_Fixed_Function_Vertex_GLSL(badFog, text, refusal)
                && refusal.find("vertex fog mode") != std::string::npos, "an unknown fog mode is refused");

        VertexPipelineDescription badTransform = vertex_of(fvf, 1);
        badTransform.Stages[0].TextureTransformFlags = 0x8;
        expect(!Gles_Fixed_Function_Vertex_GLSL(badTransform, text, refusal)
                && refusal.find("texture-transform count") != std::string::npos, "an invalid transform count is refused");

        VertexPipelineDescription projected = vertex_of(fvf, 1);
        projected.Stages[0].TextureTransformFlags = D3DTTFF_PROJECTED;
        expect(!Gles_Fixed_Function_Vertex_GLSL(projected, text, refusal)
                && refusal.find("projected texture transform") != std::string::npos,
                "a projected transform with no count is refused");

        VertexPipelineDescription sprite = vertex_of(fvf, 1);
        sprite.SmokeGlow = true;
        expect(!Gles_Fixed_Function_Vertex_GLSL(sprite, text, refusal)
                && refusal.find("sprite enhancement") != std::string::npos, "a D3D11 sprite enhancement is refused");
}

void test_the_lit_and_unlit_colour_rules()
{
        const unsigned two[1] = { 2 };
        const RenderUInt32 fvf = fvf_of(1, two, true, true);
        VertexPipelineDescription description = vertex_of(fvf, 1);
        description.LightingEnabled = true;
        description.LightCount = 3;
        description.Lights[0].Type = D3DLIGHT_DIRECTIONAL;
        description.Lights[1].Type = D3DLIGHT_POINT;
        description.Lights[2].Type = D3DLIGHT_SPOT;
        description.SpecularEnabled = true;
        description.HemiAmbient = true;
        description.ColourVertexEnabled = true;
        std::string text;
        expect(vertex_text(description, text), "a lit directional/point/spot draw is carried");
        expect_text(text, "normal = normalize(mul_rows(NormalTransform, vec4(aNormal, 0.0)).xyz);",
                "the normal uses the row-vector inverse transpose and is normalized");
        expect_text(text, "lightVector = toLight / max(distance, 0.0001);",
                "point and spot lights normalize the offset with D3D9's guard");
        expect_text(text, "spotFactor = clamp((cosAngle - lightSpot.y) / max(lightSpot.x - lightSpot.y, 0.0001), 0.0, 1.0);",
                "the spot cone uses the outer cosine first");
        expect_text(text, "sceneAmbient = GlobalAmbient.rgb * (1.0 + vec3(0.25, 0.30, 0.40) * dot(normalize(normal), MaterialPower.yzw));",
                "hemispheric ambient uses the camera-space world up");
        expect_text(text, "vDiffuse = vec4(clamp(emissive + litAmbient + litDiffuse, 0.0, 1.0),",
                "the lit diffuse is saturated");
        expect_text(text, "vSpecular = vec4(clamp(litSpecular, 0.0, 1.0), 0.0);",
                "the lit specular is saturated and its alpha is zero");

        VertexPipelineDescription unlit = vertex_of(fvf | D3DFVF_SPECULAR, 1);
        unlit.SpecularEnabled = true;
        expect(vertex_text(unlit, text), "an unlit draw with both vertex colours is carried");
        expect_text(text, "vDiffuse = vertexDiffuse;", "unlit uses the vertex diffuse colour");
        expect_text(text, "vSpecular = vertexSpecular;", "unlit uses the vertex specular colour");

        VertexPipelineDescription plain = vertex_of(fvf_of(1, two, false, false), 1);
        plain.SpecularEnabled = true;
        expect(vertex_text(plain, text), "an unlit draw with no vertex colours is carried");
        expect_text(text, "vDiffuse = vec4(1.0);", "unlit with no vertex colour is white");
        expect_text(text, "vSpecular = vec4(0.0);", "unlit with no specular colour is zero");
}

void test_the_pixel_pipeline()
{
        CombinerDescription description = combiner_of(1);
        description.PixelPipeline.AlphaTestEnabled = true;
        description.PixelPipeline.AlphaFunction = D3DCMP_GREATER;
        description.PixelPipeline.FogEnabled = true;
        description.SpecularAdd = true;
        std::string text;
        expect(pixel_text(description, text), "a fogged, alpha-tested, specular-add pixel program is carried");
        expect_text(text, "float alphaLevel = floor(clamp(current.a, 0.0, 1.0) * 255.0 + 0.5);",
                "the alpha is rounded to D3D9's eight-bit level");
        expect_text(text, "(alphaLevel > alphaReference)", "the comparison is exact on levels");
        expect_text(text, "current.rgb = clamp(current.rgb + vSpecular.rgb, 0.0, 1.0);",
                "the specular add saturates");
        const size_t fog = text.find("mix(FogColour.rgb");
        const size_t test = text.find("if (!(");
        expect(fog != std::string::npos && test != std::string::npos && fog < test,
                "fog is applied before the alpha test");

        description.PixelPipeline.AlphaFunction = D3DCMP_EQUAL;
        expect(pixel_text(description, text), "an equality alpha test is carried");
        expect_text(text, "abs(alphaLevel - alphaReference) < 0.5", "equality is exact on levels");

        description = combiner_of(1);
        description.Stages[0].AlphaOperation = D3DTOP_LERP;
        description.Stages[0].AlphaArgument0 = D3DTA_TEXTURE;
        expect(pixel_text(description, text), "LERP as an alpha operation is carried");
        expect_text(text, "mix(stageA2, stageA1, stageA0)", "and uses the alpha arguments");

        description.Stages[0].AlphaOperation = D3DTOP_DOTPRODUCT3;
        std::string refusal;
        expect(!Gles_Fixed_Function_Pixel_GLSL(description, text, refusal)
                && refusal.find("DOTPRODUCT3 as an alpha operation") != std::string::npos,
                "DOTPRODUCT3 as an alpha operation is refused by name");

        description = combiner_of(1);
        description.SoftParticle = SOFT_PARTICLE_ALPHA;
        expect(!Gles_Fixed_Function_Pixel_GLSL(description, text, refusal)
                && refusal.find("D3D11-only pixel effect") != std::string::npos,
                "a D3D11-only pixel effect is refused");
        description = combiner_of(1);
        description.PixelPipeline.AlphaToCoverage = true;
        expect(!Gles_Fixed_Function_Pixel_GLSL(description, text, refusal)
                && refusal.find("alpha-to-coverage") != std::string::npos,
                "alpha-to-coverage is refused");
        description = combiner_of(1);
        description.StageCount = MAXIMUM_COMBINER_STAGES + 1;
        expect(!Gles_Fixed_Function_Pixel_GLSL(description, text, refusal)
                && refusal.find("combiner stages") != std::string::npos,
                "a fifth combiner stage is refused");
}

/// Writes the programs a GLSL front end can check, so the shell script can run the validator on them.
unsigned write_programs(const char *directory)
{
        const unsigned widths[4] = { 2, 3, 4, 1 };
        const RenderUInt32 mixed = fvf_of(4, widths, true, true);
        std::vector<VertexPipelineDescription> vertices;
        vertices.push_back(vertex_of(fvf_of(2, widths, false, true), 2));
        vertices.push_back(vertex_of(mixed, 4));

        VertexPipelineDescription lit = vertex_of(mixed, 2);
        lit.LightingEnabled = true;
        lit.LightCount = 1;
        lit.Lights[0].Type = FF_LIGHT_DIRECTIONAL;
        vertices.push_back(lit);

        VertexPipelineDescription hemi = lit;
        hemi.HemiAmbient = true;
        hemi.LightCount = 3;
        hemi.Lights[1].Type = FF_LIGHT_POINT;
        hemi.Lights[2].Type = FF_LIGHT_SPOT;
        hemi.SpecularEnabled = true;
        vertices.push_back(hemi);

        VertexPipelineDescription unlit = vertex_of(fvf_of(2, widths, false, true), 1);
        unlit.SpecularEnabled = true;
        vertices.push_back(unlit);

        VertexPipelineDescription modes = vertex_of(mixed, 4);
        modes.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACEPOSITION | 0;
        modes.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        modes.Stages[1].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACENORMAL | 1;
        modes.Stages[1].TextureTransformFlags = D3DTTFF_COUNT3 | D3DTTFF_PROJECTED;
        modes.Stages[2].TextureCoordinateIndex = D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR | 2;
        modes.Stages[2].TextureTransformFlags = D3DTTFF_COUNT2;
        modes.LocalViewer = true;
        vertices.push_back(modes);

        VertexPipelineDescription fogged = vertex_of(fvf_of(1, widths, false, true), 1);
        fogged.FogEnabled = true;
        fogged.FogVertexMode = D3DFOG_LINEAR;
        vertices.push_back(fogged);

        VertexPipelineDescription pretransformed = vertex_of(
                D3DFVF_XYZRHW | D3DFVF_DIFFUSE | (1u << D3DFVF_TEXCOUNT_SHIFT), 1);
        pretransformed.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        vertices.push_back(pretransformed);

        VertexPipelineDescription points = vertex_of(
                D3DFVF_XYZ | D3DFVF_PSIZE | D3DFVF_DIFFUSE | (1u << D3DFVF_TEXCOUNT_SHIFT), 1);
        vertices.push_back(points);

        unsigned written = 0;
        for (size_t index = 0; index < vertices.size(); ++index) {
                std::string text;
                if (!vertex_text(vertices[index], text)) {
                        continue;
                }
                char path[1024];
                snprintf(path, sizeof(path), "%s/program%02u.vert", directory, (unsigned)index);
                FILE *file = fopen(path, "w");
                if (file == NULL) {
                        printf("FAIL cannot write %s\n", path);
                        ++g_failures;
                        continue;
                }
                fwrite(text.data(), 1, text.size(), file);
                fclose(file);
                ++written;
        }

        std::string text;
        std::string refusal;
        unsigned fragment = 0;
        if (Gles_Fixed_Function_Pixel_GLSL(combiner_of(2), text, refusal)) {
                char path[1024];
                snprintf(path, sizeof(path), "%s/program%02u.frag", directory, fragment++);
                FILE *file = fopen(path, "w");
                if (file != NULL) {
                        fwrite(text.data(), 1, text.size(), file);
                        fclose(file);
                        ++written;
                }
        } else {
                printf("FAIL the pixel generator refused a two-stage combiner: %s\n", refusal.c_str());
                ++g_failures;
        }

        CombinerDescription pipeline = combiner_of(2);
        pipeline.PixelPipeline.AlphaTestEnabled = true;
        pipeline.PixelPipeline.AlphaFunction = D3DCMP_GREATEREQUAL;
        pipeline.PixelPipeline.FogEnabled = true;
        pipeline.SpecularAdd = true;
        if (!Gles_Fixed_Function_Pixel_GLSL(pipeline, text, refusal)) {
                printf("FAIL the pixel generator refused its pipeline states: %s\n", refusal.c_str());
                ++g_failures;
        } else {
                char path[1024];
                snprintf(path, sizeof(path), "%s/program%02u.frag", directory, fragment++);
                FILE *file = fopen(path, "w");
                if (file != NULL) {
                        fwrite(text.data(), 1, text.size(), file);
                        fclose(file);
                        ++written;
                }
        }

        // Every colour operation the caps advertise, then every alpha operation the generator carries.
        const RenderUInt32 operations[] = { D3DTOP_DISABLE, D3DTOP_SELECTARG1, D3DTOP_SELECTARG2,
                D3DTOP_MODULATE, D3DTOP_MODULATE2X, D3DTOP_MODULATE4X, D3DTOP_ADD, D3DTOP_ADDSIGNED,
                D3DTOP_ADDSIGNED2X, D3DTOP_SUBTRACT, D3DTOP_ADDSMOOTH, D3DTOP_BLENDDIFFUSEALPHA,
                D3DTOP_BLENDTEXTUREALPHA, D3DTOP_BLENDFACTORALPHA, D3DTOP_BLENDCURRENTALPHA,
                D3DTOP_BLENDTEXTUREALPHAPM, D3DTOP_MODULATEALPHA_ADDCOLOR, D3DTOP_MODULATECOLOR_ADDALPHA,
                D3DTOP_MODULATEINVALPHA_ADDCOLOR, D3DTOP_MODULATEINVCOLOR_ADDALPHA,
                D3DTOP_DOTPRODUCT3, D3DTOP_MULTIPLYADD, D3DTOP_LERP };
        for (unsigned index = 0; index < sizeof(operations) / sizeof(operations[0]); ++index) {
                CombinerDescription operation = combiner_of(2);
                operation.Stages[0].ColourOperation = operations[index];
                operation.Stages[0].ColourArgument0 = D3DTA_CURRENT;
                operation.Stages[0].ColourArgument1 = D3DTA_TEXTURE;
                operation.Stages[0].ColourArgument2 = D3DTA_CURRENT;
                if (!Gles_Fixed_Function_Pixel_GLSL(operation, text, refusal)) {
                        printf("FAIL the pixel generator refused operation 0x%x: %s\n", operations[index],
                                refusal.c_str());
                        ++g_failures;
                        continue;
                }
                char path[1024];
                snprintf(path, sizeof(path), "%s/program%02u.frag", directory, fragment++);
                FILE *file = fopen(path, "w");
                if (file != NULL) {
                        fwrite(text.data(), 1, text.size(), file);
                        fclose(file);
                        ++written;
                }
        }
        const RenderUInt32 alpha_operations[] = { D3DTOP_DISABLE, D3DTOP_SELECTARG1, D3DTOP_SELECTARG2,
                D3DTOP_MODULATE, D3DTOP_MODULATE2X, D3DTOP_MODULATE4X, D3DTOP_ADD, D3DTOP_ADDSIGNED,
                D3DTOP_ADDSIGNED2X, D3DTOP_SUBTRACT, D3DTOP_ADDSMOOTH, D3DTOP_BLENDDIFFUSEALPHA,
                D3DTOP_BLENDTEXTUREALPHA, D3DTOP_BLENDFACTORALPHA, D3DTOP_BLENDCURRENTALPHA,
                D3DTOP_BLENDTEXTUREALPHAPM, D3DTOP_MODULATEALPHA_ADDCOLOR, D3DTOP_MODULATECOLOR_ADDALPHA,
                D3DTOP_MODULATEINVALPHA_ADDCOLOR, D3DTOP_MODULATEINVCOLOR_ADDALPHA, D3DTOP_MULTIPLYADD,
                D3DTOP_LERP };
        for (unsigned index = 0; index < sizeof(alpha_operations) / sizeof(alpha_operations[0]); ++index) {
                CombinerDescription operation = combiner_of(2);
                operation.Stages[0].AlphaOperation = alpha_operations[index];
                operation.Stages[0].AlphaArgument0 = D3DTA_CURRENT;
                operation.Stages[0].AlphaArgument1 = D3DTA_TEXTURE;
                operation.Stages[0].AlphaArgument2 = D3DTA_CURRENT;
                if (!Gles_Fixed_Function_Pixel_GLSL(operation, text, refusal)) {
                        printf("FAIL the pixel generator refused alpha operation 0x%x: %s\n",
                                alpha_operations[index], refusal.c_str());
                        ++g_failures;
                        continue;
                }
                char path[1024];
                snprintf(path, sizeof(path), "%s/program%02u.frag", directory, fragment++);
                FILE *file = fopen(path, "w");
                if (file != NULL) {
                        fwrite(text.data(), 1, text.size(), file);
                        fclose(file);
                        ++written;
                }
        }
        return written;
}

} // namespace

int main(int argc, char **argv)
{
        test_the_rules();
        test_every_width_is_declared_as_the_fvf_says();
        test_the_padding_is_the_one_the_texture_matrices_are_written_for();
        test_the_generated_modes();
        test_the_projection();
        test_render_target_v_flip();
        test_the_clip_space_depth_is_converted();
        test_the_complete_fvf_matrix();
        test_the_vertex_limits_are_refused();
        test_the_lit_and_unlit_colour_rules();
        test_the_pixel_pipeline();
        test_terrain_two_pass_texture_state();
        test_normalization_and_range_fog();
        test_a_pretransformed_draw_is_carried();
        test_fvf_0x252_layout();
        test_point_size();
        test_combiner_operations();

        if (argc > 1) {
                const unsigned written = write_programs(argv[1]);
                expect(written >= 7, "every program the front end is handed was written");
                printf("wrote %u programs to %s\n", written, argv[1]);
        }

        if (g_failures != 0) {
                printf("FAIL %u of %u checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u checks passed\n", g_checks);
        return 0;
}
