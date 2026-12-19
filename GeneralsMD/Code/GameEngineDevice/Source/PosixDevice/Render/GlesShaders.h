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
**                    SPIRV-Cross.  A vertex transcription reads the engine's plain float4 bank, so
**                    that half uploads VertexShaderConstants.  A pixel transcription reads the
**                    fixed CombinerConstants prefix the GLES device can fill; the D3D11-only
**                    shadow, smoke and scene-depth fields are not declared on this target.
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
#include "GlesProgramText.h"
#include "GlesShaderFailure.h"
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
        /// Where the refusal happened and which half it names, so the device reports a classified
        /// failure rather than parsing the reason text.
        GlesProgramRefusalPhase RefusalPhase = GLES_PROGRAM_REFUSAL_NONE;
        GlesShaderStage RefusalStage = GLES_SHADER_STAGE_NONE;
        std::string EngineVertexName;           // "fixed-function" or the EngineShader name
        std::string EnginePixelName;
        int VertexBlock = -1;                   // "VertexPipeline" / "EngineConstants"
        int PixelBlock = -1;                    // "CombinerConstants"
        unsigned VertexBlockBytes = 0;
        unsigned PixelBlockBytes = 0;
        int AttributeLocation[9] = { -1, -1, -1, -1, -1, -1, -1, -1, -1 };
        unsigned ActiveAttributes = 0;
        double GenerateMs = 0.0;
        double TranslateMs = 0.0;
        double CompileMs = 0.0;
        double LinkMs = 0.0;
        // Per texture stage (D3D9's sixteen): sampler uniform location, -1 if unused.  Fixed-function
        // programs use the first four; an engine program may sample any of the sixteen.
        enum { MAXIMUM_SAMPLERS = 16 };
        int SamplerLocation[MAXIMUM_SAMPLERS] = { -1, -1, -1, -1, -1, -1, -1, -1,
                -1, -1, -1, -1, -1, -1, -1, -1 };
        /// The fixed-function vertex program's render-target V-flip uniform: where it is, and the
        /// mask last uploaded.  A run of ordinary draws leaves it at zero and costs no GL call.
        int StageVFlipLocation = -1;
        mutable unsigned StageVFlipValue = 0;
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

        /// Called once per program build with the build's own phase times, so a caller can name the
        /// one variant that cost the most instead of averaging it away.  Never called for a program
        /// the cache already had.
        typedef void (*BuildReporter)(void *user, const char *key, double generate_ms, double translate_ms,
                double compile_ms, double link_ms);
        void Set_Build_Reporter(BuildReporter reporter, void *user)
        {
                Reporter = reporter;
                ReporterUser = user;
        }

        /// Whether the per-phase timings are taken.  They cost two clock reads per draw, which is
        /// nothing against a program build and not nothing against 2000 draws a frame, so the device
        /// sets this from ZH_GLES_PROFILE rather than paying for numbers nobody asked for.
        void Set_Profiling(bool profiling) { Profiling = profiling; }
        bool Profiling_Enabled() const { return Profiling; }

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
        unsigned Binary_Cache_Hits() const { return BinaryHits; }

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
                enum { MAXIMUM = 10 };
                unsigned Count;
                Attribute Attributes[MAXIMUM];
                unsigned Stride;
                /// One bit per attribute location the layout uses.  The draw path disables the
                /// locations a layout does not use, and this answers that without walking the
                /// attributes per draw.
                unsigned UsedLocations;
        };
        /// False with the reason for an FVF the generator cannot lay out (blend weights).
        static bool Vertex_Layout(RenderUInt32 fvf, Layout &layout, std::string &refusal);

private:
        GlesProgram &Make(const std::string &key, const std::string &vertex_text, const std::string &pixel_text,
                bool engine_vertex, bool engine_pixel, const char *engine_vertex_name, const char *engine_pixel_name);
        bool Compile_Stage(GLuint program, GLenum stage, const std::string &text, std::string &log);
        void Introspect(GlesProgram &program, bool engine_vertex, bool engine_pixel);
        void Dump(const std::string &key, const std::string &vertex_text, const std::string &pixel_text);
        /// The on-disk program-binary cache (ZH_USER_DATA_DIR/gles-program-cache).  Adreno spends
        /// 10-25 ms compiling and linking each program, and a match builds dozens the first time
        /// they are drawn: each one is a hitch the player sees.  The cache is keyed by the driver
        /// (GL_RENDERER + GL_VERSION) and both GLSL texts, so a driver update or a generator change
        /// misses rather than loads a stale binary.  ZH_GLES_PROGRAM_CACHE=0 turns it off.
        bool Binary_Cache_Ready();
        std::string Binary_Path(const std::string &vertex_text, const std::string &pixel_text);
        bool Load_Binary(GLuint program, const std::string &path);
        void Save_Binary(GLuint program, const std::string &path);

        /// The description-keyed cache in front of the string-keyed program map.  A draw's program
        /// key used to be built from strings - twelve snprintf calls and two std::string appends -
        /// on every single draw; equal descriptions answer from here instead.
        GlesProgramCache<GlesProgram> Quick;

        bool Profiling;
        BuildReporter Reporter;
        void *ReporterUser;
        /// The build in progress, so the reporter is handed one build's numbers rather than the
        /// session's running totals.
        double BuildGenerateMs;
        double BuildTranslateMs;
        double BuildCompileMs;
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
        int BinaryCache;                // -1 not probed, 0 off, 1 on
        std::string BinaryDirectory;
        std::string BinaryDriver;
        unsigned BinaryHits;
        unsigned BinaryWrites;
};

#endif // GLESSHADERS_H
