/*
**	Copyright 2026 İlyas Akın
**	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// SdlInput.cpp: see SdlInput.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "GameClient/Display.h"
#include "GameClient/IMEManagerPosix.h"
#include "SdlDevice/GameClient/SdlInput.h"
#include "SdlDevice/GameClient/SdlKeyTable.h"
#include "SdlDevice/GameClient/SdlKeyboard.h"
#include "SdlDevice/GameClient/SdlMouse.h"

#include <SDL3/SDL.h>

#include <math.h>

#if defined(ZH_PLATFORM_ANDROID)
#include <android/log.h>

#define LOG_TAG "GeneralsAndroid"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

#endif

namespace {

Real theWheelCarry = 0.0f;		///< the fraction of a WM_MOUSEWHEEL unit not yet reported

void startTextInput( Int x, Int y, Int width, Int height )
{
	SDL_Window *window = SdlInput_gameWindow();
	if (window == NULL)
		return;
	/* The field's rectangle is in the game's pixels; SDL wants the window's points.  It is where the
		 platform puts its candidate list, so near enough is enough. */
	Int windowWidth = 0, windowHeight = 0;
	SDL_GetWindowSize( window, &windowWidth, &windowHeight );
	const Real sx = (TheDisplay != NULL && TheDisplay->getWidth() > 0) ? (Real)windowWidth / TheDisplay->getWidth() : 1.0f;
	const Real sy = (TheDisplay != NULL && TheDisplay->getHeight() > 0) ? (Real)windowHeight / TheDisplay->getHeight() : 1.0f;
	SDL_Rect area = { (int)(x * sx), (int)(y * sy), (int)(width * sx), (int)(height * sy) };
	SDL_SetTextInputArea( window, &area, 0 );
	SDL_StartTextInput( window );
}

void stopTextInput( void )
{
	SDL_Window *window = SdlInput_gameWindow();
	if (window != NULL)
		SDL_StopTextInput( window );
}

PosixIMEManager *theIME( void )
{
	// Off Windows CreateIMEManagerInterface makes a PosixIMEManager and nothing else
	return static_cast<PosixIMEManager *>( TheIMEManager );
}

UnsignedInt milliseconds( Uint64 timestampNs )
{
	return (UnsignedInt)(timestampNs / 1000000u);
}

}  // namespace

void SdlInput_install( void )
{
	static Bool installed = FALSE;
	if (installed)
		return;
	installed = TRUE;
	SDL_SetHint( SDL_HINT_MAC_CTRL_CLICK_EMULATE_RIGHT_CLICK, "0" );	// force fire is Control + LEFT click
	SDL_SetHint( SDL_HINT_IME_IMPLEMENTED_UI, "composition" );				// W3DTextEntry draws it; the platform draws candidates
	PosixIMEManager::DeviceHooks hooks = { startTextInput, stopTextInput };
	PosixIMEManager::setDeviceHooks( hooks );
}

SDL_Window *SdlInput_gameWindow( void )
{
	int count = 0;
	SDL_Window **windows = SDL_GetWindows( &count );
	SDL_Window *window = (windows != NULL && count > 0) ? windows[0] : NULL;
	SDL_free( windows );
	return window;
}

void SdlInput_toGamePixels( Real windowX, Real windowY, Int &gameX, Int &gameY )
{
	Int windowWidth = 0, windowHeight = 0;
	SDL_Window *window = SdlInput_gameWindow();
	if (window != NULL)
		SDL_GetWindowSize( window, &windowWidth, &windowHeight );
	Int gameWidth = TheDisplay != NULL ? (Int)TheDisplay->getWidth() : 0;
	Int gameHeight = TheDisplay != NULL ? (Int)TheDisplay->getHeight() : 0;
	if (gameWidth <= 0 || gameHeight <= 0)
	{
		gameWidth = windowWidth;		// no display yet: the window is the screen
		gameHeight = windowHeight;
	}
	SdlInput_scaleToGame( windowX, windowY, windowWidth, windowHeight, gameWidth, gameHeight, gameX, gameY );
}

void SdlInput_scaleToGame( Real windowX, Real windowY, Int windowWidth, Int windowHeight,
	Int gameWidth, Int gameHeight, Int &gameX, Int &gameY )
{
	Real x = windowX, y = windowY;
	if (windowWidth > 0 && gameWidth > 0)
		x = windowX * gameWidth / windowWidth;
	if (windowHeight > 0 && gameHeight > 0)
		y = windowY * gameHeight / windowHeight;
	gameX = (Int)floorf( x );
	gameY = (Int)floorf( y );
	// the screen's edge, as far as a captured drag outside the window can go
	if (gameWidth > 0)
		gameX = gameX < 0 ? 0 : (gameX >= gameWidth ? gameWidth - 1 : gameX);
	if (gameHeight > 0)
		gameY = gameY < 0 ? 0 : (gameY >= gameHeight ? gameHeight - 1 : gameY);
}

void SdlInput_resetWheel( void )
{
	theWheelCarry = 0.0f;
}

Bool SdlInput_dispatch( const SDL_Event &event )
{
	SdlInput_install();

#if defined(ZH_PLATFORM_ANDROID)
	// Touch first: the gestures here are the RTS's (a long press is a right click, two fingers
	// zoom), and SDL's own touch-to-mouse emulation runs beside them for the plain taps.
	if (SdlInput_dispatchAndroid( event ))
		return TRUE;
#endif

	switch (event.type)
	{
		case SDL_EVENT_WINDOW_RESIZED:
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
		case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
		{
			// An attached field survives native fullscreen and Retina/display changes.
			// Recompute its rectangle in the current window's points while keeping the
			// active input session and composition. Ignore events from other windows.
			SDL_Window *window = SdlInput_gameWindow();
			if (window != NULL && event.window.windowID == SDL_GetWindowID( window )
					&& SDL_TextInputActive( window ) && theIME() != NULL)
				theIME()->refreshTextInputArea();
			return TRUE;
		}

		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
		{
			if (event.key.repeat)
				return TRUE;		// the engine repeats keys itself; DirectInput never did
			const Bool down = event.type == SDL_EVENT_KEY_DOWN;
			if (down && (event.key.scancode == SDL_SCANCODE_RETURN || event.key.scancode == SDL_SCANCODE_KP_ENTER)
					&& theIME() != NULL)
				theIME()->enterPressed();
			const UnsignedByte dik = SdlKeyTable_dikFor( event.key.scancode );
			if (dik != 0 && SdlKeyboard::active() != NULL)
				SdlKeyboard::active()->addKey( dik, down );
			return TRUE;
		}

		case SDL_EVENT_TEXT_INPUT:
			if (theIME() != NULL)
				theIME()->commitText( event.text.text );
			return TRUE;

		case SDL_EVENT_TEXT_EDITING:
			if (theIME() != NULL)
				theIME()->setComposition( event.edit.text, event.edit.start );
			return TRUE;

		case SDL_EVENT_MOUSE_MOTION:
		{
			if (SdlMouse::active() == NULL)
				return TRUE;
			Int x, y;
			SdlInput_toGamePixels( event.motion.x, event.motion.y, x, y );
			SdlMouse::active()->addEvent( SdlMouse::EVENT_MOVE, x, y, SdlMouse::BUTTON_LEFT, 0, 0, milliseconds( event.motion.timestamp ) );
			return TRUE;
		}

		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
		{
			SdlMouse::Button button;
			switch (event.button.button)
			{
				case SDL_BUTTON_LEFT:		button = SdlMouse::BUTTON_LEFT; break;
				case SDL_BUTTON_MIDDLE:	button = SdlMouse::BUTTON_MIDDLE; break;
				case SDL_BUTTON_RIGHT:	button = SdlMouse::BUTTON_RIGHT; break;		// a trackpad's secondary click too
				case SDL_BUTTON_X1:			button = SdlMouse::BUTTON_X1; break;		// back: a camera tilt step, as WM_XBUTTONDOWN
				case SDL_BUTTON_X2:			button = SdlMouse::BUTTON_X2; break;
				default:								return TRUE;
			}
			if (SdlMouse::active() == NULL)
				return TRUE;
			Int x, y;
			SdlInput_toGamePixels( event.button.x, event.button.y, x, y );
			SdlMouse::active()->addEvent( event.button.down ? SdlMouse::EVENT_BUTTON_DOWN : SdlMouse::EVENT_BUTTON_UP,
				x, y, button, event.button.clicks, 0, milliseconds( event.button.timestamp ) );
			return TRUE;
		}

		case SDL_EVENT_MOUSE_WHEEL:
		{
			// 120 a notch, WHEEL_DELTA; SDL has already applied the user's natural-scrolling setting
			theWheelCarry += event.wheel.y * 120.0f;
			const Int delta = (Int)theWheelCarry;		// toward zero: the fraction waits for the next event
			theWheelCarry -= (Real)delta;
			if (delta == 0 || SdlMouse::active() == NULL)
				return TRUE;
			Int x, y;
			SdlInput_toGamePixels( event.wheel.mouse_x, event.wheel.mouse_y, x, y );
			SdlMouse::active()->addEvent( SdlMouse::EVENT_WHEEL, x, y, SdlMouse::BUTTON_LEFT, 0, delta, milliseconds( event.wheel.timestamp ) );
			return TRUE;
		}

		case SDL_EVENT_WINDOW_MOUSE_ENTER:
		case SDL_EVENT_WINDOW_MOUSE_LEAVE:
			return TRUE;		// SdlMouse::update asks SDL's mouse focus each frame, as Win32Mouse asks Windows

		default:
			return FALSE;
	}
}

#if defined(ZH_PLATFORM_ANDROID)

// Touch state for multi-touch gesture detection
namespace {
    struct TouchPoint {
        int fingerId = -1;
        float x = 0.0f;
        float y = 0.0f;
        Uint64 timestamp = 0;
        bool active = false;
    };

    // Track up to 10 touch points
    TouchPoint g_touchPoints[10];
    int g_activeTouchCount = 0;
    float g_initialPinchDistance = 0.0f;
    float g_lastPinchDistance = 0.0f;
    bool g_isPinching = false;
    bool g_isDragging = false;
    float g_dragStartX = 0.0f;
    float g_dragStartY = 0.0f;
    Uint64 g_longPressTimer = 0;
    int g_longPressFingerId = -1;

    void resetTouchPoint(int index) {
        g_touchPoints[index].fingerId = -1;
        g_touchPoints[index].active = false;
    }

    int findTouchPoint(int fingerId) {
        for (int i = 0; i < 10; ++i) {
            if (g_touchPoints[i].fingerId == fingerId && g_touchPoints[i].active) {
                return i;
            }
        }
        return -1;
    }

    int addTouchPoint(int fingerId, float x, float y, Uint64 timestamp) {
        for (int i = 0; i < 10; ++i) {
            if (!g_touchPoints[i].active) {
                g_touchPoints[i].fingerId = fingerId;
                g_touchPoints[i].x = x;
                g_touchPoints[i].y = y;
                g_touchPoints[i].timestamp = timestamp;
                g_touchPoints[i].active = true;
                g_activeTouchCount++;
                return i;
            }
        }
        return -1;
    }

    void removeTouchPoint(int fingerId) {
        int idx = findTouchPoint(fingerId);
        if (idx >= 0) {
            resetTouchPoint(idx);
            g_activeTouchCount--;
        }
    }

    void updateTouchPoint(int fingerId, float x, float y, Uint64 timestamp) {
        int idx = findTouchPoint(fingerId);
        if (idx >= 0) {
            g_touchPoints[idx].x = x;
            g_touchPoints[idx].y = y;
            g_touchPoints[idx].timestamp = timestamp;
        }
    }

    float calcDistance(float x1, float y1, float x2, float y2) {
        float dx = x2 - x1;
        float dy = y2 - y1;
        return sqrtf(dx * dx + dy * dy);
    }

    void handlePinchGesture(const SDL_Event &event) {
        if (g_activeTouchCount >= 2) {
            // Find two active touch points
            int idx1 = -1, idx2 = -1;
            for (int i = 0; i < 10; ++i) {
                if (g_touchPoints[i].active) {
                    if (idx1 < 0) idx1 = i;
                    else if (idx2 < 0) { idx2 = i; break; }
                }
            }
            if (idx1 >= 0 && idx2 >= 0) {
                float dist = calcDistance(g_touchPoints[idx1].x, g_touchPoints[idx1].y,
                                          g_touchPoints[idx2].x, g_touchPoints[idx2].y);
                if (!g_isPinching) {
                    g_isPinching = true;
                    g_initialPinchDistance = dist;
                    g_lastPinchDistance = dist;
                } else {
                    float delta = dist - g_lastPinchDistance;
                    if (fabsf(delta) > 0.005f) { // Threshold to avoid jitter
                        // Convert pinch to mouse wheel for zoom
                        Int x, y;
                        // Use midpoint as zoom center
                        float midX = (g_touchPoints[idx1].x + g_touchPoints[idx2].x) * 0.5f;
                        float midY = (g_touchPoints[idx1].y + g_touchPoints[idx2].y) * 0.5f;
                        SdlInput_toGamePixels(midX, midY, x, y);
                        // Positive delta = zoom in (wheel up), negative = zoom out (wheel down)
                        Int wheelDelta = (delta > 0) ? 120 : -120;
                        if (SdlMouse::active() != NULL) {
                            SdlMouse::active()->addEvent(SdlMouse::EVENT_WHEEL, x, y,
                                SdlMouse::BUTTON_LEFT, 0, wheelDelta, milliseconds(event.tfinger.timestamp));
                        }
                        g_lastPinchDistance = dist;
                    }
                }
            }
        } else {
            g_isPinching = false;
        }
    }

    void handleDragGesture(const SDL_Event &event) {
        if (g_activeTouchCount == 1) {
            int idx = -1;
            for (int i = 0; i < 10; ++i) {
                if (g_touchPoints[i].active) {
                    idx = i;
                    break;
                }
            }
            if (idx >= 0) {
                TouchPoint &tp = g_touchPoints[idx];
                if (!g_isDragging) {
                    // Check if moved enough to start drag
                    float dx = tp.x - g_dragStartX;
                    float dy = tp.y - g_dragStartY;
                    float dist = sqrtf(dx * dx + dy * dy);
                    if (dist > 0.01f) { // ~1% of screen
                        g_isDragging = true;
                        // Convert to mouse drag
                        Int x, y;
                        SdlInput_toGamePixels(tp.x, tp.y, x, y);
                        if (SdlMouse::active() != NULL) {
                            SdlMouse::active()->addEvent(SdlMouse::EVENT_BUTTON_DOWN, x, y,
                                SdlMouse::BUTTON_LEFT, 1, 0, milliseconds(event.tfinger.timestamp));
                        }
                    }
                } else {
                    // Continue drag
                    Int x, y;
                    SdlInput_toGamePixels(tp.x, tp.y, x, y);
                    if (SdlMouse::active() != NULL) {
                        SdlMouse::active()->addEvent(SdlMouse::EVENT_MOVE, x, y,
                            SdlMouse::BUTTON_LEFT, 0, 0, milliseconds(event.tfinger.timestamp));
                    }
                }
            }
        } else {
            // End drag if we were dragging
            if (g_isDragging) {
                Int x, y;
                // Find any remaining touch point or use last known
                int idx = -1;
                for (int i = 0; i < 10; ++i) {
                    if (g_touchPoints[i].active) {
                        idx = i;
                        break;
                    }
                }
                if (idx >= 0) {
                    SdlInput_toGamePixels(g_touchPoints[idx].x, g_touchPoints[idx].y, x, y);
                }
                if (SdlMouse::active() != NULL) {
                    SdlMouse::active()->addEvent(SdlMouse::EVENT_BUTTON_UP, x, y,
                        SdlMouse::BUTTON_LEFT, 0, 0, milliseconds(event.tfinger.timestamp));
                }
                g_isDragging = false;
            }
        }
    }
} // namespace

void SdlInput_initAndroid( void )
{
	LOGI("SdlInput_initAndroid: resetting Android input state");

	// The SDL subsystems are started exactly once, by SdlGameEngine::createWindowAndroid's
	// SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD).  Initialising them again here only moved a
	// refcount, and the hints that shape them (touch-to-mouse, the controller database) are read
	// during that SDL_Init - setting them afterwards is too late.  This function owns input state
	// only, so the engine has one initialisation strategy and one owner for each subsystem.
	if (!SDL_WasInit( SDL_INIT_GAMEPAD ))
		LOGW("SDL_INIT_GAMEPAD is not up: gamepads will not be reported (video still runs)");

	// Reset touch state
	for (int i = 0; i < 10; ++i) {
		resetTouchPoint(i);
	}
	g_activeTouchCount = 0;
	g_isPinching = false;
	g_isDragging = false;

	LOGI("SdlInput_initAndroid: done");
}

// Android-specific touch event handling with RTS gesture support
Bool SdlInput_dispatchAndroid( const SDL_Event &event )
{
	switch (event.type) {
		case SDL_EVENT_FINGER_DOWN: {
			int idx = addTouchPoint(event.tfinger.fingerID, event.tfinger.x, event.tfinger.y, event.tfinger.timestamp);
			if (idx >= 0) {
				if (g_activeTouchCount == 1) {
					// First finger - potential drag start or long press
					g_dragStartX = event.tfinger.x;
					g_dragStartY = event.tfinger.y;
					g_longPressTimer = event.tfinger.timestamp;
					g_longPressFingerId = event.tfinger.fingerID;
				} else if (g_activeTouchCount == 2) {
					// Second finger - start pinch tracking
					g_isPinching = false; // Will be initialized on first motion
				}
			}
			// Also let SDL's touch->mouse emulation handle single tap as click
			return TRUE;
		}

		case SDL_EVENT_FINGER_UP: {
			// Check for long press before removing
			if (event.tfinger.fingerID == g_longPressFingerId) {
				Uint64 elapsed = event.tfinger.timestamp - g_longPressTimer;
				if (elapsed > 500000000 && !g_isDragging && !g_isPinching) { // 500ms = long press
					// Long press - could be right-click equivalent
					Int x, y;
					SdlInput_toGamePixels(event.tfinger.x, event.tfinger.y, x, y);
					if (SdlMouse::active() != NULL) {
						SdlMouse::active()->addEvent(SdlMouse::EVENT_BUTTON_DOWN, x, y,
							SdlMouse::BUTTON_RIGHT, 1, 0, milliseconds(event.tfinger.timestamp));
						SdlMouse::active()->addEvent(SdlMouse::EVENT_BUTTON_UP, x, y,
							SdlMouse::BUTTON_RIGHT, 0, 0, milliseconds(event.tfinger.timestamp));
					}
				}
			}
			removeTouchPoint(event.tfinger.fingerID);
			if (g_activeTouchCount == 0) {
				g_isPinching = false;
				g_longPressFingerId = -1;
			}
			return TRUE;
		}

		case SDL_EVENT_FINGER_MOTION: {
			updateTouchPoint(event.tfinger.fingerID, event.tfinger.x, event.tfinger.y, event.tfinger.timestamp);
			
			// Handle pinch-to-zoom (2 fingers)
			if (g_activeTouchCount >= 2) {
				handlePinchGesture(event);
			}
			// Handle single-finger drag (camera movement or selection box)
			else if (g_activeTouchCount == 1) {
				handleDragGesture(event);
			}
			return TRUE;
		}

		case SDL_EVENT_FINGER_CANCELED: {
			removeTouchPoint(event.tfinger.fingerID);
			if (g_activeTouchCount == 0) {
				g_isPinching = false;
				g_isDragging = false;
				g_longPressFingerId = -1;
			}
			return TRUE;
		}

		case SDL_EVENT_GAMEPAD_ADDED:
		case SDL_EVENT_GAMEPAD_REMOVED:
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			LOGI("Gamepad event: type=%d", event.type);
			return FALSE;   // no gamepad mapping yet

		case SDL_EVENT_SENSOR_UPDATE:
			// The accelerometer and gyroscope are unused.
			return FALSE;

		default:
			return FALSE;
	}
}
#endif
