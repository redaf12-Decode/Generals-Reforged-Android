#!/usr/bin/env bash
# The GLES surface-dimension cache: the pure rule that a frame's draws share one read of the
# surface, and the source pins that keep the per-draw query from coming back.
#
# The rule is host-testable because it is pure logic (GlesSurfaceCache.h).  Whether SDL reports the
# panel's real size, and whether a phone's resize event arrives before the next frame, still needs
# a device.  Run from a host checkout:
#   bash GeneralsMD/Code/Tests/run_gles_surface_cache_test.sh
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
DEVICE="$RENDER/GlesDevice9.cpp"
DEVICE_HEADER="$RENDER/GlesDevice9.h"
CACHE="$RENDER/GlesSurfaceCache.h"
SDL_ENGINE="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp"
EVENTS_HEADER="$ROOT/GeneralsMD/Code/GameEngineDevice/Include/SdlDevice/Common/SdlSurfaceEvents.h"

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
        "$HERE/gles_surface_cache_test.cpp" -o /tmp/gles_surface_cache_selfcheck.$$ \
        || fail "the surface-cache test does not compile"
/tmp/gles_surface_cache_selfcheck.$$ || fail "the surface-cache rules failed"
rm -f /tmp/gles_surface_cache_selfcheck.$$
ok "a frame's draws share one read; an event or a recreation reads again"

python3 - "$DEVICE" "$DEVICE_HEADER" "$CACHE" "$SDL_ENGINE" "$EVENTS_HEADER" <<'PY' || exit 1
import sys

device, device_header, cache, sdl_engine, events_header = (
        open(path, encoding="utf-8").read() for path in sys.argv[1:])

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(1)

def forbid(text, needle, what):
    if needle in text:
        print("FAIL %s: found %s" % (what, needle))
        sys.exit(1)

def body(text, start, end):
    index = text.find(start)
    if index < 0:
        print("FAIL cannot find %s" % start)
        sys.exit(1)
    tail = text.find(end, index)
    if tail < 0:
        print("FAIL cannot find the end of %s" % start)
        sys.exit(1)
    return text[index:tail]

# The regression: a draw must not read the surface.  The device reads it at the frame boundary.
draw = body(device, "RenderResult GlesDevice9::Gpu_Draw", "RenderResult GlesDevice9::Clear")
forbid(draw, "Update_Surface_Dimensions", "Gpu_Draw must not read the surface dimensions")
forbid(draw, "SDL_GetWindowSize", "Gpu_Draw must not query SDL for the window")
forbid(draw, "SDL_GetWindowSizeInPixels", "Gpu_Draw must not query SDL for the drawable")
forbid(draw, "Refresh_Drawable_Size", "Gpu_Draw must not query EGL")
forbid(draw, "SDL_GetDisplayForWindow", "Gpu_Draw must not query the display orientation")
require(draw, "if (!FrameInProgress)", "Gpu_Draw validates once per frame, at its first draw")
require(draw, "Ensure_Surface_Dimensions()", "Gpu_Draw uses the cached dimensions")

clear = body(device, "RenderResult GlesDevice9::Clear", "RenderResult GlesDevice9::SetRenderTarget")
forbid(clear, "Update_Surface_Dimensions", "Clear must not read the surface dimensions")
require(clear, "if (!FrameInProgress)", "a frame that begins with a clear validates there")

present = body(device, "RenderResult GlesDevice9::Present", "RenderResult GlesDevice9::Reset")
forbid(present, "Update_Surface_Dimensions", "Present must not read unconditionally")
require(present, "Ensure_Surface_Dimensions()", "Present validates before its blit")
require(present, "FrameInProgress = false", "Present closes the frame")

# Every read goes through the cache, and the cache is dropped by each kind of surface change.
require(device, "bool GlesDevice9::Ensure_Surface_Dimensions()", "the cache check is one function")
require(device, "SdlSurfaceEvents.exchange", "the platform's event counter is consumed")
require(device, "Invalidate_Surface_Dimensions(\"device creation\")", "startup reads once")
require(device, "Invalidate_Surface_Dimensions(\"a re-created context\")", "a new context invalidates")
require(device, "Invalidate_Surface_Dimensions(\"a device reset\")", "a reset invalidates")
require(device_header, "GlesSurfaceCache SurfaceCache", "the cache is a member, not a global")
require(device_header, "bool FrameInProgress", "the frame boundary is tracked")
require(cache, "bool Needs_Refresh() const", "the rule exposes its decision")

# The platform owns the events and nothing else: no backend header is included here.
require(sdl_engine, "std::atomic<unsigned> SdlSurfaceEvents(0)", "the platform defines the counter")
require(sdl_engine, "SDL_EVENT_WINDOW_RESIZED", "a window resize is a surface event")
require(sdl_engine, "SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED", "a pixel-size change is a surface event")
require(sdl_engine, "SDL_EVENT_WINDOW_DISPLAY_CHANGED", "a display change is a surface event")
require(sdl_engine, "SdlSurfaceEvents.fetch_add", "the watcher bumps the counter")
require(events_header, "extern std::atomic<unsigned> SdlSurfaceEvents", "one shared declaration")
forbid(sdl_engine, "GlesDevice9.h", "the platform must not depend on the GLES backend")

print("OK the per-draw surface query is gone and every invalidation path is wired")
PY

ok "GLES surface-cache source checks"
