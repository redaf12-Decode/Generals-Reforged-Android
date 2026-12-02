/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2026 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Added 2026 for the Android port; see NOTICE.md and the git history.

#pragma once

// ResolutionRequest.h
//
// The render size the launcher asks for, as the engine reads it off the command line.
//
// The launcher owns the render size: "Automatic" is the panel's own pixels and an explicit preset is
// exactly that size, and either way the choice has to beat Options.ini's Resolution.  It did not:
// Automatic passed nothing, so the engine took whatever Resolution a previous run had written there,
// and on a phone that had never written one, GameData's 800x600.
//
// Both are one pair of the engine's own switches, "-xres <w> -yres <h>", with "auto" standing in for
// a number: the display's size, read from the platform's display table (Monitors.h) once the whole
// command line has been parsed.  The rule lives here rather than in the parser so a test can check it
// with no display, no SDL and no device.

#include "Common/Monitors.h"
#include "Platform/MSVCCompat.h"        // strcasecmp, which its other includers happened to bring in first

#include <limits.h>
#include <stdlib.h>

/** One -xres or -yres value. */
enum ResolutionAxisKind
{
        RESOLUTION_AXIS_NONE,   ///< absent, or not a value this switch takes
        RESOLUTION_AXIS_AUTO,   ///< "auto": the display's own pixels
        RESOLUTION_AXIS_SIZE,   ///< a positive number of pixels
};

struct ResolutionAxis
{
        ResolutionAxisKind kind;
        int size;
};

/** What one value asks for.  "auto" is case-insensitive; a size is a whole positive number with
        * nothing after it, so "1280x720" and "0" are NONE rather than a guess. */
inline ResolutionAxis readResolutionAxis( const char *value )
{
        ResolutionAxis axis = { RESOLUTION_AXIS_NONE, 0 };
        if (value == NULL || value[0] == 0)
                return axis;
        if (strcasecmp( value, "auto" ) == 0)
        {
                axis.kind = RESOLUTION_AXIS_AUTO;
                return axis;
        }
        char *after = NULL;
        const long pixels = strtol( value, &after, 10 );
        if (after != NULL && *after == 0 && pixels > 0 && pixels <= INT_MAX)
        {
                axis.kind = RESOLUTION_AXIS_SIZE;
                axis.size = (int)pixels;
        }
        return axis;
}

/** What the pair asks for. */
enum ResolutionRequestKind
{
        RESOLUTION_REQUEST_NONE,        ///< neither switch: Options.ini decides, as on the desktop
        RESOLUTION_REQUEST_AUTO,        ///< "auto" on either axis: the display's own size, both axes
        RESOLUTION_REQUEST_MANUAL,      ///< a size on both axes: exactly this frame
        RESOLUTION_REQUEST_INCOMPLETE,  ///< a size on one axis only: not a frame
};

struct ResolutionRequest
{
        ResolutionRequestKind kind;
        int width;
        int height;
};

/** Both axes from the pair, so a frame always has one shape: "auto" on either axis is a request for
        * the display's size on both.  An explicit size is carried through untouched - it is the
        * launcher's choice, not a suggestion, and the engine has no business rounding it to a preset. */
inline ResolutionRequest combineResolutionAxes( ResolutionAxis width, ResolutionAxis height )
{
        ResolutionRequest request = { RESOLUTION_REQUEST_NONE, 0, 0 };
        if (width.kind == RESOLUTION_AXIS_AUTO || height.kind == RESOLUTION_AXIS_AUTO)
        {
                request.kind = RESOLUTION_REQUEST_AUTO;
                return request;
        }
        if (width.kind == RESOLUTION_AXIS_SIZE && height.kind == RESOLUTION_AXIS_SIZE)
        {
                request.kind = RESOLUTION_REQUEST_MANUAL;
                request.width = width.size;
                request.height = height.size;
                return request;
        }
        if (width.kind == RESOLUTION_AXIS_SIZE || height.kind == RESOLUTION_AXIS_SIZE)
        {
                request.kind = RESOLUTION_REQUEST_INCOMPLETE;
                request.width = width.size;
                request.height = height.size;
        }
        return request;
}
