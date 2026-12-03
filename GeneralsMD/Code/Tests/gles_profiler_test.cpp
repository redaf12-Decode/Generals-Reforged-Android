// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// The profiler's bookkeeping, on the host.  See GlesProfiler.h.
//
// What this proves: a window says which phase it belongs to, the start's own summary counts only the
// start, the slowest single program build is kept and named rather than averaged away, and the
// counters the summary reads are the cumulative ones - so nothing is counted twice or missed.

#include "GlesProfiler.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
static int checks = 0;

static void check(bool condition, const char *what)
{
        ++checks;
        if (!condition) {
                ++failures;
                printf("FAIL: %s\n", what);
        }
}

static bool contains(const char *text, const char *part)
{
        return strstr(text, part) != NULL;
}

int main()
{
        // --- the phase is the device's to set, and its name is what a log says -------------------
        {
                GlesProfiler profiler;
                check(profiler.Current_Phase() == GlesProfiler::COLD_START, "a new profiler is in the cold start");
                check(strcmp(profiler.Phase_Name(), "cold start") == 0, "the cold start is named");
                profiler.Set_Phase(GlesProfiler::FIRST_FRAME);
                check(strcmp(profiler.Phase_Name(), "first frame") == 0, "the first frame is named");
                profiler.Set_Phase(GlesProfiler::RUNNING);
                check(strcmp(profiler.Phase_Name(), "running") == 0, "the loop is named");
        }

        // --- the slowest build is kept, and only a slower one replaces it ------------------------
        {
                GlesProfiler profiler;
                check(profiler.Worst_Build_Milliseconds() == 0.0, "no build has been named yet");
                profiler.Note_Program_Build("a", 1.0, 2.0, 3.0, 4.0);
                check(profiler.Worst_Build_Milliseconds() == 10.0, "the first build is the worst so far");
                check(strcmp(profiler.Worst_Build_Key(), "a") == 0, "and it is named");
                profiler.Note_Program_Build("b", 0.1, 0.1, 0.1, 0.1);
                check(strcmp(profiler.Worst_Build_Key(), "a") == 0, "a cheaper build does not replace it");
                profiler.Note_Program_Build("c", 1.0, 2.0, 30.0, 4.0);
                check(profiler.Worst_Build_Milliseconds() == 37.0, "a dearer build does");
                check(strcmp(profiler.Worst_Build_Key(), "c") == 0, "and is named instead");

                // A key is the program's identity, which can be a long line: the report keeps it short.
                std::string long_key(400, 'k');
                profiler.Note_Program_Build(long_key.c_str(), 100.0, 0.0, 0.0, 0.0);
                check(strlen(profiler.Worst_Build_Key()) == 99, "a long key is cut to 96 characters and three dots");
        }

        // --- the start's summary reads the start's own work --------------------------------------
        {
                GlesProfiler profiler;
                profiler.Set_Enabled(true);
                GlesFrameStats &first = profiler.Frame();
                first.Draws = 7;
                first.StateIssued = 11;
                first.StateSuppressed = 3;
                first.BufferUploads = 2;
                first.BufferBytes = 512;
                first.UniformUploads = 4;
                first.UniformBytes = 64;
                first.TextureUploads = 1;
                first.TextureBytes = 4096;
                first.ShaderCompiles = 2;
                first.ShaderRefused = 1;
                first.ShaderGenerationMs = 1.5;
                first.ShaderTranslationMs = 2.5;
                first.ShaderCompilationMs = 3.5;
                first.ShaderLinkingMs = 4.5;
                profiler.End_Frame(6.0, 1.0, 0.0);

                char summary[512];
                profiler.Write_Cold_Start(summary, sizeof(summary), 1234.5);
                check(contains(summary, "cold start: 1234.5 ms to the first swap"), "the elapsed time is the one given");
                check(contains(summary, "1 frame(s)"), "the frame is counted");
                check(contains(summary, "7 draw(s)"), "the draws are counted");
                check(contains(summary, "2 program build(s)"), "the builds are counted");
                check(contains(summary, "(1 refused)"), "the refusals are counted");
                check(contains(summary, "state 11 issued/3 suppressed"), "the state calls are counted");
                check(contains(summary, "buffers 2/512 B"), "the buffer uploads are counted");
                check(contains(summary, "uniforms 4/64 B"), "the uniform uploads are counted");
                check(contains(summary, "textures 1/4096 B"), "the texture uploads are counted");
                check(contains(summary, "gen 1.5 tr 2.5 cmp 3.5 lnk 4.5 ms"), "the shader phases are counted");

                // A second frame is not part of the start: the summary is written once, before it.
                GlesFrameStats &second = profiler.Frame();
                second.Draws = 100;
                profiler.End_Frame(6.0, 1.0, 1.0);
                char later[512];
                profiler.Write_Cold_Start(later, sizeof(later), 1234.5);
                check(contains(later, "107 draw(s)"), "the counters are cumulative, so a later read sees later work");
        }

        // --- a window that is not enabled costs nothing and reports nothing ----------------------
        {
                GlesProfiler profiler;
                check(!profiler.Enabled(), "the profiler is off without ZH_GLES_PROFILE");
                profiler.Frame().Draws = 5;
                profiler.End_Frame(1.0, 1.0, 0.0);
                check(profiler.Frame().Draws == 0, "a disabled frame's counters are cleared");
        }

        // --- the device's own order: the frame is closed, then described --------------------------
        // GlesDevice9::Present fills this frame's counters, swaps, and then calls End_Frame followed by
        // Write_Cold_Start.  The order is the whole point: the summary reads the cumulative counters,
        // and End_Frame is what adds the frame to them.
        {
                GlesProfiler profiler;
                profiler.Set_Enabled(true);
                profiler.Set_Phase(GlesProfiler::FIRST_FRAME);
                GlesFrameStats &work = profiler.Frame();
                work.Draws = 812;
                work.ShaderRefused = 1;
                work.StateIssued = 64;
                work.StateSuppressed = 900;
                work.TextureUploads = 5;
                work.TextureBytes = 8192;
                work.BufferUploads = 2;
                work.BufferBytes = 4096;
                work.UniformUploads = 6;
                work.UniformBytes = 256;
                work.ShaderCompiles = 4;
                work.ShaderGenerationMs = 2.0;
                work.ShaderTranslationMs = 3.0;
                work.ShaderCompilationMs = 4.0;
                work.ShaderLinkingMs = 5.0;

                char before[512];
                profiler.Write_Cold_Start(before, sizeof(before), 900.0);
                check(contains(before, "0 frame(s)"), "a summary written before End_Frame has no frame to describe");

                profiler.End_Frame(12.5, 4.0, 1.0);
                char after[512];
                profiler.Write_Cold_Start(after, sizeof(after), 900.0);
                check(contains(after, "1 frame(s)"), "the start's frame is counted once it is closed");
                check(contains(after, "812 draw(s)"), "and its draws are the frame's, not zero");
                check(contains(after, "4 program build(s)"), "and its program builds");
                check(contains(after, "(1 refused)"), "and its refusals");
                check(contains(after, "state 64 issued/900 suppressed"), "and its state changes");
                check(contains(after, "textures 5/8192 B"), "and its texture uploads");
                check(contains(after, "buffers 2/4096 B"), "and its buffer uploads");
                check(contains(after, "uniforms 6/256 B"), "and its uniform uploads");
                check(contains(after, "gen 2.0 tr 3.0 cmp 4.0 lnk 5.0 ms"), "and its shader phases");

                // The phase the device names while that frame is the one being drawn, and after it.
                check(profiler.Current_Phase() == GlesProfiler::FIRST_FRAME, "the frame under the first swap is named");
                profiler.Set_Phase(GlesProfiler::RUNNING);
                check(profiler.Current_Phase() == GlesProfiler::RUNNING, "and the loop is named once it returns");
        }

        // --- the frame times name a distribution, not one average --------------------------------
        // A session total cannot tell a slow loop from one expensive load: 99 frames at 10 ms and one
        // at 400 ms average 13.9 ms, which reads as "fine" and hides both.  The distribution says
        // which of the two it was, and it is filled whether or not the profiler is printing.
        {
                GlesProfiler profiler;
                check(!profiler.Enabled(), "the frame times do not need the profiler switched on");
                char empty[512];
                profiler.Write_Frame_Times(empty, sizeof(empty));
                check(contains(empty, "samples=0"), "a session with no frame yet says so");
                check(contains(empty, "not a frame rate"), "and derives no frame rate");

                for (int frame = 0; frame < 99; ++frame) {
                        profiler.End_Frame(9.0, 1.0, (double)frame);
                }
                profiler.End_Frame(399.0, 1.0, 99.0);
                char times[512];
                profiler.Write_Frame_Times(times, sizeof(times));
                check(contains(times, "samples=100"), "every closed frame is a sample");
                check(contains(times, "median=10.0"), "the median is the loop's own frame, not the average");
                check(contains(times, "p95=10.0"), "the p95 is still the loop's");
                check(contains(times, "worst=400.0"), "the worst frame is named");
                check(contains(times, "over 50 ms: 1"), "and counted against the 50 ms line");
        }

        printf("%s %d checks passed\n", failures == 0 ? "OK" : "FAILED", checks);
        return failures == 0 ? 0 : 1;
}
