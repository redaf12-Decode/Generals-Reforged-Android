// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** Whether the GLES device may use the surface dimensions it already has.
**
** A D3D9 draw arrives thousands of times between two presents, and each draw used to re-read the
** SDL window, the SDL pixel size and the EGL drawable.  None of those can change without the
** surface changing, so the device asks this first and re-reads only after something invalidated
** the answer: an SDL resize/orientation event, a context re-creation, or a device reset.
**
** Pure logic on purpose - no SDL, no EGL, no android.* - so Tests/gles_surface_cache_test.cpp can
** drive it on the host.  The device supplies the dimensions; this only decides when they are read.
*/

#pragma once

#ifndef GLESSURFACECACHE_H
#define GLESSURFACECACHE_H

class GlesSurfaceCache
{
public:
        GlesSurfaceCache() : Current(false), RefreshCount(0), InvalidationCount(0) {}

        /// The stored dimensions are stale.  Only the valid -> stale transition is counted, so an
        /// event storm (a resize that arrives as several SDL events) counts once, not once each.
        void Invalidate()
        {
                if (!Current) {
                        return;
                }
                Current = false;
                ++InvalidationCount;
        }

        /// The stored dimensions are to be re-read although nothing reported a change: the device's
        /// periodic safety check, which bounds how long a surface change SDL never reported can stay
        /// unnoticed.  It counts the read, not an invalidation, so the invalidation count still means
        /// "something said the surface changed".
        void Mark_Stale() { Current = false; }

        /// True until the dimensions have been read once and nothing has invalidated them since.
        bool Needs_Refresh() const { return !Current; }

        /// The dimensions were just read and may be used until the next invalidation.  Repeated
        /// calls while current do nothing: a refresh is a read, not a frame counter.
        void Refreshed()
        {
                if (Current) {
                        return;
                }
                Current = true;
                ++RefreshCount;
        }

        bool Current_Dimensions() const { return Current; }
        /// How many times the dimensions were actually read.
        unsigned Refresh_Count() const { return RefreshCount; }
        /// How many times a valid cache was invalidated.
        unsigned Invalidation_Count() const { return InvalidationCount; }

private:
        bool Current;
        unsigned RefreshCount;
        unsigned InvalidationCount;
};

#endif // GLESSURFACECACHE_H
