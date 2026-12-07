// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Why a GLES draw's program was not used, and the one line that names it.
**
** A draw whose engine program has no transcription, fails to translate, or is refused by the driver
** is refused.  That is correct - the fixed-function generator cannot reproduce an arbitrary engine
** program - but a refusal the engine never sees is a silent drop.  This header classifies the
** refusal, keeps a bounded record of it, and gates the only fallback that would be safe: replacing
** an engine program with the fixed-function program is allowed only when the caller has proven they
** are equivalent for this draw.  Nothing in this phase proves that for any engine program, so the
** device refuses the draw and reports the reason.
**
** The component is pure: no GL, no SDL, no device, so a host test pins the classification, the
** line and the fallback gate without a GPU.
*/

#pragma once

#ifndef GLESSHADERFAILURE_H
#define GLESSHADERFAILURE_H

#include <set>
#include <string>

/// The phase a program was refused in.  GlesShaders sets it where the refusal happens, so the
/// draw-visible status is derived from the build rather than parsed out of a message.
enum GlesProgramRefusalPhase
{
        GLES_PROGRAM_REFUSAL_NONE = 0,
        GLES_PROGRAM_REFUSAL_KEY,       ///< the binary identity did not fit its buffer
        GLES_PROGRAM_REFUSAL_GENERATE,  ///< the fixed-function GLSL generator refused the state
        GLES_PROGRAM_REFUSAL_TRANSLATE, ///< the engine program's HLSL/SPIR-V transcription refused it
        GLES_PROGRAM_REFUSAL_COMPILE,   ///< the driver refused a shader stage
        GLES_PROGRAM_REFUSAL_LINK,      ///< the driver refused to link the program
        GLES_PROGRAM_REFUSAL_POLICY     ///< a GLES policy refused the program (pixel-block size)
};

/// The draw-visible classification.  The first two are not failures.
enum GlesShaderStatus
{
        GLES_SHADER_UNBOUND_FIXED_FUNCTION = 0,
        GLES_SHADER_ENGINE_READY,
        GLES_SHADER_ENGINE_UNSUPPORTED,
        GLES_SHADER_ENGINE_TRANSLATION_FAILED,
        GLES_SHADER_ENGINE_COMPILE_FAILED,
        GLES_SHADER_ENGINE_LINK_FAILED,
        GLES_SHADER_PROGRAM_KEY_INVALID,
        GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED,
        GLES_SHADER_DRAW_REJECTED_SHADER_FAILURE
};

enum GlesShaderStage
{
        GLES_SHADER_STAGE_NONE = 0,
        GLES_SHADER_STAGE_VERTEX,
        GLES_SHADER_STAGE_PIXEL,
        GLES_SHADER_STAGE_BOTH
};

struct GlesShaderFailure
{
        GlesShaderStatus Status = GLES_SHADER_UNBOUND_FIXED_FUNCTION;
        GlesShaderStage Stage = GLES_SHADER_STAGE_NONE;
        /// Engine names and a short key hash, never the shader source or its description.
        std::string Program;
        std::string Reason;
        /// The driver's compile/link log when there is one; the reason already carries it otherwise.
        std::string Log;
};

/// Maps a refusal phase and the engine halves to the draw-visible status.  A fixed-function half's
/// own refusal is `FIXED_FUNCTION_UNSUPPORTED`, whatever the other half is.
GlesShaderStatus Gles_Shader_Status(GlesProgramRefusalPhase phase, bool engine_vertex, bool engine_pixel);

/// True for a status that must not be treated as an unbound shader.
bool Gles_Shader_Status_Is_Failure(GlesShaderStatus status);

const char *Gles_Shader_Status_Name(GlesShaderStatus status);
const char *Gles_Shader_Stage_Name(GlesShaderStage stage);

/// `engineVertex|enginePixel#<8 hex of the text key>`: bounded, stable and safe for a log.
std::string Gles_Shader_Program_Id(const std::string &engine_vertex, const std::string &engine_pixel,
        const std::string &key);

/// One bounded line: status, stage, program, reason and log.  Newlines and quotes are flattened and
/// long fields are truncated, so a driver log cannot flood a logcat line.
std::string Gles_Shader_Failure_Line(const GlesShaderFailure &failure);

/// The Fixed Function fallback gate.
enum GlesShaderFallback
{
        GLES_SHADER_FALLBACK_NOT_NEEDED = 0,   ///< no engine shader was bound
        GLES_SHADER_FALLBACK_ALLOWED,          ///< the caller proved equivalence for this draw
        GLES_SHADER_FALLBACK_REFUSED           ///< equivalence is not established: reject the draw
};

GlesShaderFallback Gles_Shader_Fallback_Decision(bool engine_shader_bound, bool equivalence_proven);

/// True when a fixed pixel half reads a texture coordinate the engine vertex half does not write.
/// `vertex_texcoords` is the count the engine vertex program writes; `combiner_stages` is the
/// number of fixed pixel stages, each of which reads one coordinate.  GLES-VI-01: the engine vertex
/// program writes its unused coordinates as zero, so the pair links, but a stage past the written
/// count samples (0, 0) instead of the material's coordinate; the pair is refused instead.
bool Gles_Shader_Mixed_TexCoord_Refused(unsigned vertex_texcoords, unsigned combiner_stages);

/// The deduplicating record: one line per distinct (status, stage, program), never per draw.
class GlesShaderFailureLog
{
public:
        /// True the first time this failure is seen, so the caller prints one line.
        bool Record(const GlesShaderFailure &failure);
        bool Has_Failure() const { return Recorded != 0; }
        unsigned Total() const { return Recorded; }
        unsigned Distinct() const { return (unsigned)Seen.size(); }
        const GlesShaderFailure &Last() const { return LastFailure; }

private:
        std::set<std::string> Seen;
        unsigned Recorded = 0;
        GlesShaderFailure LastFailure;
};

#endif // GLESSHADERFAILURE_H
