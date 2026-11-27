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

// TouchInput.h: a battlefield touch expressed as what the player meant, resolved by the engine's own
// rules, with no synthesized pointer anywhere.
//
// A finger is not a mouse. It has no position when nothing is pressed, it cannot hover, it cannot be
// parked near a screen edge, and its release is not guaranteed to arrive. Every control bug this port
// had came out of that gap: a cursor left sitting on a button so the placement ghost drew there, a
// camera scroll latched by a button-up that a higher-priority translator destroyed, an ability radius
// frozen because a pan publishes no positions.
//
// The engine's decision-making does not need a pointer. It is already reachable from a screen point
// and a world position, and one part of the engine uses it that way: a click on the radar minimap
// issues real orders through evaluateContextCommand() without a single MSG_RAW_MOUSE_*. This module
// is that same path, for the battlefield:
//
//   TheTacticalView->pickDrawable()          screen point -> object under the finger
//   TheTacticalView->screenToTerrain()       screen point -> world position
//   TheGameClient->evaluateContextCommand()  (object, world) -> the actual order
//   TheInGameUI->selectDrawable() et al      selection
//
// evaluateContextCommand's EVALUATE_ONLY mode answers "would this be a legal order" WITHOUT issuing
// it, which is the real source of truth for target feedback.
//
// Taps on the control bar and menus still go through the ordinary button messages: a tap on a button
// IS a click, and the window manager's handling of it was never the problem.
//
// Nothing here invents a message. The orders this module produces are the same MSG_DO_* the mouse
// path produces, issued by the same engine code, so a replay or a network game cannot tell the
// difference.

#pragma once

#ifndef __TOUCHINPUT_H
#define __TOUCHINPUT_H

#include "Lib/BaseType.h"

namespace TouchInput
{

	/// TRUE while a GUI command (ability, special power) is armed and waiting for a target.
	Bool hasArmedCommand();

	/// TRUE if the current selection can actually be given orders by the local player.
	Bool hasControllableSelection();

	/**
		A tap on the battlefield, in logical display coordinates.

		Resolution order, and why:
		 1. A command armed -> the tap is its target, resolved by the targeting gesture.
		 2. Something the local player owns under the finger -> select it, UNLESS the engine says the
		    current selection has a more specific interaction with it than "walk over there" (enter
		    it, repair it, ...), in which case that is obviously what was meant. EVALUATE_ONLY
		    answers that; this does not guess.
		 3. Anything else, with a controllable selection -> a context order there.
		 4. Otherwise -> clear the selection.
	*/
	void tap( Int x, Int y );

	/// Second tap in the same spot: select every unit of that type on screen.
	void doubleTap( Int x, Int y );

	/// TRUE while a movie is playing and a tap skipped it. Handled here because skipping a movie is
	/// not part of the translator chain on a touch device.
	Bool skipMovieIfPlaying();

	/// A finger has started aiming an armed command: create its radius decal and record the first
	/// aim point. Sending no position messages means nothing else will.
	void beginAiming( Int x, Int y );

	/// Would the armed command accept this point? Does NOT issue it. For target feedback.
	Bool armedTargetValid( Int x, Int y );

	/// Tell the control bar that a finger is held at this point, so it can keep the held button's
	/// description alive (ControlBar::update).
	void reportUiHold( Int x, Int y, Bool held );

	/// TRUE while the command description popup is on screen. A finger lifted from a command button
	/// then was reading it, not choosing it.
	Bool isDescriptionShown();

	/// Take a held button's press back the way a mouse does -- the pointer leaves the held button,
	/// which clears its pressed state, so the release that follows is "not meant for this button"
	/// and nothing is built, bought or armed. Returns TRUE when the press was taken back.
	Bool withdrawReadButtonPress();

	/// Back out of an armed command or a pending building placement. Deselects otherwise.
	void cancelOrDeselect();

	/**
		A held finger on the minimap moves the camera there, and nothing else.

		The mouse has two answers for a click on the radar and touch had only one. A left click orders
		the selected army to that point; a right click just looks at it. A tap can only be the left
		one, so with anything selected there was no way to look at the map at all -- worse, the
		attempt sent the army across it. A press-and-hold is the natural second answer.

		Returns TRUE when the point was on the radar and the camera was moved, so the caller knows to
		consume the touch instead of replaying it as a click.
	*/
	Bool lookAtRadarPoint( Int x, Int y );

}  // namespace TouchInput

#endif  // __TOUCHINPUT_H
