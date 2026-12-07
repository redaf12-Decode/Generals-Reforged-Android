// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Host tests for the GLES program key and the cache in front of the program map.
**
** Both are pure logic: a key is bytes built from two description structs, and the cache is a table of
** those keys.  No GL, no SDL, no driver, so a draw that repeats a description is a number a test can
** read rather than an opinion about a frame rate.
**
** What is pinned here:
**
**   - a key carries exactly what the generator reads.  Each field the fixed-function GLSL generators
**     read is mutated on its own and the key must change; each field they ignore is mutated and the
**     key must not.  The shell script beside this file reads the two generator bodies and fails when a
**     field appears there that the key does not carry, so the list cannot drift.
**
**   - bytes no program reads cannot reach the key: padding, the stages past StageCount, and - the bug
**     this was written for - the description an engine-vertex draw never builds.
**
**   - the cache answers every description it has seen, however many a scene alternates.  The memo it
**     replaced held four and searched them in order, so a fifth description made every lookup a miss
**     for the rest of the frame.
**
**   - a refused program stays refused without being rebuilt, a cleared cache forgets, and a context
**     change (GlesShaders::Release_All) leaves nothing behind.
**
** The last test times the two key paths against each other on this machine, because the point of the
** change is a cost per draw that the compiler cannot prove: it prints both numbers and fails if the
** new path is not the cheaper one.
*/

#include "GlesProgramCache.h"
#include "GlesProgramKey.h"

#include "Platform/D3D9Posix.h"
#include "ffshader.h"
#include "ffvertex.h"

#include <map>
#include <string>
#include <string.h>
#include <stdio.h>
#include <time.h>

namespace {

unsigned g_failures = 0;
unsigned g_checks = 0;

/// Fills an object's bytes through a void pointer.  The descriptions carry default member
/// initialisers, so gcc's -Wclass-memaccess would flag a memset on the object itself; the point here
/// is exactly to write the bytes a real description never has, padding included.
void fill_bytes(void *memory, size_t bytes, unsigned char value)
{
        memset(memory, value, bytes);
}

void expect(unsigned actual, unsigned wanted, const char *what)
{
        ++g_checks;
        if (actual != wanted) {
                printf("FAIL %s: got %u, wanted %u\n", what, actual, wanted);
                ++g_failures;
        }
}

void expect_true(bool value, const char *what)
{
        ++g_checks;
        if (!value) {
                printf("FAIL %s\n", what);
                ++g_failures;
        }
}

//-------------------------------------------------------------------------------------------------
// The descriptions.  One realistic pair, and one field changed at a time.
//-------------------------------------------------------------------------------------------------

VertexPipelineDescription make_vertex()
{
        VertexPipelineDescription vertex = {};
        vertex.FVF = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1;
        vertex.LightingEnabled = true;
        vertex.SpecularEnabled = true;
        vertex.LocalViewer = true;
        vertex.ColourVertexEnabled = true;
        vertex.DiffuseMaterialSource = D3DMCS_COLOR1;
        vertex.AmbientMaterialSource = D3DMCS_MATERIAL;
        vertex.EmissiveMaterialSource = D3DMCS_MATERIAL;
        vertex.SpecularMaterialSource = D3DMCS_COLOR2;
        vertex.LightCount = 1;
        vertex.Lights[0].Type = D3DLIGHT_DIRECTIONAL;
        vertex.StageCount = 1;
        vertex.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_PASSTHRU;
        vertex.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
        vertex.FogEnabled = true;
        vertex.FogVertexMode = D3DFOG_LINEAR;
        return vertex;
}

CombinerDescription make_combiner()
{
        CombinerDescription combiner = {};
        combiner.StageCount = 1;
        combiner.Stages[0].ColourOperation = D3DTOP_MODULATE;
        combiner.Stages[0].ColourArgument0 = D3DTA_CURRENT;
        combiner.Stages[0].ColourArgument1 = D3DTA_TEXTURE;
        combiner.Stages[0].ColourArgument2 = D3DTA_DIFFUSE;
        combiner.Stages[0].AlphaOperation = D3DTOP_SELECTARG1;
        combiner.Stages[0].AlphaArgument0 = D3DTA_CURRENT;
        combiner.Stages[0].AlphaArgument1 = D3DTA_TEXTURE;
        combiner.Stages[0].AlphaArgument2 = D3DTA_DIFFUSE;
        combiner.Stages[0].TextureCoordinateIndex = 0;
        combiner.Stages[0].TextureBound = true;
        combiner.PixelPipeline.AlphaTestEnabled = true;
        combiner.PixelPipeline.AlphaFunction = D3DCMP_GREATEREQUAL;
        combiner.PixelPipeline.FogEnabled = true;
        return combiner;
}

// A description sized to exercise the key's capacity: the audit measured 300/312/316/352/364 bytes
// for the cases below, all of them wider than the old 288-byte buffer.
VertexPipelineDescription make_sized_vertex(bool lit, bool colour_vertex, unsigned lights,
        unsigned stages, bool fog, bool normal)
{
        VertexPipelineDescription vertex = {};
        vertex.FVF = D3DFVF_XYZ
                | (normal ? D3DFVF_NORMAL : 0)
                | (colour_vertex ? D3DFVF_DIFFUSE : 0)
                | (stages >= 4 ? D3DFVF_TEX4 : stages == 3 ? D3DFVF_TEX3
                        : stages == 2 ? D3DFVF_TEX2 : D3DFVF_TEX1);
        vertex.LightingEnabled = lit;
        vertex.SpecularEnabled = true;
        vertex.LocalViewer = true;
        vertex.NormalizeNormals = normal;
        vertex.ColourVertexEnabled = colour_vertex;
        vertex.DiffuseMaterialSource = D3DMCS_COLOR1;
        vertex.AmbientMaterialSource = D3DMCS_COLOR1;
        vertex.EmissiveMaterialSource = D3DMCS_COLOR1;
        vertex.SpecularMaterialSource = D3DMCS_COLOR2;
        vertex.LightCount = lights;
        for (unsigned i = 0; i < lights; ++i) {
                vertex.Lights[i].Type = D3DLIGHT_DIRECTIONAL;
        }
        vertex.StageCount = stages;
        for (unsigned i = 0; i < stages; ++i) {
                vertex.Stages[i].TextureCoordinateIndex = i;
                vertex.Stages[i].TextureTransformFlags = D3DTTFF_COUNT2;
        }
        vertex.FogEnabled = fog;
        vertex.FogVertexMode = D3DFOG_LINEAR;
        return vertex;
}

CombinerDescription make_sized_combiner(unsigned stages, bool fog)
{
        CombinerDescription combiner = {};
        combiner.StageCount = stages;
        for (unsigned i = 0; i < stages; ++i) {
                combiner.Stages[i].ColourOperation = D3DTOP_MODULATE;
                combiner.Stages[i].ColourArgument0 = D3DTA_CURRENT;
                combiner.Stages[i].ColourArgument1 = D3DTA_TEXTURE;
                combiner.Stages[i].ColourArgument2 = D3DTA_DIFFUSE;
                combiner.Stages[i].AlphaOperation = D3DTOP_MODULATE;
                combiner.Stages[i].AlphaArgument0 = D3DTA_CURRENT;
                combiner.Stages[i].AlphaArgument1 = D3DTA_TEXTURE;
                combiner.Stages[i].AlphaArgument2 = D3DTA_DIFFUSE;
                combiner.Stages[i].TextureBound = true;
                combiner.Stages[i].Constant = 0;
                combiner.Stages[i].ResultArgument = D3DTA_CURRENT;
        }
        combiner.PixelPipeline.AlphaTestEnabled = true;
        combiner.PixelPipeline.AlphaFunction = D3DCMP_GREATER;
        combiner.PixelPipeline.FogEnabled = fog;
        return combiner;
}


GlesProgramKey vertex_key(const VertexPipelineDescription &vertex)
{
        CombinerDescription combiner = make_combiner();
        GlesProgramKey key;
        Gles_Program_Key(key, -1, vertex, -1, combiner);
        return key;
}

GlesProgramKey combiner_key(const CombinerDescription &combiner)
{
        VertexPipelineDescription vertex = make_vertex();
        GlesProgramKey key;
        Gles_Program_Key(key, -1, vertex, -1, combiner);
        return key;
}

/// Every field Gles_Fixed_Function_Vertex_GLSL reads, changed one at a time.
struct VertexChange
{
        const char *What;
        void (*Apply)(VertexPipelineDescription &);
};

void vertex_fvf(VertexPipelineDescription &v) { v.FVF |= D3DFVF_SPECULAR; }
void vertex_lighting(VertexPipelineDescription &v) { v.LightingEnabled = false; }
void vertex_specular(VertexPipelineDescription &v) { v.SpecularEnabled = false; }
void vertex_local_viewer(VertexPipelineDescription &v) { v.LocalViewer = false; }
void vertex_colour_vertex(VertexPipelineDescription &v) { v.ColourVertexEnabled = false; }
void vertex_flat_shading(VertexPipelineDescription &v) { v.FlatShading = true; }
void vertex_normalize_normals(VertexPipelineDescription &v) { v.NormalizeNormals = true; }
void vertex_diffuse_source(VertexPipelineDescription &v) { v.DiffuseMaterialSource = D3DMCS_COLOR2; }
void vertex_ambient_source(VertexPipelineDescription &v) { v.AmbientMaterialSource = D3DMCS_COLOR1; }
void vertex_emissive_source(VertexPipelineDescription &v) { v.EmissiveMaterialSource = D3DMCS_COLOR1; }
void vertex_specular_source(VertexPipelineDescription &v) { v.SpecularMaterialSource = D3DMCS_MATERIAL; }
void vertex_light_count(VertexPipelineDescription &v)
{
        v.LightCount = 2;
        v.Lights[1].Type = D3DLIGHT_POINT;
}
void vertex_light_type(VertexPipelineDescription &v) { v.Lights[0].Type = D3DLIGHT_SPOT; }
void vertex_stage_count(VertexPipelineDescription &v)
{
        v.StageCount = 2;
        v.Stages[1].TextureCoordinateIndex = D3DTSS_TCI_PASSTHRU;
        v.Stages[1].TextureTransformFlags = D3DTTFF_COUNT2;
}
void vertex_coordinate_index(VertexPipelineDescription &v) { v.Stages[0].TextureCoordinateIndex = 1; }
void vertex_transform_flags(VertexPipelineDescription &v) { v.Stages[0].TextureTransformFlags = D3DTTFF_COUNT4; }
void vertex_fog(VertexPipelineDescription &v) { v.FogEnabled = false; }
void vertex_fog_mode(VertexPipelineDescription &v) { v.FogVertexMode = D3DFOG_EXP2; }
void vertex_range_fog(VertexPipelineDescription &v) { v.RangeFog = true; }

const VertexChange VERTEX_CHANGES[] = {
        { "the FVF", vertex_fvf },
        { "lighting", vertex_lighting },
        { "the specular vertex colour", vertex_specular },
        { "the local viewer", vertex_local_viewer },
        { "COLORVERTEX", vertex_colour_vertex },
        { "flat shading", vertex_flat_shading },
        { "normalize normals", vertex_normalize_normals },
        { "the diffuse material source", vertex_diffuse_source },
        { "the ambient material source", vertex_ambient_source },
        { "the emissive material source", vertex_emissive_source },
        { "the specular material source", vertex_specular_source },
        { "the light count", vertex_light_count },
        { "a light's type", vertex_light_type },
        { "the stage count", vertex_stage_count },
        { "a stage's coordinate set", vertex_coordinate_index },
        { "a stage's transform flags", vertex_transform_flags },
        { "fog", vertex_fog },
        { "the fog mode", vertex_fog_mode },
        { "range fog", vertex_range_fog },
};

/// Every field Gles_Fixed_Function_Pixel_GLSL reads, changed one at a time.
struct CombinerChange
{
        const char *What;
        void (*Apply)(CombinerDescription &);
};

void combiner_stage_count(CombinerDescription &c)
{
        c.StageCount = 2;
        c.Stages[1].ColourOperation = D3DTOP_MODULATE;
        c.Stages[1].ColourArgument1 = D3DTA_TEXTURE;
        c.Stages[1].ColourArgument2 = D3DTA_CURRENT;
        c.Stages[1].AlphaOperation = D3DTOP_SELECTARG1;
        c.Stages[1].AlphaArgument1 = D3DTA_TEXTURE;
        c.Stages[1].TextureBound = true;
}
void combiner_colour_operation(CombinerDescription &c) { c.Stages[0].ColourOperation = D3DTOP_ADD; }
void combiner_colour_argument0(CombinerDescription &c) { c.Stages[0].ColourArgument0 = D3DTA_TFACTOR; }
void combiner_colour_argument1(CombinerDescription &c) { c.Stages[0].ColourArgument1 = D3DTA_DIFFUSE; }
void combiner_colour_argument2(CombinerDescription &c) { c.Stages[0].ColourArgument2 = D3DTA_TFACTOR; }
void combiner_alpha_operation(CombinerDescription &c) { c.Stages[0].AlphaOperation = D3DTOP_MODULATE; }
void combiner_alpha_argument0(CombinerDescription &c) { c.Stages[0].AlphaArgument0 = D3DTA_TFACTOR; }
void combiner_alpha_argument1(CombinerDescription &c) { c.Stages[0].AlphaArgument1 = D3DTA_DIFFUSE; }
void combiner_alpha_argument2(CombinerDescription &c) { c.Stages[0].AlphaArgument2 = D3DTA_TFACTOR; }
void combiner_texture_bound(CombinerDescription &c) { c.Stages[0].TextureBound = false; }
void combiner_specular_add(CombinerDescription &c) { c.SpecularAdd = true; }
void combiner_flat_shading(CombinerDescription &c) { c.FlatShading = true; }
void combiner_constant(CombinerDescription &c) { c.Stages[0].Constant = 0x12345678u; }
void combiner_result_argument(CombinerDescription &c) { c.Stages[0].ResultArgument = D3DTA_TEMP; }
void combiner_alpha_test(CombinerDescription &c) { c.PixelPipeline.AlphaTestEnabled = false; }
void combiner_alpha_function(CombinerDescription &c) { c.PixelPipeline.AlphaFunction = D3DCMP_LESS; }
void combiner_pipeline_fog(CombinerDescription &c) { c.PixelPipeline.FogEnabled = false; }

const CombinerChange COMBINER_CHANGES[] = {
        { "the stage count", combiner_stage_count },
        { "a stage's colour operation", combiner_colour_operation },
        { "a stage's colour argument 0", combiner_colour_argument0 },
        { "a stage's colour argument 1", combiner_colour_argument1 },
        { "a stage's colour argument 2", combiner_colour_argument2 },
        { "a stage's alpha operation", combiner_alpha_operation },
        { "a stage's alpha argument 0", combiner_alpha_argument0 },
        { "a stage's alpha argument 1", combiner_alpha_argument1 },
        { "a stage's alpha argument 2", combiner_alpha_argument2 },
        { "whether a stage's texture is bound", combiner_texture_bound },
        { "the specular add", combiner_specular_add },
        { "flat shading", combiner_flat_shading },
        { "the stage constant", combiner_constant },
        { "the result argument", combiner_result_argument },
        { "the alpha test", combiner_alpha_test },
        { "the alpha function", combiner_alpha_function },
        { "the pipeline fog", combiner_pipeline_fog },
};

//-------------------------------------------------------------------------------------------------
// The key.
//-------------------------------------------------------------------------------------------------

void test_key_is_stable()
{
        const VertexPipelineDescription vertex = make_vertex();
        const CombinerDescription combiner = make_combiner();
        GlesProgramKey first, second;
        expect_true(Gles_Program_Key(first, -1, vertex, -1, combiner), "the realistic key builds");
        expect_true(Gles_Program_Key(second, -1, vertex, -1, combiner), "the realistic key builds twice");
        expect_true(!first.Overflow, "the realistic key does not overflow");
        expect_true(first == second, "the same descriptions make the same key twice");
        expect(first.Length, second.Length, "and the same length");
        expect(first.Hash, second.Hash, "and the same hash");
        expect(first.Length, 196, "the realistic fixed/fixed key is 196 bytes");
        expect_true(first.Length <= GlesProgramKey::MAXIMUM_BYTES, "the key fits its buffer");
}

// The audit's GLES-PK-01: a maximal fixed/fixed key is 364 bytes, but the buffer was 288.  Every
// named case is pinned by its exact serialized size, so a field added to the builder without a
// matching capacity update fails here as well as at the static assertion.
void test_key_capacity()
{
        struct Case
        {
                const char *What;
                bool Lit;
                bool ColourVertex;
                unsigned Lights;
                unsigned VertexStages;
                unsigned CombinerStages;
                bool Fog;
                bool Normal;
                unsigned Bytes;
        };
        static const Case cases[] = {
                { "the realistic fixed/fixed key", true, true, 1, 1, 1, true, true, 196 },
                { "a lit 3-stage key", true, true, 1, 3, 3, true, true, 300 },
                { "a lit 3-stage key with four lights", true, true, 4, 3, 3, true, true, 312 },
                { "an unlit 4-stage key", false, false, 0, 4, 4, false, false, 316 },
                { "a lit 4-stage key", true, true, 1, 4, 4, true, true, 352 },
                { "the maximum supported description", true, true, 4, 4, 4, true, true, 364 },
        };
        for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
                const Case &c = cases[i];
                const VertexPipelineDescription vertex = make_sized_vertex(
                        c.Lit, c.ColourVertex, c.Lights, c.VertexStages, c.Fog, c.Normal);
                const CombinerDescription combiner = make_sized_combiner(c.CombinerStages, c.Fog);
                GlesProgramKey key;
                expect_true(Gles_Program_Key(key, -1, vertex, -1, combiner), c.What);
                expect_true(!key.Overflow, c.What);
                expect(key.Length, c.Bytes, c.What);
                expect_true(key.Length <= GlesProgramKey::MAXIMUM_BYTES, c.What);
        }
}

// Two identical maximal descriptions must make the same key; a description differing only in the
// last words serialized must not.  The last word is the pixel pipeline's terrain-relight flag, and
// the last stage's result argument is the latest word written inside the stage loop.
void test_late_fields_are_distinct()
{
        const VertexPipelineDescription vertex = make_sized_vertex(true, true, 4, 4, true, true);
        CombinerDescription combiner = make_sized_combiner(4, true);
        combiner.PixelPipeline.TerrainRelight = true;

        GlesProgramKey first, second;
        expect_true(Gles_Program_Key(first, -1, vertex, -1, combiner), "the maximal key builds");
        expect_true(Gles_Program_Key(second, -1, vertex, -1, combiner), "the maximal key builds twice");
        expect_true(first == second, "identical maximal descriptions make the same key");
        expect(first.Length, second.Length, "and the same length");
        expect(first.Hash, second.Hash, "and the same hash");
        expect(first.Length, GlesProgramKey::MAXIMUM_BYTES, "the maximal key fills the buffer exactly");

        CombinerDescription late = combiner;
        late.PixelPipeline.TerrainRelight = false;
        GlesProgramKey changed;
        expect_true(Gles_Program_Key(changed, -1, vertex, -1, late), "the late-field key builds");
        expect_true(first != changed, "the last serialized field changes the key");

        CombinerDescription stage_late = combiner;
        stage_late.Stages[3].ResultArgument = D3DTA_TEMP;
        GlesProgramKey stage_changed;
        expect_true(Gles_Program_Key(stage_changed, -1, vertex, -1, stage_late),
                "the late-stage key builds");
        expect_true(first != stage_changed, "a late stage field changes the key");
}

// The builder clamps StageCount and LightCount to the arrays it serializes, so a description that
// claims more than the arrays hold is clamped to the maximum key, not rejected and not overrun.
void test_capacity_boundary_clamps_counts()
{
        const VertexPipelineDescription maximal_vertex = make_sized_vertex(true, true, 4, 4, true, true);
        const CombinerDescription maximal_combiner = make_sized_combiner(4, true);
        GlesProgramKey maximal;
        expect_true(Gles_Program_Key(maximal, -1, maximal_vertex, -1, maximal_combiner),
                "the maximum builds");

        VertexPipelineDescription over_vertex = maximal_vertex;
        over_vertex.LightCount = 1000;
        over_vertex.StageCount = 1000;
        CombinerDescription over_combiner = maximal_combiner;
        over_combiner.StageCount = 1000;
        GlesProgramKey over;
        expect_true(Gles_Program_Key(over, -1, over_vertex, -1, over_combiner),
                "an over-large count still builds");
        expect_true(!over.Overflow, "an over-large count does not overflow");
        expect_true(over == maximal, "counts past the arrays are clamped to the maximum");
        expect(over.Length, GlesProgramKey::MAXIMUM_BYTES, "and the key is exactly the maximum");

        VertexPipelineDescription none = maximal_vertex;
        none.StageCount = 0;
        CombinerDescription no_combiner = maximal_combiner;
        no_combiner.StageCount = 0;
        GlesProgramKey empty;
        expect_true(Gles_Program_Key(empty, -1, none, -1, no_combiner), "a zero-stage description builds");
        expect_true(!empty.Overflow, "a zero-stage description does not overflow");
        expect_true(empty.Length < maximal.Length, "and it is shorter than the maximum");
}


// The bug: GlesDevice9::Gpu_Draw built no vertex description for an engine-vertex draw, and the memo
// compared the whole struct with memcmp, so every engine draw compared stack garbage.
void test_engine_halves_ignore_the_description()
{
        CombinerDescription combiner = make_combiner();
        VertexPipelineDescription clean = make_vertex();
        VertexPipelineDescription garbage = make_vertex();
        fill_bytes(&garbage, sizeof(garbage), 0xA5);

        GlesProgramKey cleanKey, garbageKey;
        Gles_Program_Key(cleanKey, 3, clean, -1, combiner);
        Gles_Program_Key(garbageKey, 3, garbage, -1, combiner);
        expect_true(cleanKey == garbageKey, "an engine vertex program is keyed by its id, not by the description");

        GlesProgramKey otherEngine;
        Gles_Program_Key(otherEngine, 4, garbage, -1, combiner);
        expect_true(otherEngine != cleanKey, "a different engine vertex program is a different key");

        // The pixel half: an engine pixel program is keyed by its id and the pipeline it is generated
        // from, and by nothing else in the combiner.
        CombinerDescription changed = combiner;
        changed.StageCount = 3;
        changed.Stages[2].ColourOperation = D3DTOP_ADD;
        GlesProgramKey enginePixel, enginePixelChanged;
        Gles_Program_Key(enginePixel, -1, clean, 5, combiner);
        Gles_Program_Key(enginePixelChanged, -1, clean, 5, changed);
        expect_true(enginePixel == enginePixelChanged, "an engine pixel program ignores the combiner stages");

        changed.PixelPipeline.AlphaTestEnabled = false;
        Gles_Program_Key(enginePixelChanged, -1, clean, 5, changed);
        expect_true(enginePixel != enginePixelChanged, "an engine pixel program carries its pipeline");

        changed = combiner;
        changed.FlatShading = true;
        Gles_Program_Key(enginePixelChanged, -1, clean, 5, changed);
        expect_true(enginePixel != enginePixelChanged,
                "an engine pixel program carries the flat-interpolation variant");
}

void test_the_four_kinds_are_distinct()
{
        const VertexPipelineDescription vertex = make_vertex();
        const CombinerDescription combiner = make_combiner();
        GlesProgramKey fixedFixed, engineFixed, fixedEngine, engineEngine;
        Gles_Program_Key(fixedFixed, -1, vertex, -1, combiner);
        Gles_Program_Key(engineFixed, 2, vertex, -1, combiner);
        Gles_Program_Key(fixedEngine, -1, vertex, 2, combiner);
        Gles_Program_Key(engineEngine, 2, vertex, 2, combiner);
        expect_true(fixedFixed != engineFixed, "a fixed-function vertex half is not an engine vertex half");
        expect_true(fixedFixed != fixedEngine, "a fixed-function pixel half is not an engine pixel half");
        expect_true(engineFixed != fixedEngine, "the two halves' engine ids do not stand in for each other");
        expect_true(engineEngine != engineFixed && engineEngine != fixedEngine, "engine/engine is its own key");
        expect_true(fixedFixed != engineEngine, "fixed/fixed is its own key");
}

void test_padding_and_unread_bytes_do_not_reach_the_key()
{
        // Two descriptions with the same fields and different bytes everywhere else - padding, and the
        // stages past the count.  A key built from the struct's memory would differ here.
        VertexPipelineDescription zeroed = make_vertex();
        VertexPipelineDescription noisy = make_vertex();
        fill_bytes(&noisy, sizeof(noisy), 0x5A);
        noisy.FVF = zeroed.FVF;
        noisy.LightingEnabled = zeroed.LightingEnabled;
        noisy.SpecularEnabled = zeroed.SpecularEnabled;
        noisy.LocalViewer = zeroed.LocalViewer;
        noisy.ColourVertexEnabled = zeroed.ColourVertexEnabled;
        noisy.FlatShading = zeroed.FlatShading;
        noisy.NormalizeNormals = zeroed.NormalizeNormals;
        noisy.DiffuseMaterialSource = zeroed.DiffuseMaterialSource;
        noisy.AmbientMaterialSource = zeroed.AmbientMaterialSource;
        noisy.EmissiveMaterialSource = zeroed.EmissiveMaterialSource;
        noisy.SpecularMaterialSource = zeroed.SpecularMaterialSource;
        noisy.LightCount = zeroed.LightCount;
        noisy.Lights[0] = zeroed.Lights[0];
        noisy.StageCount = zeroed.StageCount;
        noisy.Stages[0] = zeroed.Stages[0];
        noisy.FogEnabled = zeroed.FogEnabled;
        noisy.FogVertexMode = zeroed.FogVertexMode;
        noisy.RangeFog = zeroed.RangeFog;
        noisy.HemiAmbient = zeroed.HemiAmbient;
        noisy.SmokeGlow = zeroed.SmokeGlow;
        noisy.SoftParticle = zeroed.SoftParticle;
        noisy.FireLook = zeroed.FireLook;
        expect_true(vertex_key(zeroed) == vertex_key(noisy),
                "unread bytes - padding, and the stages past the count - are not part of the key");

        // A stage past StageCount is read by nothing: the generator writes a constant for it.
        VertexPipelineDescription later = zeroed;
        later.Stages[1].TextureCoordinateIndex = 3;
        later.Stages[1].TextureTransformFlags = D3DTTFF_COUNT4;
        later.Stages[3].TextureTransformFlags = D3DTTFF_COUNT4;
        expect_true(vertex_key(zeroed) == vertex_key(later), "the stages past StageCount are not part of the key");

        CombinerDescription combiner = make_combiner();
        CombinerDescription combinerLater = combiner;
        combinerLater.Stages[2].ColourOperation = D3DTOP_ADD;
        combinerLater.Stages[3].AlphaOperation = D3DTOP_ADD;
        expect_true(combiner_key(combiner) == combiner_key(combinerLater),
                "the combiner stages past StageCount are not part of the key");
}

void test_the_gles_text_key_carries_what_the_shared_key_does_not()
{
        const VertexPipelineDescription vertex = make_vertex();
        VertexPipelineDescription changed = vertex;
        changed.FlatShading = true;
        expect_true(Gles_Vertex_Text_Key(vertex) != Gles_Vertex_Text_Key(changed),
                "flat shading changes the GLES vertex text key, not just the binary key");
        changed = vertex;
        changed.RangeFog = true;
        expect_true(Gles_Vertex_Text_Key(vertex) != Gles_Vertex_Text_Key(changed),
                "range fog changes the GLES vertex text key");
        changed = vertex;
        changed.NormalizeNormals = true;
        expect_true(Gles_Vertex_Text_Key(vertex) != Gles_Vertex_Text_Key(changed),
                "normalize normals changes the GLES vertex text key");
        VertexPipelineDescription no_fog = vertex;
        no_fog.FogEnabled = false;
        changed = no_fog;
        changed.RangeFog = true;
        expect_true(Gles_Vertex_Text_Key(no_fog) == Gles_Vertex_Text_Key(changed),
                "range fog is keyed only when fog is on");

        const CombinerDescription combiner = make_combiner();
        CombinerDescription changedCombiner = combiner;
        changedCombiner.FlatShading = true;
        expect_true(Gles_Combiner_Text_Key(combiner) != Gles_Combiner_Text_Key(changedCombiner),
                "flat shading changes the GLES pixel text key");
        changedCombiner = combiner;
        changedCombiner.Stages[0].Constant = 0x01020304u;
        expect_true(Gles_Combiner_Text_Key(combiner) != Gles_Combiner_Text_Key(changedCombiner),
                "a stage constant changes the GLES pixel text key");
        changedCombiner = combiner;
        changedCombiner.Stages[0].ResultArgument = D3DTA_TEMP;
        expect_true(Gles_Combiner_Text_Key(combiner) != Gles_Combiner_Text_Key(changedCombiner),
                "a result argument changes the GLES pixel text key");
}

void test_every_field_the_generator_reads_is_in_the_key()
{
        const VertexPipelineDescription vertex = make_vertex();
        for (unsigned i = 0; i < sizeof(VERTEX_CHANGES) / sizeof(VERTEX_CHANGES[0]); ++i) {
                VertexPipelineDescription changed = vertex;
                VERTEX_CHANGES[i].Apply(changed);
                char what[160];
                snprintf(what, sizeof(what), "changing %s changes the key", VERTEX_CHANGES[i].What);
                expect_true(vertex_key(vertex) != vertex_key(changed), what);
        }

        const CombinerDescription combiner = make_combiner();
        for (unsigned i = 0; i < sizeof(COMBINER_CHANGES) / sizeof(COMBINER_CHANGES[0]); ++i) {
                CombinerDescription changed = combiner;
                COMBINER_CHANGES[i].Apply(changed);
                char what[160];
                snprintf(what, sizeof(what), "changing %s changes the key", COMBINER_CHANGES[i].What);
                expect_true(combiner_key(combiner) != combiner_key(changed), what);
        }
}

void test_refused_fields_are_still_in_the_key()
{
        // The GLES generator refuses these rather than drawing a different effect.  A refusal is a
        // cached answer, so two descriptions that differ only here must not share one entry.
        const VertexPipelineDescription vertex = make_vertex();
        VertexPipelineDescription changed = vertex;
        changed.SmokeGlow = true;
        expect_true(vertex_key(vertex) != vertex_key(changed), "the smoke glow is in the GLES vertex key");
        changed = vertex;
        changed.SoftParticle = true;
        expect_true(vertex_key(vertex) != vertex_key(changed), "the soft particle flag is in the GLES vertex key");
        changed = vertex;
        changed.FireLook = true;
        expect_true(vertex_key(vertex) != vertex_key(changed), "the fire look is in the GLES vertex key");
        changed = vertex;
        changed.HemiAmbient = true;
        expect_true(vertex_key(vertex) != vertex_key(changed), "the hemispheric ambient is in the GLES vertex key");

        // A read only inside a branch is keyed only under the same condition.
        changed = vertex;
        changed.LightingEnabled = false;
        VertexPipelineDescription unlit = changed;
        changed.LocalViewer = false;
        expect_true(vertex_key(unlit) == vertex_key(changed), "the local viewer is keyed only for a lit program");
        changed = vertex;
        changed.FogEnabled = false;
        VertexPipelineDescription noFog = changed;
        changed.FogVertexMode = D3DFOG_EXP;
        expect_true(vertex_key(noFog) == vertex_key(changed), "the fog mode is keyed only with the fog on");
        changed = vertex;
        changed.ColourVertexEnabled = false;
        VertexPipelineDescription noVertexColour = changed;
        changed.DiffuseMaterialSource = D3DMCS_COLOR2;
        expect_true(vertex_key(noVertexColour) == vertex_key(changed),
                "the material sources are keyed only with COLORVERTEX on");

        const CombinerDescription combiner = make_combiner();
        CombinerDescription combinerChanged = combiner;
        combinerChanged.Stages[0].TextureCoordinateIndex = 3;
        expect_true(combiner_key(combiner) == combiner_key(combinerChanged),
                "the pixel half's coordinate set is not in the GLES key");
        combinerChanged = combiner;
        combinerChanged.PixelPipeline.AlphaToCoverage = true;
        combinerChanged.PixelPipeline.TerrainRelight = true;
        expect_true(combiner_key(combiner) != combiner_key(combinerChanged),
                "alpha to coverage and terrain relight are in the GLES key");
        combinerChanged = combiner;
        combinerChanged.ShadowReceiving = true;
        combinerChanged.SmokeGlow = true;
        combinerChanged.TeamGlow = true;
        combinerChanged.SoftParticle = 2;
        combinerChanged.DrawEffect = 4;
        combinerChanged.FireLook = 1;
        expect_true(combiner_key(combiner) != combiner_key(combinerChanged),
                "the D3D11-only combiner flags are in the GLES key");
        combinerChanged = combiner;
        combinerChanged.PixelPipeline.AlphaTestEnabled = false;
        CombinerDescription noTest = combinerChanged;
        combinerChanged.PixelPipeline.AlphaFunction = D3DCMP_LESS;
        expect_true(combiner_key(noTest) == combiner_key(combinerChanged),
                "the alpha function is keyed only with the alpha test on");
}

//-------------------------------------------------------------------------------------------------
// The cache.
//-------------------------------------------------------------------------------------------------

struct Program
{
        int Id;
        bool Refused;
};

void test_a_repeated_description_is_a_hit()
{
        GlesProgramCache<Program> cache;
        Program program = { 1, false };
        const VertexPipelineDescription vertex = make_vertex();
        const CombinerDescription combiner = make_combiner();
        GlesProgramKey key;
        Gles_Program_Key(key, -1, vertex, -1, combiner);

        expect_true(cache.Find(key) == NULL, "an empty cache misses");
        cache.Insert(key, &program);
        expect_true(cache.Find(key) == &program, "the same description is answered from the cache");
        expect(cache.Hit_Count(), 1, "one hit");
        expect(cache.Miss_Count(), 1, "one miss");
        expect(cache.Entries(), 1, "one entry");
}

// The memo held four entries; a scene that alternates five descriptions missed on every draw.
void test_five_descriptions_alternate_without_losing_the_cache()
{
        GlesProgramCache<Program> cache;
        Program programs[8];
        GlesProgramKey keys[8];
        for (unsigned i = 0; i < 8; ++i) {
                programs[i].Id = (int)i;
                programs[i].Refused = false;
                VertexPipelineDescription vertex = make_vertex();
                vertex.StageCount = 1 + (i % 4);
                CombinerDescription combiner = make_combiner();
                combiner.Stages[0].ColourOperation = D3DTOP_MODULATE + (i % 3);
                Gles_Program_Key(keys[i], -1, vertex, -1, combiner);
        }

        for (unsigned round = 0; round < 100; ++round) {
                for (unsigned i = 0; i < 8; ++i) {
                        if (cache.Find(keys[i]) == NULL) {
                                cache.Insert(keys[i], &programs[i]);
                        }
                }
        }
        const unsigned misses = cache.Miss_Count();
        const unsigned hits = cache.Hit_Count();
        expect(misses, 8, "eight descriptions are inserted once each");
        expect(hits, 800 - 8, "and the other 792 draws are all answered from the cache");
        expect(cache.Entries(), 8, "all eight are still in the table");

        // And the answer is the program that was stored for that description, not a neighbour's.
        bool right = true;
        for (unsigned i = 0; i < 8; ++i) {
                const Program *found = cache.Find(keys[i]);
                if (found == NULL || found->Id != (int)i) {
                        right = false;
                }
        }
        expect_true(right, "every description finds its own program");
}

void test_many_programs_grow_the_table()
{
        GlesProgramCache<Program> cache;
        Program programs[200];
        GlesProgramKey keys[200];
        for (unsigned i = 0; i < 200; ++i) {
                programs[i].Id = (int)i;
                programs[i].Refused = false;
                VertexPipelineDescription vertex = make_vertex();
                vertex.FVF = D3DFVF_XYZ | (i << 8);
                CombinerDescription combiner = make_combiner();
                combiner.Stages[0].ColourArgument0 = D3DTA_TEMP + i;
                Gles_Program_Key(keys[i], -1, vertex, -1, combiner);
                cache.Insert(keys[i], &programs[i]);
        }
        expect(cache.Entries(), 200, "two hundred programs are all in the table");
        expect_true(cache.Growth_Count() >= 2, "the table grew to hold them");
        bool right = true;
        for (unsigned i = 0; i < 200; ++i) {
                const Program *found = cache.Find(keys[i]);
                if (found == NULL || found->Id != (int)i) {
                        right = false;
                }
        }
        expect_true(right, "and every one of them is still found after the growth");
}

// The capacity fix must not weaken the cache: the widest keys still insert, grow the table and find
// their own program.
void test_maximal_keys_survive_cache_growth()
{
        GlesProgramCache<Program> cache;
        enum { COUNT = 96 };
        Program programs[COUNT];
        GlesProgramKey keys[COUNT];
        for (unsigned i = 0; i < COUNT; ++i) {
                programs[i].Id = (int)i;
                programs[i].Refused = false;
                VertexPipelineDescription vertex = make_sized_vertex(true, true, 4, 4, true, true);
                vertex.FogVertexMode = D3DFOG_LINEAR + (i % 3);
                CombinerDescription combiner = make_sized_combiner(4, true);
                combiner.Stages[3].ColourArgument0 = D3DTA_CURRENT + i;
                expect_true(Gles_Program_Key(keys[i], -1, vertex, -1, combiner), "a maximal key builds");
                expect_true(!keys[i].Overflow, "a maximal key does not overflow");
                cache.Insert(keys[i], &programs[i]);
        }
        expect(cache.Entries(), COUNT, "every maximal key is in the table");
        expect_true(cache.Growth_Count() >= 1, "the table grew to hold them");
        bool right = true;
        for (unsigned i = 0; i < COUNT; ++i) {
                const Program *found = cache.Find(keys[i]);
                if (found == NULL || found->Id != (int)i) {
                        right = false;
                }
        }
        expect_true(right, "every maximal key still finds its own program after growth");
}


// Two keys that hash alike are told apart by their bytes: the hash picks the slot, the comparison
// decides.  The collision is forced rather than waited for, so the probe path is always exercised.
void test_a_hash_collision_is_resolved_by_the_bytes()
{
        GlesProgramCache<Program> cache;
        Program first = { 1, false }, second = { 2, false };
        const VertexPipelineDescription vertex = make_vertex();
        const CombinerDescription combiner = make_combiner();
        GlesProgramKey one, two;
        Gles_Program_Key(one, -1, vertex, -1, combiner);
        CombinerDescription other = combiner;
        other.Stages[0].ColourOperation = D3DTOP_ADD;
        Gles_Program_Key(two, -1, vertex, -1, other);
        two.Hash = one.Hash;   // the same slot, different bytes

        cache.Insert(one, &first);
        cache.Insert(two, &second);
        expect_true(cache.Find(one) == &first, "the first of two colliding keys is found");
        expect_true(cache.Find(two) == &second, "the second is found past the first");
        expect_true(cache.Probe_Count() >= 1, "and finding it took a probe");
}

// A program the generator or the driver refused is stored as the refusal it is: the draw after it
// reads the reason instead of asking for the text again.
void test_a_refusal_is_cached()
{
        GlesProgramCache<Program> cache;
        Program refused = { 7, true };
        const VertexPipelineDescription vertex = make_vertex();
        const CombinerDescription combiner = make_combiner();
        GlesProgramKey key;
        Gles_Program_Key(key, -1, vertex, -1, combiner);
        cache.Insert(key, &refused);

        unsigned built = 0;
        for (unsigned draw = 0; draw < 50; ++draw) {
                if (cache.Find(key) == NULL) {
                        ++built;
                        cache.Insert(key, &refused);
                }
        }
        expect(built, 0, "a refused program is not rebuilt on the next draw");
        expect_true(cache.Find(key) != NULL && cache.Find(key)->Refused, "and it still reads as refused");
}

void test_clear_forgets_everything()
{
        GlesProgramCache<Program> cache;
        Program program = { 1, false };
        const VertexPipelineDescription vertex = make_vertex();
        const CombinerDescription combiner = make_combiner();
        GlesProgramKey key;
        Gles_Program_Key(key, -1, vertex, -1, combiner);
        cache.Insert(key, &program);
        cache.Clear();
        expect(cache.Entries(), 0, "a cleared cache holds nothing");
        expect_true(cache.Find(key) == NULL,
                "a program from the old context is not handed to the new one");
}

//-------------------------------------------------------------------------------------------------
// The cost, measured rather than argued.
//-------------------------------------------------------------------------------------------------

double now_ns()
{
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        return (double)now.tv_sec * 1.0e9 + (double)now.tv_nsec;
}

void test_the_new_path_is_the_cheaper_one()
{
        enum { DESCRIPTIONS = 8, DRAWS = 60000 };
        VertexPipelineDescription vertices[DESCRIPTIONS];
        CombinerDescription combiners[DESCRIPTIONS];
        for (unsigned i = 0; i < DESCRIPTIONS; ++i) {
                vertices[i] = make_vertex();
                vertices[i].StageCount = 1 + (i % 4);
                combiners[i] = make_combiner();
                combiners[i].Stages[0].ColourOperation = D3DTOP_MODULATE + (i % 3);
        }

        // The two text keys on their own, which is what a memo miss paid for before anything else.
        unsigned kept = 0;
        double start = now_ns();
        for (unsigned draw = 0; draw < DRAWS; ++draw) {
                kept += (unsigned)VertexShader_Key(vertices[draw % DESCRIPTIONS]).size();
        }
        const double vertexKeyNs = (now_ns() - start) / (double)DRAWS;
        start = now_ns();
        for (unsigned draw = 0; draw < DRAWS; ++draw) {
                kept += (unsigned)CombinerShader_Key(combiners[draw % DESCRIPTIONS]).size();
        }
        const double combinerKeyNs = (now_ns() - start) / (double)DRAWS;

        // What a draw did before: both keys, a concatenation, and a map lookup by string.
        std::map<std::string, Program> programs;
        Program stored[DESCRIPTIONS];
        for (unsigned i = 0; i < DESCRIPTIONS; ++i) {
                stored[i].Id = (int)i;
                stored[i].Refused = false;
                const std::string key = std::string("gles-3.10:v:") + VertexShader_Key(vertices[i])
                        + "|p:" + CombinerShader_Key(combiners[i]);
                programs[key] = stored[i];
        }
        unsigned found = 0;
        start = now_ns();
        for (unsigned draw = 0; draw < DRAWS; ++draw) {
                const unsigned i = draw % DESCRIPTIONS;
                const std::string key = std::string("gles-3.10:v:") + VertexShader_Key(vertices[i])
                        + "|p:" + CombinerShader_Key(combiners[i]);
                const std::map<std::string, Program>::const_iterator it = programs.find(key);
                if (it != programs.end()) {
                        ++found;
                }
        }
        const double oldNs = (now_ns() - start) / (double)DRAWS;

        // What a draw does now: the key's bytes, hashed, and the table.
        GlesProgramCache<Program> cache;
        GlesProgramKey keys[DESCRIPTIONS];
        for (unsigned i = 0; i < DESCRIPTIONS; ++i) {
                Gles_Program_Key(keys[i], -1, vertices[i], -1, combiners[i]);
                cache.Insert(keys[i], &stored[i]);
        }
        unsigned hit = 0;
        start = now_ns();
        for (unsigned draw = 0; draw < DRAWS; ++draw) {
                GlesProgramKey key;
                Gles_Program_Key(key, -1, vertices[draw % DESCRIPTIONS], -1, combiners[draw % DESCRIPTIONS]);
                if (cache.Find(key) != NULL) {
                        ++hit;
                }
        }
        const double newNs = (now_ns() - start) / (double)DRAWS;

        printf("program identity cost on this machine, per draw:\n");
        printf("  VertexShader_Key()                 %6.0f ns\n", vertexKeyNs);
        printf("  CombinerShader_Key()               %6.0f ns\n", combinerKeyNs);
        printf("  text key + std::map lookup         %6.0f ns   (what a memo miss cost)\n", oldNs);
        printf("  GlesProgramKey + hash lookup       %6.0f ns   (%.1fx cheaper)\n", newNs,
                newNs > 0.0 ? oldNs / newNs : 0.0);
        expect_true(kept != 0, "the text keys were built");
        expect(found, DRAWS, "the old path found every program");
        expect(hit, DRAWS, "the new path found every program");
        expect_true(newNs < oldNs, "the key-and-lookup path is cheaper than the text key and the map");
}

} // namespace

int main()
{
        test_key_is_stable();
        test_key_capacity();
        test_late_fields_are_distinct();
        test_capacity_boundary_clamps_counts();
        test_engine_halves_ignore_the_description();
        test_the_four_kinds_are_distinct();
        test_padding_and_unread_bytes_do_not_reach_the_key();
        test_the_gles_text_key_carries_what_the_shared_key_does_not();
        test_every_field_the_generator_reads_is_in_the_key();
        test_refused_fields_are_still_in_the_key();
        test_a_repeated_description_is_a_hit();
        test_five_descriptions_alternate_without_losing_the_cache();
        test_many_programs_grow_the_table();
        test_maximal_keys_survive_cache_growth();
        test_a_hash_collision_is_resolved_by_the_bytes();
        test_a_refusal_is_cached();
        test_clear_forgets_everything();
        test_the_new_path_is_the_cheaper_one();

        if (g_failures != 0) {
                printf("FAIL %u of %u checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u checks passed\n", g_checks);
        return 0;
}
