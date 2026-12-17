#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
# The GLES constants GlesApi.h defines, against the Khronos registry snapshot.  The snapshot is an
# independent oracle, so a wrong constant cannot pass by agreeing with the code that uses it.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wall -Wextra -Werror -I"$RENDER" -I"$HERE" \
    "$HERE/gles_api_constants_test.cpp" -o "$OUT/gles_api_constants_test" || exit 2
"$OUT/gles_api_constants_test" || exit 2

# The snapshot must cover every constant the header defines; a new constant without a regenerated
# snapshot would otherwise go unchecked.
defines=$(grep -c '^#define GL_' "$RENDER/GlesApi.h")
checked=$(grep -c '^GLES_EXPECT(' "$HERE/gles_gl_constants.inc")
if [ "$defines" -ne "$checked" ]; then
    echo "FAIL GlesApi.h defines $defines constants but the snapshot checks $checked;" >&2
    echo "     regenerate with Tests/generate_gles_gl_constants.py" >&2
    exit 2
fi
