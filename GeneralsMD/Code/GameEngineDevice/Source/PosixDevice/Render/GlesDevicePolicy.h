// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The two policies the GLES device applies before it trusts a capability query or a constant-block
** declaration.  They live here, with no GL call and no SDL dependency, so the host tests exercise the
** same rules the device uses.
*/

#pragma once

#ifndef GLESDEVICEPOLICY_H
#define GLESDEVICEPOLICY_H

#include "GlesCapabilities.h"

#include <string>

/// The fixed-function generator's own stage limit.  The caps may not exceed it.
enum { GLES_POLICY_TEXTURE_STAGES = 4 };

struct GlesCapabilityPolicyResult
{
        unsigned MaxTextureExtent;
        unsigned MaxRenderbufferExtent;
        unsigned MaxAnisotropy;
        unsigned MaxTextureStages;
        unsigned MaxSimultaneousTextures;
        bool AnisotropicFiltering;

        GlesCapabilityPolicyResult() :
                MaxTextureExtent(0),
                MaxRenderbufferExtent(0),
                MaxAnisotropy(1),
                MaxTextureStages(0),
                MaxSimultaneousTextures(0),
                AnisotropicFiltering(false)
        {
        }
};

/// A capability block is usable only when the query succeeded and every limit the device relies on
/// is known.  A failed query must not leave the base caps (8192, anisotropy 16) visible.
inline bool Gles_Device_Capabilities_Usable(const GlesCapabilities &caps, bool valid,
        GlesCapabilityPolicyResult &out)
{
        out = GlesCapabilityPolicyResult();
        if (!valid || caps.MaxTextureSize <= 0 || caps.MaxRenderbufferSize <= 0
                || caps.MaxTextureImageUnits <= 0) {
                return false;
        }
        out.MaxTextureExtent = (unsigned)caps.MaxTextureSize;
        out.MaxRenderbufferExtent = (unsigned)caps.MaxRenderbufferSize;
        out.AnisotropicFiltering = caps.Anisotropy && caps.MaxAnisotropy > 1;
        out.MaxAnisotropy = out.AnisotropicFiltering ? (unsigned)caps.MaxAnisotropy : 1u;
        out.MaxTextureStages = (unsigned)caps.MaxTextureImageUnits < (unsigned)GLES_POLICY_TEXTURE_STAGES
                ? (unsigned)caps.MaxTextureImageUnits : (unsigned)GLES_POLICY_TEXTURE_STAGES;
        out.MaxSimultaneousTextures = out.MaxTextureStages;
        return true;
}

/// The one named diagnostic for an unusable device capability block.
inline std::string Gles_Device_Capability_Refusal(const char *detail)
{
        std::string refusal =
                "GLES device initialization refused: capability query failed or returned unusable limits";
        if (detail != NULL && detail[0] != '\0') {
                refusal += ": ";
                refusal += detail;
        }
        return refusal;
}

#endif // GLESDEVICEPOLICY_H
