// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** What a GLES program *is*: the bytes that decide its text, and nothing else.
**
** A draw names a program with four things - whether each half is an engine program or the
** fixed-function generator's, the engine program's id when it is one, and the description that half
** is generated from.  The program text depends on that and on nothing else, so this is what the
** program cache is keyed by.
**
** Two properties are the whole point:
**
**   - only the bytes that decide the text are in the key.  A field the generator never reads cannot
**     split one program into two, and a field it does read cannot be missing.  The host test derives
**     that list from the generator's own source, so a field added there without a line here fails.
**
**   - the key is written field by field rather than by hashing the description's memory, so padding
**     and the stages past StageCount - bytes no program reads - cannot make two equal descriptions
**     differ.  This is the bug the memo in front of the program map had: it compared whole
**     descriptions with memcmp, which is only exact while every byte is written, and the draw path
**     handed it a VertexPipelineDescription it never built for an engine-vertex draw.
**
** An engine vertex half contributes its program id alone.  An engine pixel half contributes its
** id, the pixel-pipeline flags written into the program and the flat-interpolation variant; the
** combiner stages beside it are not what makes its text.  The draw path still zeroes the unused
** description rather than leave the choice to a caller.
*/

#pragma once

#ifndef GLESPROGRAMKEY_H
#define GLESPROGRAMKEY_H

#include <string.h>
#include <string>

struct CombinerDescription;
struct VertexPipelineDescription;

/// The serialized size of a program key, counted from the fields Gles_Program_Key writes.
///
/// Every write is one 32-bit word.  The widest shape is a fixed-function pair, so the maximum is the
/// shape word plus the widest vertex description plus the widest combiner description.  The builder
/// clamps StageCount and LightCount to the arrays it serializes, so no input can write more than
/// this.  If a field is added below, update these counts; the assertion under the struct is the
/// tripwire that forces the buffer, the audit and the capacity test to be reconsidered together.
namespace GlesProgramKeyLayout
{
        constexpr unsigned Word = 4;
        constexpr unsigned Shape = Word;

        // Vertex half: FVF, lighting, specular, flat shading, hemispheric ambient, smoke glow, soft
        // particle, fire look, colour-vertex enable, normalize normals, four material sources, local
        // viewer, light count, four light types, stage count, four stages of two words, fog enable,
        // fog mode and range fog.
        constexpr unsigned VertexFixed = 8 * Word;
        constexpr unsigned VertexNormalizeNormals = Word;
        constexpr unsigned VertexColourVertex = Word;
        constexpr unsigned VertexMaterialSources = 4 * Word;
        constexpr unsigned VertexLocalViewer = Word;
        constexpr unsigned VertexLightCount = Word;
        constexpr unsigned VertexLightTypes = 4 * Word;
        constexpr unsigned VertexStageCount = Word;
        constexpr unsigned VertexStageFields = 4 * 2 * Word;
        constexpr unsigned VertexFog = 3 * Word;
        constexpr unsigned VertexMaximum = VertexFixed + VertexNormalizeNormals + VertexColourVertex
                + VertexMaterialSources + VertexLocalViewer + VertexLightCount + VertexLightTypes
                + VertexStageCount + VertexStageFields + VertexFog;

        // Pixel half: stage count, four stages of eleven words, eight tail flags and the five
        // pipeline words (alpha test, alpha function, fog, alpha to coverage, terrain relight).
        constexpr unsigned CombinerStageCount = Word;
        constexpr unsigned CombinerStageFields = 4 * 11 * Word;
        constexpr unsigned CombinerTail = 8 * Word;
        constexpr unsigned CombinerPipeline = 5 * Word;
        constexpr unsigned CombinerMaximum = CombinerStageCount + CombinerStageFields
                + CombinerTail + CombinerPipeline;

        constexpr unsigned Maximum = Shape + VertexMaximum + CombinerMaximum;
}

struct GlesProgramKey
{
        /// The widest key the builder can write: 364 bytes (one shape word, 32 vertex words and 58
        /// combiner words).  This is the size the buffer must have; see GlesProgramKeyLayout.
        enum { MAXIMUM_BYTES = GlesProgramKeyLayout::Maximum };

        static_assert(MAXIMUM_BYTES == 364,
                "the program key layout changed; update GlesProgramKeyLayout, the audit and the capacity test");
        static_assert(MAXIMUM_BYTES % 4 == 0, "every key field is one 32-bit word");

        unsigned char Bytes[MAXIMUM_BYTES];
        unsigned Length;
        /// Mixed as the fields are appended, so hashing costs nothing beyond the copy.
        unsigned Hash;
        /// Set when a write would leave the buffer.  The builder cannot reach this for any legal
        /// description; it is the guard that keeps a future field from writing outside Bytes.
        bool Overflow = false;

        bool operator==(const GlesProgramKey &other) const
        {
                return !Overflow && !other.Overflow
                        && Length == other.Length && Hash == other.Hash
                        && memcmp(Bytes, other.Bytes, (size_t)Length) == 0;
        }
        bool operator!=(const GlesProgramKey &other) const { return !(*this == other); }
};

/// Fills `key` from the draw's program identity.  `vertexEngine`/`pixelEngine` are EngineShaderProgram
/// values, or -1 for the fixed-function half built from `vertex`/`combiner`.  Returns false, leaving
/// `key.Overflow` set, if the serialized key would not fit; the caller must refuse the draw rather
/// than use a partial identity.
bool Gles_Program_Key(GlesProgramKey &key, int vertexEngine, const VertexPipelineDescription &vertex,
        int pixelEngine, const CombinerDescription &combiner);

/// The GLES program map's string key for a fixed-function vertex half.  VertexShader_Key describes
/// the D3D9/D3D11 text, which has no flat interpolation and no range-fog switch; the GLES text reads
/// both, so the GLES key must carry them or two different programs would share one map entry.
std::string Gles_Vertex_Text_Key(const VertexPipelineDescription &vertex);

/// The GLES program map's string key for a fixed-function pixel half.  CombinerShader_Key carries the
/// stage operations and arguments but not the shader-embedded D3DTSS_CONSTANT or RESULTARG, both of
/// which change the generated text; append them here.  Flat shading also changes the GLES text.
std::string Gles_Combiner_Text_Key(const CombinerDescription &combiner);

#endif // GLESPROGRAMKEY_H
