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

// SdlTouchGesture.cpp: see SdlTouchGesture.h and TouchInput.h.
//
// WHERE THE PIECES ARE, AND WHY
//
//   TouchInput (GameClient/TouchInput.cpp)     what a tap or a double tap MEANS: pick, evaluate,
//                                             select or order, through the engine's own rules.
//   SdlTouchGesture (this file)                which gesture a touch IS, and the two things the
//                                             engine has no native entry point for:
//                                               - direct camera pan and zoom, applied per frame
//                                               - the window-manager press a UI touch still is
//   TouchControls (GameClient/TouchControls.cpp) the twin-thumb HUD: a press on one of its keys is
//                                             the HUD's, and never a battlefield tap or a pan
//   PlaceEventTranslator / SelectionXlat       building placement and box selection, untouched.
//                                             Both are fed the same MSG_RAW_MOUSE_* a mouse feeds
//                                             them, at the anchor the finger pressed, because both
//                                             are state machines that only those messages advance.
//
// A normal tap never becomes a selection box or a camera pan: one dead-zone distance decides
// tap-versus-drag, and there is no timer involved in that decision. Area selection is hold-then-drag,
// because a finger that presses and waits is asking for something other than a pan.

#include "PreRTS.h"

#include "SdlDevice/Common/SdlPresentFit.h"
#include "SdlDevice/Common/SdlPresentScale.h"
#include "SdlDevice/GameClient/SdlTouchGesture.h"

#include "Common/GameCommon.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/Radar.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/Display.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Keyboard.h"
#include "GameClient/LookAtXlat.h"
#include "GameClient/Shell.h"
#include "GameClient/TouchControls.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "SdlDevice/GameClient/SdlInput.h"
#include "SdlDevice/GameClient/SdlMouse.h"
#include "SdlDevice/GameClient/TouchInput.h"

#include <SDL3/SDL.h>

#if defined(ZH_PLATFORM_ANDROID)

namespace
{

struct TouchState
{
	enum Phase
	{
		IDLE,         // no fingers tracked
		PENDING,      // finger1 down, gesture identity not yet known, nothing sent
		PANNING,      // finger1 dragged past the dead zone -- direct camera pan, no mouse involved
		TWOFINGER,    // two fingers down -- direct camera pan (centroid) + zoom (spread), per frame
		MOMENTUM,     // finger lifted after a fast pan -- coasting with decaying velocity
		PLACING,      // finger1 dragged while a building placement is pending -- rotate the ghost
		SELECTING,    // finger1 held, THEN dragged -- area selection box
		TARGETING,    // finger1 landed while a GUI command is armed -- the finger IS the reticle
		LIST_SCROLL,  // finger1 dragged from a list box -- the list follows the finger
		UI_PRESS      // finger1 landed on a GameWindow -- a real, immediate press
	};

	Phase phase;
	SDL_FingerID finger1;
	SDL_FingerID finger2;
	float downX, downY;                 // finger1 down position, fixed until release
	float lastX, lastY;                 // finger1 latest position
	Uint64 downTicks;
	GameWindow *scrollSurface;          // the window a vertical drag scrolls, taken at touch-down
	Bool scrollRows;                    // it is a list box: the finger moves its rows; else the window scrolls itself
	float scrollLastY;                  // the last finger y a window's own scroll was told about
	Bool deferredPress;                 // UI_PRESS on a fire-on-down button: press sent at release

	float panLastPxX, panLastPxY;       // last processed finger1 position while PANNING
	float panVelX, panVelY;             // finger velocity at release, pixels per second
	float momentumX, momentumY;         // virtual finger position the coast advances
	Uint64 momentumLastNs;

	static const int PAN_SAMPLES = 16;
	float panSampleX[PAN_SAMPLES];
	float panSampleY[PAN_SAMPLES];
	Uint64 panSampleNs[PAN_SAMPLES];
	int panSampleCount;
	int panSampleNext;

	float f1px, f1py, f2px, f2py;       // both fingers' live positions while TWOFINGER
	float twoCentroidLastX, twoCentroidLastY;
	float twoDistLastPx;
	float twoDownX1, twoDownY1, twoDownX2, twoDownY2;   // frozen landing positions

	bool hasLastTap;
	Uint64 lastTapTicks;
	float lastTapX, lastTapY;
};

TouchState s_touch;

const Uint64 LONG_PRESS_MS = 600;
const Uint64 SELECT_HOLD_MS = 250;
const float TAP_DEAD_ZONE_PX = 16.0f;
const Uint64 DOUBLE_TAP_MS = 350;
const float DOUBLE_TAP_DIST_PX = 40.0f;
const float TWO_FINGER_TAP_MAX_PX = 24.0f;

const float MOMENTUM_MIN_START_PX_PER_SEC = 120.0f;
const float MOMENTUM_STOP_PX_PER_SEC = 30.0f;
const float MOMENTUM_FRICTION_PER_60TH = 0.92f;
const Uint64 PAN_VELOCITY_WINDOW_NS = 80000000;
const Uint64 PAN_REST_BEFORE_LIFT_NS = 100000000;

// One wheel tick's worth of zoom is View's own ZOOM_STEP_HEIGHT, spread over this many pixels of
// pinch, so a pinch feels exactly as fast as the wheel it replaces.
const float ZOOM_PX_PER_TICK = 40.0f;
const float ZOOM_STEP_HEIGHT = 60.0f;
const float ZOOM_HEIGHT_PER_PIXEL = ZOOM_STEP_HEIGHT / ZOOM_PX_PER_TICK;

float s_lastPublishedX = 0.0f;
float s_lastPublishedY = 0.0f;

//-------------------------------------------------------------------------------------------------
/** The [gxtouch] diagnostics, opt-in: a gx_touch_debug.txt marker in the game folder (the launcher's
		Diagnostics section writes it) or a GX_TOUCH_DEBUG env var. Resolved once, relative on purpose:
		the engine chdir()s into the selected game data folder long before any touch arrives. */
Bool touchDebugEnabled()
{
	static const Bool enabled = []() -> Bool
	{
		const char *env = getenv("GX_TOUCH_DEBUG");
		if (env != NULL && env[0] != '\0' && env[0] != '0')
			return TRUE;
		FILE *marker = fopen("gx_touch_debug.txt", "r");
		if (marker != NULL)
		{
			fclose(marker);
			return TRUE;
		}
		return FALSE;
	}();
	return enabled;
}

void resetPanSamples()
{
	s_touch.panSampleCount = 0;
	s_touch.panSampleNext = 0;
}

void recordPanSample( float x, float y, Uint64 ns )
{
	const int i = s_touch.panSampleNext;
	s_touch.panSampleX[i] = x;
	s_touch.panSampleY[i] = y;
	s_touch.panSampleNs[i] = ns;
	s_touch.panSampleNext = (i + 1) % TouchState::PAN_SAMPLES;
	if (s_touch.panSampleCount < TouchState::PAN_SAMPLES)
		++s_touch.panSampleCount;
}

/** The finger's velocity at liftNs, in pixels per second: the straight line from the oldest sample
		inside the window to the newest. Zero when the finger rested before lifting -- a deliberate stop
		stays a stop. */
void panReleaseVelocity( Uint64 liftNs, float &velX, float &velY )
{
	velX = velY = 0.0f;
	if (s_touch.panSampleCount < 2)
		return;

	const int n = TouchState::PAN_SAMPLES;
	const int newest = (s_touch.panSampleNext - 1 + n) % n;
	const Uint64 newestNs = s_touch.panSampleNs[newest];
	if (liftNs > newestNs && liftNs - newestNs > PAN_REST_BEFORE_LIFT_NS)
		return;

	int oldest = newest;
	for (int k = 1; k < s_touch.panSampleCount; ++k)
	{
		const int i = (newest - k + n) % n;
		if (newestNs - s_touch.panSampleNs[i] > PAN_VELOCITY_WINDOW_NS)
			break;
		oldest = i;
	}
	if (oldest == newest)
		return;

	const float dt = (float)(newestNs - s_touch.panSampleNs[oldest]) * 1.0e-9f;
	if (dt <= 0.0f)
		return;

	velX = (s_touch.panSampleX[newest] - s_touch.panSampleX[oldest]) / dt;
	velY = (s_touch.panSampleY[newest] - s_touch.panSampleY[oldest]) / dt;
}

//-------------------------------------------------------------------------------------------------
// The touch -> engine bridge for anything that is not direct camera control: each pushes exactly the
// GameMessage a real mouse would have produced for the same physical action, straight onto
// TheMessageStream. No SDL mouse structs, no persisted position.

ICoord2D touchPixel( float x, float y )
{
	ICoord2D p;
	p.x = (Int)x;
	p.y = (Int)y;
	return p;
}

void pushMousePosition( float x, float y )
{
	if (TheMessageStream == NULL)
		return;

	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_RAW_MOUSE_POSITION);
	msg->appendPixelArgument(touchPixel(x, y));
	msg->appendIntegerArgument(TheKeyboard ? TheKeyboard->getModifierFlags() : 0);
	s_lastPublishedX = x;
	s_lastPublishedY = y;
	if (touchDebugEnabled())
		fprintf(stderr, "[gxtouch] send POSITION %d,%d\n", (Int)x, (Int)y);
}

void pushMouseButton( GameMessage::Type type, float x, float y )
{
	if (TheMessageStream == NULL)
		return;

	GameMessage *msg = TheMessageStream->appendMessage(type);
	msg->appendPixelArgument(touchPixel(x, y));
	msg->appendIntegerArgument(TheKeyboard ? TheKeyboard->getModifierFlags() : 0);
	msg->appendIntegerArgument((Int)SDL_GetTicks());     // unread by every consumer, kept for schema parity
	if (touchDebugEnabled())
		fprintf(stderr, "[gxtouch] send BUTTON type=%d at %d,%d\n", (int)type, (Int)x, (Int)y);
}

/** Tell the window manager the pointer is gone.

		Reported on the reference port: the Guard button stayed visually pressed after the command was
		issued. GadgetPushButton clears a check-like button's WIN_STATE_SELECTED on GWM_MOUSE_LEAVING,
		not on the button-up -- on a mouse that arrives by itself the moment the pointer travels to the
		map. A finger travels nowhere: it lifts, and the region stays parked on that button.

		An off-screen position says exactly that: there is no pointer. getWindowUnderCursor() finds
		nothing there, so the enter/leave tail sends MOUSE_LEAVING to whatever held the region.

		Must come AFTER the button-up: the leave tail only runs while m_grabWindow is NULL. */
void pushPointerGone()
{
	pushMousePosition(-1.0f, -1.0f);
}

//-------------------------------------------------------------------------------------------------
Bool isRealUiHit( GameWindow *hit )
{
	return hit != NULL && BitTest(hit->winGetStyle(), GWS_PUSH_BUTTON);
}

/** Does a press at this point belong to a window at all? A null answer -- and only a null answer --
		means the press belongs to the world. getWindowUnderCursor() excludes WIN_STATUS_NO_INPUT
		windows, which is what keeps the decorative full-screen tracking windows from swallowing taps. */
Bool touchPointBelongsToUi( Real px, Real py )
{
	return TheWindowManager != NULL &&
		TheWindowManager->getWindowUnderCursor((Int)px, (Int)py) != NULL;
}

/** The window a finger's vertical drag at this point would scroll, or NULL: a list box (map lists,
		replays, a combo box's drop-down, the lobby's lists) whose rows the finger moves, or a screen
		taller than its body that asked for the drag with WIN_STATUS_TOUCH_SCROLL (the options pages)
		and scrolls itself through GWM_TOUCH_SCROLL. */
GameWindow *scrollSurfaceAt( Real px, Real py )
{
	if (TheWindowManager == NULL)
		return NULL;

	for (GameWindow *w = TheWindowManager->getWindowUnderCursor((Int)px, (Int)py); w != NULL; w = w->winGetParent())
	{
		if (BitTest(w->winGetStyle(), GWS_SCROLL_LISTBOX))
			return w;
		if (BitTest(w->winGetStatus(), WIN_STATUS_TOUCH_SCROLL))
			return w;
	}
	return NULL;
}

/** A list box's own rows scroll; every other surface is told how far the finger moved. */
Bool surfaceScrollsRows( GameWindow *surface )
{
	return surface != NULL && BitTest(surface->winGetStyle(), GWS_SCROLL_LISTBOX);
}

/** Tell a screen that scrolls itself how far the finger moved since the last report, in screen
		pixels, positive down the screen, and take back how many it used. */
void sendTouchScroll( GameWindow *surface, Int pixels )
{
	if (surface == NULL || pixels == 0 || TheWindowManager == NULL)
		return;

	Int moved = 0;
	TheWindowManager->winSendInputMsg(surface, GWM_TOUCH_SCROLL, (WindowMsgData)pixels, (WindowMsgData)&moved);
	if (touchDebugEnabled())
		fprintf(stderr, "[gxtouch] scroll %d px, took %d\n", pixels, moved);
}

//-------------------------------------------------------------------------------------------------
// Direct camera control. Pan and zoom go straight to TheTacticalView, driven by real per-frame finger
// deltas -- no synthetic mouse motion, no wheel-tick translation.

Bool cameraIsScriptOwned()
{
	return TheTacticalView != NULL && TheTacticalView->isCameraMoving();
}

Bool cameraMotionBlocked()
{
	if (TheTacticalView == NULL)
		return TRUE;
	if (TheShell != NULL && TheShell->isShellActive())
		return TRUE;    // the front end has its own camera behind the menus
	if (TheTacticalView->isCameraInputLocked())
		return TRUE;	// a script or a cinematic owns the camera
	return cameraIsScriptOwned();
}

/** Move the camera by the world delta between two screen points.

		The finger's previous and current screen position are projected to the terrain using the
		current (not-yet-moved) camera, and the camera moves by the difference: dimensionally exact by
		construction, and adapting automatically to zoom level, camera angle and screen resolution,
		unlike any pixel-to-world constant.

		forceRedraw() is not optional. View::setPosition() is a bare m_pos assignment and does not set
		W3DView::m_recalcCamera, unlike scrollBy(); while that flag is false, the next screenToTerrain()
		projects against the stale transform and the pan appears to freeze at random. */
void applyCameraPan( float fromPxX, float fromPxY, float toPxX, float toPxY )
{
	if (cameraMotionBlocked())
		return;

	// screenToTerrain() takes whole pixels, and a slow drag or a coast moves well under one pixel per
	// frame. Project a stretched copy of the step instead (at least PAN_PROJECT_MIN_PX long, same
	// direction) and scale the world delta back down.
	const float PAN_PROJECT_MIN_PX = 16.0f;
	const float stepX = toPxX - fromPxX;
	const float stepY = toPxY - fromPxY;
	const float stepLen = SDL_max(SDL_fabsf(stepX), SDL_fabsf(stepY));
	if (stepLen <= 0.0f)
		return;

	const float stretch = (stepLen < PAN_PROJECT_MIN_PX) ? (PAN_PROJECT_MIN_PX / stepLen) : 1.0f;
	ICoord2D fromScreen, toScreen;
	fromScreen.x = (Int)SDL_lroundf(fromPxX);
	fromScreen.y = (Int)SDL_lroundf(fromPxY);
	toScreen.x = (Int)SDL_lroundf(fromPxX + stepX * stretch);
	toScreen.y = (Int)SDL_lroundf(fromPxY + stepY * stretch);

	Coord3D worldFrom, worldTo;
	const Bool fromOk = TheTacticalView->screenToTerrain(&fromScreen, &worldFrom);
	const Bool toOk = TheTacticalView->screenToTerrain(&toScreen, &worldTo);
	if (!fromOk || !toOk)
	{
		// The finger is pointing off the playable terrain (past the map edge, or above the horizon
		// at a steep camera angle): skip this increment rather than pan by a bogus amount.
		if (touchDebugEnabled())
			fprintf(stderr, "[gxtouch] pan skipped: screenToTerrain %d,%d -> %d,%d\n",
				fromScreen.x, fromScreen.y, toScreen.x, toScreen.y);
		return;
	}

	Coord3D pos;
	TheTacticalView->getPosition(&pos);
	pos.x += (worldFrom.x - worldTo.x) / stretch;
	pos.y += (worldFrom.y - worldTo.y) / stretch;
	TheTacticalView->setCameraCenter(&pos);
	TheTacticalView->forceRedraw();
}

/** One frame's worth of zoom from a change in inter-finger pixel distance. Fingers moving apart
		(distance growing) zooms in.

		anchorZoomAt() is the engine's own zoom-to-cursor: it remembers the ground under the focal pixel
		so the frames that settle the height keep that ground there. That is what makes a pinch zoom
		around the gesture's focal point instead of around the screen centre. */
void applyCameraZoom( float distDeltaPx, float focusPxX, float focusPxY )
{
	if (cameraMotionBlocked() || distDeltaPx == 0.0f)
		return;

	ICoord2D focus;
	focus.x = (Int)focusPxX;
	focus.y = (Int)focusPxY;

	Real height = TheTacticalView->getHeightAboveGround() - distDeltaPx * ZOOM_HEIGHT_PER_PIXEL;
	const Real minHeight = TheTacticalView->getMinHeightAboveGround();
	// The pinch's own ceiling, scaled by the launcher's camera cap: it was the map's maximum, which is
	// what this gesture reached before the launcher could move it (getTouchZoomOutLimit).
	const Real maxHeight = TheTacticalView->getTouchZoomOutLimit();
	if (height < minHeight)
		height = minHeight;
	if (maxHeight > 0.0f && height > maxHeight)
		height = maxHeight;

	TheTacticalView->anchorZoomAt(&focus);
	TheTacticalView->setHeightAboveGround(height);
	TheTacticalView->forceRedraw();
}

//-------------------------------------------------------------------------------------------------
const char *phaseToString( TouchState::Phase phase )
{
	switch (phase)
	{
		case TouchState::IDLE:        return "IDLE";
		case TouchState::PENDING:     return "PENDING";
		case TouchState::PANNING:     return "PANNING";
		case TouchState::TWOFINGER:   return "TWOFINGER";
		case TouchState::MOMENTUM:    return "MOMENTUM";
		case TouchState::PLACING:     return "PLACING";
		case TouchState::SELECTING:   return "SELECTING";
		case TouchState::TARGETING:   return "TARGETING";
		case TouchState::LIST_SCROLL: return "LIST_SCROLL";
		case TouchState::UI_PRESS:    return "UI_PRESS";
	}
	return "?";
}

/** Pushed every frame, not only on touch events: the state worth seeing -- a camera scroll still
		latched with no finger on the screen -- is precisely the state in which no touch event is
		arriving to refresh it. */
void publishTouchDebug()
{
	if (!touchDebugEnabled() || TheInGameUI == NULL)
		return;

	Int fingers = 0;
	if (s_touch.phase == TouchState::TWOFINGER)
		fingers = 2;
	else if (s_touch.phase != TouchState::IDLE && s_touch.phase != TouchState::MOMENTUM)
		fingers = 1;

	TheInGameUI->setTouchDebugState(phaseToString(s_touch.phase),
		(Int)s_touch.downX, (Int)s_touch.downY,
		(Int)s_touch.lastX, (Int)s_touch.lastY,
		(Int)s_lastPublishedX, (Int)s_lastPublishedY,
		fingers);

	// Log the phase and the camera mode, but only when either CHANGES. A camera that moves on its own
	// has some mode latched; what the log has to show is the exact moment it latched, which a
	// per-frame dump would bury and a per-event dump would miss entirely.
	static TouchState::Phase lastLoggedPhase = TouchState::IDLE;
	static char lastLoggedCam[160] = "";
	const char *cam = TheLookAtTranslator ? TheLookAtTranslator->getCameraModeDebugText() : "(none)";
	const Bool phaseChanged = (s_touch.phase != lastLoggedPhase);
	const Bool camChanged = (strcmp(cam, lastLoggedCam) != 0);
	if (phaseChanged || camChanged)
	{
		fprintf(stderr, "[gxtouch] phase=%s finger=%d,%d down=%d,%d sent=%d,%d cam=[%s]\n",
			phaseToString(s_touch.phase),
			(Int)s_touch.lastX, (Int)s_touch.lastY,
			(Int)s_touch.downX, (Int)s_touch.downY,
			(Int)s_lastPublishedX, (Int)s_lastPublishedY, cam);
		lastLoggedPhase = s_touch.phase;
		snprintf(lastLoggedCam, sizeof(lastLoggedCam), "%s", cam);
	}
}

/** No finger on the screen means no pointer, and no pointer means a pointer-driven scroll cannot be
		legitimate.

		SCROLL_RMB and SCROLL_SCREENEDGE both exist because a pointer is being HELD somewhere, and both
		stop when a later event says the pointer moved or was released. On a touchscreen there is no
		such stream: once either latches with no finger down, nothing routine clears it, and the camera
		scrolls until something unrelated -- the pause menu -- resets it. Assert the invariant directly,
		once a frame, rather than chase the messages one path at a time. SCROLL_KEY is untouched: an
		attached keyboard is a real source and its own key-up will stop it. */
void enforceNoPointerScrollWithoutFinger()
{
	if (TheLookAtTranslator == NULL)
		return;

	const Bool noFinger = (s_touch.phase == TouchState::IDLE || s_touch.phase == TouchState::MOMENTUM);
	if (noFinger && TheLookAtTranslator->isPointerScrollActive())
	{
		if (touchDebugEnabled())
			fprintf(stderr, "[gxtouch] cancelling pointer scroll with no finger down: cam=[%s]\n",
				TheLookAtTranslator->getCameraModeDebugText());
		TheLookAtTranslator->cancelScrolling();
	}
}

/** The two things a finger loses that a mouse pointer had: it cannot hover, and it has no cursor to
		change shape. Point the health bar at whatever is under the finger, so tapping a unit says
		something about its condition. */
void updateTouchTargetFeedback()
{
	if (TheInGameUI == NULL || TheTacticalView == NULL)
		return;
	if (s_touch.phase == TouchState::IDLE || s_touch.phase == TouchState::MOMENTUM)
		return;
	if (TheShell != NULL && TheShell->isShellActive())
		return;
	if (touchPointBelongsToUi(s_touch.lastX, s_touch.lastY))
		return;

	ICoord2D pixel;
	pixel.x = (Int)s_touch.lastX;
	pixel.y = (Int)s_touch.lastY;

	Drawable *under = TheTacticalView->pickDrawable(&pixel, TheInGameUI->isInForceAttackMode(),
		(PickType)PICK_TYPE_SELECTABLE);
	TheInGameUI->setTouchHoverDrawable(under ? under->getID() : INVALID_DRAWABLE_ID);
}

/** Converts a finger event's normalized coordinates to the game's pixels.

		SDL's tfinger.x/y are [0,1] against the real window; every consumer here -- the window
		manager's hit tests and the GameMessages built above -- expects the game's logical resolution,
		which is what widget layout is done in. */
void fingerToGame( const SDL_Event &event, float &gx, float &gy )
{
	Int windowWidth = 0, windowHeight = 0;
	SDL_Window *window = SdlInput_gameWindow();
	if (window != NULL)
		SDL_GetWindowSize(window, &windowWidth, &windowHeight);

	Int gameWidth = TheDisplay != NULL ? (Int)TheDisplay->getWidth() : 0;
	Int gameHeight = TheDisplay != NULL ? (Int)TheDisplay->getHeight() : 0;
	if (gameWidth <= 0 || gameHeight <= 0)
	{
		gameWidth = windowWidth;
		gameHeight = windowHeight;
	}

	// Through the picture's own rectangle, as the pointer is: SDL's finger is against the whole
	// window, and the present bars whatever the frame does not cover - or stretches the picture
	// over all of it, which this same rule follows.
	Sdl_Present_Window_To_Frame( event.tfinger.x * (float)windowWidth, event.tfinger.y * (float)windowHeight,
		windowWidth, windowHeight, gameWidth, gameHeight,
                Sdl_Present_Keep_Aspect(), gx, gy );
}

//-------------------------------------------------------------------------------------------------
/* Fingers the twin-thumb controls own.  A key is drawn over the map, so a press that lands on one is
	the controls' and never becomes a battlefield tap, a pan or a window press -- whatever finger it is.
	They are kept out of the gesture state machine entirely: a thumb on the stick must not stop the
	other thumb's finger on the map from panning, and a thumb on the arc must not turn a pending map
	press into a pinch. */
enum { CONTROL_FINGERS_MOST = 10 };        ///< the controls' own MAX_GRABS: no key outlives its finger
SDL_FingerID s_controlFingers[ CONTROL_FINGERS_MOST ];
Int s_controlFingerCount = 0;

Bool isControlFinger( SDL_FingerID id )
{
	for (Int i = 0; i < s_controlFingerCount; ++i)
		if (s_controlFingers[ i ] == id)
			return TRUE;
	return FALSE;
}

void rememberControlFinger( SDL_FingerID id )
{
	if (isControlFinger( id ) || s_controlFingerCount >= CONTROL_FINGERS_MOST)
		return;
	s_controlFingers[ s_controlFingerCount++ ] = id;
}

void forgetControlFinger( SDL_FingerID id )
{
	for (Int i = 0; i < s_controlFingerCount; ++i)
		if (s_controlFingers[ i ] == id)
		{
			s_controlFingers[ i ] = s_controlFingers[ --s_controlFingerCount ];
			return;
		}
}

/// a finger that landed on a control: TRUE when the controls took it
Bool touchControlDown( const SDL_Event &event, float px, float py )
{
	// a finger that cannot be remembered would be handled twice: once here, once as a map finger
	if (!TouchControls_enabled() || s_controlFingerCount >= CONTROL_FINGERS_MOST
		|| !TouchControls_takesPress( (Int)px, (Int)py ))
		return FALSE;
	const Int64 id = (Int64)event.tfinger.fingerID;
	if (!TouchControls_pointerDown( id, (Int)px, (Int)py ))
		return FALSE;
	rememberControlFinger( event.tfinger.fingerID );
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
void handleTouchEvent( const SDL_Event &event )
{
	float px = 0.0f, py = 0.0f;
	fingerToGame(event, px, py);
	const Uint64 now = SDL_GetTicks();

	// A touch that landed on the UI must not leave the cursor position sitting on that button: the
	// ability radius and the placement ghost read it, and would otherwise draw there.
	const Bool touchIsOnUi = (s_touch.phase == TouchState::UI_PRESS) || touchPointBelongsToUi(px, py);

	if (TheMouse != NULL && !touchIsOnUi)
	{
		SdlMouse *sdlMouse = SdlMouse::active();
		if (sdlMouse != NULL)
			sdlMouse->setTouchCursorPos((Int)px, (Int)py);
	}

	// Report the same point as the aim point: anything that draws a preview where the player is
	// pointing reads this instead of the mouse object now. Validity only means something with a
	// command armed.
	if (TheInGameUI != NULL && !touchIsOnUi)
	{
		TheInGameUI->setTouchAimPoint((Int)px, (Int)py,
			TouchInput::hasArmedCommand() ? TouchInput::armedTargetValid((Int)px, (Int)py) : FALSE);
	}

	if (touchDebugEnabled())
		fprintf(stderr, "[gxtouch] event type=%u finger=%llu phase=%s at %.1f,%.1f\n",
			(unsigned)event.type, (unsigned long long)event.tfinger.fingerID,
			phaseToString(s_touch.phase), px, py);

	switch (event.type)
	{
		case SDL_EVENT_FINGER_DOWN:
		{
			if (touchControlDown( event, px, py ))
				break;

			if (s_touch.phase == TouchState::IDLE || s_touch.phase == TouchState::MOMENTUM)
			{
				// A finger landing on a GUI window gets a REAL, immediate press instead of the PENDING
				// classification below. A UI press is unambiguous the instant it happens, and
				// deferring it would eat part of every hold's duration -- the engine's own
				// WIN_STATE_SELECTED starts accumulating on the down.
				GameWindow *uiHit = TheWindowManager
					? TheWindowManager->getWindowUnderCursor((Int)px, (Int)py)
					: NULL;

				// A DISABLED button is a UI press too: getWindowUnderCursor() does not descend into
				// disabled windows, so on a command the player cannot use yet it returns the command
				// panel behind it. Descend from the hit container, and from it only, with
				// ignoreEnabled -- a global ignoreEnabled test would also find the description popup.
				if (uiHit != NULL && !isRealUiHit(uiHit))
				{
					GameWindow *disabledHit = uiHit->winPointInChild((Int)px, (Int)py, TRUE);
					if (isRealUiHit(disabledHit) && !BitTest(disabledHit->winGetStatus(), WIN_STATUS_ENABLED))
						uiHit = disabledHit;
				}

				if (isRealUiHit(uiHit))
				{
					s_touch.finger1 = event.tfinger.fingerID;
					s_touch.phase = TouchState::UI_PRESS;
					s_touch.downX = s_touch.lastX = px;
					s_touch.downY = s_touch.lastY = py;
					s_touch.downTicks = now;
					pushMousePosition(px, py);

					// The control bar's command buttons act on the DOWN, so no handling of the release
					// could take a purchase back. A finger cannot hover, so the hold is its only way to
					// ask "what is this?" -- hold such a button's press back and decide at release: a
					// tap sends down and up together, a hold released while the description is up
					// sends neither. The description does not need the press: ControlBar::update()
					// follows the hold POINT (reportUiHold below).
					s_touch.deferredPress =
						BitTest(uiHit->winGetStyle(), GWS_PUSH_BUTTON) &&
						BitTest(uiHit->winGetStatus(), WIN_STATUS_ON_MOUSE_DOWN) &&
						BitTest(uiHit->winGetStatus(), WIN_STATUS_ENABLED) &&
						!BitTest(uiHit->winGetStatus(), WIN_STATUS_CHECK_LIKE);
					if (!s_touch.deferredPress)
						pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, px, py);

					TouchInput::reportUiHold((Int)px, (Int)py, TRUE);
					break;
				}

				// An armed ability turns the finger into the aiming reticle, with its own phase.
				// Without it a targeting drag fell into PENDING's classification and came out as a
				// selection box or a camera pan, with the radius decal frozen while the reticle kept
				// following the finger. An armed command removes the ambiguity entirely.
				if (TheInGameUI != NULL && TheInGameUI->getGUICommand() != NULL && !touchPointBelongsToUi(px, py))
				{
					s_touch.finger1 = event.tfinger.fingerID;
					s_touch.phase = TouchState::TARGETING;
					s_touch.downX = s_touch.lastX = px;
					s_touch.downY = s_touch.lastY = py;
					s_touch.downTicks = now;
					TouchInput::beginAiming((Int)px, (Int)py);
					break;
				}

				// A finger landing during MOMENTUM grabs the map and stops the coast.
				s_touch.finger1 = event.tfinger.fingerID;
				s_touch.phase = TouchState::PENDING;
				s_touch.downX = s_touch.lastX = px;
				s_touch.downY = s_touch.lastY = py;
				s_touch.downTicks = now;
				s_touch.scrollSurface = scrollSurfaceAt(px, py);
				s_touch.scrollRows = surfaceScrollsRows(s_touch.scrollSurface);

				// Menus only: hover-driven widgets (the Challenge general buttons ignore a click unless
				// a prior mouse-enter hilited them) need a position before the click. In a game the
				// battlefield tap is resolved natively and needs no pointer, while in-game buttons take
				// the UI_PRESS path -- publishing one there would only put a phantom pointer on the
				// battlefield, where the placement ghost and the ability radius would follow it.
				const Bool inRealGame = (TheGameLogic != NULL && TheGameLogic->isInGame() &&
					!TheGameLogic->isInShellGame());
				if (!inRealGame)
					pushMousePosition(px, py);
			}
			else if (s_touch.phase == TouchState::PENDING || s_touch.phase == TouchState::PANNING ||
				s_touch.phase == TouchState::TARGETING)
			{
				// Second finger: always becomes direct two-finger pan+zoom immediately. A finger
				// landing mid-PANNING (drag-then-pinch without lifting first) picks it up the same way.
				//
				// A second finger while an armed command is aiming cancels the aiming: it is the
				// gesture's own escape, and nothing may be committed by the lift that follows.
				if (s_touch.phase == TouchState::TARGETING)
				{
					s_touch.phase = TouchState::TWOFINGER;
					s_touch.finger2 = event.tfinger.fingerID;
					s_touch.f1px = s_touch.lastX;
					s_touch.f1py = s_touch.lastY;
					s_touch.f2px = px;
					s_touch.f2py = py;
					s_touch.twoDownX1 = s_touch.f1px;
					s_touch.twoDownY1 = s_touch.f1py;
					s_touch.twoDownX2 = s_touch.f2px;
					s_touch.twoDownY2 = s_touch.f2py;
					s_touch.twoCentroidLastX = (s_touch.f1px + s_touch.f2px) * 0.5f;
					s_touch.twoCentroidLastY = (s_touch.f1py + s_touch.f2py) * 0.5f;
					const float ddx = s_touch.f2px - s_touch.f1px;
					const float ddy = s_touch.f2py - s_touch.f1py;
					s_touch.twoDistLastPx = SDL_sqrtf(ddx * ddx + ddy * ddy);
					break;
				}

				s_touch.finger2 = event.tfinger.fingerID;
				s_touch.f1px = s_touch.lastX;
				s_touch.f1py = s_touch.lastY;
				s_touch.f2px = px;
				s_touch.f2py = py;
				s_touch.twoDownX1 = s_touch.f1px;
				s_touch.twoDownY1 = s_touch.f1py;
				s_touch.twoDownX2 = s_touch.f2px;
				s_touch.twoDownY2 = s_touch.f2py;
				s_touch.twoCentroidLastX = (s_touch.f1px + s_touch.f2px) * 0.5f;
				s_touch.twoCentroidLastY = (s_touch.f1py + s_touch.f2py) * 0.5f;
				{
					const float ddx = s_touch.f2px - s_touch.f1px;
					const float ddy = s_touch.f2py - s_touch.f1py;
					s_touch.twoDistLastPx = SDL_sqrtf(ddx * ddx + ddy * ddy);
				}
				s_touch.phase = TouchState::TWOFINGER;
			}
			else if (s_touch.phase == TouchState::PLACING)
			{
				// A second finger while rotating a pending building has no other meaning: treat it as
				// an immediate cancel, which also clears the anchor and the ghost icon.
				if (TheInGameUI != NULL)
					TheInGameUI->placeBuildAvailable(NULL, NULL);
				s_touch.phase = TouchState::IDLE;
			}
			else if (s_touch.phase == TouchState::SELECTING)
			{
				// No clean "abort" exists for a selection box: SelectionXlat only clears its drag-lock
				// state from its own button-up. Finalize with whatever box has been drawn so far --
				// selecting the "wrong" units is trivially undone by tapping again, unlike a
				// half-placed building.
				pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, s_touch.lastX, s_touch.lastY);
				s_touch.phase = TouchState::IDLE;
			}
			// TWOFINGER with a third finger: ignored
			break;
		}

		case SDL_EVENT_FINGER_MOTION:
		{
			if (isControlFinger( event.tfinger.fingerID ))
			{
				TouchControls_pointerMove( (Int64)event.tfinger.fingerID, (Int)px, (Int)py );
				break;
			}
			if (event.tfinger.fingerID == s_touch.finger1)
			{
				s_touch.lastX = px;
				s_touch.lastY = py;
				if (s_touch.phase == TouchState::PANNING)
					recordPanSample(px, py, event.tfinger.timestamp);
				if (s_touch.phase == TouchState::TWOFINGER)
				{
					s_touch.f1px = px;
					s_touch.f1py = py;
				}
			}
			else if (s_touch.phase == TouchState::TWOFINGER && event.tfinger.fingerID == s_touch.finger2)
			{
				s_touch.f2px = px;
				s_touch.f2py = py;
			}
			else
			{
				break;
			}

			if (s_touch.phase == TouchState::PENDING && event.tfinger.fingerID == s_touch.finger1)
			{
				const float moved = SDL_fabsf(px - s_touch.downX) + SDL_fabsf(py - s_touch.downY);
				if (moved >= TAP_DEAD_ZONE_PX)
				{
					// A drag that started on a list scrolls the list, not the camera; on a screen that
					// scrolls itself (the options pages) it scrolls that. Re-hit-tested at the press
					// point rather than trusting the pointer taken at touch-down: a screen change in
					// between destroys windows, and a stale surface must not be touched.
					if (s_touch.scrollSurface != NULL && scrollSurfaceAt(s_touch.downX, s_touch.downY) == s_touch.scrollSurface)
					{
						if (s_touch.scrollRows)
						{
							GadgetListBoxTouchScrollBegin(s_touch.scrollSurface, (Int)s_touch.downY);
							GadgetListBoxTouchScrollMove(s_touch.scrollSurface, (Int)py);
						}
						else
						{
							s_touch.scrollLastY = s_touch.downY;
							sendTouchScroll(s_touch.scrollSurface, (Int)(s_touch.downY - py));
						}
						s_touch.phase = TouchState::LIST_SCROLL;
					}
					else if (TheInGameUI != NULL && TheInGameUI->getPendingPlaceType())
					{
						// Building placement: a drag past the dead zone is the rotate gesture. Send the
						// button-down NOW, at the ORIGINAL press point -- exactly like a real mouse
						// press, which fires before any drag -- so PlaceEventTranslator anchors the
						// building where the finger first touched. It consumes that message
						// (DESTROY_MESSAGE), so this cannot also register as an ordinary click.
						pushMousePosition(s_touch.downX, s_touch.downY);
						pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, s_touch.downX, s_touch.downY);
						pushMousePosition(px, py);
						s_touch.phase = TouchState::PLACING;
					}
					else if ((now - s_touch.downTicks) >= SELECT_HOLD_MS)
					{
						// Area selection: held past SELECT_HOLD_MS WITHOUT crossing the dead zone, then
						// dragged. Quick drags -- the vastly more common case -- are unaffected, because
						// this branch is only reachable once SELECT_HOLD_MS has already elapsed.
						// Nothing is sent until this exact moment, when the drag has genuinely started.
						pushMousePosition(s_touch.downX, s_touch.downY);
						pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, s_touch.downX, s_touch.downY);
						pushMousePosition(px, py);
						s_touch.phase = TouchState::SELECTING;
					}
					else
					{
						// Movement always wins, however long the finger sat still first: straight to a
						// direct camera pan, with no message-stream involvement at all.
						s_touch.phase = TouchState::PANNING;
						s_touch.panLastPxX = px;
						s_touch.panLastPxY = py;
						resetPanSamples();
						recordPanSample(px, py, event.tfinger.timestamp);
					}
				}
			}
			else if (s_touch.phase == TouchState::LIST_SCROLL && event.tfinger.fingerID == s_touch.finger1)
			{
				if (scrollSurfaceAt(s_touch.downX, s_touch.downY) == s_touch.scrollSurface)
				{
					if (s_touch.scrollRows)
						GadgetListBoxTouchScrollMove(s_touch.scrollSurface, (Int)py);
					else
					{
						sendTouchScroll(s_touch.scrollSurface, (Int)(s_touch.scrollLastY - py));
						s_touch.scrollLastY = py;
					}
				}
			}
			else if (s_touch.phase == TouchState::SELECTING && event.tfinger.fingerID == s_touch.finger1)
			{
				// Feeds SelectionXlat's MSG_RAW_MOUSE_POSITION case, which grows the box.
				pushMousePosition(px, py);
			}
			else if (s_touch.phase == TouchState::TARGETING && event.tfinger.fingerID == s_touch.finger1)
			{
				// Aiming asks the engine a question instead of feeding it a fake pointer:
				// armedTargetValid() runs the SAME evaluation the order will run, in EVALUATE_ONLY
				// mode, so the reticle cannot disagree with what release actually does.
				if (TheInGameUI != NULL)
				{
					TheInGameUI->setTouchAimPoint((Int)px, (Int)py,
						TouchInput::armedTargetValid((Int)px, (Int)py));
				}
			}
			else if (s_touch.phase == TouchState::PLACING && event.tfinger.fingerID == s_touch.finger1)
			{
				// Feeds PlaceEventTranslator's MSG_RAW_MOUSE_POSITION case (setPlacementEnd ->
				// rotation angle). Message-stream traffic, so no per-frame staleness concern.
				pushMousePosition(px, py);
			}
			// PANNING and TWOFINGER do not apply the camera effect here: see SdlTouch::update().
			break;
		}

		case SDL_EVENT_FINGER_UP:
		case SDL_EVENT_FINGER_CANCELED:
		{
			if (isControlFinger( event.tfinger.fingerID ))
			{
				const Int64 id = (Int64)event.tfinger.fingerID;
				if (event.type == SDL_EVENT_FINGER_CANCELED)
					TouchControls_pointerCancel( id );
				else
					TouchControls_pointerUp( id, (Int)px, (Int)py );
				forgetControlFinger( event.tfinger.fingerID );
				break;
			}
			if (event.tfinger.fingerID != s_touch.finger1 &&
				!(s_touch.phase == TouchState::TWOFINGER && event.tfinger.fingerID == s_touch.finger2))
				break;

			bool continueAsSinglePan = false;
			bool startedMomentum = false;

			switch (s_touch.phase)
			{
				case TouchState::PENDING:
					// A CANCELED touch (incoming call, notification shade, palm rejection) must not
					// become a committed tap -- that would be a phantom select or order at the cancel
					// point.
					if (event.type == SDL_EVENT_FINGER_CANCELED)
						break;

					// A long press on the minimap moves the camera there instead. Tested BEFORE the
					// deselect branch and before the window-manager replay below, because both would
					// otherwise claim it: a left click on the radar with units selected is an ORDER,
					// not a look.
					if ((now - s_touch.downTicks) >= LONG_PRESS_MS &&
						TouchInput::lookAtRadarPoint((Int)s_touch.downX, (Int)s_touch.downY))
						break;

					// ...and not for a press that landed on UI the window manager owns. Dwelling on a
					// dialog is not a battlefield gesture, and cancelOrDeselect() there would throw
					// away the armed command the player is holding the dialog open to use.
					if ((now - s_touch.downTicks) >= LONG_PRESS_MS &&
						!(TheInGameUI != NULL && TheInGameUI->getPendingPlaceType()) &&
						!touchPointBelongsToUi(s_touch.downX, s_touch.downY))
					{
						// Still PENDING at release means it never crossed the dead zone: held still for
						// the whole long-press threshold, so back out of an armed command or a pending
						// building, else clear the selection. Resolved HERE, on release, not
						// proactively while still held: firing it early and letting a LATER drag
						// "upgrade" the gesture is what broke ordinary panning after a brief pause.
						TouchInput::cancelOrDeselect();
						break;
					}
					{
						// A tap inside a panel must not also act on the battlefield underneath.
						// The old synthetic-click path was protected for free: WindowXlat handed the
						// click to the window manager and destroyed the message when the manager
						// reported WIN_INPUT_USED. Resolving the tap natively skips that, so ask the
						// manager the same question directly: a balanced down-then-up at the finger's
						// own point, which is exactly what a tap is.
						if (TheWindowManager != NULL)
						{
							ICoord2D uiPoint;
							uiPoint.x = (Int)s_touch.downX;
							uiPoint.y = (Int)s_touch.downY;

							// Hover first, and it has to be its own pass: winProcessMouseEvent() does
							// its enter/leave tracking at the very END and only while no window holds
							// the grab, so a bare LEFT_DOWN reaches the widget still un-hilited. A
							// widget that ignores a click unless WIN_STATE_HILITED was set by a prior
							// mouse-enter (the generals-promotion and Challenge checkboxes are exactly
							// that) would never see a usable click.
							TheWindowManager->winProcessMouseEvent(GWM_MOUSE_POS, &uiPoint, NULL);

							// A long press on shell UI is a right-click: the lobby's player menu opens
							// from GLM_RIGHT_CLICKED, which only a GWM_RIGHT_UP produces, and a
							// touchscreen never sends one. Shell only, because in-game a long press
							// already means cancelOrDeselect.
							const Bool shellLongPress =
								(TheShell != NULL && TheShell->isShellActive()) &&
								(now - s_touch.downTicks) >= LONG_PRESS_MS;

							const GameWindowMessage downMsg = shellLongPress ? GWM_RIGHT_DOWN : GWM_LEFT_DOWN;
							const GameWindowMessage upMsg = shellLongPress ? GWM_RIGHT_UP : GWM_LEFT_UP;

							const WinInputReturnCode usedDown =
								TheWindowManager->winProcessMouseEvent(downMsg, &uiPoint, NULL);
							const WinInputReturnCode usedUp =
								TheWindowManager->winProcessMouseEvent(upMsg, &uiPoint, NULL);

							// ...and the pointer is gone again. Direct call rather than a message
							// because this whole exchange is synchronous; the up above has already
							// cleared the grab.
							ICoord2D nowhere;
							nowhere.x = -1;
							nowhere.y = -1;
							TheWindowManager->winProcessMouseEvent(GWM_MOUSE_POS, &nowhere, NULL);

							if (usedDown == WIN_INPUT_USED || usedUp == WIN_INPUT_USED)
								break;
						}

						const float distFromLastTap = SDL_fabsf(s_touch.downX - s_touch.lastTapX) +
							SDL_fabsf(s_touch.downY - s_touch.lastTapY);
						const bool isDoubleTap = s_touch.hasLastTap &&
							(now - s_touch.lastTapTicks) <= DOUBLE_TAP_MS &&
							distFromLastTap <= DOUBLE_TAP_DIST_PX;

						// EXCEPT while a building placement is pending: placement is not a context
						// order at all -- it is PlaceEventTranslator's own press/drag/release state
						// machine, with the angle and line-build rules in between. A press-and-release
						// on a spot is exactly what a click faithfully represents here.
						if (TheInGameUI != NULL && TheInGameUI->getPendingPlaceType())
						{
							pushMousePosition(s_touch.downX, s_touch.downY);
							pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, s_touch.downX, s_touch.downY);
							pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, s_touch.downX, s_touch.downY);
						}
						else if (isDoubleTap)
						{
							TouchInput::doubleTap((Int)s_touch.downX, (Int)s_touch.downY);
						}
						else
						{
							TouchInput::tap((Int)s_touch.downX, (Int)s_touch.downY);
						}

						// A completed double-tap starts a fresh sequence rather than chaining into a
						// false "triple click".
						s_touch.hasLastTap = !isDoubleTap;
						if (!isDoubleTap)
						{
							s_touch.lastTapTicks = now;
							s_touch.lastTapX = s_touch.downX;
							s_touch.lastTapY = s_touch.downY;
						}
					}
					break;

				case TouchState::PANNING:
				{
					// Momentum: a fast release coasts, decelerating, instead of stopping dead.
					panReleaseVelocity(event.tfinger.timestamp, s_touch.panVelX, s_touch.panVelY);
					const float speed = SDL_fabsf(s_touch.panVelX) + SDL_fabsf(s_touch.panVelY);
					if (speed >= MOMENTUM_MIN_START_PX_PER_SEC)
					{
						s_touch.momentumX = s_touch.lastX;
						s_touch.momentumY = s_touch.lastY;
						s_touch.momentumLastNs = SDL_GetTicksNS();
						s_touch.phase = TouchState::MOMENTUM;
						startedMomentum = true;
					}
					break;
				}

				case TouchState::TWOFINGER:
					// If neither finger moved more than TWO_FINGER_TAP_MAX_PX from where it landed, the
					// whole gesture was a two-finger tap -> cancel, using the same precedence a long
					// press uses. Otherwise the camera was already controlled directly, and if the
					// OTHER finger is still down, keep panning with it.
					if (event.type != SDL_EVENT_FINGER_CANCELED)
					{
						const float move1 = SDL_fabsf(s_touch.f1px - s_touch.twoDownX1) +
							SDL_fabsf(s_touch.f1py - s_touch.twoDownY1);
						const float move2 = SDL_fabsf(s_touch.f2px - s_touch.twoDownX2) +
							SDL_fabsf(s_touch.f2py - s_touch.twoDownY2);
						if (move1 < TWO_FINGER_TAP_MAX_PX && move2 < TWO_FINGER_TAP_MAX_PX)
						{
							TouchInput::cancelOrDeselect();
						}
						else
						{
							if (event.tfinger.fingerID == s_touch.finger1)
							{
								s_touch.finger1 = s_touch.finger2;
								s_touch.lastX = s_touch.panLastPxX = s_touch.f2px;
								s_touch.lastY = s_touch.panLastPxY = s_touch.f2py;
							}
							else
							{
								s_touch.panLastPxX = s_touch.lastX;
								s_touch.panLastPxY = s_touch.lastY;
							}
							s_touch.finger2 = 0;
							s_touch.phase = TouchState::PANNING;
							resetPanSamples();
							recordPanSample(s_touch.lastX, s_touch.lastY, event.tfinger.timestamp);
							continueAsSinglePan = true;
						}
					}
					break;

				case TouchState::PLACING:
					// A normal lift sends the button-up, which MetaEventTranslator turns into the
					// semantic MSG_MOUSE_LEFT_CLICK that PlaceEventTranslator's click case commits (or,
					// if the spot turned out illegal, resets the anchor to try again without leaving
					// placement mode) -- exactly the same as a real press-drag-release.
					//
					// A CANCELED touch never sends a matching up, so back out of placement mode
					// entirely instead: no phantom action.
					if (event.type == SDL_EVENT_FINGER_CANCELED)
					{
						if (TheInGameUI != NULL)
							TheInGameUI->placeBuildAvailable(NULL, NULL);
					}
					else
					{
						pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, px, py);
					}
					break;

				case TouchState::SELECTING:
					// Unlike PLACING, a CANCELED touch here also sends the button-up:
					// SelectionTranslator has no clean release of its drag-lock state, so never
					// sending it would leave the camera/selection state stuck -- worse than finalizing
					// with whatever box was drawn so far.
					pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, px, py);
					break;

				case TouchState::TARGETING:
					// Release fires the ability where the finger let go. A CANCELED touch (incoming
					// call, palm rejection) must not: leave the command armed and send nothing, so the
					// player aims again rather than having a superweapon land wherever the OS
					// interrupted them.
					if (event.type != SDL_EVENT_FINGER_CANCELED)
					{
						// A long press gets you out. A long press is the cancel gesture everywhere else
						// in the game, but it lives in PENDING, and an armed command routes every
						// battlefield touch here instead -- where release unconditionally fired, and
						// where tapping again just re-fires. Aiming an area ability means moving, so a
						// deliberate aim cannot be swallowed by this; pressing and waiting is what
						// "get me out of here" looks like on a touchscreen.
						const float movedFromDown = SDL_fabsf(px - s_touch.downX) + SDL_fabsf(py - s_touch.downY);
						if ((now - s_touch.downTicks) >= LONG_PRESS_MS && movedFromDown < TAP_DEAD_ZONE_PX)
						{
							TouchInput::cancelOrDeselect();
						}
						else
						{
							// An armed command commits as a real click. evaluateContextCommand()
							// dispatches only the CONTEXT commands; Guard, evacuate and the rest belong
							// to GUICommandTranslator, which acts on MSG_MOUSE_LEFT_CLICK and nothing
							// else, and which is also what clears the mode. The AIM stays native: the
							// radius and the valid/invalid answer came from armedTargetValid() and
							// setTouchAimPoint() with no messages at all. Only the commit is a click,
							// at the point the finger let go.
							pushMousePosition(px, py);
							pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, px, py);
							pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, px, py);
						}
					}
					break;

				case TouchState::LIST_SCROLL:
					// The drag was a scroll: nothing to select, nothing to click.
					if (s_touch.scrollRows)
						GadgetListBoxTouchScrollEnd();
					s_touch.scrollSurface = NULL;
					break;

				case TouchState::UI_PRESS:
				{
					// Release at the ORIGINAL anchor, not wherever the finger ended up: this always
					// lands back on the same widget the press started on even if the finger drifted
					// during a long hold, which is the natural tremor that used to cancel a hold via
					// GWM_MOUSE_LEAVING.
					//
					// A long hold released while the description is up takes the press back BEFORE the
					// up, exactly as a mouse sliding off the button does, so the button never fires. A
					// tap, or a hold released before the description appeared, still acts.
					const Bool readHold = (now - s_touch.downTicks) >= LONG_PRESS_MS &&
						TouchInput::isDescriptionShown();
					pushMousePosition(s_touch.downX, s_touch.downY);
					if (s_touch.deferredPress)
					{
						if (!readHold && event.type != SDL_EVENT_FINGER_CANCELED)
						{
							pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, s_touch.downX, s_touch.downY);
							pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, s_touch.downX, s_touch.downY);
						}
					}
					else
					{
						if (readHold)
							TouchInput::withdrawReadButtonPress();
						pushMouseButton(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, s_touch.downX, s_touch.downY);
					}
					s_touch.deferredPress = FALSE;

					pushPointerGone();
					TouchInput::reportUiHold(0, 0, FALSE);
					break;
				}

				default:
					break;
			}

			if (!continueAsSinglePan)
			{
				// No edge-scroll guard is needed here: screen-edge scrolling is off on touch platforms
				// outright (LookAtXlat). It only ever existed to undo a hazard this file created -- a
				// position message left near an edge that no finger would follow up -- by sending
				// ANOTHER position message with no finger behind it, which is what dragged the GUI
				// hilite onto whatever widget sat at the screen centre after a release.
				if (!startedMomentum)
					s_touch.phase = TouchState::IDLE;
			}
			break;
		}

		default:
			break;
	}
}

}  // anonymous namespace

namespace SdlTouch
{

Bool handleEvent( const SDL_Event &event )
{
	if (event.type != SDL_EVENT_FINGER_DOWN && event.type != SDL_EVENT_FINGER_MOTION &&
		event.type != SDL_EVENT_FINGER_UP && event.type != SDL_EVENT_FINGER_CANCELED)
		return FALSE;

	handleTouchEvent(event);
	return TRUE;
}

void reset( void )
{
	for (Int i = 0; i < s_controlFingerCount; ++i)
		TouchControls_pointerCancel( (Int64)s_controlFingers[ i ] );
	s_controlFingerCount = 0;
	pushPointerGone();
	SDL_zero( s_touch );
	s_touch.phase = TouchState::IDLE;
	s_lastPublishedX = -1.0f;
	s_lastPublishedY = -1.0f;
}

void update( void )
{
	publishTouchDebug();
	enforceNoPointerScrollWithoutFinger();
	updateTouchTargetFeedback();

	if (s_touch.phase == TouchState::PANNING)
	{
		applyCameraPan(s_touch.panLastPxX, s_touch.panLastPxY, s_touch.lastX, s_touch.lastY);
		s_touch.panLastPxX = s_touch.lastX;
		s_touch.panLastPxY = s_touch.lastY;
	}
	else if (s_touch.phase == TouchState::TWOFINGER)
	{
		// Both signals, every frame, unconditionally: the centroid pans, the spread zooms. Two
		// fingers moving together is a pan, apart or together is a zoom, and a pinch is both at once
		// -- there is nothing to classify, so nothing switches.
		const float cx = (s_touch.f1px + s_touch.f2px) * 0.5f;
		const float cy = (s_touch.f1py + s_touch.f2py) * 0.5f;
		applyCameraPan(s_touch.twoCentroidLastX, s_touch.twoCentroidLastY, cx, cy);
		s_touch.twoCentroidLastX = cx;
		s_touch.twoCentroidLastY = cy;

		const float dx = s_touch.f2px - s_touch.f1px;
		const float dy = s_touch.f2py - s_touch.f1py;
		const float dist = SDL_sqrtf(dx * dx + dy * dy);
		applyCameraZoom(dist - s_touch.twoDistLastPx, cx, cy);
		s_touch.twoDistLastPx = dist;
	}
	else if (s_touch.phase == TouchState::MOMENTUM)
	{
		// Coast with the velocity the finger had at release, decaying every frame, using a virtual
		// "finger" that applyCameraPan()'s projection still needs real screen coordinates for.
		// Advanced by elapsed time, not by frame, so the coast covers the same distance over the same
		// time at 30, 60 or 240 fps. A long stall is clamped rather than applied as one jump.
		const Uint64 nowNs = SDL_GetTicksNS();
		float dt = (float)(nowNs - s_touch.momentumLastNs) * 1.0e-9f;
		s_touch.momentumLastNs = nowNs;
		if (dt > 0.05f)
			dt = 0.05f;

		const float newX = s_touch.momentumX + s_touch.panVelX * dt;
		const float newY = s_touch.momentumY + s_touch.panVelY * dt;
		applyCameraPan(s_touch.momentumX, s_touch.momentumY, newX, newY);
		s_touch.momentumX = newX;
		s_touch.momentumY = newY;

		const float friction = SDL_powf(MOMENTUM_FRICTION_PER_60TH, dt * 60.0f);
		s_touch.panVelX *= friction;
		s_touch.panVelY *= friction;

		const float speed = SDL_fabsf(s_touch.panVelX) + SDL_fabsf(s_touch.panVelY);
		if (speed < MOMENTUM_STOP_PX_PER_SEC)
			s_touch.phase = TouchState::IDLE;
	}
}

Bool isFingerDown( void )
{
	return s_controlFingerCount > 0 || (s_touch.phase != TouchState::IDLE && s_touch.phase != TouchState::MOMENTUM);
}

const char *phaseName( void )
{
	return phaseToString(s_touch.phase);
}

}  // namespace SdlTouch

#else  // !ZH_PLATFORM_ANDROID

namespace SdlTouch
{

Bool handleEvent( const SDL_Event & ) { return FALSE; }
void reset( void ) { }
void update( void ) { }
Bool isFingerDown( void ) { return FALSE; }
const char *phaseName( void ) { return "IDLE"; }

}  // namespace SdlTouch

#endif  // ZH_PLATFORM_ANDROID
