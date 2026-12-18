#!/usr/bin/env bash
# Source guards for the Phase 14 forensics: the shadow colour/stencil log, the classic-shadow
# A/B switch, the terrain tile counter and the readback session totals.  These are diagnostics,
# not rendering behaviour, so they are checked from the source without compiling the application.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
SRC="$ROOT/GeneralsMD/Code/GameEngineDevice/Source"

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

shadow = read("W3DDevice", "GameClient", "Shadow", "W3DVolumetricShadow.cpp")
require(shadow, "[GX-SHADOW] classic stencil compositing draw",
        "the compositing draw logs its colour and state")
require(shadow, "TheW3DShadowManager->getShadowColor()",
        "the log records the real shadow colour")
require(shadow, "blend=DESTCOLOR*ZERO", "the log records the multiply the shadow runs with")
require(shadow, "classicStencilShadowColour", "the classic multiply substitutes a black map colour")
require(shadow, "DEFAULT_SHADOW_COLOUR", "the substitute is the manager's default colour")
require(shadow, "map_colour=0x%08x", "the log records the stored and drawn colours apart")

passes = read("W3DDevice", "GameClient", "Shadow", "W3DShadow.cpp")
require(passes, "GENERALS_DISABLE_CLASSIC_SHADOWS", "the A/B switch reads its environment variable")
require(passes, "!classicShadowsDisabled && stencilPass == FALSE", "the switch gates the projected shadow")
require(passes, "!stencilShadowsDisabled && stencilPass == TRUE", "the switch gates the volumetric shadow")
require(passes, "m_classicStencilShadows", "ClassicStencilShadows is the ini switch")
require(passes, "[GX-SHADOW] classic shadow pass", "the pass logs whether it is enabled")

terrain = read("W3DDevice", "GameClient", "HeightMap.cpp")
require(terrain, "[GX-TERRAIN-DRAW] tiles drawn=", "the terrain pass logs drawn and culled tiles")

device = read("PosixDevice", "Render", "GlesDevice9.cpp")
require(device, "GLES session readbacks=", "the session summary reports the blocking readback")
require(device, "ReadbackMaxMilliseconds", "the readback keeps its maximum")

shader_manager = read("W3DDevice", "GameClient", "W3DShaderManager.cpp")
require(shader_manager, "shroudDepthCompare", "the shroud pass has a GLES depth-compare rule")
require(shader_manager, "D3DCMP_LESSEQUAL", "the GLES shroud does not require bit-identical depth")
require(shader_manager, "PosixRenderer_Backend", "the rule is limited to the GLES renderer")

program_text = read("PosixDevice", "Render", "GlesProgramText.cpp")
require(program_text, "viewPosition.z", "vertex fog uses D3D9's positive camera-space z")
if "-viewPosition.z" in program_text:
    print("FAIL GlesProgramText.cpp still negates the vertex-fog depth")
    sys.exit(2)
require(program_text, "normal = normalize(mul_rows(NormalTransform", "the lighting normal is normalized like Vulkan")

# The per-draw terrain forensic block (tile windows, pass bounds, stages 0-3 texture resolution,
# per-tile readbacks and anomaly reports) is gone: it ran a branch on every terrain draw and,
# while enabled, resolved stages through Resources->Texture inside the draw, which could upload
# and rebind textures there.  The session summary's readback counters are the only bookkeeping.
if "GlesTrace" in device:
    print("FAIL GlesDevice9.cpp still references the trace system")
    sys.exit(2)
if "Resources->Texture(*posix, refusal)" in device:
    print("FAIL the per-draw terrain block still resolves textures")
    sys.exit(2)

print("OK forensics source guards passed")
PY
