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
                        Check(Contains(pixel, "[[vk::location(2)]] float2 TexCoord0 : TEXCOORD0;"),
                                "the pixel coordinate set 0 is at location 2");
                        Check(Contains(pixel, "[[vk::location(10)]] float Fog        : FOG;"),
                                "the pixel fog input is at location 10");
                        Check(!Contains(pixel, ", space"), "no SDL3 register space reaches the GLES text");
                        Check(!Contains(pixel, "// SDL3 slot"), "no SDL3 sampler plan reaches the GLES text");
                        Check(Write(folder, File_Name(program, "frag.hlsl"), pixel),
                                "the pixel program was written");
                }
        }

        Check(vertex_programs == 2, "exactly two engine vertex programs were written");
        Check(pixel_programs == 14, "exactly fourteen engine pixel programs were written");

        if (Failures != 0) {
                std::printf("FAIL %d engine shader checks\n", Failures);
                return 1;
        }
        std::printf("OK %u engine vertex and %u engine pixel programs\n", vertex_programs, pixel_programs);
        return 0;
}
