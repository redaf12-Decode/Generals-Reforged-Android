// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The GLSL ES text of the fixed-function programs, apart from the GL that compiles it.
**
** Both halves are string builders over the descriptions the engine's own
** VertexShader_Generate/CombinerShader_Generate fill in - the transform, the vertex lighting, the
** texture-coordinate generation, the fog, the texture-stage cascade, the alpha test and the specular
** add - and they touch nothing GL, so the host tests generate every program this backend can emit and
** put the text through a GLSL ES 3.10 front end without a device.
*/

#pragma once
#ifndef GLESPROGRAMTEXT_H
#define GLESPROGRAMTEXT_H

#include <string>

struct VertexPipelineDescription;
struct CombinerDescription;

/// The cache identity's backend and shader-language tag: "gles-3.10".
extern const char *const BACKEND_TAG;

/// The fixed-function GLSL ES text for a description.  False with the reason for a description this
/// generator does not carry.
bool Gles_Fixed_Function_Vertex_GLSL(const VertexPipelineDescription &description, std::string &text,
        std::string &refusal);
bool Gles_Fixed_Function_Pixel_GLSL(const CombinerDescription &description, std::string &text,
        std::string &refusal);

#endif // GLESPROGRAMTEXT_H
