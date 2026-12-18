#!/usr/bin/env bash
# Regression checks for the fog-of-war path: the backend identity (not the HUD label) selects the
# Shroud depth comparison, the comparison is applied at the draw, and the generated camera-space
# coordinate keeps w = 1 so the Shroud texture matrix's translation reaches the sampler.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
SRC="$ROOT/GeneralsMD/Code/GameEngineDevice/Source"

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

g++ -std=c++17 -Wall -Wextra -Werror \
        -I"$ROOT/GeneralsMD/Code/Libraries/Include" \
        "$HERE/renderer_backend_test.cpp" -o "$TMP/renderer_backend_test" || exit 2
"$TMP/renderer_backend_test" || exit 2

python3 - "$SRC" <<'PY' || exit 2
import os
import sys

src = sys.argv[1]

def read(*parts):
    with open(os.path.join(src, *parts), encoding="utf-8") as handle:
        return handle.read()

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)

def forbid(text, needle, what):
    if needle in text:
        print("FAIL %s: still contains %s" % (what, needle))
        sys.exit(2)

gles = read("PosixDevice", "Render", "GlesEffectStubs.cpp")
require(gles, "RENDERER_BACKEND_GLES", "the GLES backend answers its own identity")

vulkan = read("PosixDevice", "Render", "PosixDevice9.cpp")
require(vulkan, "RENDERER_BACKEND_SDL_GPU", "the SDL_GPU backend answers its own identity")

shader = read("W3DDevice", "GameClient", "W3DShaderManager.cpp")
require(shader, "PosixRenderer_Backend()", "the Shroud rule asks the backend, not a display label")
require(shader, "Renderer_Shroud_Depth_For", "the Shroud depth policy is shared and testable")
require(shader, "Set_DX8_Render_State(D3DRS_ZFUNC,depth)",
        "the selected comparison is applied at the Shroud draw")
forbid(shader, "PosixRenderer_Name()", "the Shroud depth rule no longer reads the HUD name")

program = read("PosixDevice", "Render", "GlesProgramText.cpp")
require(program, "vec4 generated%u = vec4(cameraCoord%u, 1.0);",
        "a generated camera coordinate keeps w = 1 for the texture matrix translation")
forbid(program, "vec4(cameraCoord%u.xy, 1.0, 0.0)", "the shroud coordinate is not padded to w = 0")

for path, what in [
        (("W3DDevice", "GameClient", "W3DShroud.cpp"), "the Shroud source"),
        (("W3DDevice", "GameClient", "W3DShaderManager.cpp"), "the Shroud shader"),
        (("W3DDevice", "GameClient", "HeightMap.cpp"), "the terrain pass"),
        (("PosixDevice", "Render", "GlesDevice9.cpp"), "the GLES draw"),
]:
    require(read(*path), "[GX-FOW]", "%s records the fog-of-war diagnostics" % what)

require(read("PosixDevice", "Render", "GlesDevice9.cpp"), "GLES shroud draw submitted",
        "the GLES draw reports submitted Shroud draws")
require(read("PosixDevice", "Render", "GlesDevice9.cpp"), "GLES shroud draw refused",
        "the GLES draw reports refused Shroud draws")

print("OK fog-of-war source guards passed")
PY
