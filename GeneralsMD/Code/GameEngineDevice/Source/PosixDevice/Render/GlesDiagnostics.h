// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The opt-in GLES diagnostic record.
//
// A phone log is the only place where a driver refusal, a rejected framebuffer or a draw that never
// reached the driver can be seen.  The record is one line of counters and state, off by default and
// printed only at a first frame and an interval, so it can stay in a release build without costing a
// per-draw query.  The formatter is pure and host-tested; the device fills it from the counters it
// already keeps.

#ifndef GLESDIAGNOSTICS_H
#define GLESDIAGNOSTICS_H

#include <string>

struct GlesDiagnosticSnapshot
{
        unsigned long long Frame;
        unsigned ContextSerial;
        unsigned long long DrawRequests;
        unsigned long long DrawSubmissions;
        unsigned long long DrawRefusals;
        unsigned long long Presents;
        unsigned long long Swaps;
        unsigned StateChanges;
        unsigned TextureBinds;
        unsigned TargetSwitches;
        unsigned ProgramsBuilt;
        unsigned ProgramsRefused;
        unsigned DrawRefusalReasons;
        unsigned TextureUploadFailures;
        unsigned BufferUploadFailures;
        unsigned FramebufferChecks;
        unsigned FramebufferFailures;
        unsigned GpuErrorKinds;
        unsigned GpuErrorCount;
        int Viewport[4];       // x, y, width, height in the current draw target
        bool ScissorEnabled;
        int Scissor[4];        // left, top, right, bottom in D3D9 order
};

/// `ZH_GLES_DIAGNOSTICS`: any non-empty value enables the record.
bool Gles_Diagnostics_Enabled();

/// `ZH_GLES_DIAGNOSTICS_FRAMES`: the interval between records after the first frame.  A missing,
/// zero or unparsable value means 60.  The first frame is always recorded.
unsigned Gles_Diagnostic_Interval();

/// One line, stable enough for a CI log parser and for a device journal.
std::string Gles_Diagnostic_Line(const char *where, const GlesDiagnosticSnapshot &snapshot);

#endif // GLESDIAGNOSTICS_H
