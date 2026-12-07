// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The fixed-function pixel constant-block rule.  It lives here, with no GL call and no SDL
** dependency, so the host tests exercise the same rule the shader builder and the device use.
*/

#pragma once

#ifndef GLESPIXELBLOCKPOLICY_H
#define GLESPIXELBLOCKPOLICY_H

#include <stdio.h>
#include <string>

/// The bytes a fixed-function pixel program may upload.  Zero declares no block.  A declaration
/// larger than the SDL block is refused, never truncated to the smaller bank.
inline bool Gles_Fixed_Pixel_Block_Upload(unsigned declared, unsigned available, unsigned &bytes,
        std::string &refusal)
{
        bytes = 0;
        refusal.clear();
        if (declared == 0) {
                return true;
        }
        if (declared > available) {
                char detail[160];
                snprintf(detail, sizeof(detail),
                        "a fixed-function pixel constant block larger than the device bank (%u > %u bytes)",
                        declared, available);
                refusal = detail;
                return false;
        }
        bytes = declared;
        return true;
}

#endif // GLESPIXELBLOCKPOLICY_H
