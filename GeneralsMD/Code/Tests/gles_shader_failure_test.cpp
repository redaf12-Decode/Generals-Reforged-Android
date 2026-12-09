// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// Host tests for the GLES shader-failure classification, the bounded log line and the Fixed
// Function fallback gate.  Pure logic: no GL, no SDL, no device, so a GPU is not involved.
//
// The device path that consumes this (GlesDevice9::Gpu_Draw) is source-asserted by
// run_gles_shader_failure_test.sh; a host test cannot stand up an EGL context.

#include "GlesShaderFailure.h"

#include <stdio.h>
#include <string.h>
#include <string>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const char *what)
{
        ++checks;
        if (!condition) {
                ++failures;
                printf("FAIL %s\n", what);
        }
}

bool same(const char *a, const char *b)
{
        return a != NULL && b != NULL && strcmp(a, b) == 0;
}

GlesShaderFailure failure(GlesShaderStatus status, GlesShaderStage stage, const char *program,
        const char *reason, const char *log)
{
        GlesShaderFailure result;
        result.Status = status;
        result.Stage = stage;
        result.Program = program;
        result.Reason = reason;
        result.Log = log;
        return result;
}

} // namespace

int main()
{
        // A. No engine shader is the normal Fixed Function path, not an error.
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_NONE, false, false) == GLES_SHADER_UNBOUND_FIXED_FUNCTION,
                "no engine half classifies as the unbound Fixed Function path");
        check(!Gles_Shader_Status_Is_Failure(GLES_SHADER_UNBOUND_FIXED_FUNCTION),
                "the unbound Fixed Function path is not a failure");

        // B. A ready engine half, whichever half it is.
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_NONE, true, false) == GLES_SHADER_ENGINE_READY,
                "an engine vertex half alone is ready");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_NONE, false, true) == GLES_SHADER_ENGINE_READY,
                "an engine pixel half alone is ready");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_NONE, true, true) == GLES_SHADER_ENGINE_READY,
                "a mixed engine half is ready");
        check(!Gles_Shader_Status_Is_Failure(GLES_SHADER_ENGINE_READY),
                "a ready engine program is not a failure");

        // C/D. Unsupported and translation are distinct.
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_GENERATE, false, false) == GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED,
                "a fixed-function generator refusal is fixed-function unsupported");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_GENERATE, true, false) == GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED,
                "a fixed-function half's refusal stays fixed-function even beside an engine half");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_TRANSLATE, true, false) == GLES_SHADER_ENGINE_TRANSLATION_FAILED,
                "an engine vertex translation refusal is a translation failure");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_TRANSLATE, false, true) == GLES_SHADER_ENGINE_TRANSLATION_FAILED,
                "an engine pixel translation refusal is a translation failure");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_TRANSLATE, true, false)
                        != Gles_Shader_Status(GLES_PROGRAM_REFUSAL_GENERATE, true, false),
                "translation failure is distinguishable from unsupported");

        // E. Compile and link are distinct, and a fixed-function program's driver refusal is not
        // reported as an engine-shader failure.
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_COMPILE, true, false) == GLES_SHADER_ENGINE_COMPILE_FAILED,
                "an engine compile refusal is a compile failure");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_LINK, true, true) == GLES_SHADER_ENGINE_LINK_FAILED,
                "an engine link refusal is a link failure");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_COMPILE, true, false)
                        != Gles_Shader_Status(GLES_PROGRAM_REFUSAL_LINK, true, false),
                "compile failure is distinguishable from link failure");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_COMPILE, false, false) == GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED,
                "a fixed-function compile refusal is fixed-function unsupported");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_LINK, false, false) == GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED,
                "a fixed-function link refusal is fixed-function unsupported");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_POLICY, true, false) == GLES_SHADER_ENGINE_UNSUPPORTED,
                "a policy refusal on an engine program is unsupported");

        // F. An invalid key is its own status.
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_KEY, false, false) == GLES_SHADER_PROGRAM_KEY_INVALID,
                "an overflowing key is a key failure");
        check(Gles_Shader_Status(GLES_PROGRAM_REFUSAL_KEY, true, false) == GLES_SHADER_PROGRAM_KEY_INVALID,
                "an overflowing key is a key failure for an engine half too");

        // A failed engine shader must never read as an unbound one.
        const GlesShaderStatus engineFailures[] = {
                GLES_SHADER_ENGINE_UNSUPPORTED, GLES_SHADER_ENGINE_TRANSLATION_FAILED,
                GLES_SHADER_ENGINE_COMPILE_FAILED, GLES_SHADER_ENGINE_LINK_FAILED,
                GLES_SHADER_PROGRAM_KEY_INVALID, GLES_SHADER_FIXED_FUNCTION_UNSUPPORTED,
                GLES_SHADER_DRAW_REJECTED_SHADER_FAILURE
        };
        for (unsigned i = 0; i < sizeof(engineFailures) / sizeof(engineFailures[0]); ++i) {
                check(engineFailures[i] != GLES_SHADER_UNBOUND_FIXED_FUNCTION,
                        "a shader failure is never the unbound status");
                check(Gles_Shader_Status_Is_Failure(engineFailures[i]),
                        "every shader failure reads as a failure");
        }

        // The names are the contract a log parser reads.
        check(same(Gles_Shader_Status_Name(GLES_SHADER_UNBOUND_FIXED_FUNCTION), "UNBOUND_FIXED_FUNCTION"),
                "unbound status name");
        check(same(Gles_Shader_Status_Name(GLES_SHADER_ENGINE_READY), "ENGINE_SHADER_READY"),
                "ready status name");
        check(same(Gles_Shader_Status_Name(GLES_SHADER_ENGINE_UNSUPPORTED), "ENGINE_SHADER_UNSUPPORTED"),
                "unsupported status name");
        check(same(Gles_Shader_Status_Name(GLES_SHADER_ENGINE_TRANSLATION_FAILED), "ENGINE_SHADER_TRANSLATION_FAILED"),
                "translation status name");
        check(same(Gles_Shader_Status_Name(GLES_SHADER_ENGINE_COMPILE_FAILED), "ENGINE_SHADER_COMPILE_FAILED"),
                "compile status name");
        check(same(Gles_Shader_Status_Name(GLES_SHADER_ENGINE_LINK_FAILED), "ENGINE_SHADER_LINK_FAILED"),
                "link status name");
        check(same(Gles_Shader_Status_Name(GLES_SHADER_PROGRAM_KEY_INVALID), "PROGRAM_KEY_INVALID"),
                "key status name");
        check(same(Gles_Shader_Status_Name(GLES_SHADER_DRAW_REJECTED_SHADER_FAILURE), "DRAW_REJECTED_SHADER_FAILURE"),
                "rejected status name");
        check(same(Gles_Shader_Stage_Name(GLES_SHADER_STAGE_VERTEX), "VERTEX"), "vertex stage name");
        check(same(Gles_Shader_Stage_Name(GLES_SHADER_STAGE_PIXEL), "PIXEL"), "pixel stage name");
        check(same(Gles_Shader_Stage_Name(GLES_SHADER_STAGE_BOTH), "BOTH"), "both stage name");

        // The program identity is stable, bounded and distinguishes programs that share engine names.
        const std::string id = Gles_Shader_Program_Id("trees.vso", "fixed-function", "key-one");
        check(id == Gles_Shader_Program_Id("trees.vso", "fixed-function", "key-one"),
                "the program identity is stable");
        check(id != Gles_Shader_Program_Id("trees.vso", "fixed-function", "key-two"),
                "the program identity changes with the text key");
        check(id.find("trees.vso|fixed-function#") == 0,
                "the program identity names the engine halves");
        check(id.size() < 128, "the program identity is bounded");
        check(Gles_Shader_Program_Id("", "", "k").find("fixed-function|fixed-function#") == 0,
                "an empty engine name reads as fixed-function");

        // The line is one line, bounded, and carries the classification and the reason.
        const std::string line = Gles_Shader_Failure_Line(failure(GLES_SHADER_ENGINE_COMPILE_FAILED,
                GLES_SHADER_STAGE_PIXEL, "trees.vso|fixed-function#00000000",
                "pixel: ERROR: 0:12: 'x' : undeclared identifier", ""));
        check(line.find("status=ENGINE_SHADER_COMPILE_FAILED") != std::string::npos, "the line names the status");
        check(line.find("stage=PIXEL") != std::string::npos, "the line names the stage");
        check(line.find("program=trees.vso|fixed-function#00000000") != std::string::npos,
                "the line names the program");
        check(line.find("undeclared identifier") != std::string::npos, "the line carries the reason");
        check(line.find('\n') == std::string::npos && line.find('\r') == std::string::npos,
                "the line has no embedded newline");

        std::string longReason(4000, 'x');
        longReason[100] = '\n';
        longReason[200] = '"';
        const std::string bounded = Gles_Shader_Failure_Line(failure(GLES_SHADER_ENGINE_TRANSLATION_FAILED,
                GLES_SHADER_STAGE_VERTEX, "a.vso|fixed-function#00000000", longReason.c_str(), ""));
        check(bounded.size() < 1024, "a long reason is truncated");
        check(bounded.find("...") != std::string::npos, "a truncated reason says so");
        check(bounded.find('\n') == std::string::npos, "a newline in a reason is flattened");
        check(bounded.find("'") != std::string::npos, "a quote in a reason is flattened");

        const std::string withLog = Gles_Shader_Failure_Line(failure(GLES_SHADER_ENGINE_LINK_FAILED,
                GLES_SHADER_STAGE_BOTH, "a.vso|b.pso#00000000", "link refused", "link: varying mismatch"));
        check(withLog.find("log=\"link: varying mismatch\"") != std::string::npos,
                "the line carries the driver log when there is one");

        // The fallback gate: not needed when no engine shader is bound, allowed only with a proof,
        // refused otherwise.  This is the condition the device relies on to reject the draw.
        check(Gles_Shader_Fallback_Decision(false, false) == GLES_SHADER_FALLBACK_NOT_NEEDED,
                "no engine shader needs no fallback");
        check(Gles_Shader_Fallback_Decision(false, true) == GLES_SHADER_FALLBACK_NOT_NEEDED,
                "no engine shader needs no fallback even with a proof");
        check(Gles_Shader_Fallback_Decision(true, false) == GLES_SHADER_FALLBACK_REFUSED,
                "an unproven engine shader is refused, never replaced");
        check(Gles_Shader_Fallback_Decision(true, true) == GLES_SHADER_FALLBACK_ALLOWED,
                "a proven equivalent engine shader may fall back");

        // GLES-VI-01: a fixed pixel half with more stages than the engine vertex half writes would
        // link but sample the zeroed coordinates, so the pair is refused.
        check(!Gles_Shader_Mixed_TexCoord_Refused(2, 1), "one stage within two written coordinates is accepted");
        check(!Gles_Shader_Mixed_TexCoord_Refused(2, 2), "two stages within two written coordinates are accepted");
        check(Gles_Shader_Mixed_TexCoord_Refused(2, 3), "a third stage past two written coordinates is refused");
        check(Gles_Shader_Mixed_TexCoord_Refused(2, 4), "a fourth stage past two written coordinates is refused");
        check(!Gles_Shader_Mixed_TexCoord_Refused(4, 4), "four stages within four written coordinates are accepted");
        check(Gles_Shader_Mixed_TexCoord_Refused(0, 1), "a stage with no written coordinate is refused");

        // The record prints one line per distinct failure, not one per draw.
        GlesShaderFailureLog log;
        check(!log.Has_Failure(), "a new log has no failure");
        const GlesShaderFailure first = failure(GLES_SHADER_ENGINE_COMPILE_FAILED, GLES_SHADER_STAGE_VERTEX,
                "trees.vso|fixed-function#00000001", "vertex: refused", "");
        check(log.Record(first), "the first occurrence is new");
        check(!log.Record(first), "the same failure is not new the second time");
        check(log.Total() == 2, "both occurrences are counted");
        check(log.Distinct() == 1, "the distinct count stays one");
        check(log.Last().Status == GLES_SHADER_ENGINE_COMPILE_FAILED, "the last failure is kept");
        GlesShaderFailure other = first;
        other.Stage = GLES_SHADER_STAGE_PIXEL;
        check(log.Record(other), "the same program at the other stage is a new failure");
        check(log.Distinct() == 2, "the stage is part of the identity");
        other = first;
        other.Program = "grass.vso|fixed-function#00000002";
        check(log.Record(other), "the same failure for another program is new");
        check(log.Distinct() == 3, "the program is part of the identity");

        printf("%s: %d checks, %d failures\n", failures == 0 ? "OK" : "FAILED", checks, failures);
        return failures == 0 ? 0 : 1;
}
