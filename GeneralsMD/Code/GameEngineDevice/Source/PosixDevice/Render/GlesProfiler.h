// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GPL section 7 apply: see LICENSE.md.

/*
** The GLES backend's profiler.
**
** What it answers is the question a frame rate alone cannot: is this frame waiting on the CPU, on
** the driver, on the GPU, or on the swap?  So it counts both the work (draws, state calls the cache
** issued and calls it suppressed, uploads and their bytes, program builds) and the time (the device's
** own CPU time in draw submission, the time spent looking programs up, generating their text,
** translating HLSL to GLSL ES, compiling it and linking it, and the time SDL_GL_SwapWindow spent
** blocked).
**
** It is off by default.  With ZH_GLES_PROFILE=1 in the environment it prints one line every two
** seconds, followed by a line naming where that window's time went; the counters themselves are plain
** integer and double additions, so a release build pays for arithmetic it already had.
**
** A window's numbers are not one thing: the start before the first swap, the first frame, and the
** loop after it are three different loads, and a frame rate averaged across them answers none of
** them.  So every line carries the phase it belongs to, and the first swap prints the start's own
** summary once - the elapsed time and the work that got there - rather than leaving it to be
** inferred from a 2-second window that began before the device existed.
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

#include <string>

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
        /// Per-draw constant-block construction: blocks built, and draws where the linked program
        /// needed no block at all and the CPU build was skipped.
        unsigned UniformBuilds;
        unsigned UniformBuildSkips;
        /// Fixed-function blocks whose inputs had not changed since the last build: the memo
        /// answered them without a matrix, light or material pass.
        unsigned ConstantBuildSkips;
        unsigned TextureUploads;
        unsigned TextureBytes;
        unsigned Blits;
        unsigned Readbacks;
        unsigned ReadbackBytes;
        double ReadbackMilliseconds;
        unsigned ShaderCompiles;

        /// The program cache this frame: lookups, the ones it answered, and the ones that reached the
        /// text key and the map - of which some were already compiled and only had to be re-entered.
        unsigned ShaderLookups;
        unsigned ShaderHits;
        unsigned ShaderMisses;
        unsigned ShaderMapHits;
        /// Programs that exist, and the ones the driver or a generator refused - totals, not deltas.
        unsigned ShaderPrograms;
        unsigned ShaderRefused;
        /// Where the frame's program work went, in milliseconds.
        double ShaderLookupMs;
        double ShaderGenerationMs;
        double ShaderTranslationMs;
        double ShaderCompilationMs;
        double ShaderLinkingMs;

        void Clear() { memset(this, 0, sizeof(*this)); }
};

class GlesProfiler
{
public:
        /// Which load a window's numbers describe.  The device sets it; nothing here guesses.
        enum Phase
        {
                COLD_START,     ///< from the device's construction to the first swap returning
                FIRST_FRAME,    ///< that first frame, on its own
                RUNNING,        ///< every frame after it
        };

        const char *Phase_Name() const
        {
                switch (PhaseNow) {
                case COLD_START: return "cold start";
                case FIRST_FRAME: return "first frame";
                case RUNNING: return "running";
                }
                return "running";
        }
        Phase Current_Phase() const { return PhaseNow; }
        void Set_Phase(Phase phase) { PhaseNow = phase; }

        /// The slowest single program build of the session, named with the phase it spent its time in.
        /// One variant that costs 40 ms matters more than two hundred that cost 0.4, and a frame
        /// average hides it.
        void Note_Program_Build(const char *key, double generate_ms, double translate_ms, double compile_ms,
                double link_ms)
        {
                const double total = generate_ms + translate_ms + compile_ms + link_ms;
                if (total <= WorstBuildMs) {
                        return;
                }
                WorstBuildMs = total;
                WorstBuildKey = key != NULL ? key : "";
                if (WorstBuildKey.size() > 96) {
                        WorstBuildKey = WorstBuildKey.substr(0, 96) + "...";
                }
                WorstGenerateMs = generate_ms;
                WorstTranslateMs = translate_ms;
                WorstCompileMs = compile_ms;
                WorstLinkMs = link_ms;
        }
        double Worst_Build_Milliseconds() const { return WorstBuildMs; }
        const char *Worst_Build_Key() const { return WorstBuildKey.c_str(); }

        /// The start's own summary, written once when the first swap returns: the elapsed time and the
        /// work that produced the first picture.  It reads the cumulative counters, which at that
        /// moment are the start's, so nothing is double counted.
        void Write_Cold_Start(char *text, size_t size, double elapsed_ms) const
        {
                snprintf(text, size,
                        "cold start: %.1f ms to the first swap; %u frame(s), %u draw(s), %u program build(s)"
                        " (%u refused), state %u issued/%u suppressed, buffers %u/%u B, uniforms %u/%u B"
                        " (built %u, skipped %u), textures %u/%u B, shader gen %.1f tr %.1f cmp %.1f lnk %.1f ms",
                        elapsed_ms, Frames, CumulativeDraws, CumulativeShaderBuilds, CumulativeShaderRefused,
                        CumulativeStateIssued, CumulativeStateSuppressed, CumulativeBufferUploads,
                        CumulativeBufferBytes, CumulativeUniformUploads, CumulativeUniformBytes,
                        CumulativeUniformBuilds, CumulativeUniformBuildSkips,
                        CumulativeTextureUploads, CumulativeTextureBytes, CumulativeShaderGenerationMs,
                        CumulativeShaderTranslationMs, CumulativeShaderCompilationMs, CumulativeShaderLinkingMs);
        }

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
                // Accumulated before the report, so the window a line describes includes every frame
                // it covers and the verdict's shares add up to the window's own total.
                Accumulate(cpu_ms, present_ms);
                if (FirstFrame) {
                        FirstFrame = false;
                        WindowStart = now_seconds;
                }
                if (!EnabledFlag) {
                        Stats.Clear();
                        return;
                }
                if (now_seconds - WindowStart < REPORT_SECONDS) {
                        Stats.Clear();
                        return;
                }
                Print(cpu_ms, present_ms, now_seconds - WindowStart);
                WindowStart = now_seconds;
                WindowFrames = 0;
                WindowMilliseconds = 0.0;
                WindowCpuMs = 0.0;
                WindowPresentMs = 0.0;
                WindowShaderLookupMs = 0.0;
                WindowShaderGenerationMs = 0.0;
                WindowShaderTranslationMs = 0.0;
                WindowShaderCompilationMs = 0.0;
                WindowShaderLinkingMs = 0.0;
                WindowShaderBuilds = 0;
                WindowShaderMapHits = 0;
                WindowLookups = 0;
                WindowHits = 0;
                Stats.Clear();
        }

        /// The report a caller can show rather than print (the probe's "what did it cost" line).
        void Write_Summary(char *text, size_t size) const
        {
                snprintf(text, size,
                        "frames=%u cpu=%.1fms swap=%.1fms draws=%u state=%u/%u buf=%u/%u bytes uniform=%u/%u bytes"
                        " prog=%u/%u memo=%u/%u ubuild=%u/%u cbuild=%u gen=%.1f tr=%.1f cmp=%.1f lnk=%.1f ms",
                        Frames, (float)CumulativeCpuMs, (float)CumulativePresentMs, CumulativeDraws,
                        CumulativeStateIssued, CumulativeStateSuppressed, CumulativeBufferUploads,
                        CumulativeBufferBytes, CumulativeUniformUploads, CumulativeUniformBytes,
                        CumulativeShaderBuilds, CumulativeShaderRefused, CumulativeHits,
                        CumulativeLookups > CumulativeHits ? CumulativeLookups - CumulativeHits : 0u,
                        CumulativeUniformBuilds, CumulativeUniformBuildSkips, CumulativeConstantBuildSkips,
                        (float)CumulativeShaderGenerationMs, (float)CumulativeShaderTranslationMs,
                        (float)CumulativeShaderCompilationMs, (float)CumulativeShaderLinkingMs);
        }

        /// The last frames' own times, as a distribution rather than one average.
        ///
        /// The shutdown line already totals the session, and a total that includes the cold start,
        /// the map load and every stall cannot say whether the loop itself is slow: a session that
        /// spends 20 s loading and then runs at 30 frames a second and one that runs at 5 the whole
        /// way report the same average.  A count, a median, a p95 and the worst separate them.  They
        /// are per-frame cpu+swap spans, not GPU time, and no frame rate is derived from them.
        void Write_Frame_Times(char *text, size_t size) const
        {
                if (text == NULL || size == 0) {
                        return;
                }
                unsigned over50 = 0;
                float worst = 0.0f;
                for (unsigned i = 0; i < Filled; ++i) {
                        if (FrameTimes[i] > worst) {
                                worst = FrameTimes[i];
                        }
                        if (FrameTimes[i] > 50.0f) {
                                ++over50;
                        }
                }
                snprintf(text, size,
                        "samples=%u median=%.1f p95=%.1f worst=%.1f ms, over 50 ms: %u"
                        " (per-frame cpu+swap spans of the last frames; not GPU time, not a frame rate)",
                        Filled, (float)Percentile(0.5f), (float)Percentile(0.95f), (float)worst, over50);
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
                CumulativeUniformBuilds += Stats.UniformBuilds;
                CumulativeUniformBuildSkips += Stats.UniformBuildSkips;
                CumulativeConstantBuildSkips += Stats.ConstantBuildSkips;
                CumulativeTextureUploads += Stats.TextureUploads;
                CumulativeTextureBytes += Stats.TextureBytes;

                const double shader = Stats.ShaderLookupMs + Stats.ShaderGenerationMs + Stats.ShaderTranslationMs
                        + Stats.ShaderCompilationMs + Stats.ShaderLinkingMs;
                CumulativeShaderMs += shader;
                CumulativeShaderBuilds += Stats.ShaderCompiles;
                CumulativeShaderRefused = Stats.ShaderRefused;
                CumulativeLookups += Stats.ShaderLookups;
                CumulativeHits += Stats.ShaderHits;
                CumulativeShaderGenerationMs += Stats.ShaderGenerationMs;
                CumulativeShaderTranslationMs += Stats.ShaderTranslationMs;
                CumulativeShaderCompilationMs += Stats.ShaderCompilationMs;
                CumulativeShaderLinkingMs += Stats.ShaderLinkingMs;

                WindowCpuMs += cpu_ms;
                WindowPresentMs += present_ms;
                WindowShaderLookupMs += Stats.ShaderLookupMs;
                WindowShaderGenerationMs += Stats.ShaderGenerationMs;
                WindowShaderTranslationMs += Stats.ShaderTranslationMs;
                WindowShaderCompilationMs += Stats.ShaderCompilationMs;
                WindowShaderLinkingMs += Stats.ShaderLinkingMs;
                WindowShaderBuilds += Stats.ShaderCompiles;
                WindowShaderMapHits += Stats.ShaderMapHits;
                WindowLookups += Stats.ShaderLookups;
                WindowHits += Stats.ShaderHits;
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
                fprintf(stderr, "GLES perf: phase=%s\n", Phase_Name());
                fprintf(stderr,
                        "GLES perf: %5.1f fps  frame avg %.1f min %.1f max %.1f p95 %.1f ms"
                        "  cpu %.1f swap %.1f ms"
                        "  draws %u (%u indexed)  prog %u  tex %u  fb %u  state %u/%u"
                        "  buf %u/%u B  ubuf %u/%u B  ubuild %u/%u cbuild %u  texupload %u/%u B  blits %u  readback %u/%u B %.1f ms  shaders %u\n",
                        fps, average, (double)minimum, (double)maximum, (double)Percentile(0.95f),
                        cpu_ms, present_ms, Stats.Draws, Stats.IndexedDraws, Stats.ProgramSwitches,
                        Stats.TextureBinds, Stats.TargetSwitches, Stats.StateIssued, Stats.StateSuppressed,
                        Stats.BufferUploads, Stats.BufferBytes, Stats.UniformUploads, Stats.UniformBytes,
                        Stats.UniformBuilds, Stats.UniformBuildSkips, Stats.ConstantBuildSkips,
                        Stats.TextureUploads, Stats.TextureBytes, Stats.Blits, Stats.Readbacks, Stats.ReadbackBytes,
                        Stats.ReadbackMilliseconds, Stats.ShaderCompiles);
                fprintf(stderr,
                        "GLES perf: programs %u built, %u already compiled, %u refused of %u  memo %u/%u hit (%.0f%%)"
                        "  lookup %.2f gen %.2f translate %.2f compile %.2f link %.2f ms\n",
                        WindowShaderBuilds, WindowShaderMapHits, Stats.ShaderRefused, Stats.ShaderPrograms,
                        WindowHits, WindowLookups,
                        (double)Percent(WindowHits, WindowLookups), WindowShaderLookupMs,
                        WindowShaderGenerationMs, WindowShaderTranslationMs, WindowShaderCompilationMs,
                        WindowShaderLinkingMs);
                if (WorstBuildMs > 0.0) {
                        fprintf(stderr,
                                "GLES perf: slowest program build %s: %.2f ms (gen %.2f tr %.2f cmp %.2f lnk %.2f)\n",
                                WorstBuildKey.c_str(), WorstBuildMs, WorstGenerateMs, WorstTranslateMs,
                                WorstCompileMs, WorstLinkMs);
                }
                Print_Verdict(window);
        }

        /// Names the one thing this window spent most of its time on, out of the five the backend can
        /// be slow in: the program cache, the shader text, the driver's compile and link, the rest of
        /// the CPU, and the swap.  A frame rate says none of that; this says one of them.
        void Print_Verdict(double window)
        {
                const double cpu = WindowCpuMs;
                const double present = WindowPresentMs;
                const double total = cpu + present;
                if (total <= 0.0) {
                        return;
                }
                const double shader = WindowShaderLookupMs + WindowShaderGenerationMs + WindowShaderTranslationMs
                        + WindowShaderCompilationMs + WindowShaderLinkingMs;
                const double submission = cpu > shader ? cpu - shader : 0.0;

                struct Cost
                {
                        double Milliseconds;
                        const char *Name;
                };
                const Cost costs[] = {
                        { WindowShaderLookupMs, "the program cache (key and hash lookup)" },
                        { WindowShaderGenerationMs, "shader generation" },
                        { WindowShaderTranslationMs, "HLSL -> SPIR-V -> GLSL ES translation" },
                        { WindowShaderCompilationMs, "glCompileShader" },
                        { WindowShaderLinkingMs, "glLinkProgram" },
                        { submission, "the rest of the CPU (draw submission, state, uploads)" },
                        { present, "the present (vsync or mailbox wait)" },
                };
                const unsigned count = (unsigned)(sizeof(costs) / sizeof(costs[0]));
                unsigned largest = 0;
                for (unsigned i = 1; i < count; ++i) {
                        if (costs[i].Milliseconds > costs[largest].Milliseconds) {
                                largest = i;
                        }
                }
                fprintf(stderr, "GLES perf: over %.1f s, cost is in %s: %.1f of %.1f ms (%.0f%%)\n", window,
                        costs[largest].Name, costs[largest].Milliseconds, total,
                        (double)Percent((unsigned)costs[largest].Milliseconds, (unsigned)total));
        }

        static double Percent(unsigned part, unsigned whole)
        {
                return whole == 0 ? 0.0 : 100.0 * (double)part / (double)whole;
        }

        Phase PhaseNow = COLD_START;
        std::string WorstBuildKey;
        double WorstBuildMs = 0.0;
        double WorstGenerateMs = 0.0;
        double WorstTranslateMs = 0.0;
        double WorstCompileMs = 0.0;
        double WorstLinkMs = 0.0;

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

        // The window a report describes, so the verdict's shares add up to that window.
        double WindowCpuMs = 0.0;
        double WindowPresentMs = 0.0;
        double WindowShaderLookupMs = 0.0;
        double WindowShaderGenerationMs = 0.0;
        double WindowShaderTranslationMs = 0.0;
        double WindowShaderCompilationMs = 0.0;
        double WindowShaderLinkingMs = 0.0;
        unsigned WindowShaderBuilds = 0;
        unsigned WindowShaderMapHits = 0;
        unsigned WindowLookups = 0;
        unsigned WindowHits = 0;

        double CumulativeShaderMs = 0.0;
        unsigned CumulativeShaderBuilds = 0;
        unsigned CumulativeShaderRefused = 0;
        unsigned CumulativeLookups = 0;
        unsigned CumulativeHits = 0;
        double CumulativeShaderGenerationMs = 0.0;
        double CumulativeShaderTranslationMs = 0.0;
        double CumulativeShaderCompilationMs = 0.0;
        double CumulativeShaderLinkingMs = 0.0;

        unsigned CumulativeDraws = 0;
        unsigned CumulativeStateIssued = 0;
        unsigned CumulativeStateSuppressed = 0;
        unsigned CumulativeBufferUploads = 0;
        unsigned CumulativeBufferBytes = 0;
        unsigned CumulativeUniformUploads = 0;
        unsigned CumulativeUniformBytes = 0;
        unsigned CumulativeUniformBuilds = 0;
        unsigned CumulativeUniformBuildSkips = 0;
        unsigned CumulativeConstantBuildSkips = 0;
        unsigned CumulativeTextureUploads = 0;
        unsigned CumulativeTextureBytes = 0;
        double CumulativeCpuMs = 0.0;
        double CumulativePresentMs = 0.0;
};

#endif // GLESPROFILER_H
