#!/usr/bin/env bash
# Source guards for the terrain coverage fixes: the draw window follows the visible ground instead
# of forcing DrawEntireTerrain, the ground plane is in world units, the retail cliff UV adjustment
# is on, and a missing texture is white rather than magenta.  Pure source checks: no GL, no device.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
SRC="$ROOT/GeneralsMD/Code/GameEngineDevice/Source"
WW="$ROOT/GeneralsMD/Code/Libraries/Source/WWVegas"

python3 - "$SRC" "$WW" <<'PY' || exit 2
import os
import re
import sys

src, ww = sys.argv[1], sys.argv[2]

def read(*parts):
    with open(os.path.join(*parts), encoding="utf-8") as handle:
        return handle.read()

def require(text, needle, what):
    if needle not in text:
        print("FAIL %s: missing %r" % (what, needle))
        sys.exit(2)

def forbid(text, needle, what):
    if needle in text:
        print("FAIL %s: still present %r" % (what, needle))
        sys.exit(2)

terrain = read(src, "W3DDevice", "GameClient", "HeightMap.cpp")

# Fix B: the window grows from the projected frustum footprint, bounded by the map.
require(terrain, "[GX-TERRAIN-WINDOW] grow", "the window growth is logged with its cost")
require(terrain, "const Real intersectionZ = m_minHeight;",
        "the ground plane is the map minimum in world units, not a raw 0..255 sample")
require(terrain, "if (rayDirection.Z >= 0.0f) {",
        "a corner ray that never meets the ground is left out of the footprint")
require(terrain, "(m_minHeight - cam.Z) / forward.Z",
        "the first full rebuild centres the window on what the camera looks at")
require(terrain, "needW > m_x || needH > m_y", "growth is driven by the footprint against the buffer")
require(terrain, "m_map->getXExtent()", "the grown width is bounded by the map")
require(terrain, "m_map->getYExtent()", "the grown height is bounded by the map")
require(terrain, "VERTEX_BUFFER_TILE_LENGTH - 1", "the window rounds up to a vertex-buffer tile")
forbid(terrain, "Nothing left to widen", "oversizeTerrain is not a no-op")
require(terrain, "max(m_map->getDrawWidth(), WorldHeightMap::NORMAL_DRAW_WIDTH + 32*tilesToOversize)",
        "the oversize script action never shrinks the current window")
require(terrain, "m_needFullUpdate = false;", "growth does not schedule a second full rebuild")
forbid(terrain, "m_originX += deltaX",
        "the window no longer slides the ring origin that takeTileBounds/tileInView assume is zero")

# Fix B: the retail whole-map switch is a choice again, not the only path.
map = read(src, "W3DDevice", "GameClient", "WorldHeightMap.cpp")
require(map, "if (TheGlobalData && TheGlobalData->m_drawEntireTerrain) {",
        "the constructor honours DrawEntireTerrain instead of always taking the whole map")
require(map, "m_drawWidthX(NORMAL_DRAW_WIDTH)", "the normal draw window is still the default")

# Fix E: the retail old cliff UV adjustment is compiled in, as upstream keeps it.
require(map, "#define DO_OLD_UV", "the old cliff UV adjustment is enabled")
if re.search(r"^//\s*#define DO_OLD_UV", map, re.MULTILINE):
    print("FAIL the old cliff UV adjustment is commented out")
    sys.exit(2)

# Fix A: the missing texture must not tint a MODULATE stage.
missing = read(ww, "WW3D2", "missingtexture.cpp")
require(missing, "MISSING_TEXTURE_PIXEL = 0x7FFFFFFF", "the placeholder is opaque-ish white")
require(missing, "*buffer++=MISSING_TEXTURE_PIXEL;", "the placeholder pixels use the constant")
forbid(missing, "*buffer++=0x7FFF00FF;", "the magenta placeholder is gone")

# Fix C: loose-file lookups match without regard to case; archives fold their keys.
path = read(ww, "WWLib", "posixpath.cpp")
require(path, "match_in(", "loose paths resolve a component without regard to case")
require(path, "fold(", "the case folding is shared by the resolver")
archive = read(os.path.join(src, "..", ".."), "GameEngine", "Source", "Common", "System", "ArchiveFileSystem.cpp")
require(archive, "toLower()", "archive keys are folded to lower case")

# Fix D: the D3D9-shaped device keeps real D3D9 depth defaults and does not approximate stages.
draw = read(src, "PosixDevice", "Render", "PosixDevice9Draw.cpp")
require(draw, "rs[D3DRS_ZENABLE] = Parameters.EnableAutoDepthStencil ? D3DZB_TRUE : D3DZB_FALSE;",
        "ZENABLE defaults to the device's depth buffer, as D3D9 does")
require(draw, "rs[D3DRS_DEPTHBIAS] = 0;", "the depth bias default is zero")
program = read(src, "PosixDevice", "Render", "GlesProgramText.cpp")
require(program, "case D3DTOP_ADDSIGNED:", "ADDSIGNED is translated, not approximated")

print("OK terrain window, ground plane, cliff UV, missing texture and state defaults")
PY
