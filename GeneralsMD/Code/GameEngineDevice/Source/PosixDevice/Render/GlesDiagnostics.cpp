// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

#include "GlesDiagnostics.h"

#include <stdio.h>
#include <stdlib.h>

bool Gles_Diagnostics_Enabled()
{
        const char *value = getenv("ZH_GLES_DIAGNOSTICS");
        return value != NULL && value[0] != '\0' && value[0] != '0';
}

unsigned Gles_Diagnostic_Interval()
{
        const char *value = getenv("ZH_GLES_DIAGNOSTICS_FRAMES");
        if (value == NULL) {
                return 60;
        }
        char *end = NULL;
        const unsigned long parsed = strtoul(value, &end, 10);
        if (end == value || *end != '\0' || parsed == 0) {
                return 60;
        }
        return parsed > 0xFFFFFFFFul ? 0xFFFFFFFFu : (unsigned)parsed;
}

std::string Gles_Diagnostic_Line(const char *where, const GlesDiagnosticSnapshot &s)
{
        char line[768];
        snprintf(line, sizeof(line),
                "GLES_DIAGNOSTICS where=%s frame=%llu context=%u"
                " draws=req:%llu/sub:%llu/refused:%llu"
                " presents=%llu swaps=%llu"
                " state_changes=%u texture_binds=%u target_switches=%u"
                " programs=built:%u/refused:%u draw_refusal_reasons=%u"
                " texture_upload_failures=%u buffer_upload_failures=%u framebuffer=checks:%u/failures:%u"
                " gpu_errors=kinds:%u/count:%u"
                " viewport=%d,%d,%d,%d scissor=%s,%d,%d,%d,%d",
                where != NULL ? where : "?", s.Frame, s.ContextSerial, s.DrawRequests, s.DrawSubmissions,
                s.DrawRefusals, s.Presents, s.Swaps, s.StateChanges, s.TextureBinds, s.TargetSwitches,
                s.ProgramsBuilt, s.ProgramsRefused, s.DrawRefusalReasons, s.TextureUploadFailures,
                s.BufferUploadFailures, s.FramebufferChecks, s.FramebufferFailures, s.GpuErrorKinds,
                s.GpuErrorCount, s.Viewport[0],
                s.Viewport[1], s.Viewport[2], s.Viewport[3], s.ScissorEnabled ? "on" : "off", s.Scissor[0],
                s.Scissor[1], s.Scissor[2], s.Scissor[3]);
        return line;
}
