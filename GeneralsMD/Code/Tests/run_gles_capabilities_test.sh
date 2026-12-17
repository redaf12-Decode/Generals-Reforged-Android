#!/usr/bin/env bash
# Host checks for the GLES capability rules and the entry-point requirement table.
#
# GlesCapabilities.cpp and GlesApiRequirements.h contain no GL call and no SDL dependency, so the
# rules run anywhere a C++ compiler does.  The query is driven by a fake GlesApi; the optional
# base-vertex entry point is checked as optional, not as a missing required function.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}

fail()
{
        echo "FAIL $1"
        exit 2
}

"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -I"$RENDER" \
        -c "$HERE/gles_capabilities_test.cpp" -o "$OUT/test.o" \
        || fail "the capability test does not compile"
"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -I"$RENDER" \
        -c "$RENDER/GlesCapabilities.cpp" -o "$OUT/capabilities.o" \
        || fail "GlesCapabilities.cpp does not compile"
"$CXX" "$OUT/test.o" "$OUT/capabilities.o" -o "$OUT/gles_capabilities_test" \
        || fail "the capability test does not link"

echo "== capability rules, requirement table and report"
"$OUT/gles_capabilities_test" || fail "the capability tests failed"

echo "== the requirement list and the loader share one source"
grep -q 'GLES_API_REQUIRED_FUNCTIONS' "$RENDER/GlesApi.cpp" \
        || fail "GlesApi.cpp does not expand the required list"
grep -q 'GLES_API_OPTIONAL_FUNCTIONS' "$RENDER/GlesApi.cpp" \
        || fail "GlesApi.cpp does not expand the optional list"
grep -q 'GlesApi_First_Missing' "$RENDER/GlesApi.cpp" \
        || fail "GlesApi_Load does not name the first missing required entry point"
grep -q 'Gles_Capabilities_Query' "$RENDER/GlesContext.cpp" \
        || fail "GlesContext does not query capabilities after making the context current"
grep -q 'Gles_Capability_Report' "$RENDER/GlesDevice9.cpp" \
        || fail "the device report does not use the capability report"
grep -q '0x00030001' "$ROOT/android/app/src/main/AndroidManifest.xml" \
        || fail "the manifest does not advertise the GLES 3.1 floor"
grep -q 'REQUIRED_GLES_VERSION = 0x00030001' \
        "$ROOT/android/app/src/main/java/com/ports/zerohourreforged/AndroidRequirements.java" \
        || fail "the compatibility screen does not require GLES 3.1"

echo "== the device refuses an unusable capability block instead of returning base values"
grep -q 'Gles_Device_Capabilities_Usable' "$RENDER/GlesDevice9.cpp" \
        || fail "GlesDevice9 does not apply the capability policy"
grep -q 'GLES device initialization refused' "$RENDER/GlesDevicePolicy.h" \
        || fail "the capability refusal is not named"
grep -q 'Gl.Destroy();' "$RENDER/GlesDevice9.cpp" \
        || fail "Gles_Create_Frame does not destroy the rejected context"
grep -q '\*caps = D3DCAPS9();' "$RENDER/GlesDevice9.cpp" \
        || fail "GetDeviceCaps can still hand back fabricated base caps"
grep -q 'caps->MaxAnisotropy = policy.MaxAnisotropy' "$RENDER/GlesDevice9.cpp" \
        || fail "GetDeviceCaps does not advertise the policy's anisotropy"
grep -q 'caps->MaxTextureWidth = policy.MaxTextureExtent' "$RENDER/GlesDevice9.cpp" \
        || fail "GetDeviceCaps does not advertise the policy's texture limit"

echo "== TextureAddressCaps matches the modes GlesState actually translates"
grep -q 'caps->TextureAddressCaps = D3DPTADDRESS_WRAP | D3DPTADDRESS_MIRROR | D3DPTADDRESS_CLAMP;' \
        "$RENDER/PosixD3D9Caps.cpp" \
        || fail "base GLES caps do not advertise wrap/mirror/clamp"
grep -q 'Gl.Capabilities().BorderClamp ? D3DPTADDRESS_BORDER : 0' \
        "$RENDER/GlesDevice9.cpp" \
        || fail "BORDER address cap is not gated on the queried border-clamp extension"
grep -q 'case D3DTADDRESS_MIRROR: mode = GL_MIRRORED_REPEAT' \
        "$RENDER/GlesState.cpp" \
        || fail "GlesState mirror translation changed; re-check TextureAddressCaps"

echo "OK capability rules and device contract"
