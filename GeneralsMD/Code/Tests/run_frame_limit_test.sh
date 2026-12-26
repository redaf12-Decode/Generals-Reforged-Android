#!/usr/bin/env bash
#	Copyright 2026 İlyas Akın
#	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#	This program is free software: you can redistribute it and/or modify
#	it under the terms of the GNU General Public License as published by
#	the Free Software Foundation, either version 3 of the License, or
#	(at your option) any later version.
#
#	This program is distributed in the hope that it will be useful,
#	but WITHOUT ANY WARRANTY; without even the implied warranty of
#	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#	GNU General Public License for more details.
#
#	You should have received a copy of the GNU General Public License
#	along with this program.  If not, see <http://www.gnu.org/licenses/>.
# Host tests for the picture limit, and for the two things that broke it or paid for nothing.
#
# What is checked, none of which needs a display or a device:
#
#   1. the rule itself - Common/PictureRate.h, compiled and run against the catalogue's real numbers;
#   2. that the limit is applied once, in the engine's loop, outside the pass: both renderers present
#      inside GameEngine::update() and come back here, so one wait covers GLES and SDL_GPU/Vulkan;
#   3. that neither device kept a second cap of its own.  The GLES device had one (a hard 60), which
#      is why FrameRateLimit=Off and -noFPSLimit ran at 60 on GLES only, and the probe had to switch
#      it off by environment variable to measure the device at all;
#   4. that the Vulkan frame no longer copies the whole picture into a front buffer every Present:
#      D3D9's only GetFrontBufferData caller, WW3D::Make_Screen_Shot, is Windows-only, so that copy
#      was a full read and write of the frame (25 MB at 2640x1200) for a query nothing could ask;
#   5. that the app gets the phone's picture rows without -touch.  It draws its own touch layer, so it
#      never passes -touch, and while the phone's rules were keyed on that flag alone the app offered the
#      desktop's eight rates and held no cap at all - the reason this session was asked for 60 and 30.
#
# A source check cannot see a device, but it can see a rule that only holds on one backend, and that
# is what this session got wrong twice.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
ENGINE="$ROOT/GeneralsMD/Code/GameEngine/Source/Common"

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

echo "== the picture-rate rule =="
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror \
        -I"$ROOT/GeneralsMD/Code/Tests" -I"$ROOT/GeneralsMD/Code/GameEngine/Include" \
        "$HERE/test_picture_rate.cpp" "$HERE/test_main.cpp" -o "$OUT/test_picture_rate" || exit 2
"$OUT/test_picture_rate" || exit 2

echo "== the loop is where the limit is =="
want "$ENGINE/GameEngine.cpp" 'static Int renderCapFramesPerSecond( Int logicFps )' \
        "the engine still has the picture cap"
want "$ENGINE/GameEngine.cpp" 'return Picture_Rate_For( limit );' \
        "the cap is the shared rule, not a private copy"
want "$ENGINE/GameEngine.cpp" 'limit.optionFps = frameRateLimitForLevel( TheGlobalData->m_frameRateLimit );' \
        "the cap reads the player's FrameRateLimit row"
want "$ENGINE/GameEngine.cpp" 'limit.noCap = TheGlobalData->m_noFrameRateCap;' \
        "the cap still honours -noFPSLimit"
want "$ENGINE/GameEngine.cpp" 'waitForRenderCap( m_maxFPS );' \
        "the wait is applied in the loop, after the pass that presented"

echo "== both backends present inside that pass =="
want "$RENDER/GlesDevice9.cpp" 'RenderResult GlesDevice9::Present(' \
        "the GLES device has its present, so the loop's cap covers it"
want "$RENDER/SdlGpuFrame.cpp" 'bool SdlGpuFrame::Present(const uint16_t (*ramp)[256])' \
        "the SDL_GPU/Vulkan frame has its present, so the loop's cap covers it"

echo "== no device holds a second cap =="
reject "$RENDER/GlesDevice9.cpp" 'ZH_GLES_FPS_CAP' \
        "the GLES device has no rate switch of its own"
reject "$RENDER/GlesDevice9.cpp" 'SDL_DelayPrecise' \
        "the GLES present path does not sleep to a rate the engine already holds"
reject "$RENDER/GlesDevice9.h" 'Pace_Present' \
        "the GLES pacer is gone, not only unused"
reject "$RENDER/GraphicsProbe.cpp" 'ZH_GLES_FPS_CAP' \
        "the probe no longer has to disable a device cap to measure the device"

echo "== the Vulkan frame makes no front copy =="
reject "$RENDER/SdlGpuFrame.cpp" 'Copy_To_Front' \
        "Present submits the batch only; the picture is not copied for a query nothing asks"
reject "$RENDER/SdlGpuFrame.h" 'FrontCopy' \
        "there is no front texture allocated either"
reject "$RENDER/PosixDevice9.cpp" 'Gpu->Front_Copy()' \
        "GetFrontBufferData reads the back buffer, which still holds the presented picture"
want "$RENDER/PosixDevice9.cpp" 'Gpu->Read_Back(Gpu->Back_Buffer(), width, height, presented)' \
        "the front-buffer query reads the frame the back buffer holds"

echo "== the app is a phone without -touch =="
cat > "$OUT/phone_options.cpp" <<'EOF'
#include "Common/OptionsCatalog.h"
int main( void )
{
        if( phoneBuildIsAPhone() != ( EXPECT_PHONE_BUILD != 0 ) ) return 1;
        if( phoneOptionsOn( FALSE, FALSE ) != FALSE ) return 2;
        if( phoneOptionsOn( FALSE, TRUE ) != TRUE ) return 3;
        if( phoneOptionsOn( TRUE, FALSE ) != TRUE ) return 4;
        if( phoneOptionsOn( TRUE, TRUE ) != TRUE ) return 5;
        return 0;
}
EOF
# Lib/BaseType.h carries MSVC's #pragma warning, which GCC reports as unknown
PHONE_INC=(-I"$ROOT/GeneralsMD/Code/GameEngine/Include" -I"$ROOT/GeneralsMD/Code/Libraries/Include"
        -Wno-unknown-pragmas)
"$CXX" -std=c++17 -Wall -Wextra -Werror "${PHONE_INC[@]}" -DEXPECT_PHONE_BUILD=0 \
        "$OUT/phone_options.cpp" -o "$OUT/phone_desktop" || exit 2
"$OUT/phone_desktop" || { echo "FAIL: a desktop build is no phone" >&2; fail=1; }
"$CXX" -std=c++17 -Wall -Wextra -Werror "${PHONE_INC[@]}" -DZH_PLATFORM_ANDROID -DEXPECT_PHONE_BUILD=1 \
        "$OUT/phone_options.cpp" -o "$OUT/phone_app" || exit 2
"$OUT/phone_app" || { echo "FAIL: the Android build is a phone" >&2; fail=1; }

want "$ENGINE/OptionsCatalog.cpp" 'return phoneOptionsOn( phoneBuildIsAPhone(), TheGlobalData != NULL && TheGlobalData->m_touchControls );' \
        "the run's phone answer is the build's or -touch's"
want "$ENGINE/OptionsCatalog.cpp" 'if( phoneOptionsThisRun() )' \
        "the picture box is the phone's two rows wherever the phone's settings hold"
want "$ENGINE/OptionsCatalog.cpp" 'data->m_frameRateLimit != FRAME_RATE_LIMIT_30' \
        "the 60 cap holds on a phone, and only 30 may replace it"
want "$ENGINE/OptionsCatalog.cpp" 'if( TheWritableGlobalData == NULL || !phone )' \
        "the whole phone profile answers to the run, not to the twin thumbs"
want "$ENGINE/OptionsCatalog.cpp" 'forcePhoneOptionsFor( phoneOptionsThisRun() );' \
        "and forcePhoneOptions is that call with the run's answer"
want "$ENGINE/GlobalData.cpp" 'forcePhoneOptions();' \
        "the profile is applied while Options.ini is parsed, before the command line"
want "$ENGINE/GameLOD.cpp" 'forcePhoneOptions();' \
        "and again after the preset and the command line"

if [ "$fail" != 0 ]; then
        echo "frame limit checks failed" >&2
        exit 1
fi
echo "frame limit checks passed"
