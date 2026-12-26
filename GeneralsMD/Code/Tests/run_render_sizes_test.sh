#!/usr/bin/env bash
#	Copyright 2026 İlyas Akın
#	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#	This program is free software: you can redistribute it and/or modify
#	it under the terms of the GNU General Public License as published by
#	the Free Software Foundation, either version 3 of the License, or
#	(at your option) any later version.
#
#	This program is distributed in the hope that it will be useful,
#	but WITHOUT ANY WARRANTY; without even the implied warranty of
#	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#	GNU General Public License for more details.
#
#	You should have received a copy of the GNU General Public License
#	along with this program.  If not, see <http://www.gnu.org/licenses/>.
# Host tests for the render sizes: one list, offered by the launcher and by the game.
#
# A player picks a size in the launcher's Graphics page and the game draws it.  That promise is kept
# by four things, none of which needs a device:
#
#   1. the table itself - GameEngine/Include/Common/RenderSizes.h, compiled and run: every size at
#      least the floor the .wnd layouts were drawn at, smallest first, none twice;
#   2. that the game offers the table back: SdlDisplays.cpp's phone branch adds it, because a phone's
#      display reports one size (and SDL may report none, which left the options menu listing nothing
#      but the 800x600 floor while the game drew another size);
#   3. that the adapter enumerates it (PosixDirect3D9), with no second table to drift from it;
#   4. that a size on the list is drawn as asked - SdlGameEngine's 1080-line cap is for the panel's
#      own size, which is what Automatic asks for, and must not shrink a size the player chose.
#
# And that the launcher and the engine still hold the same list: the Java in
# android/.../DisplayResolution.java, the labels the Kotlin draws for each mode, and the two
# strings.xml files.  A size added on one side alone is a choice the other cannot show - which is
# the bug this file exists to catch.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
ENGINE="$ROOT/GeneralsMD/Code/GameEngine"
DEVICE="$ROOT/GeneralsMD/Code/GameEngineDevice"
LAUNCHER="$ROOT/android/app/src/main/java/com/ports/zerohourreforged"
RES="android/app/src/main/res"
SIZES="$ENGINE/Include/Common/RenderSizes.h"
DISPLAYS="$DEVICE/Source/SdlDevice/Common/SdlDisplays.cpp"
ADAPTER="$DEVICE/Source/PosixDevice/Render/PosixDirect3D9.cpp"
ENGINE_SDL="$DEVICE/Source/SdlDevice/Common/SdlGameEngine.cpp"
JAVA="$LAUNCHER/DisplayResolution.java"
KOTLIN="$ROOT/android/app/src/main/kotlin/com/ports/zerohourreforged/ui/screens/launcher/ResolutionSection.kt"

CXX=${CXX:-c++}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

fail=0
want() {  # want <file> <fixed string> <what it proves>
        if grep -qF -- "$2" "$1"; then
                return 0
        fi
        echo "FAIL: $3" >&2
        echo "      $1 does not contain: $2" >&2
        fail=1
}
reject() {  # reject <file> <fixed string> <why it must not be there>
        if ! grep -qF -- "$2" "$1"; then
                return 0
        fi
        echo "FAIL: $3" >&2
        echo "      $1 still contains: $2" >&2
        fail=1
}

echo "== the render sizes are one run from the layouts' floor upwards =="
"$CXX" -std=c++17 -O1 -Wall -Wno-unused-parameter -Wno-unknown-pragmas \
        -I"$HERE" -I"$ENGINE/Include" \
        "$HERE/test_render_sizes.cpp" "$HERE/test_main.cpp" -o "$OUT/test_render_sizes" || exit 2
"$OUT/test_render_sizes" || exit 2

echo "== the game offers the sizes back =="
want "$DISPLAYS" '#include "Common/RenderSizes.h"' \
        "SdlDisplays reads the game's own list"
want "$DISPLAYS" 'for (int index = 0; index < RENDER_SIZE_COUNT; ++index)' \
        "the phone branch adds every size on the list"
want "$DISPLAYS" '#if defined(ZH_PLATFORM_ANDROID)' \
        "the branch that adds them is the phone's, where SDL has no list of its own"
want "$ADAPTER" 'if (mode < (unsigned int)RENDER_SIZE_COUNT) {' \
        "the adapter enumerates the same list"
reject "$ADAPTER" 'static const PosixMode MODES[] =' \
        "there is no second mode table in the adapter to drift from the list"

echo "== a size the launcher offers is drawn as asked =="
want "$ENGINE_SDL" 'if (isRenderSize( data->m_xResolution, data->m_yResolution ))' \
        "the 1080-line cap leaves a size on the list alone"
want "$ENGINE_SDL" '#include "Common/RenderSizes.h"' \
        "SdlGameEngine reads the same list"

echo "== the launcher offers exactly the engine's list =="
python3 - "$SIZES" "$JAVA" "$KOTLIN" "$ROOT/$RES/values/strings.xml" "$ROOT/$RES/values-ar/strings.xml" <<'PY'
import io
import re
import sys

sizes_path, java_path, kotlin_path, en_path, ar_path = sys.argv[1:6]

header = io.open(sizes_path, encoding="utf-8").read()
table = header[header.index("static const DisplayModeEntry sizes"):]
table = table[:table.index("};")]
engine = [(int(w), int(h)) for w, h in re.findall(r"\{\s*(\d+),\s*(\d+)\s*\}", table)]
declared = re.search(r"RENDER_SIZE_COUNT\s*=\s*(\d+)", header)
count = int(declared.group(1)) if declared else -1

java = io.open(java_path, encoding="utf-8").read()
modes = re.findall(r'new Mode\("([^"]+)",\s*(\d+),\s*(\d+)\)', java)
launcher = [(int(w), int(h)) for _, w, h in modes]
ids = [mode for mode, _, _ in modes]

problems = []
if not engine:
    problems.append("no sizes found in RenderSizes.h")
if count != len(engine):
    problems.append("RENDER_SIZE_COUNT is %d but the table holds %d sizes" % (count, len(engine)))
if engine != launcher:
    problems.append("the engine's list and the launcher's differ:\n  engine:   %s\n  launcher: %s"
                    % (engine, launcher))

# The launcher draws a label per mode id and the Kotlin throws on an id it has none for, so an id
# without a string is a Graphics page that crashes on opening.
kotlin = io.open(kotlin_path, encoding="utf-8").read()
for mode in ids:
    if '"%s" -> R.string.graphics_resolution_%s' % (mode, mode) not in kotlin:
        problems.append("ResolutionSection.kt has no label for the mode '%s'" % mode)
    for path in (en_path, ar_path):
        if 'name="graphics_resolution_%s"' % mode not in io.open(path, encoding="utf-8").read():
            problems.append("%s has no graphics_resolution_%s" % (path.rsplit("/", 2)[-2], mode))
if "vga" in ids or '"vga" ->' in kotlin:
    problems.append("640x480 is back: it is under the floor the layouts were drawn at")

if problems:
    for problem in problems:
        print("FAIL: " + problem, file=sys.stderr)
    raise SystemExit(1)
print("  ok   the launcher's %d sizes are the engine's, with a label and both strings for each" % len(engine))
PY
if [ "$?" -ne 0 ]; then
        fail=1
fi

if [ "$fail" -ne 0 ]; then
        echo "render size tests failed" >&2
        exit 1
fi
echo "OK: one list of render sizes, offered by the launcher and drawn by the game"
