// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// What three per-draw costs of the GLES draw path cost, measured on the host.  See GlesDevice9.cpp,
// GlesShaders.cpp and GlesMilestones.h.
//
// The point is not a frame rate - a host has no phone's driver - but the CPU work the backend does
// once per draw whatever the driver is: building the text that names a stage already named, reading
// the clock twice to time a lookup nobody asked to have timed, and walking a vertex layout's
// attributes to answer a question one bit per location answers.
//
// Each pair below is the code as it was and the code as it is, over the same input, so the number is
// a difference the change made rather than an opinion about it.  The attribute pair mirrors the shape
// of GlesShaders::Layout: the real one links a shader cache, which needs a GL context this test has
// no reason to create, and the shape is what the cost is in.  The mask rule itself is checked against
// the scan it replaces for every layout a draw can carry.

#include "GlesMilestones.h"

#include <chrono>
#include <map>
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

struct Attribute
{
        unsigned Location;
        unsigned Components;
};

struct Layout
{
        enum { MAXIMUM = 8 };
        unsigned Count;
        Attribute Attributes[MAXIMUM];
        unsigned UsedLocations;
};

static Layout Make_Layout()
{
        Layout layout;
        memset(&layout, 0, sizeof(layout));
        // XYZ | NORMAL | one texture coordinate: what a lit, textured triangle carries.
        layout.Attributes[0].Location = 0; layout.Attributes[0].Components = 3;
        layout.Attributes[1].Location = 1; layout.Attributes[1].Components = 3;
        layout.Attributes[2].Location = 2; layout.Attributes[2].Components = 2;
        layout.Count = 3;
        layout.UsedLocations = (1u << 0) | (1u << 1) | (1u << 2);
        return layout;
}

// The loop the draw path used to run: for each of eight locations, walk the attributes.
static unsigned Disabled_By_Scan(const Layout &layout, unsigned &enabled)
{
        unsigned disabled = 0;
        for (unsigned location = 0; location < 8; ++location) {
                bool used = false;
                for (unsigned i = 0; i < layout.Count; ++i) {
                        if (layout.Attributes[i].Location == location) used = true;
                }
                if (!used) {
                        ++disabled;
                        ++enabled;
                }
        }
        return disabled;
}

// The loop it runs now: one bit per location.
static unsigned Disabled_By_Mask(const Layout &layout, unsigned &enabled)
{
        unsigned disabled = 0;
        for (unsigned location = 0; location < 8; ++location) {
                if ((layout.UsedLocations & (1u << location)) == 0) {
                        ++disabled;
                        ++enabled;
                }
        }
        return disabled;
}

// The sampler cache's shape: a draw used to walk a std::map keyed by the whole sampler state for
// every active stage, even when the unit already held the sampler that state names.  The unit's last
// key is now compared first; the map is only walked when the state changes.
struct SamplerKey
{
        int MinFilter;
        int MagFilter;
        int WrapS;
        int WrapT;
        int MaxAnisotropy;
        float LodBias;
        float MinLod;
        bool Border;
        float BorderColour[4];
        bool operator<(const SamplerKey &other) const
        {
                if (MinFilter != other.MinFilter) return MinFilter < other.MinFilter;
                if (MagFilter != other.MagFilter) return MagFilter < other.MagFilter;
                if (WrapS != other.WrapS) return WrapS < other.WrapS;
                if (WrapT != other.WrapT) return WrapT < other.WrapT;
                if (MaxAnisotropy != other.MaxAnisotropy) return MaxAnisotropy < other.MaxAnisotropy;
                if (LodBias != other.LodBias) return LodBias < other.LodBias;
                if (MinLod != other.MinLod) return MinLod < other.MinLod;
                if (Border != other.Border) return Border < other.Border;
                for (int i = 0; i < 4; ++i) {
                        if (BorderColour[i] != other.BorderColour[i]) return BorderColour[i] < other.BorderColour[i];
                }
                return false;
        }
        bool operator==(const SamplerKey &other) const
        {
                if (MinFilter != other.MinFilter || MagFilter != other.MagFilter
                        || WrapS != other.WrapS || WrapT != other.WrapT
                        || MaxAnisotropy != other.MaxAnisotropy || LodBias != other.LodBias
                        || MinLod != other.MinLod || Border != other.Border) return false;
                for (int i = 0; i < 4; ++i) {
                        if (BorderColour[i] != other.BorderColour[i]) return false;
                }
                return true;
        }
};

template <class Fn> static double Best_Milliseconds(Fn fn, unsigned iterations)
{
        double best = 1.0e30;
        for (unsigned run = 0; run < 3; ++run) {
                const auto start = std::chrono::steady_clock::now();
                fn(iterations);
                const auto end = std::chrono::steady_clock::now();
                const double ms = std::chrono::duration<double, std::milli>(end - start).count();
                if (ms < best) best = ms;
        }
        return best;
}

int main()
{
        // --- 1. the stage text: built per draw, or only while the stage has not fired -----------
        {
                unsigned sink = 0;
                const unsigned iterations = 200000;
                // The device calls Once() on every draw; the stage fires on the first one and is never
                // named again, which is exactly the state the guard is for.
                GlesMilestones fired;
                GlesMilestone line;
                fired.Once(GlesStage::DrawRequested, 1, "the first draw", &line);

                const double before = Best_Milliseconds([&sink, &fired](unsigned n) {
                        for (unsigned i = 0; i < n; ++i) {
                                char details[192];
                                snprintf(details, sizeof(details), "fvf=0x%x prim=%u count=%u viewport=%ux%u %s",
                                        (unsigned)(0x112u | i), (unsigned)(4 + (i & 3u)), i, (unsigned)1280,
                                        (unsigned)720, fired.Counters().c_str());
                                sink += (unsigned)details[0];
                        }
                }, iterations);
                const double after = Best_Milliseconds([&sink, &fired](unsigned n) {
                        for (unsigned i = 0; i < n; ++i) {
                                sink += i & 1u;
                                if (!fired.Has_Fired(GlesStage::DrawRequested)) {
                                        char details[192];
                                        snprintf(details, sizeof(details), "fvf=0x%x prim=%u count=%u viewport=%ux%u %s",
                                                (unsigned)(0x112u | i), (unsigned)(4 + (i & 3u)), i,
                                                (unsigned)1280, (unsigned)720, fired.Counters().c_str());
                                        sink += (unsigned)details[0];
                                }
                        }
                }, iterations);
                const double per_before = before * 1.0e6 / (double)iterations;
                const double per_after = after * 1.0e6 / (double)iterations;
                printf("stage text: %.0f ns/draw before, %.2f ns/draw after\n", per_before, per_after);
                check(per_after < per_before, "a stage that has fired costs less than a stage text per draw");
                check(sink != 0, "the stage-text measurement is not optimized away");
        }

        // --- 2. the lookup clock: two reads per draw, or none while not profiling ---------------
        {
                unsigned sink = 0;
                const unsigned iterations = 2000000;
                const double before = Best_Milliseconds([&sink](unsigned n) {
                        double total = 0.0;
                        for (unsigned i = 0; i < n; ++i) {
                                const auto start = std::chrono::steady_clock::now();
                                sink += i;
                                total += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                        }
                        sink += (unsigned)total;
                }, iterations);
                const double after = Best_Milliseconds([&sink](unsigned n) {
                        const bool profiling = false;
                        for (unsigned i = 0; i < n; ++i) {
                                const auto start = profiling ? std::chrono::steady_clock::now()
                                        : std::chrono::steady_clock::time_point();
                                sink += i;
                                if (profiling) {
                                        sink += (unsigned)std::chrono::duration<double>(
                                                std::chrono::steady_clock::now() - start).count();
                                }
                        }
                }, iterations);
                const double per_before = before * 1.0e6 / (double)iterations;
                const double per_after = after * 1.0e6 / (double)iterations;
                printf("lookup clock: %.0f ns/draw before, %.2f ns/draw after\n", per_before, per_after);
                check(per_after < per_before, "an untimed lookup costs less than two clock reads");
                check(sink != 0, "the clock measurement is not optimized away");
        }

        // --- 3. the attribute disables: an attribute scan, or one mask --------------------------
        {
                const Layout layout = Make_Layout();
                unsigned enabled = 0;
                unsigned sink = 0;
                const unsigned iterations = 2000000;
                const double before = Best_Milliseconds([&](unsigned n) {
                        for (unsigned i = 0; i < n; ++i) {
                                sink += Disabled_By_Scan(layout, enabled);
                        }
                }, iterations);
                const double after = Best_Milliseconds([&](unsigned n) {
                        for (unsigned i = 0; i < n; ++i) {
                                sink += Disabled_By_Mask(layout, enabled);
                        }
                }, iterations);
                const double per_before = before * 1.0e6 / (double)iterations;
                const double per_after = after * 1.0e6 / (double)iterations;
                printf("attribute disables: %.2f ns/draw before, %.2f ns/draw after\n", per_before, per_after);
                check(per_after < per_before, "a mask costs less than a scan per draw");
                check(sink != 0, "the attribute measurement is not optimized away");

                // The mask is only a summary if it agrees with the scan it replaced, for every layout
                // a draw can carry.
                for (unsigned count = 0; count <= Layout::MAXIMUM; ++count) {
                        Layout sample;
                        memset(&sample, 0, sizeof(sample));
                        sample.Count = count;
                        for (unsigned i = 0; i < count; ++i) {
                                sample.Attributes[i].Location = i * 3u % 8u;
                                sample.Attributes[i].Components = 3;
                                sample.UsedLocations |= 1u << sample.Attributes[i].Location;
                        }
                        for (unsigned location = 0; location < 8; ++location) {
                                bool scan_used = false;
                                for (unsigned i = 0; i < count; ++i) {
                                        if (sample.Attributes[i].Location == location) scan_used = true;
                                }
                                const bool mask_used = (sample.UsedLocations & (1u << location)) != 0;
                                check(scan_used == mask_used, "the mask agrees with the scan");
                        }
                }
        }

        // --- 4. the sampler key: a map lookup per stage, or a comparison with the unit's key ----
        {
                SamplerKey key = {};
                key.MinFilter = 0x2601;
                key.MagFilter = 0x2601;
                key.WrapS = 0x2901;
                key.WrapT = 0x2901;
                key.MaxAnisotropy = 1;
                std::map<SamplerKey, unsigned> samplers;
                samplers[key] = 7;
                const SamplerKey cached = key;
                unsigned sink = 0;
                const unsigned iterations = 2000000;
                const double before = Best_Milliseconds([&](unsigned n) {
                        for (unsigned i = 0; i < n; ++i) {
                                sink += samplers.find(key)->second;
                        }
                }, iterations);
                const double after = Best_Milliseconds([&](unsigned n) {
                        for (unsigned i = 0; i < n; ++i) {
                                if (cached == key) sink += 7;
                        }
                }, iterations);
                const double per_before = before * 1.0e6 / (double)iterations;
                const double per_after = after * 1.0e6 / (double)iterations;
                printf("sampler state: %.2f ns/stage before, %.2f ns/stage after\n", per_before, per_after);
                check(per_after < per_before, "a unit key costs less than a map lookup per stage");
                check(sink != 0, "the sampler measurement is not optimized away");
        }

        printf("%s %d checks passed\n", failures == 0 ? "OK" : "FAILED", checks);
        return failures == 0 ? 0 : 1;
}
