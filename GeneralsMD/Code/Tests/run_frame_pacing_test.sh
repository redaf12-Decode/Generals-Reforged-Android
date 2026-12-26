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
# Host tests for the frame pacer, and for the wiring that makes it the only wait in the loop.
#
# What is checked, none of which needs a display or a device:
#
#   1. the schedule itself - Common/FramePacer.cpp, driven by a virtual clock and a model of the display,
#      on a 60 Hz, a 90 Hz and a 120 Hz panel at 30 and 60 pictures a second: the delivered interval, the
#      tails, the variance, and the count of missed slots;
#   2. that the grid does not drift - 1e9/144 ns is not a whole number and a hundred thousand pictures must
#      still add up to exactly 1e9 * N / 144;
#   3. that a pass which overruns drops its backlog instead of paying it back in a burst;
#   4. that a rate picked in the Options page mid-match starts a new grid, and that a resume after minutes in
#      the background inherits nothing;
#   5. that uncapped (-noFPSLimit, -turbo, -headless, a fast replay) never sleeps and never spins;
#   6. that a cap above the panel's rate yields to the panel rather than asking for a slot that cannot exist;
#   7. that the spin - the part that costs battery - is bounded by the margin the machine needs and not by
#      the picture;
#   8. that the wait exists once: the engine's loop asks the pacer and holds no clock loop of its own, and
#      both devices report how long their present blocked so the cap cannot wait on top of VSync.
#
# A source check cannot see a device, but it can see a second limiter, and that is the defect this file is
# here to keep out: the GLES device held a hard 60 of its own, and the engine's wait would have stacked on
# top of the display's if the present's block had not been reported.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
ENGINE="$ROOT/GeneralsMD/Code/GameEngine/Source/Common"
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
SDLDEVICE="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common"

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

echo "== the schedule, on a clock that is not the machine's =="
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror \
        -I"$ROOT/GeneralsMD/Code/Tests" -I"$ROOT/GeneralsMD/Code/GameEngine/Include" \
        "$HERE/test_frame_pacing.cpp" "$HERE/test_main.cpp" \
        "$ROOT/GeneralsMD/Code/GameEngine/Source/Common/FramePacer.cpp" \
        -o "$OUT/test_frame_pacing" || exit 2
"$OUT/test_frame_pacing" || exit 2

echo "== the loop asks the pacer, and waits nowhere else =="
want "$ENGINE/GameEngine.cpp" 'FramePacer_WaitForNextPicture( fps,' \
        "the cap's wait is the pacer's"
want "$ENGINE/GameEngine.cpp" 'return Picture_Rate_For( limit );' \
        "the rate the pacer is given is still the one shared rule"
want "$ENGINE/GameEngine.cpp" 'TheNetwork->serviceSockets();' \
        "a network match's socket is still serviced through the wait"
want "$ENGINE/GameEngine.cpp" 'waitForRenderCap( m_maxFPS );' \
        "the wait is applied in the loop, after the pass that presented"
want "$ENGINE/GameEngine.cpp" 'FramePacer_SetLog( logFramePacingLine );' \
        "the pacing report reaches the log"
want "$ENGINE/GameEngine.cpp" 'FramePacer_Tick();' \
        "and it is emitted on the loop's own tick"
reject "$ENGINE/GameEngine.cpp" 'while (Clock_Ticks() < deadline)' \
        "the engine holds no clock loop of its own: one authority"
reject "$ENGINE/GameEngine.cpp" 's_nextPicture' \
        "the old private grid is gone, not only unused"
reject "$ENGINE/GameEngine.cpp" 'sleepForTicks' \
        "and so is the sleep that served it"

echo "== both devices say how long their present blocked =="
want "$RENDER/GlesDevice9.cpp" 'FramePacer_NotePresent(' \
        "the GLES swap's block reaches the pacer"
want "$RENDER/GlesDevice9.cpp" 'FramePacer_NoteNoPresent();' \
        "a frame with no surface is not counted as paced"
want "$RENDER/SdlGpuFrame.cpp" 'FramePacer_NotePresent(acquire_ms);' \
        "the SDL_GPU swapchain wait reaches the pacer"
want "$RENDER/SdlGpuFrame.cpp" 'FramePacer_NoteNoPresent();' \
        "and a frame that reached no display is not counted as paced"
reject "$RENDER/GlesDevice9.cpp" 'ZH_GLES_FPS_CAP' \
        "there is still no device-side rate"
reject "$RENDER/SdlGpuFrame.cpp" 'ZH_GLES_FPS_CAP' \
        "on either backend"

echo "== the schedule is dropped when it stops meaning anything =="
want "$SDLDEVICE/SdlGameEngine.cpp" 'FramePacer_ResetTiming( "the app went to the background" );' \
        "a pause ends the grid"
want "$SDLDEVICE/SdlGameEngine.cpp" 'FramePacer_ResetTiming( "the app came back to the foreground" );' \
        "and so does the resume"
want "$SDLDEVICE/SdlGameEngine.cpp" 'FramePacer_ResetTiming( "the display changed" );' \
        "a display change ends it too"
want "$SDLDEVICE/SdlGameEngine.cpp" 'FramePacer_SetDisplayRefresh( hz > 0.0 ? hz : 0.0 );' \
        "the panel's rate is published, and 0 when SDL will not answer"
want "$ENGINE/FramePacer.cpp" 'reset( "the rate changed" );' \
        "a rate change starts a new grid"

echo "== the report names what a stutter came from =="
for metric in 'p50' 'p95' 'p99' 'var ' 'cpu ' 'present ' 'wait ' 'missed' 'late start' 'late present' 'display '; do
        want "$ENGINE/FramePacer.cpp" "$metric" \
                "the pacing report still reports $metric"
done

if [ "$fail" -ne 0 ]; then
        echo "frame pacing: FAILED" >&2
        exit 1
fi
echo "frame pacing: ok"
