#!/usr/bin/env bash
# Source guards for the projected shadow's texture copy: a render target's CPU image is stale, so a
# D3DX surface copy has to read it back first.  The check needs no device and no compiler.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
LIB="$ROOT/GeneralsMD/Code/Libraries/Source/WWVegas"
DEV="$ROOT/GeneralsMD/Code/GameEngineDevice/Source"

python3 - "$LIB" "$DEV" <<'PY' || exit 2
import sys

lib, dev = sys.argv[1], sys.argv[2]

def read(*parts):
    with open("/".join(parts), encoding="utf-8") as handle:
        return handle.read()

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %s" % (what, needle))
        sys.exit(2)

wrapper = read(lib, "WW3D2", "dx8wrapper.cpp")
require(wrapper, "GetRenderTargetData(pSourceSurface, pSourceSurface)",
        "the surface copy reads a render target source back before D3DX copies it")
require(wrapper, "(source_desc.Usage & D3DUSAGE_RENDERTARGET) != 0",
        "only a render target source is read back")
require(wrapper, "const bool via_d3dx", "the D3DX branch is named once and reused")
require(wrapper, "if (via_d3dx) {", "the copy takes the named branch")
require(wrapper, "[GX-COPY]", "the read-back says once that it ran")

# The read-back has to sit in front of the copy it protects, and inside the Windows guard: Windows
# D3DX reads the target back itself, and there GetRenderTargetData(surface, surface) is invalid.
copy_start = wrapper.index("void DX8Wrapper::_Copy_DX8_Rects(")
copy_end = wrapper.index("IDirect3DBaseTexture9 *", copy_start)
body = wrapper[copy_start:copy_end]
download = body.find("GetRenderTargetData(pSourceSurface, pSourceSurface)")
d3dx = body.find("D3DXLoadSurfaceFromSurface(")
if download < 0 or d3dx < 0 or download > d3dx:
    print("FAIL the read-back must precede the D3DX copy in _Copy_DX8_Rects")
    sys.exit(2)
if "#if !defined(_WIN32)" not in body[:download]:
    print("FAIL the read-back is not behind the Windows guard")
    sys.exit(2)

shadow = read(dev, "W3DDevice", "GameClient", "Shadow", "W3DProjectedShadow.cpp")
require(shadow, "[GX-SHADOW] projected shadow image", "the generated shadow image is reported")
require(shadow, "oldSurface->Copy(0,0,0,0,DEFAULT_RENDER_TARGET_WIDTH,DEFAULT_RENDER_TARGET_HEIGHT,newSurface)",
        "the shadow texture still comes from the render target")
require(shadow, "shadow_desc.Format == WW3D_FORMAT_A8R8G8B8",
        "the image statistics only run on the format they can read")

# The copy must keep marking the destination texture dirty, or a managed texture that was written
# through its surface is never uploaded and the projector samples the previous image.
require(wrapper, "AddDirtyRect(&destination_rect)",
        "the D3DX copy marks the destination texture dirty")

print("OK shadow copy guards: render target read-back, shadow image report, dirty rect")
PY
