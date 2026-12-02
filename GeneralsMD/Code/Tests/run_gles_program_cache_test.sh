#!/usr/bin/env bash
# Host tests for the GLES program key and the program cache in front of the program map.
#
# Both are pure logic - a key is bytes built from two description structs, and the cache is a table of
# those keys - so they run anywhere a C++ compiler does, and "a draw that repeats a description does
# not build a key string" is a counted number rather than an opinion about a frame rate.
#
# The contract between the key and the generators is checked against their sources, because no
# compiler sees across the two: a field the generator reads but the key does not carry would hand two
# different programs one entry, and a field it ignores but the key carries would split one program
# into two.  The C++ half pins the second direction with a mutation per field; this half pins the
# first by walking the generators' own bodies.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
RENDER="$ROOT/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render"
WW="$ROOT/GeneralsMD/Code/Libraries/Source/WWVegas"
INCLUDES=(-I"$RENDER" -I"$WW/WW3D2" -I"$ROOT/GeneralsMD/Code/Libraries/Include"
          -I"$ROOT/GeneralsMD/Code/GameEngine/Include" -I"$ROOT/GeneralsMD/Code/GameEngineDevice/Include")

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

CXX=${CXX:-c++}

fail()
{
        echo "FAIL $1"
        exit 2
}

# The key and the cache are new code and are held to -Werror.  ffvertex.cpp and ffshader.cpp are the
# generators the real key builders come from, and are compiled as the project compiles them.
"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -c "${INCLUDES[@]}" \
    "$HERE/gles_program_cache_test.cpp" -o "$OUT/test.o" || fail "the test does not compile"
"$CXX" -std=c++17 -O2 -Wall -Wextra -Werror -c "${INCLUDES[@]}" \
    "$RENDER/GlesProgramKey.cpp" -o "$OUT/key.o" || fail "GlesProgramKey.cpp does not compile"
"$CXX" -std=c++17 -O2 -c "${INCLUDES[@]}" \
    "$WW/WW3D2/ffvertex.cpp" -o "$OUT/ffvertex.o" || fail "ffvertex.cpp does not compile"
"$CXX" -std=c++17 -O2 -c "${INCLUDES[@]}" \
    "$WW/WW3D2/ffshader.cpp" -o "$OUT/ffshader.o" || fail "ffshader.cpp does not compile"
"$CXX" "$OUT/test.o" "$OUT/key.o" "$OUT/ffvertex.o" "$OUT/ffshader.o" -o "$OUT/gles_program_cache_test" \
    || fail "the test does not link"

echo "== key properties, cache behaviour and the cost of the two key paths"
"$OUT/gles_program_cache_test" || fail "the program key and cache tests failed"

echo "== the key carries every field the GLSL generators read"
# The two fixed-function generators' own bodies: GlesProgramText.cpp is the only place that knows what a
# description means, and GlesProgramKey.cpp is the only place that knows what a key carries.
GENERATORS=$(awk '/^bool Gles_Fixed_Function_Vertex_GLSL/,/^}/' "$RENDER/GlesProgramText.cpp"
             awk '/^bool Gles_Fixed_Function_Pixel_GLSL/,/^}/' "$RENDER/GlesProgramText.cpp")
[ -n "$GENERATORS" ] || fail "the GLSL generators were not found in GlesProgramText.cpp"

FIELDS=$(printf '%s\n' "$GENERATORS" \
    | grep -oE '(description|s)\.[A-Za-z_0-9]+(\.[A-Za-z_0-9]+)?' \
    | sed -E 's/^(description|s)\.//' \
    | awk -F. '{ print $NF }' \
    | sort -u)
[ -n "$FIELDS" ] || fail "no description field was read out of the generators"

MISSING=0
for field in $FIELDS; do
        if ! grep -q "\.$field\b" "$RENDER/GlesProgramKey.cpp"; then
                echo "FAIL the generator reads $field and GlesProgramKey.cpp does not key it"
                MISSING=1
        fi
done
[ "$MISSING" = 0 ] || exit 2
echo "   $(printf '%s\n' "$FIELDS" | wc -l) fields, every one of them in the key"

echo "== the draw path never hands an unbuilt description to the cache"
# GlesDevice9::Gpu_Draw builds the vertex description only for a fixed-function vertex half.  The key
# ignores it for an engine half, and the draw zeroes it anyway, so neither half can read a stale stack.
grep -q 'VertexPipelineDescription vertex = {}' "$RENDER/GlesDevice9.cpp" \
    || fail "Gpu_Draw's vertex description is not zeroed; an engine-vertex draw would key stack bytes"

echo "== the cache is looked up before any key string is built"
PROGRAM_BODY=$(awk '/^const GlesProgram &GlesShaders::Program/,/^}/' "$RENDER/GlesShaders.cpp")
[ -n "$PROGRAM_BODY" ] || fail "GlesShaders::Program was not found"
LOOKUP_LINE=$(printf '%s\n' "$PROGRAM_BODY" | grep -n 'Quick.Find' | head -1 | cut -d: -f1)
KEY_LINE=$(printf '%s\n' "$PROGRAM_BODY" | grep -n 'Gles_Vertex_Text_Key' | head -1 | cut -d: -f1)
[ -n "$LOOKUP_LINE" ] || fail "GlesShaders::Program does not look the description up in the cache"
if [ -n "$KEY_LINE" ] && [ "$KEY_LINE" -lt "$LOOKUP_LINE" ]; then
        fail "GlesShaders::Program builds the text key before the cache answers"
fi
printf '%s\n' "$PROGRAM_BODY" | grep -q 'Gles_Program_Key' \
    || fail "GlesShaders::Program does not key a draw with Gles_Program_Key"
printf '%s\n' "$PROGRAM_BODY" | grep -q 'Gles_Vertex_Text_Key' \
    || fail "GlesShaders::Program does not use the GLES vertex text key"
printf '%s\n' "$PROGRAM_BODY" | grep -q 'Gles_Combiner_Text_Key' \
    || fail "GlesShaders::Program does not use the GLES combiner text key"

echo "== a context change empties the cache"
RELEASE_BODY=$(awk '/^void GlesShaders::Release_All/,/^}/' "$RENDER/GlesShaders.cpp")
printf '%s\n' "$RELEASE_BODY" | grep -q 'Quick.Clear()' \
    || fail "GlesShaders::Release_All leaves the cache holding programs from the old context"

echo "== a refused program is stored, not retried"
printf '%s\n' "$PROGRAM_BODY" | grep -q 'Quick.Insert(identity, &stored)' \
    || fail "a refused program is not cached, so every draw would ask for it again"

echo "== a program built for one backend cannot be found under another"
# The text key carries the backend's tag, so a program compiled for the GLES backend is never reused
# by a lookup that names another one - the in-memory map is per process, but the key says so anyway.
printf '%s\n' "$PROGRAM_BODY" | grep -q 'BACKEND_TAG' \
    || fail "the program's text key does not carry BACKEND_TAG, so two backends could share an entry"

echo "== a cache hit does not report a build"
# The build reporter is the profiler's "this is the variant that cost the most": a hit must not reach
# it, or every draw would claim to have built something.
MAKE_BODY=$(awk '/^GlesProgram &GlesShaders::Make/,/^}/' "$RENDER/GlesShaders.cpp")
printf '%s\n' "$MAKE_BODY" | grep -q 'Reporter(' \
    || fail "GlesShaders::Make does not report a build"
if printf '%s\n' "$PROGRAM_BODY" | grep -q 'Reporter('; then
        fail "GlesShaders::Program reports a build on the lookup path, where a hit must report nothing"
fi

echo "== the only clock read on the lookup path is the profiler's"
# Two clock reads per draw is nothing against a build and not nothing against 2000 draws a frame, so
# the lookup's timing is taken only while ZH_GLES_PROFILE asked for numbers.
printf '%s\n' "$PROGRAM_BODY" | grep -q 'Profiling ? SDL_GetTicksNS()' \
    || fail "GlesShaders::Program reads the clock on every lookup instead of only while profiling"

echo "GLES program cache checks OK: the key, the cache and the draw path agree"
