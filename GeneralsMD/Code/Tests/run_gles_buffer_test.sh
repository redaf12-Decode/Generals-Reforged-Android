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

ring = section("bool GlesDevice9::Upload_Constants_Ring", "bool GlesDevice9::Upload_Constants(")
require(ring, "GlesResources::Map_Write(api, GL_UNIFORM_BUFFER, offset", "the constant ring writes unsynchronized")
require(ring, "State.BindUniformRange(slot, buffer, offset", "the constant ring binds the written range")
require(ring, "offset + glBytes > ConstantRingCapacity", "the constant ring orphans only on wrap")
require(constants, "api.BindBufferRange != NULL", "the ring is used only when glBindBufferRange exists")
require(constants, "GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT", "the ring honours the driver offset alignment")
resources_src = open(sys.argv[1].replace("GlesDevice9.cpp", "GlesResources.cpp"), encoding="utf-8").read()
require(resources_src, "storage.nooverwrite() && Write_Unsynchronized(", "NOOVERWRITE appends map unsynchronized")
require(resources_src, "GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | extraFlags", "the map is unsynchronized")

scan = section("bool GlesDevice9::Scan_Indexed_Draw", "bool GlesDevice9::Upload_Index_List")
require(scan, "GlesIndexedDraw::Scan_Indices", "the indexed draw scans the actual indices")
require(scan, "IndexScanVersion == storage.version()", "the index scan cache is version keyed")
require(scan, "IndexScanLifetime == lifetime", "the index scan cache is lifetime keyed")
require(scan, "IndexScanCached", "the index scan result is cached")

upload_index = section("bool GlesDevice9::Upload_Index_List", "bool GlesDevice9::Ensure_Context")
require(upload_index, "BufferData(GL_ELEMENT_ARRAY_BUFFER", "transient index data is stored")
require(upload_index, "Upload_Error(api, operation", "transient index stores are checked")
require(upload_index, "State.ForgetBuffer(failed)", "a failed transient index store drops its binding")

draw = section("RenderResult GlesDevice9::Gpu_Draw", "RenderResult GlesDevice9::Clear")
require(draw, "if (!Bind_Constants(", "a draw refuses a failed constant upload")
require(draw, "GlesResources::Upload_Error(api, \"streaming vertex upload\"",
        "the streaming vertex store is checked")
require(draw, "UpVertexBuffer = 0", "a failed streaming store drops its buffer")
require(draw, "Size_Multiply(reads, stride", "the streaming size is overflow checked for the vertices read")
require(draw, "baseVertexFallback = call.BaseVertex != 0 && api.DrawElementsBaseVertex == NULL",
        "the BaseVertex fallback is selected only when the entry point is absent")
require(draw, "Resources->Buffer_Vertex_Range(indexedVertexBufferLength", "the actual vertex range is checked")
require(draw, "} else if (!baseVertexFallback) {", "the original index buffer is skipped when fallback rewrites")
require(draw, "Upload_Index_List(RewrittenIndexBuffer, baseVertexOrder",
        "the non-flat fallback uploads a rewritten index list")
require(draw, "api.DrawElements(mode, fallbackCount, GL_UNSIGNED_INT, (const void *)(uintptr_t)listOffset)",
        "the fallback draw does not pass BaseVertex again")
require(draw, "api.DrawElementsBaseVertex(mode, drawCount, type, offset, call.BaseVertex)",
        "the native BaseVertex draw keeps the base on the API call")
require(draw, "Upload_Index_List(FlatIndexBuffer, flatOrder", "flat index data is uploaded transactionally")
require(draw, "GlesIndexedDraw::Add_Base_Vertex(flatOrder", "flat fallback applies BaseVertex after reordering")
if "api.DrawElementsBaseVertex(mode, fallbackCount" in draw:
    print("FAIL the fallback draw passes BaseVertex a second time")
    sys.exit(2)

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
