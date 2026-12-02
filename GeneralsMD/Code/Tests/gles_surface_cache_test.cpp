// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Host tests for the GLES surface-dimension cache.
**
** The cache is the rule that decides when the device may use the dimensions it already has.  It is
** pure logic - no SDL, no EGL, no Android surface - so the rule that matters can be driven here:
** a draw is not a frame, and a frame's thousands of draws must share one read of the surface.
**
** These tests model the device's call pattern (frame-start Ensure, per-draw reuse, present, a
** resize event) but not the device itself; they prove the decision, not that SDL reports the size
** a phone's panel has.
*/

#include "GlesSurfaceCache.h"

#include <stdio.h>

namespace {

unsigned g_checks = 0;
unsigned g_failures = 0;

void expect(bool condition, const char *what)
{
        ++g_checks;
        if (!condition) {
                ++g_failures;
                printf("FAIL %s\n", what);
        }
}

/// What the device stores: the dimensions are only written when the cache is refreshed, so a stale
/// read would be visible as an old value rather than as a wrong counter.
struct Dimensions
{
        unsigned Width;
        unsigned Height;
        unsigned Rotation;
        /// Counts adopted configurations, not reads: the first read establishes generation 0 and a
        /// later read of an identical size and rotation does not claim a new one.
        unsigned Generation;
        unsigned Reads;
        bool Adopted;

        Dimensions() : Width(0), Height(0), Rotation(0), Generation(0), Reads(0), Adopted(false) {}

        /// The device's Ensure_Surface_Dimensions, minus SDL: read only when the cache says to.
        void Ensure(GlesSurfaceCache &cache, unsigned width, unsigned height, unsigned rotation)
        {
                if (!cache.Needs_Refresh()) {
                        return;
                }
                if (Adopted && (width != Width || height != Height || rotation != Rotation)) {
                        ++Generation;
                }
                Width = width;
                Height = height;
                Rotation = rotation;
                Adopted = true;
                ++Reads;
                cache.Refreshed();
        }
};

void test_fresh_cache_reads_once()
{
        GlesSurfaceCache cache;
        Dimensions dimensions;

        expect(cache.Needs_Refresh(), "a new cache has no dimensions to use");
        expect(cache.Refresh_Count() == 0, "nothing has been read yet");

        dimensions.Ensure(cache, 2390, 1077, 0);

        expect(!cache.Needs_Refresh(), "a read makes the cache current");
        expect(cache.Refresh_Count() == 1, "one read is counted once");
        expect(dimensions.Reads == 1 && dimensions.Width == 2390 && dimensions.Height == 1077,
                "the read stored the surface's size");
}

void test_many_draws_in_one_frame_read_once()
{
        // The Adreno capture's shape: ~270 draws per present, and each draw used to re-query SDL and
        // EGL.  The frame's first draw validates; the rest must not.
        GlesSurfaceCache cache;
        Dimensions dimensions;
        bool frameInProgress = false;

        for (int frame = 0; frame < 3; ++frame) {
                frameInProgress = false;
                for (int draw = 0; draw < 270; ++draw) {
                        if (!frameInProgress) {
                                dimensions.Ensure(cache, 2390, 1077, 0);
                                frameInProgress = true;
                        }
                }
                // Present closes the frame; it validates too, and finds nothing to do.
                frameInProgress = false;
                dimensions.Ensure(cache, 2390, 1077, 0);
        }

        expect(dimensions.Reads == 1, "three frames of 270 draws read the surface once");
        expect(cache.Refresh_Count() == 1, "the cache counted one refresh");
        expect(cache.Invalidation_Count() == 0, "nothing invalidated an unchanged surface");
}

void test_resize_event_reads_again_on_the_next_frame()
{
        GlesSurfaceCache cache;
        Dimensions dimensions;

        dimensions.Ensure(cache, 2390, 1077, 0);
        expect(dimensions.Generation == 0, "the first read is the baseline generation");

        // The platform saw a resize while the frame was being drawn.
        cache.Invalidate();
        expect(cache.Needs_Refresh(), "an invalidated cache must be read before it is used again");
        expect(dimensions.Width == 2390, "the old dimensions are still there until the next read");

        dimensions.Ensure(cache, 2640, 1200, 0);
        expect(dimensions.Reads == 2, "the next frame read the surface again");
        expect(dimensions.Width == 2640 && dimensions.Height == 1200, "the new size replaced the old one");
        expect(dimensions.Generation == 1, "a changed size is a new generation");
}

void test_orientation_change_reads_again_and_keeps_the_size()
{
        GlesSurfaceCache cache;
        Dimensions dimensions;

        dimensions.Ensure(cache, 1077, 2390, 90);
        cache.Invalidate();
        dimensions.Ensure(cache, 1077, 2390, 0);

        expect(dimensions.Reads == 2, "an orientation change is a reason to read again");
        expect(dimensions.Rotation == 0, "the new transform replaced the old one");
        expect(dimensions.Generation == 1, "a changed rotation is a new generation");
}

void test_event_storm_counts_one_transition()
{
        // A resize arrives as several SDL events (resized, pixel size, display).  The cache must not
        // read the surface once per event, and its counter must not say the surface changed four times.
        GlesSurfaceCache cache;
        cache.Refreshed();

        cache.Invalidate();
        cache.Invalidate();
        cache.Invalidate();
        cache.Invalidate();

        expect(cache.Invalidation_Count() == 1, "four events on a current cache are one invalidation");
        expect(cache.Refresh_Count() == 1, "invalidating does not read anything by itself");

        cache.Refreshed();
        expect(cache.Refresh_Count() == 2, "one read serves all four events");

        cache.Invalidate();
        expect(cache.Invalidation_Count() == 2, "a later transition counts again");
}

void test_no_read_without_an_invalidation()
{
        // The regression this change exists for: before it, every draw read SDL and EGL.
        GlesSurfaceCache cache;
        Dimensions dimensions;
        dimensions.Ensure(cache, 800, 600, 0);

        for (int draw = 0; draw < 35340; ++draw) {
                dimensions.Ensure(cache, 800, 600, 0);
        }

        expect(dimensions.Reads == 1, "35,340 draws with no surface event read the surface once");
        expect(cache.Refresh_Count() == 1, "the refresh count stays at one");
}

void test_surface_recreation_forces_a_read()
{
        // A re-created context or a device reset invalidates even though no SDL event arrived: the
        // drawable those dimensions described no longer exists.
        GlesSurfaceCache cache;
        Dimensions dimensions;
        dimensions.Ensure(cache, 2390, 1077, 0);

        cache.Invalidate();         // the device's Invalidate_Surface_Dimensions("a re-created context")
        dimensions.Ensure(cache, 2390, 1077, 0);

        expect(dimensions.Reads == 2, "a re-created surface is read, not assumed");
        expect(dimensions.Generation == 0, "the same size and rotation is the same generation");
}

void test_stale_dimensions_never_outlive_a_new_generation()
{
        GlesSurfaceCache cache;
        Dimensions dimensions;

        dimensions.Ensure(cache, 2390, 1077, 0);
        const unsigned firstGeneration = dimensions.Generation;

        cache.Invalidate();
        dimensions.Ensure(cache, 2640, 1200, 0);
        expect(dimensions.Generation == firstGeneration + 1, "the new surface is a new generation");
        expect(dimensions.Width == 2640 && dimensions.Height == 1200,
                "no old size survives the new generation");

        // A second invalidation with the same size (a surface recreation that reports the same
        // pixels) must still be read, but must not claim a new generation.
        cache.Invalidate();
        dimensions.Ensure(cache, 2640, 1200, 0);
        expect(dimensions.Reads == 3, "the recreation was read");
        expect(dimensions.Generation == firstGeneration + 1, "an identical size is not a new generation");
}

void test_periodic_reread_counts_a_refresh_not_an_invalidation()
{
        // The device re-reads every SURFACE_SAFETY_FRAMES presents in case SDL never reported a
        // change.  That is a read, not an invalidation: the invalidation count must keep meaning
        // "something said the surface changed", or a long session would look like a broken one.
        GlesSurfaceCache cache;
        Dimensions dimensions;
        dimensions.Ensure(cache, 2390, 1077, 0);

        cache.Mark_Stale();
        expect(cache.Needs_Refresh(), "a periodic re-read is due");
        expect(cache.Invalidation_Count() == 0, "a periodic re-read is not an invalidation");

        dimensions.Ensure(cache, 2390, 1077, 0);
        expect(dimensions.Reads == 2, "the periodic re-read happened");
        expect(cache.Refresh_Count() == 2, "the read is counted");
        expect(dimensions.Generation == 0, "an unchanged surface is not a new generation");
}

} // namespace

int main()
{
        test_fresh_cache_reads_once();
        test_many_draws_in_one_frame_read_once();
        test_resize_event_reads_again_on_the_next_frame();
        test_orientation_change_reads_again_and_keeps_the_size();
        test_event_storm_counts_one_transition();
        test_no_read_without_an_invalidation();
        test_surface_recreation_forces_a_read();
        test_stale_dimensions_never_outlive_a_new_generation();
        test_periodic_reread_counts_a_refresh_not_an_invalidation();

        if (g_failures != 0) {
                printf("%u of %u surface-cache checks failed\n", g_failures, g_checks);
                return 1;
        }
        printf("OK %u surface-cache checks\n", g_checks);
        return 0;
}
