// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "GlesShaderFailure.h"

#include <stdio.h>

namespace {

/// FNV-1a over the text key: a short, stable identity that never carries the key's (long) body.
unsigned key_hash(const std::string &text)
{
        unsigned hash = 2166136261u;
        for (size_t i = 0; i < text.size(); ++i) {
                hash ^= (unsigned char)text[i];
                hash *= 16777619u;
        }
        return hash;
}

/// One line of a log is not the place for a driver's multi-line dump: flatten it and cap it.
std::string flatten(const std::string &text, size_t limit)
{
        std::string out;
        out.reserve(text.size() < limit ? text.size() + 4 : limit + 4);
        for (size_t i = 0; i < text.size() && out.size() < limit; ++i) {
                char c = text[i];
                if (c == '\n' || c == '\r' || c == '\t') {
                        c = ' ';
                } else if (c == '"') {
                        c = '\'';
                }
                out += c;
        }
        if (text.size() > limit) {
                out += "...";
        }
        return out;
}

} // namespace

GlesShaderStatus Gles_Shader_Status(GlesProgramRefusalPhase phase, bool engine_vertex, bool engine_pixel)
{
        const bool engine = engine_vertex || engine_pixel;
        switch (phase) {
                case GLES_PROGRAM_REFUSAL_NONE:
                        return engine ? GLES_SHADER_ENGINE_READY : GLES_SHADER_UNBOUND_FIXED_FUNCTION;
                case GLES_PROGRAM_REFUSAL_KEY:
                        return GLES_SHADER_PROGRAM_KEY_INVALID;
                case GLES_PROGRAM_REFUSAL_GENERATE:
                        // The fixed-function generator is the only generator that refuses a state.
                        return GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED;
                case GLES_PROGRAM_REFUSAL_TRANSLATE:
                        return engine ? GLES_SHADER_ENGINE_TRANSLATION_FAILED
                                : GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED;
                case GLES_PROGRAM_REFUSAL_COMPILE:
                        return engine ? GLES_SHADER_ENGINE_COMPILE_FAILED
                                : GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED;
                case GLES_PROGRAM_REFUSAL_LINK:
                        return engine ? GLES_SHADER_ENGINE_LINK_FAILED
                                : GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED;
                case GLES_PROGRAM_REFUSAL_POLICY:
                        return engine ? GLES_SHADER_ENGINE_UNSUPPORTED
                                : GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED;
        }
        return GLES_SHADER_DRAW_REJECTED_SHADER_FAILURE;
}

bool Gles_Shader_Status_Is_Failure(GlesShaderStatus status)
{
        return status != GLES_SHADER_UNBOUND_FIXED_FUNCTION && status != GLES_SHADER_ENGINE_READY;
}

const char *Gles_Shader_Status_Name(GlesShaderStatus status)
{
        switch (status) {
                case GLES_SHADER_UNBOUND_FIXED_FUNCTION:        return "UNBOUND_FIXED_FUNCTION";
                case GLES_SHADER_ENGINE_READY:                  return "ENGINE_SHADER_READY";
                case GLES_SHADER_ENGINE_UNSUPPORTED:            return "ENGINE_SHADER_UNSUPPORTED";
                case GLES_SHADER_ENGINE_TRANSLATION_FAILED:     return "ENGINE_SHADER_TRANSLATION_FAILED";
                case GLES_SHADER_ENGINE_COMPILE_FAILED:         return "ENGINE_SHADER_COMPILE_FAILED";
                case GLES_SHADER_ENGINE_LINK_FAILED:            return "ENGINE_SHADER_LINK_FAILED";
                case GLES_SHADER_PROGRAM_KEY_INVALID:           return "PROGRAM_KEY_INVALID";
                case GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED:    return "FIXED_FUNCTION_UNSUPPORTED";
                case GLES_SHADER_DRAW_REJECTED_SHADER_FAILURE:  return "DRAW_REJECTED_SHADER_FAILURE";
        }
        return "DRAW_REJECTED_SHADER_FAILURE";
}

const char *Gles_Shader_Stage_Name(GlesShaderStage stage)
{
        switch (stage) {
                case GLES_SHADER_STAGE_NONE:    return "NONE";
                case GLES_SHADER_STAGE_VERTEX:  return "VERTEX";
                case GLES_SHADER_STAGE_PIXEL:   return "PIXEL";
                case GLES_SHADER_STAGE_BOTH:    return "BOTH";
        }
        return "NONE";
}

std::string Gles_Shader_Program_Id(const std::string &engine_vertex, const std::string &engine_pixel,
        const std::string &key)
{
        char suffix[16];
        snprintf(suffix, sizeof(suffix), "#%08x", key_hash(key));
        const std::string vertex = engine_vertex.empty() ? "fixed-function" : engine_vertex;
        const std::string pixel = engine_pixel.empty() ? "fixed-function" : engine_pixel;
        return vertex + "|" + pixel + suffix;
}

std::string Gles_Shader_Failure_Line(const GlesShaderFailure &failure)
{
        const std::string program = flatten(failure.Program, 128);
        const std::string reason = flatten(failure.Reason, 384);
        const std::string log = flatten(failure.Log, 384);
        char line[1024];
        if (log.empty()) {
                snprintf(line, sizeof(line), "GLES_SHADER_FAILURE status=%s stage=%s program=%s reason=\"%s\"",
                        Gles_Shader_Status_Name(failure.Status), Gles_Shader_Stage_Name(failure.Stage),
                        program.c_str(), reason.c_str());
        } else {
                snprintf(line, sizeof(line),
                        "GLES_SHADER_FAILURE status=%s stage=%s program=%s reason=\"%s\" log=\"%s\"",
                        Gles_Shader_Status_Name(failure.Status), Gles_Shader_Stage_Name(failure.Stage),
                        program.c_str(), reason.c_str(), log.c_str());
        }
        return line;
}

GlesShaderFallback Gles_Shader_Fallback_Decision(bool engine_shader_bound, bool equivalence_proven)
{
        if (!engine_shader_bound) {
                return GLES_SHADER_FALLBACK_NOT_NEEDED;
        }
        return equivalence_proven ? GLES_SHADER_FALLBACK_ALLOWED : GLES_SHADER_FALLBACK_REFUSED;
}

bool Gles_Shader_Mixed_TexCoord_Refused(unsigned vertex_texcoords, unsigned combiner_stages)
{
        return combiner_stages > vertex_texcoords;
}

bool GlesShaderFailureLog::Record(const GlesShaderFailure &failure)
{
        ++Recorded;
        LastFailure = failure;
        char key[224];
        snprintf(key, sizeof(key), "%d|%d|%s", (int)failure.Status, (int)failure.Stage,
                failure.Program.substr(0, 160).c_str());
        return Seen.insert(key).second;
}
