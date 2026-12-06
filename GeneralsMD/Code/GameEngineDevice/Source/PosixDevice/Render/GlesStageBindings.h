// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The draw's texture units, bound in two phases.
**
** Resolving a stage's texture is not free of side effects: a texture that has never been seen is
** created and uploaded, and an upload has to bind the GL texture to some unit to write into it, which
** the resource cache does on unit 0.  A stage resolved after stage 0 therefore binds unit 0 to its
** own texture on the way past, and stage 0's binding - made a moment earlier - is gone by the time the
** draw is issued.  The unit that loses is always unit 0, because that is the unit uploads use.
**
** So a draw resolves every stage first, keeping only the answers, and binds the units afterwards:
**
**   phase A  for every active stage: resolve the texture (creating and uploading it if needed) and
**            its sampler parameters, and record them here;
**   phase B  bind every recorded stage to its final unit, then give each texture its parameters.
**
** `GlesStageBindings` is that record, and `GlesTextureUnits` is the only thing it touches, so the
** order can be asserted on the host with a recording sink instead of on a phone with a suspicion.
*/

#pragma once

#ifndef GLESSTAGEBINDINGS_H
#define GLESSTAGEBINDINGS_H

#include "GlesApi.h"

/// D3D9 samples a stage with no texture bound as opaque white; GLES samples an unbound unit as
/// black.  An engine pixel program samples every stage its text names, whether the draw bound a
/// texture there or not, so the device substitutes this white for the empty stage.
inline GLuint Gles_Sampled_Texture(GLuint bound, GLuint white)
{
        return bound != 0 ? bound : white;
}

/// The sampler parameters a stage applies to its texture object (object state, not unit state).
struct GlesStageSampler
{
        GLint MinFilter;
        GLint MagFilter;
        GLint WrapS;
        GLint WrapT;
        GLint MaxAnisotropy = 1;
        GLfloat LodBias = 0.0f;
        GLfloat MinLod = 0.0f;
        bool Border = false;
        GLfloat BorderColour[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
};

/// Where phase B sends its calls: the device over GlesState, a test over a recording array.
class GlesTextureUnits
{
public:
        virtual ~GlesTextureUnits() {}
        virtual void Bind(GLint unit, GLuint name) = 0;
        virtual void Parameters(GLint unit, GLuint name, const GlesStageSampler &sampler) = 0;
};

class GlesStageBindings
{
public:
        enum { MAXIMUM_STAGES = 16 };

        GlesStageBindings() : Count(0) {}

        /// Starts a draw: nothing is resolved yet.
        void Clear() { Count = 0; }

        /// Phase A's answer for one stage.  A stage whose texture could not be resolved is not added,
        /// so phase B never binds a name the draw cannot sample.
        void Set(GLint unit, GLuint name, const GlesStageSampler &sampler)
        {
                if (Count >= MAXIMUM_STAGES) {
                        return;
                }
                Stage &stage = Stages[Count++];
                stage.Unit = unit;
                stage.Name = name;
                stage.Sampler = sampler;
        }

        unsigned Resolved() const { return Count; }
        GLint Unit_Of(unsigned index) const { return Stages[index].Unit; }
        GLuint Name_Of(unsigned index) const { return Stages[index].Name; }
        const GlesStageSampler &Sampler_Of(unsigned index) const { return Stages[index].Sampler; }

        /// Phase B: every unit bound first, then every texture given its parameters.  The two passes
        /// are the point - a parameter call may bind to apply it, and it must not take a unit's final
        /// texture away after that unit was bound.
        void Apply(GlesTextureUnits &units) const
        {
                for (unsigned index = 0; index < Count; ++index) {
                        units.Bind(Stages[index].Unit, Stages[index].Name);
                }
                for (unsigned index = 0; index < Count; ++index) {
                        units.Parameters(Stages[index].Unit, Stages[index].Name, Stages[index].Sampler);
                }
        }

private:
        struct Stage
        {
                GLint Unit;
                GLuint Name;
                GlesStageSampler Sampler;
        };
        Stage Stages[MAXIMUM_STAGES];
        unsigned Count;
};

#endif // GLESSTAGEBINDINGS_H
