// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The GLES shader path.
**
** Two kinds of program reach the GPU, both compiled from GLSL ES 3.10 text by the driver:
**
**   Fixed function   VertexShader_Generate/CombinerShader_Generate's descriptions are the input, but
**                    the text is written directly here as GLSL ES rather than going through HLSL: the
**                    transform, the vertex lighting, the texture-coordinate generation, the fog, the
**                    texture-stage cascade, the alpha test and the specular add are emitted from the
**                    same VertexPipelineDescription/CombinerDescription the Vulkan path builds, so a
**                    draw produces the same state on both backends without sharing a single GPU call.
**
**   Engine programs  The game's own D3D8 shader programs have no hand-written GLSL; they are D3's
**                    transcription to HLSL (engineshader.cpp), compiled to SPIR-V by the same glslang
**                    front end the Vulkan path uses, and translated SPIR-V -> GLSL ES 3.10 by
**                    SPIRV-Cross.  The engine's constant buffer is a plain float4 array, so the
**                    device uploads the raw VertexShaderConstants/PixelShaderConstants block.
**
** Cache identity carries the backend and the shader-language version ("gles-3.10"), so a program
** compiled for one backend or version is never handed to another.  A description or program the
** generator, the translator or the driver refuses is kept as a refusal with its reason and reported,
** never approximated or silently replaced.
**
** The cache in front of the program map is keyed by GlesProgramKey - the bytes that decide the text,
** built field by field - and found by hash.  The text key is only built on the way to building a
** program, so a draw that repeats a description costs a few hundred nanoseconds and no allocation.
*/

#pragma once

#ifndef GLESSHADERS_H
#define GLESSHADERS_H

#include "GlesApi.h"
#include "GlesProgramCache.h"
#include "Platform/RenderTypes.h"

#include <map>
#include <string>
#include <vector>

struct CombinerDescription;
struct VertexPipelineDescription;
struct PixelPipelineDescription;
struct SdlVertexConstants;
struct SdlPixelConstants;

/// A compiled GLSL ES program and what the device needs to bind it.
struct GlesProgram
{
        GLuint Program = 0;
        std::string Key;
        std::string Refusal;                    // set when Program == 0
        int VertexBlock = -1;                   // "VertexPipeline" / "EngineConstants"
        int PixelBlock = -1;                    // "CombinerConstants" / "EngineConstants"
        unsigned VertexBlockBytes = 0;
        unsigned PixelBlockBytes = 0;
        // Per texture stage (D3D9's sixteen): sampler uniform location, -1 if unused.  Fixed-function
        // programs use the first four; an engine program may sample any of the sixteen.
        enum { MAXIMUM_SAMPLERS = 16 };
        int SamplerLocation[MAXIMUM_SAMPLERS] = { -1, -1, -1, -1, -1, -1, -1, -1,
                -1, -1, -1, -1, -1, -1, -1, -1 };
        bool Uses = false;
};

class GlesShaders
{
public:
        explicit GlesShaders(GlesApi &api);
        ~GlesShaders();

        /// The linked program a draw uses.  `vertexEngine`/`pixelEngine` are EngineShaderProgram
        /// values, or -1 for the fixed-function half built from `vertex`/`combiner`.  Never null; a
        /// refusal comes back with Program == 0 and Refusal set.
        const GlesProgram &Program(int vertexEngine, const VertexPipelineDescription &vertex,
                int pixelEngine, const CombinerDescription &combiner);

        /// Releases every GL program.  Called before the context is destroyed.
        void Release_All();

        /// The cache in front of the map, for the profiler: how many draws it answered without
        /// building a key string, how many went on to the map, and how many had to be built.
        unsigned Memo_Hits() const { return Quick.Hit_Count(); }
        unsigned Memo_Misses() const { return Quick.Miss_Count(); }
        unsigned Memo_Lookups() const { return Quick.Lookup_Count(); }
        /// Programs that were already compiled when a lookup missed the cache (a cleared table).
        unsigned Map_Hits() const { return Found; }

        unsigned Programs_Built() const { return Built; }
        unsigned Programs_Refused() const { return Refused; }
        unsigned Unique_Programs() const { return (unsigned)Programs.size(); }
        unsigned Cache_Entries() const { return Quick.Entries(); }
        unsigned Cache_Capacity() const { return Quick.Table_Capacity(); }
        unsigned Cache_Growths() const { return Quick.Growth_Count(); }
        unsigned Cache_Probes() const { return Quick.Probe_Count(); }

        /// Where a frame's program time went, so the profiler can say which phase a stall was in.
        double Milliseconds_Looking_Up() const { return LookupMs; }
        double Milliseconds_Generating() const { return GenerateMs; }
        double Milliseconds_Translating() const { return TranslateMs; }
        double Milliseconds_Compiling() const { return CompileMs; }
        double Milliseconds_Linking() const { return LinkMs; }

        /// The vertex attribute layout the generated programs declare for an FVF, as GLES reads it.
        struct Attribute
        {
                GLuint Location;
                GLint Components;
                GLenum Type;
                GLboolean Normalised;
                unsigned Offset;
        };
        struct Layout
        {
                enum { MAXIMUM = 8 };
                unsigned Count;
                Attribute Attributes[MAXIMUM];
                unsigned Stride;
        };
        /// False with the reason for an FVF the generator cannot lay out (blend weights).
        static bool Vertex_Layout(RenderUInt32 fvf, Layout &layout, std::string &refusal);

private:
        GlesProgram &Make(const std::string &key, const std::string &vertex_text, const std::string &pixel_text,
                bool engine_vertex, bool engine_pixel);
        bool Compile_Stage(GLuint program, GLenum stage, const std::string &text, std::string &log);
        void Introspect(GlesProgram &program, bool engine_vertex, bool engine_pixel);
        void Dump(const std::string &key, const std::string &vertex_text, const std::string &pixel_text);

        /// The description-keyed cache in front of the string-keyed program map.  A draw's program
        /// key used to be built from strings - twelve snprintf calls and two std::string appends -
        /// on every single draw; equal descriptions answer from here instead.
        GlesProgramCache<GlesProgram> Quick;

        GlesApi &Api;
        std::map<std::string, GlesProgram> Programs;
        unsigned Built;
        unsigned Refused;
        unsigned Found;
        double LookupMs;
        double GenerateMs;
        double TranslateMs;
        double CompileMs;
        double LinkMs;
};

/// The fixed-function GLSL ES text for a description, exposed for its test.  False with the reason
/// for a description this generator does not carry.
bool Gles_Fixed_Function_Vertex_GLSL(const VertexPipelineDescription &description, std::string &text, std::string &refusal);
bool Gles_Fixed_Function_Pixel_GLSL(const CombinerDescription &description, std::string &text, std::string &refusal);

#endif // GLESSHADERS_H
