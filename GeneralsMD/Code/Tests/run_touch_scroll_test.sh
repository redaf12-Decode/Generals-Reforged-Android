#!/usr/bin/env bash
# The phone's scroll bars.  Three things went wrong at once and none of them needs a device to see:
# the list box kept its desktop grabber (21 px square whatever the bar's width) inside a 3 dp bar,
# so a square hung out over the rows; the settings pages answered the wheel and a 4 px tap and
# nothing a finger can do, so a long page could not be scrolled at all; and the touch layer only
# knew list boxes, so no screen could ask a drag to scroll it.
#   bash GeneralsMD/Code/Tests/run_touch_scroll_test.sh
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
GAMEENGINE="$ROOT/GeneralsMD/Code/GameEngine"
DEVICE="$ROOT/GeneralsMD/Code/GameEngineDevice"

python3 - "$GAMEENGINE" "$DEVICE" <<'PY' || exit 2
import os
import re
import sys

engine, device = sys.argv[1], sys.argv[2]


def read(base, *parts):
    with open(os.path.join(base, *parts), encoding="utf-8") as handle:
        return handle.read()


def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)


def forbid(text, needle, what):
    if needle in text:
        print("FAIL %s: found %s" % (what, needle))
        sys.exit(2)


# --- the status bit, and the name table that must agree with it ---------------
window = read(engine, "Include", "GameClient", "GameWindow.h")
statuses = [(name, int(value, 16)) for name, value in
            re.findall(r"WIN_STATUS_(\w+)\s*=\s*0x([0-9A-Fa-f]+)", window)]
# NONE is no status at all and has no name in WindowStatusNames
bits = {}
for index, (name, value) in enumerate([s for s in statuses if s[0] != "NONE"]):
    bits[name] = (index, value)
if "TOUCH_SCROLL" not in bits:
    print("FAIL a screen cannot ask a finger's drag to scroll it: no WIN_STATUS_TOUCH_SCROLL")
    sys.exit(2)
index, value = bits["TOUCH_SCROLL"]
if value != 1 << index:
    print("FAIL WIN_STATUS_TOUCH_SCROLL is bit %d but its value is 0x%08x" % (index, value))
    sys.exit(2)
if value in [v for n, (i, v) in bits.items() if n != "TOUCH_SCROLL"]:
    print("FAIL WIN_STATUS_TOUCH_SCROLL reuses a bit another status holds")
    sys.exit(2)

script = read(engine, "Source", "GameClient", "GUI", "GameWindowManagerScript.cpp")
table = re.search(r"const char \*WindowStatusNames\[\] = \{(.*?)NULL \};", script, re.S)
if table is None:
    print("FAIL WindowStatusNames is gone: the .wnd parser has no names")
    sys.exit(2)
names = re.findall(r'"(\w+)"', table.group(1))
if len(names) != index + 1 or names[index] != "TOUCH_SCROLL":
    print("FAIL WindowStatusNames[%d] is not TOUCH_SCROLL: a saved layout writes the wrong status" % index)
    sys.exit(2)

# --- a list box draws the phone's bar, not the desktop's grabber -------------
listbox = read(engine, "Source", "GameClient", "GUI", "Gadget", "GadgetListBox.cpp")
require(listbox, "GadgetVerticalSliderPhoneBarDraw", "a list's bar is the phone's own figure")
require(listbox, "winGetChild()->winHide( TRUE )",
        "the 21 px desktop grabber is hidden inside the 3 dp bar")
require(listbox, "winSetSize( thin, max( 1, bottom - 4 ) )",
        "the bar is thin, so the rows keep its width")
require(listbox, "if( sData )",
        "a slider that gave up its data is not dereferenced by the finger's scroll")

bar = read(engine, "Source", "GameClient", "GUI", "Gadget", "GadgetVerticalSlider.cpp")
require(bar, "data->displayHeight / data->totalHeight",
        "the thumb is as long as the rows that show")
require(bar, "data->displayPos / max( 1, travel )",
        "the thumb sits where the rows stand, over the whole travel")
require(bar, "data->totalHeight <= data->displayHeight",
        "a list whose every row fits has no bar")

# --- a screen taller than its body follows the finger ------------------------
options = read(engine, "Source", "GameClient", "GUI", "GUICallbacks", "Menus", "OptionsMenu.cpp")
require(options, "optionsPage[ page ]->winSetStatus( WIN_STATUS_TOUCH_SCROLL )",
        "an options page asks for the finger's drag")
require(options, "if( msg == GWM_TOUCH_SCROLL )",
        "an options page scrolls by the drag it is handed")
require(options, "min( p.flow.maxScroll, p.scroll + board )",
        "the drag cannot scroll a page past its last row")
require(options, "TouchUI_dp( 28 )",
        "the page's thumb is a finger long, and its track a finger wide")

# --- the map picker's grid scrolls itself, not its hidden rows --------------
picker = read(engine, "Source", "GameClient", "GUI", "MapPicker.cpp")
require(picker, "WIN_STATUS_TOUCH_SCROLL",
        "the map picker asks the touch layer to scroll its grid")
require(picker, "case GWM_TOUCH_SCROLL:",
        "the map picker scrolls by the finger's pixels")
require(picker, "grooveHitLeft",
        "the picker's track has a finger's hit area")

manager = read(engine, "Source", "GameClient", "GUI", "GameWindowManager.cpp")
require(manager, "BitTest( list->winGetStatus(), WIN_STATUS_TOUCH_SCROLL )",
        "a self-scrolling list gets the drag, not GadgetListBoxScrollPixels")
require(manager, "winSendInputMsg( list, GWM_TOUCH_SCROLL",
        "the map grid is handed the finger's pixels")

# --- the touch layer hands the drag to the surface --------------------------
touch = read(device, "Source", "SdlDevice", "GameClient", "SdlTouchGesture.cpp")
require(touch, "BitTest(w->winGetStatus(), WIN_STATUS_TOUCH_SCROLL)",
        "a drag finds a screen that asked to be scrolled")
require(touch, "winSendInputMsg(surface, GWM_TOUCH_SCROLL",
        "the drag is handed over as GWM_TOUCH_SCROLL, the pixels it moved")
require(touch, "s_touch.scrollLastY - py",
        "a screen that scrolls itself is told each step the finger took")
require(touch, "if (s_touch.scrollRows)",
        "only a list box is told its drag began and ended")
forbid(touch, "listBoxAt(",
        "the layer no longer knows list boxes alone")

print("OK touch scroll source guards passed")
PY
