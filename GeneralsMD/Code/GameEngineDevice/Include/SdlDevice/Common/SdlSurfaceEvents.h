// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

/*
** The one edge between the platform's SDL event watcher and a GPU backend that caches the
** surface's dimensions.
**
** The platform layer (SdlGameEngine) owns the events; the backend owns the dimensions.  Neither
** may include the other: SdlGameEngine.cpp is compiled for every renderer, and the GLES device
** must not be a dependency of the Vulkan build.  A counter is enough, because all the backend
** needs to know is that something it cached is now stale.
**
** It is atomic because Android can deliver these events from the activity's thread while the game
** thread is drawing.  A backend that does not cache dimensions never reads it, and a backend that
** is not built does not exist, so nothing here depends on the renderer choice.
*/

#pragma once

#ifndef SDLSURFACEEVENTS_H
#define SDLSURFACEEVENTS_H

#include <atomic>

/// Bumped by the platform for each SDL event that can change the surface's size or orientation:
/// a window resize, a pixel-size change, a display change, or a display scale change.  A backend
/// that caches surface dimensions exchanges it to zero at its next refresh.
extern std::atomic<unsigned> SdlSurfaceEvents;

#endif // SDLSURFACEEVENTS_H
