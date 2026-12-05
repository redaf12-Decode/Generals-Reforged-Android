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

struct GlesProgramKey
{
        /// Every field of both descriptions at their widest: four lights, four vertex stages and four
        /// combiner stages.  A maximal fixed-function pair writes well under the 288-byte limit (see
        /// Gles_Program_Key).
        enum { MAXIMUM_BYTES = 288 };

        unsigned char Bytes[MAXIMUM_BYTES];
        unsigned Length;
        /// Mixed as the fields are appended, so hashing costs nothing beyond the copy.
        unsigned Hash;

        bool operator==(const GlesProgramKey &other) const
        {
                return Length == other.Length && Hash == other.Hash
                        && memcmp(Bytes, other.Bytes, (size_t)Length) == 0;
        }
        bool operator!=(const GlesProgramKey &other) const { return !(*this == other); }
};

/// Fills `key` from the draw's program identity.  `vertexEngine`/`pixelEngine` are EngineShaderProgram
/// values, or -1 for the fixed-function half built from `vertex`/`combiner`.
void Gles_Program_Key(GlesProgramKey &key, int vertexEngine, const VertexPipelineDescription &vertex,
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
