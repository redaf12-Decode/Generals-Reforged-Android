#!/usr/bin/env bash
#       Copyright 2026 İlyas Akın
#       Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#       This program is free software: you can redistribute it and/or modify
#       it under the terms of the GNU General Public License as published by
#       the Free Software Foundation, either version 3 of the License, or
#       (at your option) any later version.
#
#       This program is distributed in the hope that it will be useful,
#       but WITHOUT ANY WARRANTY; without even the implied warranty of
#       MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#       GNU General Public License for more details.
#
#       You should have received a copy of the GNU General Public License
#       along with this program.  If not, see <http://www.gnu.org/licenses/>.
# Host tests for the camera's zoom limits: the launcher's two rows, and the four places in the engine
# that have to honour them.
#
# What is checked, none of which needs a device or a match:
#
#   1. the rule itself - GameClient/View.h's View_zoomCeilingFor/View_zoomInLimitFor, compiled and run
#      against the retail numbers (MaxCameraHeight 310, MinCameraHeight 100, a map framed at 310);
#   2. that 100% is exactly what the game did before the switches existed - the reason a default
#      install's command line and camera still look the same;
#   3. that both switches exist, are parsed, and are clamped.  A percentage typed by hand must not put
#      the camera in orbit or against the ground;
#   4. that every path the player's own zoom takes ends at one of those limits: the wheel and the
#      keys (setHeightAboveGround), StartAtMaxZoom (setZoomToMax), the scroll cutoff in update(), and
#      the touch pinch in the SDL gesture layer, which used the map's height directly;
#   5. that the launcher's Java sends the same two switch names the engine's table reads.
#
# The rule is in a header, but the call sites are not: a limit that only exists in View.h and never
# reaches setHeightAboveGround is the bug this file exists to catch, and it cannot be seen from a
# compiled table of numbers.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
ENGINE="$ROOT/GeneralsMD/Code/GameEngine"
DEVICE="$ROOT/GeneralsMD/Code/GameEngineDevice"
WW="$ROOT/GeneralsMD/Code/Libraries/Source/WWVegas"
LAUNCHER="$ROOT/android/app/src/main/java/com/ports/zerohourreforged"

CXX=${CXX:-c++}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

fail=0
want() {  # want <file> <fixed string> <what it proves>
        if grep -qF -- "$2" "$1"; then
                return 0
        fi
        echo "FAIL: $3" >&2
        echo "      $1 does not contain: $2" >&2
        fail=1
}
reject() {  # reject <file> <fixed string> <why it must not be there>
        if ! grep -qF -- "$2" "$1"; then
                return 0
        fi
        echo "FAIL: $3" >&2
        echo "      $1 still contains: $2" >&2
        fail=1
}

echo "== the camera's two limits =="
# The engine's own headers are compiled here as they are in the build: they carry MSVC pragmas and
# unused parameters that a strict -Werror would turn into errors about the engine, not about this test.
"$CXX" -std=c++17 -O1 -Wall -Wno-unused-parameter -Wno-unknown-pragmas -Wno-format-security \
        -I"$HERE" \
        -I"$ENGINE/Include" -I"$ENGINE/Include/Precompiled" \
        -I"$DEVICE/Include" \
        -I"$ROOT/GeneralsMD/Code/Libraries/Include" \
        -I"$WW" -I"$WW/WW3D2" -I"$WW/WWLib" -I"$WW/WWMath" \
        "$HERE/test_camera_limits.cpp" "$HERE/test_main.cpp" -o "$OUT/test_camera_limits" || exit 2
"$OUT/test_camera_limits" || exit 2

echo "== the switches reach GlobalData, and are clamped =="
want "$ENGINE/Include/Common/GlobalData.h" 'Real m_cameraZoomOutPercent;' \
        "GlobalData still carries the zoom-out percentage"
want "$ENGINE/Include/Common/GlobalData.h" 'Real m_cameraZoomInPercent;' \
        "GlobalData still carries the zoom-in percentage"
want "$ENGINE/Source/Common/GlobalData.cpp" 'm_cameraZoomOutPercent = 0.0f;' \
        "a run without the switches starts at the game's own limits"
want "$ENGINE/Source/Common/GlobalData.cpp" 'm_cameraZoomInPercent = 0.0f;' \
        "a run without the switches starts at the game's own limits"
want "$ENGINE/Source/Common/CommandLine.cpp" '{ "-cameraZoomOut", parseCameraZoomOut }' \
        "-cameraZoomOut is in the engine's switch table"
want "$ENGINE/Source/Common/CommandLine.cpp" '{ "-cameraZoomIn", parseCameraZoomIn }' \
        "-cameraZoomIn is in the engine's switch table"
want "$ENGINE/Source/Common/CommandLine.cpp" 'percent < 25.0f || percent > 400.0f' \
        "a mistyped percentage is clamped instead of trusted"

echo "== View reads the percentages and owns the limits =="
want "$ENGINE/Source/GameClient/View.cpp" 'm_zoomOutPercent = TheGlobalData->m_cameraZoomOutPercent;' \
        "the view takes the zoom-out percentage"
want "$ENGINE/Source/GameClient/View.cpp" 'View_zoomInLimitFor( TheGlobalData->m_minCameraHeight, m_zoomInPercent )' \
        "the view's closest height is scaled by the zoom-in percentage"
want "$ENGINE/Source/GameClient/View.cpp" 'if( m_minHeightAboveGround >= m_maxHeightAboveGround )' \
        "a zoom-in cap that would trap the camera outside the framing falls back to the game's own floor"
want "$ENGINE/Include/GameClient/View.h" 'virtual Real getZoomOutLimit( void ) const' \
        "the wheel limit has one owner"
want "$ENGINE/Include/GameClient/View.h" 'virtual Real getTouchZoomOutLimit( void ) const' \
        "the pinch limit has one owner"

echo "== every path the player's zoom takes ends at a limit =="
want "$DEVICE/Source/W3DDevice/GameClient/W3DView.cpp" 'if (m_heightAboveGround > getZoomOutLimit())' \
        "the wheel and the zoom keys stop at the capped ceiling"
want "$DEVICE/Source/W3DDevice/GameClient/W3DView.cpp" 'setZoomToHeight( m_zoomLimited ? getZoomOutLimit() : m_maxHeightAboveGround );' \
        "StartAtMaxZoom opens at the capped ceiling"
want "$DEVICE/Source/W3DDevice/GameClient/W3DView.cpp" 'm_currentHeightAboveGround > getZoomOutLimit()' \
        "the scroll cutoff settles inside the capped ceiling"
reject "$DEVICE/Source/W3DDevice/GameClient/W3DView.cpp" 'm_maxHeightAboveGround * ZOOM_OUT_LIMIT_FACTOR' \
        "no call site stretches the ceiling by the constant behind the cap's back"
want "$DEVICE/Source/SdlDevice/GameClient/SdlTouchGesture.cpp" 'TheTacticalView->getTouchZoomOutLimit()' \
        "the touch pinch stops at the capped ceiling"
reject "$DEVICE/Source/SdlDevice/GameClient/SdlTouchGesture.cpp" 'const Real maxHeight = TheTacticalView->getMaxHeightAboveGround();' \
        "the pinch no longer ignores the launcher's cap"

echo "== the launcher sends what the engine reads =="
want "$LAUNCHER/LaunchArguments.java" 'CAMERA_ZOOM_OUT_OPTION = "-cameraZoomOut"' \
        "the launcher names -cameraZoomOut"
want "$LAUNCHER/LaunchArguments.java" 'CAMERA_ZOOM_IN_OPTION = "-cameraZoomIn"' \
        "the launcher names -cameraZoomIn"
want "$LAUNCHER/CameraLimits.java" 'public static final int ZOOM_OUT_MIN = 100;' \
        "the launcher offers no zoom-out cap under the map's framing"
want "$LAUNCHER/CameraLimits.java" 'public static final int ZOOM_IN_MIN = 50;' \
        "the zoom-in row can go the other way as well"
for percent in 300; do
        want "$LAUNCHER/CameraLimits.java" "public static final int ZOOM_OUT_MAX = $percent;" \
                "the launcher's top stays inside the engine's clamp"
done

if [ "$fail" -ne 0 ]; then
        echo "camera limit tests failed" >&2
        exit 1
fi
echo "OK: the camera's limits hold on every path the player's own zoom takes"
