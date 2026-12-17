#!/usr/bin/env bash
# Source guards for the projected shadow's texture copy.  The copy is a render target read into a
# texture: on a backend that can blit it stays on the GPU, and only a backend that cannot falls back
# to reading the target back.  The check needs no device and no compiler.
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
require(wrapper, "(source_desc.Usage & D3DUSAGE_RENDERTARGET) != 0",
        "only a render target source takes the copy path")
require(wrapper, "CopyRenderTargetRect(pSourceSurface, &gpu_source",
        "the copy asks the backend for a GPU blit first")
require(wrapper, "GetRenderTargetData(pSourceSurface, pSourceSurface)",
        "a backend without the blit still reads the target back")
require(wrapper, "const bool via_d3dx", "the D3DX branch is named once and reused")
require(wrapper, "if (via_d3dx) {", "the copy takes the named branch")
require(wrapper, "[GX-COPY]", "the read-back says once that it ran")

# The blit has to sit in front of the download it replaces, the download has to sit in front of the
# copy it protects, and both have to be inside the Windows guard: Windows D3DX reads the target back
# itself, and there GetRenderTargetData(surface, surface) is invalid.
copy_start = wrapper.index("void DX8Wrapper::_Copy_DX8_Rects(")
copy_end = wrapper.index("IDirect3DBaseTexture9 *", copy_start)
body = wrapper[copy_start:copy_end]
gpu = body.find("CopyRenderTargetRect(pSourceSurface, &gpu_source")
download = body.find("GetRenderTargetData(pSourceSurface, pSourceSurface)")
d3dx = body.find("D3DXLoadSurfaceFromSurface(")
if gpu < 0 or download < 0 or d3dx < 0 or not gpu < download < d3dx:
    print("FAIL the GPU blit, the read-back and the D3DX copy are out of order in _Copy_DX8_Rects")
    sys.exit(2)
if "#if !defined(_WIN32)" not in body[:gpu]:
    print("FAIL the GPU blit and the read-back are not behind the Windows guard")
    sys.exit(2)

shadow = read(dev, "W3DDevice", "GameClient", "Shadow", "W3DProjectedShadow.cpp")
require(shadow, "oldSurface->Copy(0,0,0,0,DEFAULT_RENDER_TARGET_WIDTH,DEFAULT_RENDER_TARGET_HEIGHT,newSurface)",
        "the shadow texture still comes from the render target")

device = read(dev, "PosixDevice", "Render", "GlesDevice9.cpp")
require(device, "RenderResult GlesDevice9::CopyRenderTargetRect(",
        "the GLES device answers the GPU copy")
require(device, "Blit_To_Target(source, source_rect, dest, dest_rect, D3DTEXF_NONE, false)",
        "the copy blits into a texture the device never draws into")
require(device, "Resources->Mark_Uploaded(dest_image)",
        "the blitted texture is not uploaded again from its stale CPU image")

# The copy must keep marking the destination texture dirty, or a managed texture that was written
# through its surface is never uploaded and the projector samples the previous image.
require(wrapper, "AddDirtyRect(&destination_rect)",
        "the D3DX copy marks the destination texture dirty")

print("OK shadow copy guards: GPU blit first, read-back fallback, shadow texture, dirty rect")
PY
