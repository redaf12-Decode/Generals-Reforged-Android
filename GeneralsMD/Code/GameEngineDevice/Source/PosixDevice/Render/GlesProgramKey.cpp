// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The program key.  See GlesProgramKey.h for what belongs in it and why.
//
// The field list below is the list of things Gles_Fixed_Function_Vertex_GLSL and
// Gles_Fixed_Function_Pixel_GLSL read; the host test walks those two functions' own source and fails
// when a field appears there that is not here.  A field read only inside a branch is written only
// under the same condition, so two draws that generate one text are one key.

#include "GlesProgramKey.h"

#include "GlesTexCoord.h"

#include "Platform/D3D9Posix.h"

#include <stdio.h>
#include "ffvertex.h"
#include "ffshader.h"

namespace {

// FNV-1a's offset basis and prime, applied a word at a time: a 144-byte key hashes in about thirty
// multiply-xors, and the cache compares the bytes afterwards, so a collision costs a probe and never
// a wrong program.
const unsigned HASH_SEED = 2166136261u;
const unsigned HASH_PRIME = 16777619u;

void put_u32(GlesProgramKey &key, unsigned value)
{
        // A write that would leave Bytes is refused rather than allowed to overwrite Length/Hash or
        // the stack behind them.  The buffer is the builder's computed maximum, so no legal
        // description reaches this; the guard is what keeps a future field from corrupting the key.
        if (key.Overflow || key.Length > GlesProgramKey::MAXIMUM_BYTES - 4u) {
                key.Overflow = true;
                return;
        }
        unsigned char *at = key.Bytes + key.Length;
        at[0] = (unsigned char)(value & 0xFFu);
        at[1] = (unsigned char)((value >> 8) & 0xFFu);
        at[2] = (unsigned char)((value >> 16) & 0xFFu);
        at[3] = (unsigned char)((value >> 24) & 0xFFu);
        key.Length += 4;
        key.Hash = (key.Hash ^ value) * HASH_PRIME;
}

void put_flag(GlesProgramKey &key, bool value) { put_u32(key, value ? 1u : 0u); }

void put_vertex_description(GlesProgramKey &key, const VertexPipelineDescription &description)
{
        const unsigned fvf = (unsigned)description.FVF;
        const bool lighting = description.LightingEnabled;

        put_u32(key, fvf);
        put_flag(key, lighting);
        put_flag(key, description.SpecularEnabled);
        put_flag(key, description.FlatShading);
        put_flag(key, description.HemiAmbient);
        // These are refused by the generator, but a refusal is still a keyed answer: two descriptions
        // that differ only here must not share the cached refusal of one of them.
        put_flag(key, description.SmokeGlow);
        put_flag(key, description.SoftParticle);
        put_flag(key, description.FireLook);
        if (lighting && (fvf & D3DFVF_NORMAL)) {
                put_flag(key, description.NormalizeNormals);
        }
        put_flag(key, description.ColourVertexEnabled);

        const unsigned stages = description.StageCount < MAXIMUM_VERTEX_STAGES
                ? description.StageCount : MAXIMUM_VERTEX_STAGES;

        // LOCALVIEWER reaches the text twice: as the lit eye vector, and as the incident direction a
        // reflection-vector coordinate is generated from.  Everywhere else it is not read, so it is keyed
        // only where one of those applies - a key names one text.
        bool reads_local_viewer = lighting;
        for (unsigned stage = 0; stage < stages; ++stage) {
                if (GlesTexCoord::Mode_Of(description.Stages[stage].TextureCoordinateIndex) == GlesTexCoord::CAMERA_REFLECTION) {
                        reads_local_viewer = true;
                }
        }
        if (reads_local_viewer) {
                put_flag(key, description.LocalViewer);
        }
        // Read only with COLORVERTEX on; the generator falls back to the material colour otherwise.
        if (description.ColourVertexEnabled) {
                put_u32(key, (unsigned)description.DiffuseMaterialSource);
                put_u32(key, (unsigned)description.AmbientMaterialSource);
                put_u32(key, (unsigned)description.EmissiveMaterialSource);
                put_u32(key, (unsigned)description.SpecularMaterialSource);
        }

        const unsigned lights = description.LightCount < MAXIMUM_VERTEX_LIGHTS
                ? description.LightCount : MAXIMUM_VERTEX_LIGHTS;
        put_u32(key, lights);
        for (unsigned light = 0; light < lights; ++light) {
                put_u32(key, (unsigned)description.Lights[light].Type);
        }

        put_u32(key, stages);
        for (unsigned stage = 0; stage < stages; ++stage) {
                // The generation mode, the coordinate set, the transform count and the projected flag all
                // decide the text, and the whole word carries all four.
                put_u32(key, (unsigned)description.Stages[stage].TextureCoordinateIndex);
                put_u32(key, (unsigned)description.Stages[stage].TextureTransformFlags);
        }

        put_flag(key, description.FogEnabled);
        // Read only with the fog on; the generator writes a constant factor otherwise.
        if (description.FogEnabled) {
                put_u32(key, (unsigned)description.FogVertexMode);
                put_flag(key, description.RangeFog);
        }
}

void put_pipeline(GlesProgramKey &key, const PixelPipelineDescription &pipeline, bool whole)
{
        put_flag(key, pipeline.AlphaTestEnabled);
        // Read only with the alpha test on: the comparison is written inside that branch.
        if (pipeline.AlphaTestEnabled) {
                put_u32(key, (unsigned)pipeline.AlphaFunction);
        }
        put_flag(key, pipeline.FogEnabled);
        // The fixed-function generator refuses both of these rather than drawing a D3D11 effect as
        // something else, and the refusal is cached under the same key as a successful program.
        put_flag(key, pipeline.AlphaToCoverage);
        put_flag(key, pipeline.TerrainRelight);
        (void)whole;
}

void put_combiner_description(GlesProgramKey &key, const CombinerDescription &description)
{
        const unsigned stages = description.StageCount < MAXIMUM_COMBINER_STAGES
                ? description.StageCount : MAXIMUM_COMBINER_STAGES;
        put_u32(key, stages);
        for (unsigned stage = 0; stage < stages; ++stage) {
                const CombinerStage &source = description.Stages[stage];
                put_u32(key, (unsigned)source.ColourOperation);
                put_u32(key, (unsigned)source.ColourArgument0);
                put_u32(key, (unsigned)source.ColourArgument1);
                put_u32(key, (unsigned)source.ColourArgument2);
                put_u32(key, (unsigned)source.AlphaOperation);
                put_u32(key, (unsigned)source.AlphaArgument0);
                put_u32(key, (unsigned)source.AlphaArgument1);
                put_u32(key, (unsigned)source.AlphaArgument2);
                put_flag(key, source.TextureBound);
                put_u32(key, (unsigned)source.Constant);
                put_u32(key, (unsigned)source.ResultArgument);
        }
        put_flag(key, description.SpecularAdd);
        put_flag(key, description.FlatShading);
        put_flag(key, description.ShadowReceiving);
        put_flag(key, description.SmokeGlow);
        put_flag(key, description.TeamGlow);
        put_u32(key, description.SoftParticle);
        put_u32(key, description.DrawEffect);
        put_u32(key, description.FireLook);
        put_pipeline(key, description.PixelPipeline, false);
}

} // namespace

std::string Gles_Vertex_Text_Key(const VertexPipelineDescription &vertex)
{
        std::string key = VertexShader_Key(vertex);
        // The shared key names the D3D9/D3D11 text.  Flat interpolation and range fog exist only in
        // the GLES text, so without these suffixes two different programs would collide in the map
        // in front of it (the binary key already distinguishes them, but the map is keyed by string).
        if (vertex.FlatShading) {
                key += ":FF";
        }
        if (vertex.FogEnabled && vertex.RangeFog) {
                key += ":RF";
        }
        if (vertex.LightingEnabled && (vertex.FVF & D3DFVF_NORMAL) && vertex.NormalizeNormals) {
                key += ":NN";
        }
        if (vertex.HemiAmbient) {
                key += ":HA";
        }
        if (vertex.SmokeGlow) {
                key += ":SG";
        }
        if (vertex.SoftParticle) {
                key += ":SP";
        }
        if (vertex.FireLook) {
                key += ":FL";
        }
        return key;
}

std::string Gles_Combiner_Text_Key(const CombinerDescription &combiner)
{
        std::string key = CombinerShader_Key(combiner);
        if (combiner.FlatShading) {
                key += ":FF";
        }
        if (combiner.ShadowReceiving) {
                key += ":SR";
        }
        if (combiner.SmokeGlow) {
                key += ":SG";
        }
        if (combiner.TeamGlow) {
                key += ":TG";
        }
        if (combiner.SoftParticle != 0) {
                key += ":SP";
        }
        if (combiner.DrawEffect != 0) {
                key += ":DE";
        }
        if (combiner.FireLook != 0) {
                key += ":FL";
        }
        if (combiner.PixelPipeline.AlphaToCoverage) {
                key += ":AC";
        }
        if (combiner.PixelPipeline.TerrainRelight) {
                key += ":TR";
        }
        // D3DTSS_CONSTANT is written into the generated expression, and D3DTSS_RESULTARG chooses
        // whether the stage writes CURRENT or TEMP; neither is in CombinerShader_Key.
        char field[32];
        for (unsigned stage = 0; stage < combiner.StageCount && stage < MAXIMUM_COMBINER_STAGES; ++stage) {
                snprintf(field, sizeof(field), ":K%08lxR%08lx",
                        (unsigned long)combiner.Stages[stage].Constant,
                        (unsigned long)combiner.Stages[stage].ResultArgument);
                key += field;
        }
        return key;
}

bool Gles_Program_Key(GlesProgramKey &key, int vertexEngine, const VertexPipelineDescription &vertex,
        int pixelEngine, const CombinerDescription &combiner)
{
        key.Length = 0;
        key.Hash = HASH_SEED;
        key.Overflow = false;

        const bool engineVertex = vertexEngine >= 0;
        const bool enginePixel = pixelEngine >= 0;

        // The kind first, so the four shapes - fixed/fixed, engine/fixed, fixed/engine and
        // engine/engine - can never share a key whatever their descriptions hold.
        put_u32(key, (engineVertex ? 1u : 0u) | (enginePixel ? 2u : 0u));
        if (engineVertex) {
                put_u32(key, (unsigned)vertexEngine);
        } else {
                put_vertex_description(key, vertex);
        }
        if (enginePixel) {
                put_u32(key, (unsigned)pixelEngine);
                // The GLES engine-pixel text marks the colour inputs flat when the fixed vertex half
                // provokes, so the interpolation is part of the program identity.
                put_flag(key, combiner.FlatShading);
                put_pipeline(key, combiner.PixelPipeline, true);
        } else {
                put_combiner_description(key, combiner);
        }
        return !key.Overflow;
}
