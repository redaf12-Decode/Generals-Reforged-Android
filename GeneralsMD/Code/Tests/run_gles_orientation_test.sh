#!/usr/bin/env bash
# The orientation contract: one effective rotation, applied exactly once, checked with four
# labelled corners in all four quarter turns.  The geometry is pure arithmetic, so it needs no
# SDL, EGL, emulator or device.  The source checks pin the single authority and the device log
# that must name it.
#
# This script is intentionally not wired into the engine's main test run: the picture on a phone
# is still the final check, and this phase could not run one.
#   bash GeneralsMD/Code/Tests/run_gles_orientation_test.sh
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
DEVICE="$RENDER/GlesDevice9.cpp"
VIEWPORT="$RENDER/GlesViewport.h"
MANIFEST="$ROOT/android/app/src/main/AndroidManifest.xml"

fail()
{
        echo "FAIL $1"
        exit 1
}

ok()
{
        echo "OK $1"
}

"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -I"$RENDER" \
        "$HERE/gles_orientation_test.cpp" -o /tmp/gles_orientation_selfcheck.$$ \
        || fail "the orientation test does not compile"
/tmp/gles_orientation_selfcheck.$$ || fail "the orientation rules failed"
rm -f /tmp/gles_orientation_selfcheck.$$
ok "the four corner labels through all four quarter turns"

python3 - "$DEVICE" "$VIEWPORT" "$MANIFEST" <<'PY' || exit 1
import sys

device, viewport, manifest = (open(path, encoding="utf-8").read() for path in sys.argv[1:])

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(1)

def forbid(text, needle, what):
    if needle in text:
        print("FAIL %s: found %s" % (what, needle))
        sys.exit(1)

# One authority: the source decides, the rotation answers from it, the device asks it.
require(viewport, "enum GlesRotationSource", "the rotation source is a named enum")
require(viewport, "inline GlesRotationSource Gles_Rotation_Source", "the source is a pure rule")
require(viewport, "Gles_Surface_Rotation", "the effective rotation is one function")
require(viewport, "switch (Gles_Rotation_Source(", "the rotation answers from the source, not beside it")
require(viewport, "Gles_Rotation_Source_Name", "every source has a name for the log")
require(device, "Gles_Rotation_Source(Parameters.BackBufferWidth", "the device asks the authority")
require(device, "rotation_source=%s", "the surface log names the rotation source")
require(device, "display_natural=%d", "the log names the natural display orientation")
require(device, "display_current=%d", "the log names the current display orientation")
require(device, "SDL_GetNaturalDisplayOrientation", "the natural orientation comes from SDL")
require(device, "SDL_GetCurrentDisplayOrientation", "the current orientation comes from SDL")
require(device, "egl_drawable=%ux%u", "the log names the EGL drawable")
require(device, "window_points=%ux%u", "the log names the SDL window size")
require(device, "sdl_drawable=%ux%u", "the log names the SDL pixel size")

# The offscreen target keeps the logical orientation; the turn belongs to the present.
require(device, "SurfaceRotationApplies = default_framebuffer",
        "the surface rotation applies to the default framebuffer only")
require(device, "SurfaceRotationApplies = false", "render targets are not surface-rotated")
require(device, "Gles_Rotation_Uv_Rect(SurfaceRotation", "the present takes its turn from the same rotation")
require(device, "Gles_Map_Rect_To_Target", "viewport, scissor and clear share one rectangle rule")

# A rotated surface must not take the direct path, even when the rotated canvas equals the logical
# size: that is the portrait-drawable-of-a-landscape-frame case.  The direct path is the else-branch
# of that test, and it is also what a drawable smaller than the frame takes (Gles_Direct_Frame_Usable).
back = device[device.index("GLuint GlesDevice9::Back_Target"):]
back = back[:back.index("void GlesDevice9::Release_Back_Target")]
rotated = back.find("if (SurfaceRotation != 0)")
direct = back.find("Release_Back_Target();")
if rotated < 0 or direct < 0 or rotated > direct:
    print("FAIL the rotation test must come before the direct-path return in Back_Target")
    sys.exit(1)
if "else if (!force_offscreen && backIsRGBA8 && Gl.DefaultFramebufferRGBA8() && defaultDepthUsable" not in back[rotated:direct]:
    print("FAIL the direct path must be the else-branch of the rotation test")
    sys.exit(1)
if "Gles_Direct_Frame_Usable(backWidth, backHeight, drawableWidth, drawableHeight" not in back[rotated:direct]:
    print("FAIL the direct path must be the shared drawable rule, not a private comparison")
    sys.exit(1)

# The game stays a landscape game, and a rotation must not recreate the activity.
require(manifest, 'android:screenOrientation="landscape"', "the game activity stays landscape-locked")
require(manifest, "orientation|screenSize", "a rotation is handled in place, not by recreation")

print("OK the source pins one rotation authority, its log, and the direct-path guard")
PY

ok "GLES orientation source checks"
