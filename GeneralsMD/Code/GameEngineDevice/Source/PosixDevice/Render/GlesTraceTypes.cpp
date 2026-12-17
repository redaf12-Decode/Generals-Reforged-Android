// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** GLES Trace Types - Implementation
**
** This file exists to provide a compilation unit for the types defined in GlesTraceTypes.h.
** Most types are header-only (structs with inline members), but this file ensures
** the symbols are available for linking if needed.
*/

#include "GlesTraceTypes.h"

// This file intentionally left mostly empty - all types are defined in the header.
// The cpp file exists to satisfy the build system's expectation of a .cpp for each module.

namespace GlesTraceTypes
{
    // Version string for debugging
    const char *Version() { return "1.0"; }
}