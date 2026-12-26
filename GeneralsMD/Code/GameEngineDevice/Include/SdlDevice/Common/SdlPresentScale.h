// SPDX-License-Identifier: GPL-3.0-or-later
// Additional terms under GNU GPL section 7 apply: see LICENSE.md.

// How the picture fills the surface it is presented to.
//
// Options.ini's FullscreenScaling, which is the engine's own key for this (the options catalog owns
// it and the Windows renderer places its window by it): 1 keeps the picture's own shape with black
// bars beside it, 0 stretches it over the whole surface.  On a phone the launcher's Graphics page
// writes the value - the game's own control for it is hidden there - and the engine reads it once,
// before the first present, because it is a start-up setting like the render size.

#ifndef SDL_PRESENT_SCALE_H
#define SDL_PRESENT_SCALE_H

#include "Common/EarlyOptions.h"

namespace SdlPresentScale
{
        /// The value read from Options.ini, or -1 before it has been read.
        inline int &Cache()
        {
                static int value = -1;
                return value;
        }
}

/// Whether the picture keeps its own shape on the way out.  The default, for a player who has never
/// chosen, is to keep it: a frame of another shape fits with bars rather than reaching the edges
/// stretched.
inline bool Sdl_Present_Keep_Aspect()
{
        int &cached = SdlPresentScale::Cache();
        if (cached < 0) {
                cached = getEarlyOptionInt("FullscreenScaling", 1, 0, 1);
        }
        return cached != 0;
}

/// Sets the choice for this run instead of reading it.  The tests' way in, so neither of the two
/// pictures depends on the Options.ini of the machine running them.
inline void Sdl_Present_Set_Keep_Aspect(bool keep)
{
        SdlPresentScale::Cache() = keep ? 1 : 0;
}

#endif // SDL_PRESENT_SCALE_H
