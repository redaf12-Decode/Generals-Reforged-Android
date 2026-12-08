#!/usr/bin/env bash
# Host tests for the fixed-function constant memo and the draw-category counters.
#
# The memo is pure arithmetic over a state serial, so it is checked here.  The serial is only
# correct when every setter that feeds Build_Constants bumps it; those call sites are checked from
# the source because the device itself needs a GL context and cannot run on the host.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" \
    "$HERE/gles_constant_cache_test.cpp" -o "$OUT/gles_constant_cache_test" || exit 2
"$OUT/gles_constant_cache_test" || exit 2

python3 - "$RENDER" <<'PY' || exit 2
import os
import sys

render = sys.argv[1]

def read(name):
    with open(os.path.join(render, name), encoding="utf-8") as handle:
        return handle.read()

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)

device = read("GlesDevice9.cpp")
require(device, "ConstantMemo.Needs_Vertex(serial)", "the draw asks the memo about the vertex half")
require(device, "ConstantMemo.Needs_Pixel(serial)", "the draw asks the memo about the pixel half")
require(device, "ConstantMemo.Built(buildVertex, buildPixel, serial)",
        "the draw records exactly the halves it built")
require(device, "ConstantMemo.Invalidate()", "a reset or constant-buffer rebuild invalidates the memo")
require(device, "CachedVertexConstants", "the vertex block is stored for reuse")
require(device, "CachedPixelConstants", "the pixel block is stored for reuse")
require(device, "GLES session draw categories terrain=",
        "the session summary splits the draws it could not previously attribute")
require(device, "TerrainDraws", "terrain draws are counted")
require(device, "ModelDraws", "model draws are counted")
require(device, "WaterDraws", "water draws are counted")
require(device, "ShadowDraws", "sun-capture draws are counted")
require(device, "UiDraws", "interface draws are counted")

base = read("PosixDevice9.cpp")
for setter in ("SetTransform", "SetViewport", "SetMaterial", "SetLight", "LightEnable", "SetRenderState"):
    start = base.find("RenderResult PosixDevice9::" + setter + "(")
    end = base.find("\n}", start)
    if start < 0 or end < 0:
        print("FAIL cannot find %s" % setter)
        sys.exit(2)
    if "Touch_Constants()" not in base[start:end]:
        print("FAIL %s does not invalidate the constant memo" % setter)
        sys.exit(2)

lighting = read("PosixDevice9Lighting.cpp")
start = lighting.find("void PosixDevice9::Set_Light_Environments(")
end = lighting.find("\n}", start)
if start < 0 or end < 0 or "Touch_Constants()" not in lighting[start:end]:
    print("FAIL Set_Light_Environments does not invalidate the constant memo")
    sys.exit(2)

# A new render target 0 resets the viewport directly.  That reset must invalidate the memo here:
# the caller's SetViewport that follows repeats the same rectangle, and a redundant setter leaves
# the serial alone, so without this the block keeps the previous target's ViewportInverse.
device_resources = read("PosixDevice9Resources.cpp")
start = device_resources.find("RenderResult PosixDevice9::SetRenderTarget(")
end = device_resources.find("\n}", start)
if start < 0 or end < 0 or "Touch_Constants()" not in device_resources[start:end]:
    print("FAIL SetRenderTarget does not invalidate the constant memo after resetting the viewport")
    sys.exit(2)

sun = read("PosixDevice9SunShadow.cpp")
if sun.count("Touch_Constants()") < 2:
    print("FAIL the sun capture's viewport change does not invalidate the constant memo")
    sys.exit(2)

resources = read("GlesResources.cpp")
require(resources, "trackContents", "dynamic buffer uploads are content checked")
require(resources, "entry.Shadow", "the last uploaded dynamic bytes are kept")
print("OK constant memo, setter invalidation and draw-category source checks")
PY
