#!/usr/bin/env bash
# The touch controls' placement aim: the heading is the bearing from the crosshair, where the
# structure stands and where PLACE puts it down, to the finger.  Measured from the press point it
# was measured from the PLACE key in the screen's corner instead, so the ghost could only face the
# directions a thumb reaches from that key.  The gesture itself needs a device; the source pins the
# geometry, and the heading arithmetic is covered by test_gameengine's
# placement_heading_is_the_bearing_of_the_ground_dragged_over.
#   bash GeneralsMD/Code/Tests/run_touch_placement_test.sh
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
GAMEENGINE="$ROOT/GeneralsMD/Code/GameEngine"

python3 - "$GAMEENGINE" <<'PY' || exit 2
import os
import sys

engine = sys.argv[1]


def read(*parts):
    with open(os.path.join(engine, *parts), encoding="utf-8") as handle:
        return handle.read()


def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)


def forbid(text, needle, what):
    if needle in text:
        print("FAIL %s: found %s" % (what, needle))
        sys.exit(2)


touch = read("Source", "GameClient", "TouchControls.cpp")
require(touch, "const ICoord2D pivot = crosshair();",
        "a placement turn is measured from the crosshair")
require(touch, "finger.x - pivot.x",
        "a finger within slop of the pivot holds the heading (no jitter bearing)")
require(touch, "computePlacementAngle( &pivot, &finger )",
        "the crosshair is the pivot the heading is computed from")
forbid(touch, "computePlacementAngle( &grab->from",
        "the press point (the PLACE key) is not the pivot")

ui = read("Source", "GameClient", "InGameUI.cpp")
require(ui, "loc = TouchControls_crosshair();",
        "the ghost stands at the crosshair, where the building will go")
require(ui, "PLACEMENT_TURN_DEAD_ZONE",
        "a drag too short to have a bearing holds the heading")
require(ui, "placementHeading( worldStart, worldEnd",
        "the heading comes from the ground the drag crossed, not the glass")

header = read("Include", "GameClient", "InGameUI.h")
require(header, "static Bool placementHeading(",
        "the heading arithmetic is a pure rule a test can reach")
require(header, "if( v.x * v.x + v.y * v.y <= 1.0e-6f )",
        "a drag with no length has no heading")

print("OK touch placement source guards passed")
PY
