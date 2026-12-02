#!/usr/bin/env bash
# Host regression test for dynamic vertex/index buffer updates and bounds.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$ROOT/GeneralsMD/Code/Libraries/Include" \
    "$HERE/gles_buffer_test.cpp" "$RENDER/GlesResources.cpp" "$RENDER/GlesState.cpp" \
    "$RENDER/GlesTexture.cpp" "$RENDER/PosixResources9.cpp" "$RENDER/PosixImage.cpp" "$RENDER/PosixPixelCodec.cpp" \
    -o "$OUT/gles_buffer_test" || exit 2
"$OUT/gles_buffer_test" || exit 2

# The device's constant, streaming-vertex, flat-index and clear paths need SDL and a GL context,
# so a host build cannot execute them.  Pin the ordering that makes them transactional.
python3 - "$RENDER/GlesDevice9.cpp" <<'PY' || exit 2
import sys

device = open(sys.argv[1], encoding="utf-8").read()

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)

def section(start, end):
    first = device.find(start)
    last = device.find(end, first + 1) if first >= 0 else -1
    if first < 0 or last < 0:
        print("FAIL cannot find section %s .. %s" % (start, end))
        sys.exit(2)
    return device[first:last]

constants = section("bool GlesDevice9::Make_Constant_Buffers()", "bool GlesDevice9::Upload_Constants")
require(constants, "VertexUniformBuffer == 0", "constant creation checks the vertex name")
require(constants, "PixelUniformBuffer == 0", "constant creation checks the pixel name")
require(constants, "Upload_Error(api, \"vertex constant buffer allocation\"",
        "constant creation checks the vertex store")
require(constants, "Upload_Error(api, \"pixel constant buffer allocation\"",
        "constant creation checks the pixel store")

upload = section("bool GlesDevice9::Upload_Constants", "bool GlesDevice9::Ensure_Context")
require(upload, "buffer == 0", "constant upload rejects a missing buffer")
require(upload, "Upload_Error(api, \"constant upload\"", "constant upload checks the store")
if upload.find("valid = true") < upload.find("Upload_Error(api, \"constant upload\""):
    print("FAIL constant upload marks valid before the store is checked")
    sys.exit(2)
require(upload, "valid = false", "a failed constant store invalidates the shadow")

draw = section("RenderResult GlesDevice9::Gpu_Draw", "RenderResult GlesDevice9::Clear")
require(draw, "if (!Bind_Constants(", "a draw refuses a failed constant upload")
require(draw, "GlesResources::Upload_Error(api, \"streaming vertex upload\"",
        "the streaming vertex store is checked")
require(draw, "UpVertexBuffer = 0", "a failed streaming store drops its buffer")
require(draw, "GlesResources::Upload_Error(api, \"flat index upload\"",
        "the flat index store is checked")
require(draw, "FlatIndexBuffer = 0", "a failed flat store drops its buffer")
require(draw, "Size_Multiply(call.PrimitiveCount, 3", "the streaming size is overflow checked")
require(draw, "Size_To_GLsizei(flatOrder.size(), flatCount", "the flat index count is checked")

clear = section("RenderResult GlesDevice9::Clear", "void GlesDevice9::Report_Context_Loss")
full = clear.find("if (count == 0)")
if full < 0 or clear.find("api.Clear(bits);", full) < 0:
    print("FAIL full Clear does not issue glClear")
    sys.exit(2)
if clear.find("Check_Gpu_Error(\"clear\")", full) < 0:
    print("FAIL full Clear does not check the clear error")
    sys.exit(2)
rect = clear[clear.find("} else {", full):]
require(rect, "api.Clear(bits);", "rect Clear issues glClear")
require(rect, "Check_Gpu_Error(\"clear\")", "rect Clear checks the clear error")
require(clear, "count != 0 && rects == NULL", "Clear rejects a missing rectangle array")
require(clear, "count == 0 && rects != NULL", "Clear rejects rectangles for a full clear")
print("OK constant, streaming, flat-index and full/rect clear source checks")
PY
