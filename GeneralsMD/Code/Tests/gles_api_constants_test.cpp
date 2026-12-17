// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The GLES constants GlesApi.h defines, checked against a snapshot generated from the Khronos
** OpenGL Registry (gl.xml).
**
** The snapshot is the oracle, not the header.  That distinction is the whole point: a texture-format
** test once asserted the same wrong bit order the implementation wrote, so hundreds of checks passed
** while the terrain atlas rendered as a rainbow.  A constant checked against itself cannot catch
** anything; a constant checked against the registry can.
**
** Regenerate the snapshot with generate_gles_gl_constants.py (it reads gl.xml from Khronos).
*/

#include "GlesApi.h"

#include <stdio.h>

namespace {

unsigned g_failures = 0;
unsigned g_checks = 0;

#define GLES_EXPECT(name, value)                                                       \
        do {                                                                           \
                ++g_checks;                                                            \
                if ((unsigned)(name) != (unsigned)(value)) {                           \
                        ++g_failures;                                                  \
                        printf("FAIL %s: header has 0x%x, Khronos registry has 0x%x\n", \
                                #name, (unsigned)(name), (unsigned)(value));           \
                }                                                                      \
        } while (0)

void check_constants()
{
#include "gles_gl_constants.inc"
}

} // namespace

int main()
{
        check_constants();
        if (g_failures != 0) {
                printf("FAIL %u of %u GLES constants disagree with the Khronos registry\n", g_failures,
                        g_checks);
                return 1;
        }
        printf("OK %u GLES constants match the Khronos registry\n", g_checks);
        return 0;
}
