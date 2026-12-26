/*
**      Copyright 2026 İlyas Akın
**      Additional terms under GNU GPL section 7 apply: see LICENSE.md.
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

// SdlTouchGesture.h: the finger gesture state machine -- which gesture a touch is, and what each
// phase sends or applies.  The decisions themselves (what a tap orders, what is selectable) live in
// TouchInput; this file only classifies and routes.

#pragma once

#ifndef __SDLTOUCHGESTURE_H
#define __SDLTOUCHGESTURE_H

#include "Lib/BaseType.h"

union SDL_Event;

namespace SdlTouch
{

	/// One finger event. TRUE when this layer consumed it (the mouse path must not see it too).
	Bool handleEvent( const SDL_Event &event );

	/// Drops every finger it is tracking.  The activity pausing, resuming or being torn down does not
	/// guarantee a cancel for each finger, and a remembered id must not outlive its finger.
	void reset( void );

	/// Once per frame, after the event queue has been drained: applies whatever camera motion the
	/// drained events left behind. Doing it here, and only here, guarantees at most one
	/// screenToTerrain projection per frame, always against a camera transform consistent for both
	/// ends of the step.
	void update( void );

	/// TRUE while a finger is on the glass (for the pointer-scroll guard and the debug overlay).
	Bool isFingerDown( void );

	/// Names the current phase, for the [gxtouch] log and the diagnostics overlay.
	const char *phaseName( void );

}  // namespace SdlTouch

#endif  // __SDLTOUCHGESTURE_H
