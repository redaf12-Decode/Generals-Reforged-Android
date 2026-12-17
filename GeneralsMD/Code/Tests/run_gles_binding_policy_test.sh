#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
# The GLES binding policy: the stored formats, the deliberately refused ones, and the channel order
# of the packed 16-bit formats.  The expectations are derived from the GLES packed-type and D3D9
# format definitions, not copied from the table under test.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
INCLUDE="$ROOT/GeneralsMD/Code/Libraries/Include"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$INCLUDE" \
    "$HERE/gles_binding_policy_test.cpp" "$RENDER/GlesTexture.cpp" "$RENDER/GlesState.cpp" "$HERE/gles_trace_stub.cpp" \
    "$RENDER/PosixImage.cpp" "$RENDER/PosixPixelCodec.cpp" -o "$OUT/gles_binding_policy_test" || exit 2
"$OUT/gles_binding_policy_test" || exit 2

# One depth-format table.  The caps answer and the storage answer must both come from
# Gles_Depth_Format_Bits; a second list is how they drifted apart before (the caps omitted
# D3DFMT_D16_LOCKABLE that the device still accepted).
grep -q 'Gles_Depth_Format_Bits' "$RENDER/PosixD3D9Caps.cpp" || {
    echo "FAIL PosixD3D9Caps.cpp does not derive isDepthFormat from Gles_Depth_Format_Bits" >&2
    exit 2
}
grep -q 'Gles_Depth_Format_Bits' "$RENDER/GlesResources.cpp" || {
    echo "FAIL GlesResources.cpp does not derive its depth storage from Gles_Depth_Format_Bits" >&2
    exit 2
}
if grep -qE 'case D3DFMT_D(16|24|32|15)' "$RENDER/GlesResources.cpp"; then
    echo "FAIL GlesResources.cpp keeps a second depth-format list" >&2
    exit 2
fi
