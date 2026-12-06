// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GPL section 7 apply: see LICENSE.md.

// The fixed-function constant memo, on the host.  See GlesConstantCache.h.
//
// A terrain pass submits many state-identical tiles.  The memo must rebuild on the first draw,
// reuse for the rest, forget both halves when a constant-feeding setter runs, and still build the
// half a later program declares when the first program declared only the other one.

#include "GlesConstantCache.h"

#include <stdio.h>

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

int main()
{
        // A fresh memo has neither half and its serial is not a live state serial.
        {
                GlesConstantMemo memo;
                check(memo.Needs_Vertex(0), "a fresh memo builds the vertex half");
                check(memo.Needs_Pixel(0), "a fresh memo builds the pixel half");
                check(!memo.Has_Vertex() && !memo.Has_Pixel(), "a fresh memo has built nothing");
        }

        // One build serves every later draw at the same serial.
        {
                GlesConstantMemo memo;
                memo.Built(true, true, 7);
                check(!memo.Needs_Vertex(7), "the vertex half is reused at the same serial");
                check(!memo.Needs_Pixel(7), "the pixel half is reused at the same serial");
                check(memo.Has_Vertex() && memo.Has_Pixel(), "both halves are recorded");
                check(memo.Built_Serial() == 7, "the serial is the one that was built");
        }

        // Any constant-feeding setter changes the serial; both halves are stale even if only one
        // of them is later requested.
        {
                GlesConstantMemo memo;
                memo.Built(true, true, 7);
                check(memo.Needs_Vertex(8), "a new serial rebuilds the vertex half");
                check(memo.Needs_Pixel(8), "a new serial rebuilds the pixel half");
                memo.Built(false, true, 8);
                check(!memo.Needs_Pixel(8), "the built pixel half is reused");
                check(memo.Needs_Vertex(8), "the half the build did not produce is still missing");
                memo.Built(true, false, 8);
                check(!memo.Needs_Vertex(8), "the later vertex build is reused");
                check(!memo.Needs_Pixel(8), "the earlier pixel build is still reused");
        }

        // A terrain-like run: 892 draws with no constant-feeding setter between them.  The
        // builder runs once and the remaining 891 draws reuse the block.
        {
                GlesConstantMemo memo;
                unsigned builds = 0;
                unsigned skips = 0;
                for (unsigned draw = 0; draw < 892; ++draw) {
                        const bool need = memo.Needs_Vertex(11) || memo.Needs_Pixel(11);
                        if (need) {
                                ++builds;
                                memo.Built(true, true, 11);
                        } else {
                                ++skips;
                        }
                }
                check(builds == 1, "a state-identical 892-draw run builds the block once");
                check(skips == 891, "the other 891 draws reuse the block");
        }

        // A reset or context loss must not trust either half.
        {
                GlesConstantMemo memo;
                memo.Built(true, true, 3);
                memo.Invalidate();
                check(memo.Needs_Vertex(3), "invalidation forgets the vertex half");
                check(memo.Needs_Pixel(3), "invalidation forgets the pixel half");
                check(!memo.Has_Vertex() && !memo.Has_Pixel(), "invalidation clears both flags");
        }

        printf("%s %d checks passed\n", failures == 0 ? "OK" : "FAILED", checks);
        return failures == 0 ? 0 : 1;
}
