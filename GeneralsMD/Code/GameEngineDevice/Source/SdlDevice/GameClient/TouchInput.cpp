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

// TouchInput.cpp -- see TouchInput.h for why this exists.

#include "PreRTS.h"

#include "SdlDevice/GameClient/TouchInput.h"

#include "Common/AcademyStats.h"
#include "Common/GameCommon.h"
#include "Common/GameType.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/ThingTemplate.h"
#include "GameClient/CommandXlat.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/InGameUI.h"
#include "GameClient/SelectionInfo.h"
#include "GameClient/SelectionXlat.h"
#include "GameClient/View.h"
#include "GameLogic/Object.h"

namespace
{

	/**
		The object under a screen point, as the ORDER path sees it.

		Mirrors what CommandXlat does before every evaluateContextCommand() call: pick with the
		context's pick types, then discard a corpse. A dead unit left in the pick result blocks
		positional orders -- the aim would be read as "interact with the wreck" instead of "go there".
	*/
	Drawable *pickForOrder( const ICoord2D &pixel )
	{
		if (TheTacticalView == NULL || TheInGameUI == NULL)
			return NULL;

		const Bool forceAttack = TheInGameUI->isInForceAttackMode();
		const UnsignedInt pickType = getPickTypesForContext(forceAttack);
		Drawable *draw = TheTacticalView->pickDrawable(&pixel, forceAttack, (PickType)pickType);

		const Object *obj = draw ? draw->getObject() : NULL;
		if (obj == NULL || (obj->isEffectivelyDead() && !obj->isKindOf(KINDOF_ALWAYS_SELECTABLE)))
			return NULL;

		return draw;
	}

	/// The object under a screen point that the player could SELECT, or NULL.
	Drawable *pickForSelection( const ICoord2D &pixel )
	{
		if (TheTacticalView == NULL)
			return NULL;

		Drawable *draw = TheTacticalView->pickDrawable(&pixel, FALSE, PICK_TYPE_SELECTABLE);
		if (!CanSelectDrawable(draw, FALSE))
			return NULL;

		return draw;
	}

	/**
		Replace the whole selection with this one drawable, and tell the logic about it.

		The selection is game state, not a local highlight: it travels over the network and into
		replays. Skipping the message would make the unit look selected and take no orders.

		MSG_CREATE_SELECTED_GROUP is what an ordinary click sends and is what produces the voice
		response. MSG_CREATE_SELECTED_GROUP_NO_SOUND exists for exactly one caller -- the double-click
		path, which selects one unit and then widens the selection to every matching unit on screen;
		that second step sends the sound-carrying message itself, so the first has to stay quiet.
	*/
	void selectOnly( Drawable *draw, Bool playSound )
	{
		if (draw == NULL || TheInGameUI == NULL)
			return;

		TheInGameUI->deselectAllDrawables();
		TheInGameUI->selectDrawable(draw);

		Object *obj = draw->getObject();
		if (obj != NULL && TheMessageStream != NULL)
		{
			GameMessage *msg = TheMessageStream->appendMessage(
				playSound ? GameMessage::MSG_CREATE_SELECTED_GROUP
				          : GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND);
			msg->appendBooleanArgument(TRUE);
			msg->appendObjectIDArgument(obj->getID());
		}
	}

	/**
		Does the current selection have a MORE SPECIFIC interaction with this object than simply
		moving to where it stands?

		This is the one genuinely ambiguous tap on a touchscreen. Tapping something the player owns
		usually means "select that instead". But tapping your own transport while infantry is
		selected means "get in", and tapping your own damaged tank while a repair vehicle is selected
		means "repair it" -- and on a mouse those are separate buttons, which a finger does not have.

		Rather than guess, ask the engine: evaluateContextCommand in EVALUATE_ONLY mode returns the
		order that WOULD be issued without issuing it. A plain move (or nothing) means the tap carries
		no special meaning and is a selection; anything else means the two objects interact.
	*/
	Bool selectionInteractsWith( Drawable *draw, const Coord3D &pos )
	{
		if (draw == NULL || TheGameClient == NULL)
			return FALSE;

		const GameMessage::Type t =
			TheGameClient->evaluateContextCommand(draw, &pos, CommandTranslator::EVALUATE_ONLY);

		switch (t)
		{
			case GameMessage::MSG_INVALID:
			case GameMessage::MSG_DO_MOVETO:
			case GameMessage::MSG_DO_ATTACKMOVETO:
			// Waypoint mode turns every order into a waypoint, so a tap on your own unit would always
			// "interact". With Alt held, a click on your own unit still selects it.
			case GameMessage::MSG_ADD_WAYPOINT:
				return FALSE;
			default:
				return TRUE;
		}
	}

	/// Issue the context order for a point, exactly as the click path does.
	void issueContextOrder( Drawable *draw, const Coord3D &pos )
	{
		if (TheGameClient == NULL || TheInGameUI == NULL)
			return;

		// Force attack is answered in tap() before this is reached (forceAttackTap).
		TheGameClient->evaluateContextCommand(draw, &pos, CommandTranslator::DO_COMMAND);

		TheInGameUI->clearAttackMoveToMode();
	}

	/**
		The tap after the force-attack button was pressed.

		A mouse player force-attacks by clicking with Ctrl held: CommandXlat reads isForceFireOn()
		(the Ctrl flag, or the attack key's armed flag) and evaluates that click as a force fire,
		which is what lets the target be the player's own unit or bare ground. The mode is already
		on, so the ordinary context evaluation with the force-attack pick IS that path.

		The mode stays on after the order, the way Ctrl stays down for as long as it is held. The
		button or cancelOrDeselect() turns it off.

		Returns FALSE when the mode is not armed, or armed with nothing controllable selected -- then
		there is nothing to order, the mode is dropped, and the tap is an ordinary one.
	*/
	Bool forceAttackTap( const ICoord2D &pixel )
	{
		if (TheInGameUI == NULL || !TheInGameUI->isInForceAttackMode())
			return FALSE;

		if (!TheInGameUI->areSelectedObjectsControllable())
		{
			TheInGameUI->setForceAttackMode(FALSE);
			return FALSE;
		}

		Coord3D pos;
		if (TheTacticalView != NULL && TheGameClient != NULL &&
			TheTacticalView->screenToTerrain(&pixel, &pos))
		{
			TheGameClient->evaluateContextCommand(pickForOrder(pixel), &pos, CommandTranslator::DO_COMMAND);
		}
		// Off the terrain: keep the mode armed, the player simply missed the map.
		return TRUE;
	}

}  // anonymous namespace

namespace TouchInput
{

	Bool hasArmedCommand()
	{
		return (TheInGameUI != NULL && TheInGameUI->getGUICommand() != NULL);
	}

	Bool hasControllableSelection()
	{
		return (TheInGameUI != NULL && TheInGameUI->areSelectedObjectsControllable());
	}

	//---------------------------------------------------------------------------------------------
	Bool skipMovieIfPlaying()
	{
		// Skipping a movie was never handled by the translator chain: WindowXlat watches for a raw
		// MSG_RAW_MOUSE_LEFT_BUTTON_DOWN that nothing else consumed and calls stopMovie() on it. With
		// battlefield taps no longer synthesizing that button, the branch was unreachable, and the
		// intro could only be skipped with the system Back gesture.
		if (TheDisplay != NULL && TheDisplay->isMoviePlaying() &&
			TheGlobalData != NULL && TheGlobalData->m_allowExitOutOfMovies)
		{
			TheDisplay->stopMovie();
			return TRUE;
		}
		return FALSE;
	}

	//---------------------------------------------------------------------------------------------
	void beginAiming( Int x, Int y )
	{
		// The radius decal is created by setRadiusCursor(), which on the mouse path is called from
		// createCommandHint() every time a position message produces a fresh hint. Native aiming
		// sends no position messages, so nothing would ever create it. Create it here, at the moment
		// a finger actually starts aiming -- not when the button is pressed (there is nowhere to draw
		// it yet) and not on every motion (it only needs creating once).
		if (TheInGameUI == NULL)
			return;

		const CommandButton *command = TheInGameUI->getGUICommand();
		if (command == NULL)
			return;

		TheInGameUI->setRadiusCursor(command->getRadiusCursorType(),
			command->getSpecialPowerTemplate(),
			command->getWeaponSlot());
		TheInGameUI->setTouchAimPoint(x, y, armedTargetValid(x, y));
	}

	//---------------------------------------------------------------------------------------------
	void tap( Int x, Int y )
	{
		if (skipMovieIfPlaying())
			return;

		if (TheInGameUI == NULL || TheTacticalView == NULL)
			return;

		ICoord2D pixel;
		pixel.x = x;
		pixel.y = y;

		// 1. An armed command owns the tap outright -- but it is not dispatched here. A battlefield
		//    touch with a command armed is the TARGETING gesture, which commits it as a real click on
		//    release, because GUICommandTranslator (guard, evacuate, ...) acts on nothing else. This
		//    branch exists so a tap arriving by some other route cannot fall through and be read as a
		//    move order.
		if (hasArmedCommand())
			return;

		// 1b. The force-attack button owns the next tap the same way: whatever is under the finger,
		//     your own units included, is the target -- never a selection.
		if (forceAttackTap(pixel))
			return;

		Coord3D pos;
		const Bool onTerrain = TheTacticalView->screenToTerrain(&pixel, &pos);

		// 2. Something of the player's own under the finger.
		Drawable *selectable = pickForSelection(pixel);
		if (selectable != NULL)
		{
			const Object *obj = selectable->getObject();
			const Bool isOwn = (obj != NULL && obj->isLocallyControlled());

			if (isOwn)
			{
				const Bool interacts = onTerrain && hasControllableSelection() &&
					!selectable->isSelected() &&
					selectionInteractsWith(selectable, pos);
				if (!interacts)
				{
					selectOnly(selectable, TRUE);
					return;
				}
				// else: fall through and let it be an order onto that object
			}
		}

		if (!onTerrain)
			return;

		// 3. An order, if there is anything to order.
		if (hasControllableSelection())
		{
			issueContextOrder(pickForOrder(pixel), pos);
			return;
		}

		// 4. Nothing selectable, nothing to order: a tap on empty ground clears the selection, the
		//    same as a click on empty ground does.
		if (selectable != NULL)
			selectOnly(selectable, TRUE);
		else
			TheInGameUI->deselectAllDrawables();
	}

	//---------------------------------------------------------------------------------------------
	void doubleTap( Int x, Int y )
	{
		if (skipMovieIfPlaying())
			return;

		if (TheInGameUI == NULL || TheTacticalView == NULL)
			return;

		if (hasArmedCommand())
			return;

		// With a touch modifier mode on the second tap is just another tap: a force attack, or one
		// more waypoint -- not a select-all-of-type or a guard order the mode was never asked for.
		if (TheInGameUI->isInForceAttackMode() || TheInGameUI->isInWaypointMode())
		{
			tap(x, y);
			return;
		}

		ICoord2D pixel;
		pixel.x = x;
		pixel.y = y;

		Drawable *picked = pickForSelection(pixel);
		Object *obj = picked ? picked->getObject() : NULL;

		// Only the player's own, mass-selectable units answer to this. Anything else falls back to an
		// ordinary tap so a double tap is never worse than a single one.
		if (picked == NULL || obj == NULL || !obj->isLocallyControlled() || !picked->isMassSelectable())
		{
			// ...except a double tap on bare ground, which has its own meaning the player can switch
			// on: Options -> CONTROL OPTIONS -> "Double Click Guard" makes it an attack-move. That
			// flag is only ever read while handling MSG_MOUSE_LEFT_DOUBLE_CLICK, and a natively
			// resolved double tap never puts that message in the stream, so do here exactly what that
			// case does -- same message, same guard mode, same stat and hint.
			//
			// Only for a tap that picked nothing at all: double-tapping an enemy or a neutral object
			// stays an ordinary tap (an attack, a capture).
			if (picked == NULL &&
				TheGlobalData != NULL && TheGlobalData->m_doubleClickAttackMove &&
				hasControllableSelection() && TheMessageStream != NULL)
			{
				Coord3D pos;
				if (TheTacticalView->screenToTerrain(&pixel, &pos))
				{
					GameMessage *newMsg =
						TheMessageStream->appendMessage(GameMessage::MSG_DO_GUARD_POSITION);
					newMsg->appendLocationArgument(pos);
					newMsg->appendIntegerArgument(GUARDMODE_NORMAL);

					if (ThePlayerList != NULL && ThePlayerList->getLocalPlayer() != NULL)
						ThePlayerList->getLocalPlayer()->getAcademyStats()
							->recordDoubleClickAttackMoveOrderGiven();

					// The touch entry point, not the mouse one: that reads TheMouse's position,
					// which on a touch device is not where the player pointed, and it leaves the
					// decal to createCommandHint(), which runs off mouseover hints a finger never
					// generates. Pass the point that was actually ordered.
					TheInGameUI->triggerTouchAttackMoveGuardHint(&pos);
					return;
				}
			}

			tap(x, y);
			return;
		}

		selectOnly(picked, FALSE);
		TheInGameUI->selectMatchingAcrossScreen();
	}

	//---------------------------------------------------------------------------------------------
	Bool armedTargetValid( Int x, Int y )
	{
		if (!hasArmedCommand() || TheGameClient == NULL || TheTacticalView == NULL)
			return FALSE;

		ICoord2D pixel;
		pixel.x = x;
		pixel.y = y;

		Coord3D pos;
		if (!TheTacticalView->screenToTerrain(&pixel, &pos))
			return FALSE;

		// EVALUATE_ONLY: the same question the engine asks itself to pick between the valid and
		// invalid cursor art, asked directly instead of read back off a bitmap.
		const GameMessage::Type t =
			TheGameClient->evaluateContextCommand(pickForOrder(pixel), &pos, CommandTranslator::EVALUATE_ONLY);

		return (t != GameMessage::MSG_INVALID);
	}

	//---------------------------------------------------------------------------------------------
	void reportUiHold( Int x, Int y, Bool held )
	{
		if (TheControlBar != NULL)
			TheControlBar->setTouchHoldPoint(x, y, held);
	}

	//---------------------------------------------------------------------------------------------
	Bool isDescriptionShown()
	{
		return TheControlBar != NULL && TheControlBar->isBuildTooltipLayoutVisible();
	}

	//---------------------------------------------------------------------------------------------
	Bool withdrawReadButtonPress()
	{
		if (TheWindowManager == NULL)
			return FALSE;

		// The grab window is the button the press went to (the window manager grabs it on the down
		// and routes the matching up to it). Check-like buttons act on the down already, so there is
		// nothing left to take back for them.
		GameWindow *pressed = TheWindowManager->winGetGrabWindow();
		if (pressed == NULL || !BitTest(pressed->winGetStyle(), GWS_PUSH_BUTTON) ||
			BitTest(pressed->winGetStatus(), WIN_STATUS_CHECK_LIKE))
			return FALSE;

		TheWindowManager->winSendInputMsg(pressed, GWM_MOUSE_LEAVING, 0, 0);
		return TRUE;
	}

	//---------------------------------------------------------------------------------------------
	void cancelOrDeselect()
	{
		if (TheInGameUI == NULL)
			return;

		// Same precedence a right-click has, minus the right-click: back out of the most recent
		// commitment first, and only clear the selection if there is nothing to back out of.
		if (TheInGameUI->getGUICommand() != NULL)
		{
			TheInGameUI->setGUICommand(NULL);
			return;
		}

		// The touch modifier modes end here, together with the selection, in one gesture: a mode is a
		// way of giving orders to the selection, so it has no use once the selection is gone. To
		// leave the mode and keep the units, press the lit button.
		TheInGameUI->setForceAttackMode(FALSE);
		TheInGameUI->setWaypointMode(FALSE);

		if (TheInGameUI->getPendingPlaceSourceObjectID() != INVALID_ID)
		{
			TheInGameUI->placeBuildAvailable(NULL, NULL);
			TheInGameUI->setPreventLeftClickDeselectionInAlternateMouseModeForOneClick(FALSE);
			return;
		}

		TheInGameUI->deselectAllDrawables();
	}

	//---------------------------------------------------------------------------------------------
	Bool lookAtRadarPoint( Int x, Int y )
	{
		if (TheRadar == NULL || TheWindowManager == NULL || TheTacticalView == NULL)
			return FALSE;

		// getWindowUnderCursor() reports the deepest window a press here would be routed to, which
		// for the radar is whatever child happens to sit at that pixel -- so walk up to the radar
		// window itself. Radar::isRadarWindow() is the engine's own test.
		Bool onRadar = FALSE;
		for (GameWindow *win = TheWindowManager->getWindowUnderCursor(x, y);
			win != NULL;
			win = win->winGetParent())
		{
			if (TheRadar->isRadarWindow(win))
			{
				onRadar = TRUE;
				break;
			}
		}

		if (!onRadar)
			return FALSE;

		// Radar::screenPixelToWorld does the whole conversion the radar callback does by hand --
		// window-relative pixel, radar cell, world point -- and fails cleanly for a pixel that is
		// inside the window but outside the map's part of it.
		ICoord2D pixel;
		pixel.x = x;
		pixel.y = y;

		Coord3D world;
		if (!TheRadar->screenPixelToWorld(&pixel, &world))
			return FALSE;

		// Straight to the view, exactly as the radar's right-click does. Not a synthesized right
		// click: a raw right button in the message stream is what left the camera latched into a
		// scroll, and nothing about moving the camera needs the message stream.
		TheTacticalView->lookAt(&world);
		TheTacticalView->forceRedraw();
		return TRUE;
	}

}  // namespace TouchInput
