#!/usr/bin/env bash
# The twin-thumb keys on a phone.  SdlTouchGesture is the only consumer of a finger event on Android:
# SdlInput hands every finger to it and returns, so the SdlInput touch path never ran and the HUD saw
# no finger at all.  A thumb on ÜRET, İNŞA or HAVA SALDIRISI was read as a battlefield tap at that
# corner, while the stick and the order keys looked like they worked because a tap there happens to
# move or deselect.  These guards pin the routing that fixes it; the gesture itself needs a device.
#   bash GeneralsMD/Code/Tests/run_touch_hud_routing_test.sh
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
GAMEENGINE="$ROOT/GeneralsMD/Code/GameEngine"
DEVICE="$ROOT/GeneralsMD/Code/GameEngineDevice"

python3 - "$GAMEENGINE" "$DEVICE" <<'PY' || exit 2
import os
import sys

engine, device = sys.argv[1], sys.argv[2]


def read(base, *parts):
    with open(os.path.join(base, *parts), encoding="utf-8") as handle:
        return handle.read()


def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)


gesture = read(device, "Source", "SdlDevice", "GameClient", "SdlTouchGesture.cpp")
touch = read(engine, "Source", "GameClient", "TouchControls.cpp")
header = read(engine, "Include", "GameClient", "TouchControls.h")
sdl_input = read(device, "Source", "SdlDevice", "GameClient", "SdlInput.cpp")

require(gesture, '#include "GameClient/TouchControls.h"',
        "the gesture layer must know the controls it routes to")

# A press is offered to the controls before the gesture decides it is a window, a pan or a tap.
require(gesture, "case SDL_EVENT_FINGER_DOWN:\n\t\t{\n\t\t\tif (touchControlDown( event, px, py ))",
        "a finger down asks the controls before the gesture classifies it")

require(gesture, "TouchControls_pointerMove( (Int64)event.tfinger.fingerID",
        "a control finger's motion reaches its key")
require(gesture, "TouchControls_pointerUp( id, (Int)px, (Int)py )",
        "a control finger's lift reaches its key")
require(gesture, "TouchControls_pointerCancel( id )",
        "a canceled touch drops the grab without acting")
require(gesture, "isControlFinger( event.tfinger.fingerID )",
        "control fingers stay out of the pan/pinch state machine")
require(gesture, "void reset( void )",
        "a remembered finger can be dropped when the activity restarts")
require(gesture, "s_controlFingerCount = 0;",
        "reset forgets every control finger")
require(sdl_input, "\tSdlTouch::reset();",
              "resuming the activity forgets the last session's fingers")

require(header, "Bool TouchControls_takesPress( Int x, Int y );",
        "the gesture can ask, without side effects, whether a point is a key")
require(header, "void TouchControls_pointerCancel( Int64 id );",
        "a canceled finger has a path that acts on nothing")

require(touch, "Bool TouchControls_takesPress( Int x, Int y )",
        "the query is implemented")
require(touch, "if (theFan.sticky)\n\t\treturn TRUE;",
        "an open fan owns the whole screen")
require(touch, "if (control == CONTROL_NONE)\n\t\treturn FALSE;",
        "a press that misses every key stays the map's")
require(touch, "void TouchControls_pointerCancel( Int64 id )",
        "the cancel path is implemented")

# An open fan is modal: a press outside it closes it and is not also a map click.
require(touch, "tapOpenFan( x, y );\n\t\taddGrab( id, CONTROL_PLATE, x, y );\n\t\treturn TRUE;",
        "a sticky fan spends the press instead of passing it to the map")

print("OK touch HUD routing source guards passed")
PY
