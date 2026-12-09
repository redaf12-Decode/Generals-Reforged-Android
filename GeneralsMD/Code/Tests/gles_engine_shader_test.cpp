// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Host checks for the GLES engine-shader path.
**
** The transcribed engine programs are HLSL before they are GLSL ES: the generator builds the text,
** glslang turns it into SPIR-V, and SPIRV-Cross turns that into GLSL ES 3.10.  This test owns the
** first step and the text-level contract; run_gles_engine_shader_test.sh runs the two compilers over
** every file written here.  No device is involved, and a device would not help: the failures this
** catches are a program the generator refuses, a varying on the wrong location, or SDL3-only
** register spaces leaking into the GLES text.
*/

#include "engineshader.h"
#include "ffshader.h"
#include "GlesPixelBlockPolicy.h"
#include "SdlConstants.h"

#include <cstddef>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

int Failures = 0;

void Check(bool condition, const char *what)
{
        if (!condition) {
                std::printf("FAIL %s\n", what);
                ++Failures;
        }
}

bool Contains(const std::string &text, const char *needle)
{
        return text.find(needle) != std::string::npos;
}

std::string File_Name(EngineShaderProgram program, const char *suffix)
{
        std::string name = EngineShader_Name(program);
        for (size_t at = 0; at < name.size(); ++at) {
                if (name[at] == ':' || name[at] == '\\' || name[at] == '/') {
                        name[at] = '_';
                }
        }
        char path[512];
        std::snprintf(path, sizeof(path), "%02d-%s.%s", (int)program, name.c_str(), suffix);
        return path;
}

bool Write(const std::string &folder, const std::string &name, const std::string &text)
{
        std::ofstream file(folder + "/" + name, std::ios::binary);
        if (!file) {
                return false;
        }
        file.write(text.data(), (std::streamsize)text.size());
        return file.good();
}

} // namespace

int main(int argc, char **argv)
{
        const std::string folder = argc > 1 ? argv[1] : ".";
        PixelPipelineDescription pipeline = {};
        pipeline.AlphaTestEnabled = true;
        pipeline.AlphaFunction = FF_CMP_GREATER;
        pipeline.FogEnabled = true;

        unsigned vertex_programs = 0;
        unsigned pixel_programs = 0;

        for (int id = ENGINE_SHADER_TREES; id <= ENGINE_SHADER_GRASS; ++id) {
                const EngineShaderProgram program = (EngineShaderProgram)id;

                std::string vertex;
                const bool vertex_written = EngineShader_Vertex_Program(program, vertex, VERTEX_SHADER_TARGET_GLES);
                const bool vertex_expected = program == ENGINE_SHADER_TREES || program == ENGINE_SHADER_GRASS;
                Check(vertex_written == vertex_expected,
                        "only Trees and Grass have a transcribed vertex program");
                if (vertex_written) {
                        ++vertex_programs;
                        Check(Contains(vertex, "[[vk::location(0)]] float3 Position : POSITION;"),
                                "the vertex position is at location 0");
                        Check(Contains(vertex, "[[vk::location(1)]] float3 Sway : NORMAL;"),
                                "the tree sway word is at the normal location");
                        Check(Contains(vertex, "[[vk::location(2)]] float4 Diffuse : COLOR0;"),
                                "the vertex colour is at location 2");
                        Check(Contains(vertex, "[[vk::location(4)]] float2 TexCoord0 : TEXCOORD0;"),
                                "the first coordinate set is at location 4, not declaration order 3");
                        Check(Contains(vertex, "[[vk::location(10)]] float Fog : FOG;"),
                                "the fog varying is at location 10");
                        Check(Contains(vertex, "input.Diffuse = input.Diffuse.bgra;"),
                                "the vertex colour is swapped from BGRA");
                        Check(!Contains(vertex, ", space"), "no SDL3 register space reaches the GLES text");
                        Check(!Contains(vertex, "// SDL3 slot"), "no SDL3 sampler plan reaches the GLES text");
                        Check(Write(folder, File_Name(program, "vert.hlsl"), vertex),
                                "the vertex program was written");
                }

                std::string pixel;
                const bool pixel_written = EngineShader_Pixel_Program(program, pipeline, pixel,
                        COMBINER_SHADER_TARGET_GLES);
                const bool modern_water = program == ENGINE_SHADER_WATER_TRAPEZOID
                        || program == ENGINE_SHADER_WATER_RIVER;
                const bool pixel_expected = program != ENGINE_SHADER_TREES && program != ENGINE_SHADER_GRASS
                        && !modern_water;
                Check(pixel_written == pixel_expected,
                        "every transcribed program except Trees, Grass and Modern water has a pixel half");
                if (pixel_written) {
                        ++pixel_programs;
                        Check(Contains(pixel, "cbuffer CombinerConstants : register(b0)"),
                                "the pixel half declares the device's CombinerConstants block");
                        Check(Contains(pixel, "[[vk::location(0)]] float4 Diffuse   : COLOR0;"),
                                "the pixel diffuse input is at location 0");
                        Check(Contains(pixel, "[[vk::location(1)]] float4 Specular  : COLOR1;"),
                                "the pixel specular input is at location 1");
                        Check(Contains(pixel, "[[vk::location(2)]] float2 TexCoord0 : TEXCOORD0;"),
                                "the pixel coordinate set 0 is at location 2");
                        // The terrain samples its atlas through sets 0 and 1 and its cloud/noise
                        // through 2 and 3; the fixed-function vertex writes vTexCoord0..3 at these
                        // same locations.  A shift here would sample the wrong set.
                        Check(Contains(pixel, "[[vk::location(3)]] float2 TexCoord1 : TEXCOORD1;"),
                                "the pixel coordinate set 1 is at location 3");
                        Check(Contains(pixel, "[[vk::location(4)]] float2 TexCoord2 : TEXCOORD2;"),
                                "the pixel coordinate set 2 is at location 4");
                        Check(Contains(pixel, "[[vk::location(5)]] float2 TexCoord3 : TEXCOORD3;"),
                                "the pixel coordinate set 3 is at location 5");
                        Check(Contains(pixel, "[[vk::location(10)]] float Fog        : FOG;"),
                                "the pixel fog input is at location 10");
                        Check(!Contains(pixel, ", space"), "no SDL3 register space reaches the GLES text");
                        Check(!Contains(pixel, "// SDL3 slot"), "no SDL3 sampler plan reaches the GLES text");
                        // GLES cannot fill the D3D11-only shadow, smoke or scene-depth fields.  The
                        // transcription must not declare them and leave them zero.
                        Check(!Contains(pixel, "ShadowMap"), "no sun-shadow sampler reaches the GLES text");
                        Check(!Contains(pixel, "SceneDepth"), "no scene-depth sampler reaches the GLES text");
                        Check(!Contains(pixel, "WorldFromClip"), "no scene reconstruction matrix reaches the GLES text");
                        Check(!Contains(pixel, "VolumeParameters"), "no smoke constants reach the GLES text");
                        Check(Contains(pixel, "float4 TextureFactor;"), "the device-fillable prefix is declared");
                        Check(Contains(pixel, "float4 FogColour;"), "the fog constant is declared");
                        Check(Contains(pixel, "float4 AlphaReference;"), "the alpha reference is declared");
                        Check(Write(folder, File_Name(program, "frag.hlsl"), pixel),
                                "the pixel program was written");
                }
        }

        Check(vertex_programs == 2, "exactly two engine vertex programs were written");
        Check(pixel_programs == 14, "exactly fourteen engine pixel programs were written");

        // The CPU block the device uploads and the HLSL block the generators declare must agree.
        Check(offsetof(SdlPixelConstants, TextureFactor) == 0, "TextureFactor is the first pixel field");
        Check(offsetof(SdlPixelConstants, FogColour) == 16, "FogColour follows TextureFactor");
        Check(offsetof(SdlPixelConstants, AlphaReference) == 32, "AlphaReference closes the prefix");
        Check(sizeof(SdlPixelConstants) == 48, "the GLES pixel block is three float4s");

        // The fixed-function pixel block may be a prefix of the 48-byte bank, but never longer.
        // A longer declaration is refused; it must not be truncated to the bank size.
        {
                unsigned bytes = 99;
                std::string refusal;
                Check(Gles_Fixed_Pixel_Block_Upload(0, sizeof(SdlPixelConstants), bytes, refusal),
                        "a zero-byte fixed-function block is accepted as no block");
                Check(bytes == 0 && refusal.empty(), "a zero-byte block uploads nothing");

                bytes = 99;
                Check(Gles_Fixed_Pixel_Block_Upload(sizeof(SdlPixelConstants), sizeof(SdlPixelConstants),
                                bytes, refusal),
                        "the exact 48-byte fixed-function block is accepted");
                Check(bytes == sizeof(SdlPixelConstants), "the exact 48-byte block uploads 48 bytes");

                bytes = 99;
                Check(Gles_Fixed_Pixel_Block_Upload(32, sizeof(SdlPixelConstants), bytes, refusal),
                        "a smaller fixed-function block is accepted");
                Check(bytes == 32, "a smaller block uploads its declared size");

                bytes = 99;
                Check(!Gles_Fixed_Pixel_Block_Upload(sizeof(SdlPixelConstants) + 16,
                                sizeof(SdlPixelConstants), bytes, refusal),
                        "an oversized fixed-function block is refused");
                Check(bytes == 0, "an oversized block uploads nothing");
                Check(refusal.find("fixed-function pixel constant block") != std::string::npos,
                        "the oversized block has a stable named refusal");

                std::string repeated;
                unsigned repeatedBytes = 99;
                Check(!Gles_Fixed_Pixel_Block_Upload(sizeof(SdlPixelConstants) + 16,
                                sizeof(SdlPixelConstants), repeatedBytes, repeated),
                        "a repeated oversized request is still refused");
                Check(repeated == refusal && repeatedBytes == 0,
                        "a repeated oversized request gives the same refusal and no upload");
        }

        // The engine-pixel path keeps the fixed 48-byte prefix and zero-fills a larger declared
        // block; a repeat of the same size must not retain stale prefix or tail bytes.
        {
                unsigned char prefix[48];
                std::memset(prefix, 0xAB, sizeof(prefix));
                std::vector<unsigned char> block;
                Gles_Engine_Pixel_Block_Fill(block, sizeof(prefix), prefix, sizeof(prefix));
                Check(block.size() == sizeof(prefix), "the engine pixel block keeps its 48-byte size");
                Check(block[0] == 0xAB && block[47] == 0xAB, "the engine pixel prefix is copied");

                Gles_Engine_Pixel_Block_Fill(block, 64, prefix, sizeof(prefix));
                Check(block.size() == 64, "a larger engine pixel block keeps its declared size");
                Check(block[47] == 0xAB, "the larger engine block copies the fixed prefix");
                Check(block[48] == 0 && block[63] == 0, "the larger engine block zero-fills its tail");

                std::memset(prefix, 0xCD, sizeof(prefix));
                Gles_Engine_Pixel_Block_Fill(block, 64, prefix, sizeof(prefix));
                Check(block[0] == 0xCD && block[47] == 0xCD,
                        "a same-size repeat refreshes the engine pixel prefix");
                Check(block[48] == 0 && block[63] == 0,
                        "a same-size repeat leaves the engine pixel tail zeroed");

                Gles_Engine_Pixel_Block_Fill(block, 32, prefix, sizeof(prefix));
                Check(block.size() == 32, "a smaller engine pixel block keeps its declared size");
                Check(block[31] == 0xCD, "a smaller engine block copies only its declared prefix");
        }
        Check(offsetof(SdlEnginePixelConstants, ShadowFromClip) == 13 * 16,
                "the extended block keeps the D3D11 shadow offset");
        Check(offsetof(SdlEnginePixelConstants, DrawEffectParameters) == 158 * 16,
                "the extended block keeps the draw-effect offset");

        // A fixed vertex half with D3DSHADE_FLAT writes flat colour varyings.  The engine pixel
        // half must declare the same interpolation or the pair does not link.
        {
                std::string flat;
                const bool written = EngineShader_Pixel_Program(ENGINE_SHADER_TERRAIN, pipeline, flat,
                        COMBINER_SHADER_TARGET_GLES, false, false, true);
                Check(written, "an engine pixel program can be generated for a flat vertex half");
                Check(Contains(flat, "nointerpolation float4 Diffuse"),
                        "flat shading marks the diffuse input");
                Check(Contains(flat, "nointerpolation float4 Specular"),
                        "flat shading marks the specular input");
                Check(Write(folder, File_Name(ENGINE_SHADER_TERRAIN, "flat.frag.hlsl"), flat),
                        "the flat pixel variant was written");
        }

        // Terrain relight reads a terrain-height texture and WorldFromClip, neither of which the
        // GLES device uploads.  It must be refused, not compiled into a zero-valued program.
        {
                PixelPipelineDescription relight = pipeline;
                relight.TerrainRelight = true;
                std::string refused;
                Check(!EngineShader_Pixel_Program(ENGINE_SHADER_TERRAIN, relight, refused,
                        COMBINER_SHADER_TARGET_GLES),
                        "terrain relight is refused on GLES");
        }

        if (Failures != 0) {
                std::printf("FAIL %d engine shader checks\n", Failures);
                return 1;
        }
        std::printf("OK %u engine vertex and %u engine pixel programs\n", vertex_programs, pixel_programs);
        return 0;
}
