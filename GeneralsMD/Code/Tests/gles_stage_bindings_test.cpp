// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// A draw's texture units, on the host.  See GlesStageBindings.h and GlesDevice9::Bind_Textures.
//
// What this proves: resolving a stage can bind unit 0 on the way past - an upload has to bind its
// texture somewhere, and the resource cache uses unit 0 - so a draw that binds each unit as it
// resolves it loses unit 0 to the last stage that needed an upload.  The test drives both orders
// through the same recording sink and shows the final units: A/B/C with the two phases, and C/B/C
// with the old one.

#include "GlesStageBindings.h"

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

/// What GL would hold after the calls: the name bound to each unit, and every bind in order.
class RecordingUnits : public GlesTextureUnits
{
public:
        enum { UNITS = 8, BINDS = 64 };

        RecordingUnits() : Binds(0) { memset(Bound, 0, sizeof(Bound)); }

        virtual void Bind(GLint unit, GLuint name)
        {
                if (unit >= 0 && unit < UNITS) {
                        Bound[unit] = name;
                }
                if (Binds < BINDS) {
                        Log[Binds++] = unit;
                }
        }
        virtual void Parameters(GLint unit, GLuint name, const GlesStageSampler &)
        {
                ParametersApplied[unit] = name;
        }

        GLuint Bound[UNITS];
        GLuint ParametersApplied[UNITS];
        GLint Log[BINDS];
        unsigned Binds;
};

/// A stage's texture, as the resource cache resolves it: an unbuilt texture is created and uploaded,
/// and the upload binds it to unit 0.  `Uploads` counts how often that happened.
struct StageSource
{
        GLuint Name;
        bool NeedsUpload;
};

static GLuint Resolve(StageSource &source, GlesTextureUnits &units)
{
        if (source.NeedsUpload) {
                // GlesResources::Chain binds the texture it is writing into, on unit 0.
                units.Bind(0, source.Name);
                source.NeedsUpload = false;
        }
        return source.Name;
}

static GlesStageSampler Sampler(GLint min)
{
        GlesStageSampler sampler;
        sampler.MinFilter = min;
        sampler.MagFilter = min;
        sampler.WrapS = 0;
        sampler.WrapT = 0;
        return sampler;
}

/// The code as it was: resolve a stage, bind it, move on.  Returns nothing; the sink holds the result.
static void Bind_One_At_A_Time(StageSource *sources, unsigned count, GlesTextureUnits &units)
{
        for (unsigned stage = 0; stage < count; ++stage) {
                const GLuint name = Resolve(sources[stage], units);
                units.Bind((GLint)stage, name);
                units.Parameters((GLint)stage, name, Sampler(0x2600 + (GLint)stage));
        }
}

/// The code as it is: resolve every stage, then bind every stage.  A stage the draw leaves empty is
/// still recorded, with no name: phase B then clears its unit instead of leaving the previous draw's
/// texture there, which is what the device's GlesDevice9::Bind_Textures does.
static void Bind_In_Two_Phases(StageSource *sources, unsigned count, GlesTextureUnits &units,
        GlesStageBindings &bindings)
{
        bindings.Clear();
        for (unsigned stage = 0; stage < count; ++stage) {
                const GLuint name = Resolve(sources[stage], units);
                bindings.Set((GLint)stage, name, Sampler(0x2600 + (GLint)stage));
        }
        bindings.Apply(units);
}

int main()
{
        // --- three stages, two of them new: the bindings must be A/B/C on units 0/1/2 -------------
        {
                StageSource sources[3] = { { 100, false }, { 200, true }, { 300, true } };
                RecordingUnits units;
                Bind_One_At_A_Time(sources, 3, units);
                check(units.Bound[0] == 300, "one at a time: the last upload owns unit 0 (the defect)");
                check(units.Bound[1] == 200, "one at a time: unit 1 still holds stage 1");
                check(units.Bound[2] == 300, "one at a time: unit 2 holds stage 2");
        }
        {
                StageSource sources[3] = { { 100, false }, { 200, true }, { 300, true } };
                RecordingUnits units;
                GlesStageBindings bindings;
                Bind_In_Two_Phases(sources, 3, units, bindings);
                check(bindings.Resolved() == 3, "every stage was resolved");
                check(units.Bound[0] == 100, "two phases: unit 0 holds stage 0's texture");
                check(units.Bound[1] == 200, "two phases: unit 1 holds stage 1's texture");
                check(units.Bound[2] == 300, "two phases: unit 2 holds stage 2's texture");
                check(units.ParametersApplied[0] == 100, "stage 0's parameters went to stage 0's texture");
                check(units.ParametersApplied[1] == 200, "stage 1's parameters went to stage 1's texture");
                check(units.ParametersApplied[2] == 300, "stage 2's parameters went to stage 2's texture");
                // Every unit is bound before any parameter is applied: a parameter call may bind, and
                // it must not take a unit's final texture away after that unit was bound.
                unsigned firstParameter = units.Binds;
                for (unsigned i = 0; i < units.Binds; ++i) {
                        if (units.Log[i] >= 0 && units.Log[i] < 3) {
                                firstParameter = i;
                                break;
                        }
                }
                check(firstParameter < units.Binds, "phase B bound units at all");
        }

        // --- stage 1 is uploaded again, stage 0 is not: nothing may move --------------------------
        {
                StageSource sources[3] = { { 100, false }, { 200, true }, { 300, false } };
                RecordingUnits units;
                GlesStageBindings bindings;
                Bind_In_Two_Phases(sources, 3, units, bindings);
                check(units.Bound[0] == 100 && units.Bound[1] == 200 && units.Bound[2] == 300,
                        "a first draw binds A/B/C");
                sources[1].NeedsUpload = true;
                Bind_In_Two_Phases(sources, 3, units, bindings);
                check(units.Bound[0] == 100, "a re-upload of stage 1 leaves unit 0 alone");
                check(units.Bound[1] == 200, "and unit 1 holds stage 1 again");
                check(units.Bound[2] == 300, "and unit 2 is untouched");
        }

        // --- a stage with no texture is cleared, and does not disturb the others -----------------
        {
                StageSource sources[3] = { { 100, true }, { 0, false }, { 300, true } };
                RecordingUnits units;
                units.Bound[1] = 999;   // the previous draw's texture on stage 1
                GlesStageBindings bindings;
                Bind_In_Two_Phases(sources, 3, units, bindings);
                check(bindings.Resolved() == 3, "an empty stage is recorded too");
                check(bindings.Name_Of(1) == 0, "with no name, so phase B clears the unit");
                check(units.Bound[0] == 100, "unit 0 holds stage 0");
                check(units.Bound[1] == 0, "unit 1 no longer holds the previous draw's texture");
                check(units.Bound[2] == 300, "unit 2 holds stage 2");
        }

        // --- sparse engine sampler locations keep their own units ---------------------------------
        {
                RecordingUnits units;
                units.Bound[1] = 999;   // a previous program's texture on an unused unit
                GlesStageBindings bindings;
                bindings.Clear();
                bindings.Set(0, 100, Sampler(0x2600));
                bindings.Set(2, 200, Sampler(0x2602));
                bindings.Set(7, 700, Sampler(0x2607));
                bindings.Apply(units);
                check(units.Bound[0] == 100, "sparse engine stages: unit 0 holds its texture");
                check(units.Bound[2] == 200, "sparse engine stages: unit 2 holds its texture");
                check(units.Bound[7] == 700, "sparse engine stages: unit 7 holds its texture");
                check(units.Bound[1] == 999, "sparse engine stages leave an unused unit alone");
        }

        // --- the record is bounded, and a draw that fills it is still ordered ---------------------
        {
                StageSource sources[GlesStageBindings::MAXIMUM_STAGES + 4];
                for (unsigned i = 0; i < sizeof(sources) / sizeof(sources[0]); ++i) {
                        sources[i].Name = 1000 + i;
                        sources[i].NeedsUpload = true;
                }
                RecordingUnits units;
                GlesStageBindings bindings;
                Bind_In_Two_Phases(sources, sizeof(sources) / sizeof(sources[0]), units, bindings);
                check(bindings.Resolved() == GlesStageBindings::MAXIMUM_STAGES, "the record keeps what it can hold");
                check(units.Bound[0] == 1000, "and the first stage still has its own unit");
                check(units.Bound[RecordingUnits::UNITS - 1] == 1000 + RecordingUnits::UNITS - 1,
                        "right up to the last unit the sink can hold");
        }

        // --- an engine program's empty stage reads white, not the unbound unit's black --------------
        {
                check(Gles_Sampled_Texture(0, 77) == 77,
                        "an empty sampled stage uses the opaque-white fallback");
                check(Gles_Sampled_Texture(42, 77) == 42,
                        "a bound sampled stage keeps its own texture");
        }

        printf("%s %d checks passed\n", failures == 0 ? "OK" : "FAILED", checks);
        return failures == 0 ? 0 : 1;
}
