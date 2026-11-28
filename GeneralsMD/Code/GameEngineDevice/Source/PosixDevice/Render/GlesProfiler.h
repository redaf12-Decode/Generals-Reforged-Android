// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GPL section 7 apply: see LICENSE.md.

/*
** The GLES backend's profiler.
**
** What it answers is the question a frame rate alone cannot: is this frame waiting on the CPU, on
** the driver, on the GPU, or on the swap?  So it counts both the work (draws, state calls the cache
** issued and calls it suppressed, uploads and their bytes) and the time (the device's own CPU time
** in draw submission, and the time SDL_GL_SwapWindow spent blocked).
**
** It is off by default.  With ZH_GLES_PROFILE=1 in the environment it prints one line every two
** seconds; the counters themselves are plain integer increments, so a release build pays for
** arithmetic it already had.
**
** GPU time is deliberately not measured here: GLES has no core timer query, the EXT_disjoint
** variants cannot be relied on to exist, and a synchronous query would stall exactly what is being
** measured.  GPU cost is inferred from the CPU and swap times instead, which is stated in the
** report rather than guessed at.
*/

#pragma once

#ifndef GLESPROFILER_H
#define GLESPROFILER_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/// One frame's work, counted at the call sites that do it.
struct GlesFrameStats
{
        unsigned Draws;
        unsigned IndexedDraws;
        unsigned ProgramSwitches;
        unsigned TextureBinds;
        unsigned TargetSwitches;
        unsigned StateIssued;
        unsigned StateSuppressed;
        unsigned BufferUploads;
        unsigned BufferBytes;
        unsigned UniformUploads;
        unsigned UniformBytes;
        unsigned TextureUploads;
        unsigned TextureBytes;
        unsigned Blits;
        unsigned Readbacks;
        unsigned ReadbackBytes;
        double ReadbackMilliseconds;
        unsigned ShaderCompiles;

        void Clear() { memset(this, 0, sizeof(*this)); }
};

class GlesProfiler
{
public:
        GlesProfiler() :
                EnabledFlag(false),
                Frames(0),
                Filled(0),
                Next(0),
                WindowFrames(0),
                WindowMilliseconds(0.0),
                FirstFrame(true),
                Stats()
        {
                memset(FrameTimes, 0, sizeof(FrameTimes));
                const char *setting = getenv("ZH_GLES_PROFILE");
                EnabledFlag = setting != NULL && setting[0] != '\0' && strcmp(setting, "0") != 0;
        }

        bool Enabled() const { return EnabledFlag; }
        /// Turns it on at runtime (the graphics probe asks for one frame's report).
        void Set_Enabled(bool enabled) { EnabledFlag = enabled; }

        GlesFrameStats &Frame() { return Stats; }
        const GlesFrameStats &Frame() const { return Stats; }

        /// Ends a frame: `cpu_ms` is the time this frame spent in the device, `present_ms` the time
        /// the swap blocked.  `now_seconds` is a monotonic clock in seconds.
        void End_Frame(double cpu_ms, double present_ms, double now_seconds)
        {
                ++Frames;
                ++WindowFrames;
                FrameTimes[Next] = (float)(cpu_ms + present_ms);
                Next = (Next + 1) % CAPACITY;
                if (Filled < CAPACITY) {
                        ++Filled;
                }
                WindowMilliseconds += cpu_ms + present_ms;
                if (FirstFrame) {
                        FirstFrame = false;
                        WindowStart = now_seconds;
                }
                if (!EnabledFlag) {
                        Stats.Clear();
                        return;
                }
                if (now_seconds - WindowStart < REPORT_SECONDS) {
                        Accumulate(cpu_ms, present_ms);
                        Stats.Clear();
                        return;
                }
                Print(cpu_ms, present_ms, now_seconds - WindowStart);
                Accumulate(cpu_ms, present_ms);
                WindowStart = now_seconds;
                WindowFrames = 0;
                WindowMilliseconds = 0.0;
                Stats.Clear();
        }

        /// The report a caller can show rather than print (the probe's "what did it cost" line).
        void Write_Summary(char *text, size_t size) const
        {
                snprintf(text, size,
                        "frames=%u cpu=%.1fms swap=%.1fms draws=%u state=%u/%u buf=%u/%u bytes uniform=%u/%u bytes",
                        Frames, (float)CumulativeCpuMs, (float)CumulativePresentMs, CumulativeDraws,
                        CumulativeStateIssued, CumulativeStateSuppressed, CumulativeBufferUploads,
                        CumulativeBufferBytes, CumulativeUniformUploads, CumulativeUniformBytes);
        }

private:
        enum { CAPACITY = 256 };
        static constexpr double REPORT_SECONDS = 2.0;

        void Accumulate(double cpu_ms, double present_ms)
        {
                CumulativeCpuMs += cpu_ms;
                CumulativePresentMs += present_ms;
                CumulativeDraws += Stats.Draws;
                CumulativeStateIssued += Stats.StateIssued;
                CumulativeStateSuppressed += Stats.StateSuppressed;
                CumulativeBufferUploads += Stats.BufferUploads;
                CumulativeBufferBytes += Stats.BufferBytes;
                CumulativeUniformUploads += Stats.UniformUploads;
                CumulativeUniformBytes += Stats.UniformBytes;
        }

        float Percentile(float fraction) const
        {
                if (Filled == 0) {
                        return 0.0f;
                }
                float sorted[CAPACITY];
                memcpy(sorted, FrameTimes, sizeof(float) * Filled);
                // Insertion sort: 256 entries, once every two seconds.
                for (unsigned i = 1; i < Filled; ++i) {
                        const float value = sorted[i];
                        unsigned j = i;
                        while (j > 0 && sorted[j - 1] > value) {
                                sorted[j] = sorted[j - 1];
                                --j;
                        }
                        sorted[j] = value;
                }
                unsigned index = (unsigned)(fraction * (float)(Filled - 1) + 0.5f);
                if (index >= Filled) {
                        index = Filled - 1;
                }
                return sorted[index];
        }

        void Print(double cpu_ms, double present_ms, double window)
        {
                float minimum = FrameTimes[0], maximum = FrameTimes[0];
                for (unsigned i = 0; i < Filled; ++i) {
                        if (FrameTimes[i] < minimum) minimum = FrameTimes[i];
                        if (FrameTimes[i] > maximum) maximum = FrameTimes[i];
                }
                const double fps = window > 0.0 ? (double)WindowFrames / window : 0.0;
                const double average = WindowFrames > 0 ? WindowMilliseconds / (double)WindowFrames : 0.0;
                fprintf(stderr,
                        "GLES perf: %5.1f fps  frame avg %.1f min %.1f max %.1f p95 %.1f ms"
                        "  cpu %.1f swap %.1f ms"
                        "  draws %u (%u indexed)  prog %u  tex %u  fb %u  state %u/%u"
                        "  buf %u/%u B  ubuf %u/%u B  texupload %u/%u B  blits %u  readback %u/%u B %.1f ms  shaders %u\n",
                        fps, average, (double)minimum, (double)maximum, (double)Percentile(0.95f),
                        cpu_ms, present_ms, Stats.Draws, Stats.IndexedDraws, Stats.ProgramSwitches,
                        Stats.TextureBinds, Stats.TargetSwitches, Stats.StateIssued, Stats.StateSuppressed,
                        Stats.BufferUploads, Stats.BufferBytes, Stats.UniformUploads, Stats.UniformBytes,
                        Stats.TextureUploads, Stats.TextureBytes, Stats.Blits, Stats.Readbacks, Stats.ReadbackBytes,
                        Stats.ReadbackMilliseconds, Stats.ShaderCompiles);
        }

        bool EnabledFlag;
        float FrameTimes[CAPACITY];
        unsigned Frames;
        unsigned Filled;
        unsigned Next;
        double WindowStart;
        unsigned WindowFrames;
        double WindowMilliseconds;
        bool FirstFrame;
        GlesFrameStats Stats;

        unsigned CumulativeDraws = 0;
        unsigned CumulativeStateIssued = 0;
        unsigned CumulativeStateSuppressed = 0;
        unsigned CumulativeBufferUploads = 0;
        unsigned CumulativeBufferBytes = 0;
        unsigned CumulativeUniformUploads = 0;
        unsigned CumulativeUniformBytes = 0;
        double CumulativeCpuMs = 0.0;
        double CumulativePresentMs = 0.0;
};

#endif // GLESPROFILER_H
