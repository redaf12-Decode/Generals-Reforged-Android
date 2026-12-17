#!/usr/bin/env bash
# Host regression test for the release of a resource's GPU copy when the CPU resource dies.
#
# The POSIX layer announces a destruction with the resource's address *and* the lifetime it had from
# construction to destruction, and GlesResources keys every record on both.  A queue of addresses did
# not work: the allocator hands the same address out again, so a texture destroyed between two frames
# and the one made in its place were the same pointer, and the frame's collection either leaked the
# dead one's GL name or deleted the live one's.  The real GlesResources and PosixResources9 run here
# against a recording GLES, so "which names did the frame release" is asked of the shipping code.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$ROOT/GeneralsMD/Code/Libraries/Include" \
    "$HERE/gles_resource_lifetime_test.cpp" "$RENDER/GlesResources.cpp" "$RENDER/GlesState.cpp" "$HERE/gles_trace_stub.cpp" \
    "$RENDER/GlesTexture.cpp" "$RENDER/PosixResources9.cpp" "$RENDER/PosixImage.cpp" "$RENDER/PosixPixelCodec.cpp" \
    -o "$OUT/gles_resource_lifetime_test" || exit 2
"$OUT/gles_resource_lifetime_test" || exit 2
