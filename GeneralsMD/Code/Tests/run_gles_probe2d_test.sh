#!/usr/bin/env bash
# Host tests for the 2D cases the graphics test draws.
#
# The plan and its verdict are pure geometry and arithmetic over a pixel buffer: which pixels a
# filled progress bar promises, where an outline is and is not, what a half-transparent quad blends
# to, and which pixel a failed read-back names.  Checking them here means the device run is a
# confirmation, not the only evidence.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" \
    "$HERE/gles_probe2d_test.cpp" "$RENDER/GlesProbe2D.cpp" -o "$OUT/gles_probe2d_test" || exit 2
"$OUT/gles_probe2d_test" || exit 2

# Presentation alpha is not part of the 2D plan, but the 2D cases end up in the default framebuffer.
# Pin the one rule that keeps a transparent frame from reaching the compositor, and the actual
# EGLConfig readback that decides whether there is an alpha channel to clear.
DEVICE="$RENDER/GlesDevice9.cpp"
CONTEXT="$RENDER/GlesContext.cpp"
CONTEXT_HEADER="$RENDER/GlesContext.h"
python3 - "$DEVICE" "$CONTEXT" "$CONTEXT_HEADER" <<'PY' || exit 2
import sys

device, context, context_header = (open(path, encoding="utf-8").read() for path in sys.argv[1:])

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)

require(device, "Make_Default_Opaque", "presentation makes the default framebuffer opaque")
require(device, "GL_ALPHA_BITS", "the alpha rule reads the actual default framebuffer")
require(device, "ClearColor(0.0f, 0.0f, 0.0f, 1.0f)", "the opaque present clears alpha to 1")
require(device, "Make_Default_Opaque();", "Present calls the alpha rule after composing")
require(context, "SDL_GL_GetAttribute", "the actual EGLConfig is read, not assumed")
require(context_header, "DefaultFramebufferRGBA8", "the format verdict is named")
require(context, "SDL_GL_ALPHA_SIZE", "alpha is requested explicitly")
print("OK presentation alpha and the actual EGLConfig are pinned")
PY
