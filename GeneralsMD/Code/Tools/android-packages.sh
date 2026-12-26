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
#
# Package Zero Hour Reforged for Android: generate APK/AAB from CMake build output.
#
#   android-packages.sh --build <build-dir> --config <Release|Debug> --out <output-dir>
#
# Requires: Android SDK (command line tools), Gradle 8+, JDK 17+, NDK (for CMake, already used)

set -euo pipefail

say()  { echo "[android-packages] $1"; }
fail() { echo "[android-packages] ERROR: $1" >&2; exit 1; }

hash_file() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | cut -d' ' -f1
    else
        shasum -a 256 "$1" | cut -d' ' -f1
    fi
}

# --- Parse arguments ---
BUILD_DIR=""
CONFIG="Release"
OUT_DIR=""
# A unified APK carries one independently built engine library per renderer.  Each extra library is
# named with --extra-engine-library and its renderer with --extra-engine-renderer; the first library
# (--build) keeps the historical path and stays exactly as it was.
EXTRA_ENGINE_LIBRARIES=()
EXTRA_ENGINE_RENDERERS=()

while [ $# -gt 0 ]; do
    case "$1" in
        --build) BUILD_DIR="$2"; shift 2 ;;
        --config) CONFIG="$2"; shift 2 ;;
        --out) OUT_DIR="$2"; shift 2 ;;
        --extra-engine-library) EXTRA_ENGINE_LIBRARIES+=("$2"); shift 2 ;;
        --extra-engine-renderer) EXTRA_ENGINE_RENDERERS+=("$2"); shift 2 ;;
        *) fail "Unknown argument: $1" ;;
    esac
done

if (( ${#EXTRA_ENGINE_LIBRARIES[@]} != ${#EXTRA_ENGINE_RENDERERS[@]} )); then
    fail "each --extra-engine-library needs exactly one --extra-engine-renderer"
fi

[ -n "$BUILD_DIR" ] || fail "--build <dir> required"
[ -d "$BUILD_DIR" ] || fail "Build directory not found: $BUILD_DIR"
[ -n "$OUT_DIR" ] || fail "--out <dir> required"

# Absolute from here on.  The script changes into android/ for Gradle before it hashes the build
# tree and reads the engine's ELF Build ID, and a relative --build (or --extra-engine-library) would
# stop resolving at that point: readelf would fail on a missing file with its message discarded, and
# the pipeline would abort the script with no explanation.
BUILD_DIR=$(cd "$BUILD_DIR" && pwd)
if (( ${#EXTRA_ENGINE_LIBRARIES[@]} > 0 )); then
    for i in "${!EXTRA_ENGINE_LIBRARIES[@]}"; do
        extra="${EXTRA_ENGINE_LIBRARIES[$i]}"
        [[ -f "$extra" ]] || fail "extra engine library not found: $extra"
        EXTRA_ENGINE_LIBRARIES[$i]="$(cd "$(dirname "$extra")" && pwd)/$(basename "$extra")"
    done
fi

# The build tree is the renderer capability.  A stale or mixed tree must not be packaged behind a
# Gradle BuildConfig that names a different renderer.
CMAKE_CACHE="$BUILD_DIR/CMakeCache.txt"
[ -f "$CMAKE_CACHE" ] || fail "no CMakeCache.txt in $BUILD_DIR; the renderer backend cannot be verified"
CMAKE_RENDERER=$(sed -n 's/^ANDROID_RENDERER_BACKEND:[^=]*=//p' "$CMAKE_CACHE" | tail -1)
[ -n "$CMAKE_RENDERER" ] || fail "ANDROID_RENDERER_BACKEND is missing from $CMAKE_CACHE"
CMAKE_RENDERER=$(echo "$CMAKE_RENDERER" | tr '[:lower:]' '[:upper:]')

# Version values come from the workflow (or a local build).  They are embedded in the generated
# Gradle defaultConfig, not just in the APK filename, so the package manager reports them too.
VERSION_NAME="${ZH_VERSION_NAME:-1.0}"
VERSION_CODE="${ZH_VERSION_CODE:-1}"
[[ "$VERSION_CODE" =~ ^[1-9][0-9]*$ ]] \
    || fail "ZH_VERSION_CODE must be a positive integer, got '$VERSION_CODE'"
[[ "$VERSION_NAME" =~ ^[0-9A-Za-z][0-9A-Za-z._+-]*$ ]] \
    || fail "ZH_VERSION_NAME contains characters that are not valid in a version/tag, got '$VERSION_NAME'"

# app/build.gradle.kts reads these; exporting them is how a substituted generated file became a
# checked-in one.
export ZH_VERSION_NAME ZH_VERSION_CODE

# The launcher's default backend must match the native library in --build.  The GLES build script
# names its tree build-android-gles, so a caller who omits the variable still gets the right default;
# a Vulkan tree keeps the historical Vulkan default.
if [ -z "${ZH_RENDERER_BACKEND:-}" ]; then
    case "$BUILD_DIR" in
        *gles*) ZH_RENDERER_BACKEND=GLES ;;
        *) ZH_RENDERER_BACKEND=VULKAN ;;
    esac
fi
ZH_RENDERER_BACKEND=$(echo "$ZH_RENDERER_BACKEND" | tr '[:lower:]' '[:upper:]')
case "$ZH_RENDERER_BACKEND" in
    VULKAN|GLES) ;;
    *) fail "ZH_RENDERER_BACKEND must be VULKAN or GLES" ;;
esac
export ZH_RENDERER_BACKEND
if [[ "$ZH_RENDERER_BACKEND" != "$CMAKE_RENDERER" ]]; then
    fail "package backend $ZH_RENDERER_BACKEND does not match CMake backend $CMAKE_RENDERER in $CMAKE_CACHE"
fi
RENDERER_BACKEND_LOWER=$(echo "$ZH_RENDERER_BACKEND" | tr '[:upper:]' '[:lower:]')
RENDERER_MARKER="zh-renderer=$RENDERER_BACKEND_LOWER"
say "Renderer backend: $ZH_RENDERER_BACKEND (CMake $CMAKE_RENDERER)"

# The renderers the generated BuildConfig names, in build order (the first is the default).  Gradle
# turns this into BuildConfig.GRAPHICS_BACKENDS; the launcher uses it to list and switch backends.
ZH_GRAPHICS_BACKENDS="$RENDERER_BACKEND_LOWER"
for extra_renderer in ${EXTRA_ENGINE_RENDERERS[@]+"${EXTRA_ENGINE_RENDERERS[@]}"}; do
    case "$(echo "$extra_renderer" | tr '[:lower:]' '[:upper:]')" in
        VULKAN) [[ ",$ZH_GRAPHICS_BACKENDS," == *",vulkan,"* ]] || ZH_GRAPHICS_BACKENDS+=",vulkan" ;;
        GLES)   [[ ",$ZH_GRAPHICS_BACKENDS," == *",gles,"* ]]   || ZH_GRAPHICS_BACKENDS+=",gles" ;;
        *) fail "--extra-engine-renderer must be VULKAN or GLES, not '$extra_renderer'" ;;
    esac
done
export ZH_GRAPHICS_BACKENDS
say "Bundled renderers: $ZH_GRAPHICS_BACKENDS"

# Absolute, because the Gradle step below runs from the android/ directory.
mkdir -p "$OUT_DIR"
OUT_DIR=$(cd "$OUT_DIR" && pwd)

# --- Locate Android SDK ---
: "${ANDROID_HOME:?Set ANDROID_HOME to your Android SDK root}"
[ -d "$ANDROID_HOME" ] || fail "Android SDK not found at $ANDROID_HOME"

# Find build-tools
BUILD_TOOLS_DIR=$(find "$ANDROID_HOME/build-tools" -maxdepth 1 -type d | sort -V | tail -1)
[ -n "$BUILD_TOOLS_DIR" ] || fail "No build-tools found in $ANDROID_HOME/build-tools"

# Find platform
PLATFORM_DIR=$(find "$ANDROID_HOME/platforms" -maxdepth 1 -name "android-34" -type d | head -1)
[ -n "$PLATFORM_DIR" ] || fail "Android platform android-34 not found in $ANDROID_HOME/platforms"

# --- Locate NDK ---
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to your NDK root}"
[ -d "$ANDROID_NDK_HOME" ] || fail "NDK not found at $ANDROID_NDK_HOME"

# --- Project Structure ---
# android/ is a complete Gradle project in this repository: its sources, resources, manifest and build
# files are checked in, so it opens and builds as an ordinary Android project.  This script assembles
# what a build produces - the native libraries, the overlay assets, the SDK paths - and then runs
# Gradle in it.  SDL3's Java glue is refreshed over the repository's copy, because that glue must
# match the SDL3 the native build actually linked against.
PROJECT_ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
# The commit is embedded in libgenerals.so at CMake configure time and in BuildConfig at Gradle
# time.  Resolve it once here so both halves name the same source; a library built without the
# same value is refused below instead of being shipped under a newer launcher identity.
SOURCE_COMMIT="${ZH_SOURCE_COMMIT:-}"
if [[ -z "$SOURCE_COMMIT" ]]; then
    SOURCE_COMMIT=$(git -C "$PROJECT_ROOT" rev-parse HEAD 2>/dev/null || true)
fi
[[ -n "$SOURCE_COMMIT" ]] || fail "cannot determine ZH_SOURCE_COMMIT; refusing to package an unidentified native library"
export ZH_SOURCE_COMMIT="$SOURCE_COMMIT"
say "Source commit: $SOURCE_COMMIT"
ANDROID_PROJECT="$PROJECT_ROOT/android"
APP_MAIN="$ANDROID_PROJECT/app/src/main"
JNILIBS="$APP_MAIN/jniLibs/arm64-v8a"
JAVA_SDL="$APP_MAIN/java/org/libsdl/app"
JAVA_GAME="$APP_MAIN/java/com/ports/zerohourreforged"
KOTLIN_GAME="$APP_MAIN/kotlin/com/ports/zerohourreforged"
KOTLIN_TEST="$ANDROID_PROJECT/app/src/test/kotlin/com/ports/zerohourreforged"
RES_SRC="$APP_MAIN/res"
ASSETS_OVERLAY="$APP_MAIN/assets/Assets"
ASSETS_OVERLAY_FORMER="$APP_MAIN/assets/overlay"   # where builds before the rename staged it
ASSETS_STALE="$APP_MAIN/assets/gamedata"

# Only the assembled payload is cleared; the sources and resources around it belong to the repository.
rm -rf "$JNILIBS" "$ASSETS_OVERLAY" "$ASSETS_OVERLAY_FORMER" "$ASSETS_STALE"
mkdir -p "$JNILIBS" "$JAVA_SDL" "$ASSETS_OVERLAY"

# A checkout without these is not the project this script packages, and every later step would fail
# with a Gradle error instead of a statement of what is missing.
for required in "$APP_MAIN/AndroidManifest.xml" "$ANDROID_PROJECT/app/build.gradle.kts" \
                "$ANDROID_PROJECT/settings.gradle.kts" "$APP_MAIN/res/values/strings.xml" \
                "$APP_MAIN/res/values-ar/strings.xml" \
                "$APP_MAIN/res/xml/network_security_config.xml" "$APP_MAIN/res/xml/file_paths.xml"; do
    [[ -e "$required" ]] || fail "the Android project is incomplete: $required is missing"
done
for source_dir in "$JAVA_GAME" "$KOTLIN_GAME" "$KOTLIN_TEST"; do
    [[ -d "$source_dir" ]] || fail "the Android project is incomplete: $source_dir is missing"
done

# --- 1. Native Libraries ---
say "Staging native libraries..."

# Find the main game library (libgenerals.so)
GAME_LIB=$(find "$BUILD_DIR" -name "libgenerals.so" -not -path "*/_deps/*" 2>/dev/null | head -1)
if [[ -z "$GAME_LIB" ]]; then
    fail "libgenerals.so not found — run CMake build first."
fi
cp "$GAME_LIB" "$JNILIBS/libgenerals.so"
say "Packaging game library: libgenerals.so ($(du -h "$GAME_LIB" | cut -f1)) [$RENDERER_MARKER] commit=$SOURCE_COMMIT"

# The launcher's GPU probe.  Android has no Java Vulkan binding, so naming the GPU and checking the
# extensions the renderer needs means calling the loader from native code.  It is a second library
# on purpose: loading libgenerals.so to ask a question would run the engine in the launcher process.
# A GLES APK deliberately omits it: it would add a libvulkan.so DT_NEEDED entry to the package for a
# backend this APK cannot start.  NativeVulkanProbe treats the missing library as "could not verify",
# not as "no Vulkan", and EglGpuProbe still names the GPU for the GLES screen.
GPU_PROBE_SRC="$APP_MAIN/cpp/gpu_info_jni.c"
if [[ "$ZH_RENDERER_BACKEND" == "GLES" ]]; then
    say "Skipping libgpuinfo.so: a GLES APK carries no Vulkan loader dependency"
elif [[ -f "$GPU_PROBE_SRC" ]]; then
    # minSdk's triple when the NDK has it, else the highest it ships.
    GPU_CLANG=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" -maxdepth 4 \
        -name "aarch64-linux-android34-clang" 2>/dev/null | head -1)
    [[ -n "$GPU_CLANG" ]] || GPU_CLANG=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" \
        -maxdepth 4 -name "aarch64-linux-android*-clang" 2>/dev/null | sort | tail -1)
    [[ -n "$GPU_CLANG" ]] || fail "no aarch64 clang under $ANDROID_NDK_HOME"
    "$GPU_CLANG" -shared -fPIC -O2 -Wall -Werror -Wl,--build-id=sha1 \
        -o "$JNILIBS/libgpuinfo.so" "$GPU_PROBE_SRC" -lvulkan || \
        fail "libgpuinfo.so did not build"
    say "Packaging GPU probe: libgpuinfo.so"
else
    say "  WARNING: $GPU_PROBE_SRC is missing; the launcher will report the GPU without Vulkan details"
fi

# The NDK tools are the only reliable way to read an AArch64 Android ELF here.  They also make the
# dependency decision below evidence-based: a hard-coded list of .so names cannot tell a static
# archive from a missing shared library, and that guess is what produced the old warnings.
NDK_TOOL_BIN=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" -maxdepth 2 -type d -name bin 2>/dev/null | head -1)
[[ -n "$NDK_TOOL_BIN" ]] || fail "no LLVM toolchain under $ANDROID_NDK_HOME"
READELF="$NDK_TOOL_BIN/llvm-readelf"
NM="$NDK_TOOL_BIN/llvm-nm"
STRINGS="$NDK_TOOL_BIN/llvm-strings"
OBJCOPY="$NDK_TOOL_BIN/llvm-objcopy"
[[ -x "$READELF" && -x "$NM" ]] || fail "llvm-readelf/llvm-nm not found in $NDK_TOOL_BIN"
[[ -x "$STRINGS" ]] || STRINGS=strings
[[ -x "$OBJCOPY" ]] || OBJCOPY=""

# The native identity is an explicit metadata section (.zh_build), not an incidental occurrence of
# the SHA in the binary.  Dump the raw section so a readelf formatting difference cannot change
# the answer; `readelf -p` remains the fallback for a toolchain without llvm-objcopy.
native_metadata_field() {
    local lib=$1 key=$2 tmp value
    if [[ -n "$OBJCOPY" ]]; then
        tmp=$(mktemp)
        if "$OBJCOPY" --dump-section .zh_build="$tmp" "$lib" >/dev/null 2>&1; then
            value=$(tr '\0' '\n' < "$tmp" | sed -n "s/^${key}=//p" | head -1)
            rm -f "$tmp"
            if [[ -n "$value" ]]; then
                printf '%s\n' "$value"
                return 0
            fi
        else
            rm -f "$tmp"
        fi
    fi
    "$READELF" -p .zh_build "$lib" 2>/dev/null | sed -n "s/.*${key}=\([^.]*\).*/\1/p" | head -1
}

verify_native_identity() {
    local lib=$1 commit renderer
    commit=$(native_metadata_field "$lib" zh-commit)
    renderer=$(native_metadata_field "$lib" zh-renderer)
    if [[ -z "$commit" || -z "$renderer" ]]; then
        say "  identity probe failed: lib=$lib readelf=$READELF objcopy=${OBJCOPY:-none}"
        "$READELF" -S "$lib" 2>&1 | grep -i 'zh_build' || say "  .zh_build is absent from the section table"
        "$READELF" -p .zh_build "$lib" 2>&1 | head -5 || true
    fi
    [[ "${commit,,}" == "${SOURCE_COMMIT,,}" ]] \
        || fail "$lib does not carry source commit $SOURCE_COMMIT (found '${commit:-none}'); the build tree is stale"
    [[ "${renderer,,}" == "${ZH_RENDERER_BACKEND,,}" ]] \
        || fail "$lib names renderer '${renderer:-none}', not $ZH_RENDERER_BACKEND"
    say "Native identity: $(basename "$lib") commit=$commit renderer=$renderer"
}

verify_native_identity "$GAME_LIB"

read_needed() {
    "$READELF" -d "$1" 2>/dev/null \
        | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' \
        | sort -u
}

find_build_output() {
    find "$BUILD_DIR" -type f -name "$1" 2>/dev/null | head -1
}

# The NDK's stable ABI: these are supplied by Android, never by the APK.
is_platform_dep() {
    case "$1" in
        libc.so|libm.so|libdl.so|liblog.so|libandroid.so|libEGL.so|libGLESv1_CM.so|\
        libGLESv2.so|libGLESv3.so|libvulkan.so|libOpenSLES.so|libaaudio.so|\
        libnativewindow.so|libmediandk.so|libjnigraphics.so|libz.so|libcamera2ndk.so|\
        libsync.so|libhardware.so|libstdc++.so)
            return 0 ;;
    esac
    return 1
}

LIBCXX=$(ls "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so 2>/dev/null | head -1)
[[ -n "$LIBCXX" ]] || fail "libc++_shared.so not found in the NDK sysroot."

# Stage the dynamic dependency closure of libgenerals.so.  This is the only list that may decide
# what goes into jniLibs: DT_NEEDED entries that are neither Android platform libraries nor already
# staged.  A missing one fails now, instead of producing an APK that cannot load at runtime.
declare -a pending=("$GAME_LIB")
declare -A seen=()
while (( ${#pending[@]} > 0 )); do
    current="${pending[0]}"
    pending=("${pending[@]:1}")
    while IFS= read -r dep; do
        [[ -n "$dep" ]] || continue
        if [[ -n "${seen[$dep]:-}" ]]; then
            continue
        fi
        seen[$dep]=1
        if is_platform_dep "$dep"; then
            continue
        fi

        if [[ "$dep" == "libc++_shared.so" ]]; then
            src="$LIBCXX"
        else
            src=$(find_build_output "$dep")
        fi
        if [[ -z "$src" || ! -f "$src" ]]; then
            fail "$(basename "$current") needs $dep, but no $dep was produced in $BUILD_DIR or the NDK"
        fi
        cp "$src" "$JNILIBS/$dep"
        pending+=("$src")
        say "  Staged dynamic dependency: $dep"
    done < <(read_needed "$current")
done

# A unified APK's other renderer: an independently built library copied under its own name.  Nothing
# is linked or merged with the first one - that is the isolation this keeps - so it only has to be
# the right binary, carry this commit and its own renderer marker, and need nothing the APK does not
# already stage.
if (( ${#EXTRA_ENGINE_LIBRARIES[@]} > 0 )); then
    for i in "${!EXTRA_ENGINE_LIBRARIES[@]}"; do
        extra="${EXTRA_ENGINE_LIBRARIES[$i]}"
        extra_renderer=$(echo "${EXTRA_ENGINE_RENDERERS[$i]}" | tr '[:lower:]' '[:upper:]')
        case "$extra_renderer" in
            VULKAN|GLES) ;;
            *) fail "--extra-engine-renderer must be VULKAN or GLES, not '$extra_renderer'" ;;
        esac
        [[ -f "$extra" ]] || fail "extra engine library not found: $extra"
        extra_name=$(basename "$extra")
        [[ "$extra_name" != "$(basename "$GAME_LIB")" ]] \
            || fail "the extra engine library must not share the first one's name ($extra_name)"

        extra_commit=$(native_metadata_field "$extra" zh-commit)
        extra_marker=$(native_metadata_field "$extra" zh-renderer)
        [[ "${extra_commit,,}" == "${SOURCE_COMMIT,,}" ]] \
            || fail "$extra_name does not carry source commit $SOURCE_COMMIT (found '${extra_commit:-none}'); the build tree is stale"
        [[ "${extra_marker,,}" == "${extra_renderer,,}" ]] \
            || fail "$extra_name names renderer '${extra_marker:-none}', not $extra_renderer"

        while IFS= read -r dep; do
            [[ -n "$dep" ]] || continue
            is_platform_dep "$dep" && continue
            [[ -f "$JNILIBS/$dep" ]] || fail "$extra_name needs $dep, which the APK does not stage"
        done < <(read_needed "$extra")

        cp "$extra" "$JNILIBS/$extra_name"
        say "Packaging extra engine library: $extra_name (renderer $extra_renderer)"
    done
fi

# Read the direct DT_NEEDED list once for the audit; a pipeline into grep -q would be sensitive to
# SIGPIPE under pipefail when the match is early.
NEEDED_LIST=$(read_needed "$GAME_LIB")

# Audit the libraries the old script guessed at.  Each row names the actual evidence:
#   dynamic   DT_NEEDED in libgenerals.so; the copied .so must be in jniLibs
#   static    an archive exists in the build tree, is not a DT_NEEDED entry, and its probe symbol
#             is present in libgenerals.so
#   not built no archive and no DT_NEEDED entry: this dependency is not part of this build
# A static row is not a warning.  A dynamic row without a staged file is a hard failure.
say "Native dependency audit:"
printf '  %-24s %-10s %-9s %-8s %s\n' "library" "mode" "packaged" "verified" "evidence"
while IFS='|' read -r label shared archive probe; do
    [[ -n "$label" ]] || continue
    needed=0
    if grep -Fxq "$shared" <<< "$NEEDED_LIST"; then
        needed=1
    fi
    archive_path=""
    if [[ -n "$archive" ]]; then
        archive_path=$(find_build_output "$archive")
    fi
    shared_path=$(find_build_output "$shared")

    if (( needed )); then
        [[ -f "$JNILIBS/$shared" ]] || fail "$shared is DT_NEEDED by libgenerals.so but is not staged"
        mode="dynamic"
        where="$JNILIBS/$shared"
        packaged="yes"
        evidence="DT_NEEDED"
    elif [[ -n "$archive_path" ]]; then
        mode="static"
        where="$archive_path"
        packaged="no"
        if [[ -n "$probe" ]] && "$NM" -D --defined-only "$GAME_LIB" \
                | awk 'NF{print $NF}' | grep -E "$probe" >/dev/null; then
            evidence="symbol $probe"
        else
            evidence="archive present; no DT_NEEDED"
        fi
    elif [[ -n "$shared_path" ]]; then
        mode="built, unused"
        where="$shared_path"
        packaged="no"
        evidence="not in DT_NEEDED"
    else
        mode="not built"
        where="-"
        packaged="no"
        evidence="no archive, no DT_NEEDED"
    fi
    printf '  %-24s %-10s %-9s %-8s %s\n' "$shared" "$mode" "$packaged" "$evidence" "$where"
done <<'AUDIT'
SDL3|libSDL3.so|libSDL3.a|^SDL_Init$
SDL3_image|libSDL3_image.so||
freetype|libfreetype.so|libfreetype.a|^FT_Init_FreeType$
glslang|libglslang.so|libglslang.a|^glslang_initialize_process$
SPIRV-Cross|libspirv_cross.so|libspirv-cross-core.a|CompilerGLSL
SPIRV-Cross C|libspirv_cross_c.so|libspirv-cross-c.a|^spvc_context_create$
SPIRV-Cross GLSL|libspirv_cross_glsl.so|libspirv-cross-glsl.a|CompilerGLSL
mbedTLS|libmbedtls.so|libmbedtls.a|^mbedtls_ssl_init$
mbedX509|libmbedx509.so|libmbedtls.a|^mbedtls_x509_crt_init$
mbedcrypto|libmbedcrypto.so|libmbedtls.a|^mbedtls_aes_init$
miniaudio|libminiaudio.so|libminiaudio.a|^ma_context_init$
GameSpy|libgamespy.so|libgamespy.a|^GSIStartAvailableCheckA$
AUDIT

# The CMake build keeps debug info (libgenerals.so is 322MB with it, 40MB without), and the APK
# stores every library twice on API 34's default.  Strip the staged copies, not the build tree.
# llvm-strip is a symlink to llvm-objcopy, so no -type f here.
STRIP=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" -maxdepth 3 -name llvm-strip 2>/dev/null | head -1)
if [[ -n "$STRIP" ]]; then
    for lib in "$JNILIBS"/*.so; do
        "$STRIP" --strip-unneeded "$lib"
    done
    say "  Stripped $(ls "$JNILIBS"/*.so | wc -l) libraries with $(basename "$STRIP")"
else
    say "  WARNING: llvm-strip not found in the NDK; the APK will carry debug info"
fi

# zlib and LZH-Light are compiled into libgenerals.so.  A libz.so in the APK (the NDK's link-time
# stub, or a stale shared zlib) would shadow the platform library, and the stub's `_dist_code` is a
# no-op function rather than the table deflate.c reads.  Nothing stages one; refuse it if it appears.
for forbidden in libz.so liblzhl.so; do
    if [[ -e "$JNILIBS/$forbidden" ]]; then
        fail "$forbidden was staged; zlib and LZH-Light belong inside libgenerals.so"
    fi
done

# The APK is the last place an unresolved native dependency can be caught: -Wl,--no-undefined does
# not see through the NDK's stub libz.so, which exports zlib's private tables.  This checks the
# exact bytes that ship (architecture, undefined symbols, DT_NEEDED).
TOOLS_DIR=$(cd "$(dirname "$0")" && pwd)
say "Verifying native libraries..."
"$TOOLS_DIR/verify-android-libs.sh" "$JNILIBS"

# --- 2. SDL3 Java Glue ---
say "Staging SDL3 Java glue..."
SDL_JAVA_SRC=$(find "$BUILD_DIR" -path "*/_deps/sdl3-src/android-project/app/src/main/java/org/libsdl/app" -type d 2>/dev/null | head -1)
if [[ -z "$SDL_JAVA_SRC" ]]; then
    # Try the vendored SDL3 source
    SDL_JAVA_SRC="$PROJECT_ROOT/GeneralsMD/Code/Libraries/Source/SDL3/android-project/app/src/main/java/org/libsdl/app"
fi
if [[ ! -d "$SDL_JAVA_SRC" ]]; then
    # Try the source directory directly
    SDL_JAVA_SRC=$(find "$PROJECT_ROOT" -path "*/SDL3/android-project/app/src/main/java/org/libsdl/app" -type d 2>/dev/null | head -1)
fi
if [[ ! -d "$SDL_JAVA_SRC" ]]; then
    # There is no usable stand-in: NativeActivity overrides getLibraries, getMainSharedObject,
    # getMainFunction and getArguments, all of them SDLActivity's, and a stub would compile into an
    # APK that cannot start.  vendor.sh fetches SDL3, so this only means the build tree is wrong.
    fail "SDL3's Java sources are missing (looked for org/libsdl/app under build-android/_deps and
      Libraries/Source/SDL3); run Tools/vendor.sh first"
fi

cp "$SDL_JAVA_SRC"/*.java "$JAVA_SDL/"
say "  Staged $(ls "$JAVA_SDL" | wc -l) SDL Java files"

# --- 2b. The game's own Java, Kotlin and tests ---
# They live in the Android project (app/src/main/java/com/ports/zerohourreforged, .../kotlin,
# app/src/test/kotlin) and Gradle compiles them from there; nothing is copied into place for them.
say "Game sources in the project: $(find "$JAVA_GAME" -name '*.java' | wc -l) Java files, \
$(find "$KOTLIN_GAME" -name '*.kt' | wc -l) Kotlin files, \
$(find "$KOTLIN_TEST" -name '*.kt' | wc -l) Kotlin test files"

# --- 3. Runtime Assets (fonts, DefaultOptions.ini, gamecontrollerdb.txt) ---
say "Staging runtime assets..."

# Fonts: Android has no fontconfig, so GlyphRasteriserClass can use only two sources - fonts bundled
# in the overlay (registered first, so they win) and the device's own /system/fonts faces, which
# AndroidMain.cpp's registerSystemFonts() registers when the APK carries none.  This repository
# ships no font on purpose: every Android device carries Roboto and the Noto/Droid fallbacks, so a
# bare build draws text, and bundling a face (a metric-compatible substitute for Arial, say) remains
# an option this script picks up automatically.  So "no bundled fonts" is the supported
# configuration, not a degraded one - and it is only safe while the engine still has that fallback,
# which is what the check below protects.
FONTS_SRC="$RES_SRC/fonts"
if compgen -G "$FONTS_SRC/*.ttf" > /dev/null || compgen -G "$FONTS_SRC/*.otf" > /dev/null; then
    mkdir -p "$ASSETS_OVERLAY/fonts"
    cp -R "$FONTS_SRC"/. "$ASSETS_OVERLAY/fonts/"
    say "  Staged $(find "$ASSETS_OVERLAY/fonts" -maxdepth 1 \( -name '*.ttf' -o -name '*.otf' \) | wc -l) bundled font files"
else
    if ! grep -q "registerSystemFonts" "$PROJECT_ROOT/GeneralsMD/Code/Main/AndroidMain.cpp"; then
        fail "no bundled fonts in $FONTS_SRC and AndroidMain.cpp no longer registers the device's
      system fonts: the game would draw no text"
    fi
    say "  No bundled fonts (none shipped): the engine registers the device's own /system/fonts faces"
fi

# dxvk.conf — tuned translation-layer defaults for the Vulkan APK.  The GLES APK runs the native
# D3D9-to-GLES backend and carries no DXVK object, so the file would only suggest a translation
# layer that is not present.
if [[ "$ZH_RENDERER_BACKEND" == "VULKAN" ]]; then
    cat > "$ASSETS_OVERLAY/dxvk.conf" <<'EOF'
# DXVK configuration for Zero Hour Reforged on Android.
dxvk.logLevel = none
d3d9.samplerAnisotropy = 16
dxvk.enableMemoryDefrag = False
EOF
    say "  Staged: dxvk.conf"
else
    say "  No dxvk.conf: the native GLES backend does not use a D3D translation layer"
fi

# DefaultOptions.ini — seed full detail on first run
cat > "$ASSETS_OVERLAY/DefaultOptions.ini" <<'EOF'
AntiAliasing = 1
BuildingOcclusion = yes
DynamicLOD = no
ExtraAnimations = yes
GameSpyIPAddress = 0.0.0.0
HeatEffects = yes
IPAddress = 0.0.0.0
IdealStaticGameLOD = High
Retaliation = yes
ShowSoftWaterEdge = yes
ShowTrees = yes
StaticGameLOD = High
TextureReduction = 0
UseAlternateMouse = no
UseCloudMap = yes
UseDoubleClickAttackMove = no
UseLightMap = yes
UseShadowDecals = yes
UseShadowVolumes = yes
EOF
say "  Staged: DefaultOptions.ini"

# gamecontrollerdb.txt
if [[ -f "$PROJECT_ROOT/GeneralsMD/Code/Main/gamecontrollerdb.txt" ]]; then
    cp "$PROJECT_ROOT/GeneralsMD/Code/Main/gamecontrollerdb.txt" "$ASSETS_OVERLAY/gamecontrollerdb.txt"
    say "  Staged: gamecontrollerdb.txt"
fi

# The fork's own data (P1's staged overlay): the game reads it through PosixPath_Set_Overlays, and
# AndroidMain extracts it from assets/Assets on first run.  The packaged defaults above live in the
# same overlay, so the engine finds them there instead of the launcher writing into the player's
# installation.  AAssetManager cannot list subdirectories, so the file list is written beside it.
OVERLAY_SRC="$BUILD_DIR/overlay"
if [[ ! -d "$OVERLAY_SRC" ]]; then
    fail "no staged overlay at $OVERLAY_SRC — build the zh_overlay target first; without it the APK
      carries none of the fork's Data/ or Art/, and the game starts on the retail files alone."
fi
cp -R "$OVERLAY_SRC"/. "$ASSETS_OVERLAY/"
say "  Staged the game overlay ($(du -sh "$ASSETS_OVERLAY" | cut -f1))"

(
    cd "$ASSETS_OVERLAY"
    # Every entry carries the file's size and SHA-256, so AndroidMain verifies the extraction
    # before writing the completion marker and again on the next launch.  A version over the
    # overlay's names and contents makes a new APK replace the old extraction; the hashes make a
    # damaged extraction fail even when the marker says the version matches.
    entries() {
        find . -type f ! -name '.extracted' -printf '%P\n' | LC_ALL=C sort \
            | while IFS= read -r f; do
                printf '%s\t%s\t%s\n' "$f" "$(stat -c %s "$f")" "$(hash_file "$f")"
            done
    }
    VERSION=$(entries | cksum | cut -d' ' -f1)
    {
        printf '#version %s\n' "$VERSION"
        entries
    } > "$ANDROID_PROJECT/app/src/main/assets/overlay-manifest.txt"
)
say "  Wrote assets/overlay-manifest.txt ($(wc -l < "$ANDROID_PROJECT/app/src/main/assets/overlay-manifest.txt") files)"

# --- 4. AndroidManifest.xml ---
# The manifest is a source file of the project (app/src/main/AndroidManifest.xml) and is not copied:
# its component names, permissions and features are edited there and nowhere else, and the check
# above refuses to package a tree without it.
say "Manifest: app/src/main/AndroidManifest.xml"

# --- 5. Resources the launcher draws from ---
# Every string, colour, theme, the adaptive icon and the overlay artwork are checked-in resources of
# the Android project (app/src/main/res).  They are not copied: the Compose screens hold no English
# and no colours of their own, and a resource that is a build output is a resource no review sees.
# Tools/verify-android-resources.py checks the Arabic set, the icon's alpha channel and the version
# wiring; this only states what will be packaged.
say "Resources in the project: $(find "$RES_SRC" -name '*.xml' | wc -l) XML files and \
$(find "$RES_SRC" -name '*.png' | wc -l) images"
for density in mdpi hdpi xhdpi xxhdpi xxxhdpi; do
    for icon in ic_launcher.png ic_launcher_round.png; do
        [[ -f "$RES_SRC/mipmap-$density/$icon" ]] || fail "launcher icon missing at $RES_SRC/mipmap-$density/$icon"
    done
done
for icon in ic_launcher.xml ic_launcher_round.xml; do
    [[ -f "$RES_SRC/mipmap-anydpi-v26/$icon" ]] || fail "adaptive launcher icon missing at $RES_SRC/mipmap-anydpi-v26/$icon"
done
[[ -f "$RES_SRC/drawable-nodpi/ic_launcher_foreground.png" ]] \
    || fail "adaptive launcher foreground missing at $RES_SRC/drawable-nodpi/ic_launcher_foreground.png"

# --- 6. res/xml ---
# network_security_config.xml (no cleartext, system trust anchors only) and file_paths.xml (the
# FileProvider's cache root the logs ZIP is shared from) are source files of the project too.
say "res/xml: network_security_config.xml, file_paths.xml"

# --- 7. Gradle build files ---
# They are checked in (android/settings.gradle.kts, android/build.gradle.kts,
# android/app/build.gradle.kts, android/gradle.properties, android/gradle/wrapper), so the project can
# be opened and built without this script.  The version values reach it through the environment
# (exported at the top of this script) instead of being substituted into a generated file.
say "Gradle project: android/ (checked in)"

# --- 8. local.properties ---
cat > "$ANDROID_PROJECT/local.properties" <<EOF
sdk.dir=$ANDROID_HOME
ndk.dir=$ANDROID_NDK_HOME
EOF

# --- 9. Debug keystore ---
if [[ ! -f "$ANDROID_PROJECT/app/debug.keystore" ]]; then
    say "Generating debug keystore..."
    keytool -genkey -v -keystore "$ANDROID_PROJECT/app/debug.keystore" \
        -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=Android Debug,O=Android,C=US" \
        -storepass android -keypass android
fi

# --- 10. Gradle wrapper ---
# android/gradle/wrapper/gradle-wrapper.properties is checked in; gradlew and the wrapper jar are
# build outputs (ignored by git) and are generated here the first time this runs on a machine.
cd "$ANDROID_PROJECT"
# The wrapper is pinned to the published checksum of the 8.9 binary distribution, so ./gradlew
# verifies what it downloads and every machine builds with the same Gradle.
GRADLE_DISTRIBUTION_SHA256="d725d707bfabd4dfdc958c624003b3c80accc03f7037b5122c4b1d0ef15cecab"
# Retried, because generating the wrapper resolves the plugin's own dependencies from Maven Central
# and a rate-limited mirror (HTTP 429) fails the step before a single line of this project is
# compiled.  Three attempts with a pause between them turn a transient refusal into a slower build
# instead of a red run.
if [[ ! -x gradlew ]]; then
    say "  gradlew is absent; generating it"
    wrapper_attempt=1
    until gradle wrapper --gradle-version 8.9 \
            --gradle-distribution-sha256-sum "$GRADLE_DISTRIBUTION_SHA256"; do
      if (( wrapper_attempt >= 3 )); then
        fail "Failed to generate Gradle wrapper (3 attempts)"
      fi
      say "  wrapper generation failed (attempt ${wrapper_attempt}); retrying"
      wrapper_attempt=$((wrapper_attempt + 1))
      sleep $((wrapper_attempt * 15))
    done
    chmod +x gradlew
fi

# The renderer identity travels inside the APK.  It is generated from the same
# ZH_RENDERER_BACKEND that Gradle reads for BuildConfig and that the native marker was checked
# against, so a mismatch is visible in the packaged bytes.  The commit, ELF build ID and hashes
# make the packaged library independently identifiable: the launcher commit alone is not proof.
ASSETS_ROOT="$APP_MAIN/assets"
mkdir -p "$ASSETS_ROOT"
RENDERER_IDENTITY="$ASSETS_ROOT/renderer-identity.txt"
ELF_BUILD_ID=$("$READELF" -n "$GAME_LIB" 2>/dev/null | sed -n 's/.*Build ID: //p' | head -1)
[[ -n "$ELF_BUILD_ID" ]] || fail "libgenerals.so has no ELF Build ID; cannot identify the native build"
BUILD_SHA256=$(hash_file "$GAME_LIB")
PACKAGED_SHA256=$(hash_file "$JNILIBS/libgenerals.so")
cat > "$RENDERER_IDENTITY" <<EOF
backend=$RENDERER_BACKEND_LOWER
native=$RENDERER_MARKER
cmake=$CMAKE_RENDERER
library=libgenerals.so
commit=$SOURCE_COMMIT
elf_build_id=$ELF_BUILD_ID
build_sha256=$BUILD_SHA256
packaged_sha256=$PACKAGED_SHA256
EOF
say "Renderer identity: $RENDERER_IDENTITY"
say "Native build: commit=$SOURCE_COMMIT elf_build_id=$ELF_BUILD_ID"

# --- 11. Test and build with Gradle ---
# The launcher's host tests run first: they are pure Kotlin and need no device, and a failing one must
# stop the APK rather than ship a screen whose rules are broken.
say "Running the launcher's host tests..."
# Robolectric resolves its android-all runtime through Gradle, so a cold Gradle cache fetches it
# from Maven Central, which rate-limits shared CI addresses (HTTP 429).  Only that resolution
# failure is retried, with a backoff long enough to outlast the window; a failed test is reported
# at once.
HOST_TEST_LOG="$ANDROID_PROJECT/app/build/host-tests.log"
mkdir -p "$(dirname "$HOST_TEST_LOG")"
test_attempt=1
test_attempts=4
while true; do
    if ./gradlew testReleaseUnitTest --no-daemon 2>&1 | tee "$HOST_TEST_LOG"; then
        break
    fi
    if ! grep -qE 'status code 429|Could not (download|resolve|GET)' "$HOST_TEST_LOG"; then
        fail "The launcher's host tests failed"
    fi
    if (( test_attempt >= test_attempts )); then
        fail "The launcher's host tests could not resolve the Robolectric SDK: Maven Central kept refusing the download"
    fi
    backoff=$(( 30 * (1 << (test_attempt - 1)) ))
    say "  the Robolectric SDK download failed (attempt ${test_attempt}); retrying in ${backoff}s"
    test_attempt=$((test_attempt + 1))
    sleep "$backoff"
done

say "Building APK with Gradle..."
./gradlew assembleRelease --no-daemon || fail "Gradle build failed"

# --- 12. Copy output ---
APK_PATH="$ANDROID_PROJECT/app/build/outputs/apk/release/app-release.apk"
AAB_PATH="$ANDROID_PROJECT/app/build/outputs/bundle/release/app-release.aab"

if [[ -f "$APK_PATH" ]]; then
    cp "$APK_PATH" "$OUT_DIR/ZeroHourReforged.apk"
    APK="$OUT_DIR/ZeroHourReforged.apk"
    # Verify the bytes that ship, not just the inputs: the identity asset and the packaged engine
    # must both name this build's renderer.
    IDENTITY_IN_APK=$(unzip -p "$APK" assets/renderer-identity.txt 2>/dev/null || true)
    grep -Fxq "backend=$RENDERER_BACKEND_LOWER" <<< "$IDENTITY_IN_APK" \
        || fail "packaged renderer-identity.txt does not name $RENDERER_BACKEND_LOWER"
    grep -Fxq "native=$RENDERER_MARKER" <<< "$IDENTITY_IN_APK" \
        || fail "packaged renderer-identity.txt does not carry $RENDERER_MARKER"
    grep -Fxq "commit=$SOURCE_COMMIT" <<< "$IDENTITY_IN_APK" \
        || fail "packaged renderer-identity.txt does not name source commit $SOURCE_COMMIT"
    grep -Fxq "elf_build_id=$ELF_BUILD_ID" <<< "$IDENTITY_IN_APK" \
        || fail "packaged renderer-identity.txt does not name ELF build ID $ELF_BUILD_ID"
    grep -Fxq "packaged_sha256=$PACKAGED_SHA256" <<< "$IDENTITY_IN_APK" \
        || fail "packaged renderer-identity.txt does not name the staged library hash"
    VERIFY_TMP=$(mktemp -d)
    trap 'rm -rf "$VERIFY_TMP"' EXIT
    unzip -p "$APK" lib/arm64-v8a/libgenerals.so > "$VERIFY_TMP/libgenerals.so" 2>/dev/null \
        || fail "the APK has no lib/arm64-v8a/libgenerals.so"
    verify_native_identity "$VERIFY_TMP/libgenerals.so"
    PACKAGED_BUILD_ID=$("$READELF" -n "$VERIFY_TMP/libgenerals.so" 2>/dev/null | sed -n 's/.*Build ID: //p' | head -1)
    [[ "$PACKAGED_BUILD_ID" == "$ELF_BUILD_ID" ]] \
        || fail "packaged libgenerals.so ELF build ID '$PACKAGED_BUILD_ID' does not match the built library '$ELF_BUILD_ID'"
    [[ "$(hash_file "$VERIFY_TMP/libgenerals.so")" == "$PACKAGED_SHA256" ]] \
        || fail "packaged libgenerals.so SHA-256 does not match the staged library"
    if [[ "$ZH_RENDERER_BACKEND" == "GLES" ]]; then
        if [[ -e "$JNILIBS/libgpuinfo.so" ]]; then
            fail "the GLES APK staged the Vulkan GPU probe"
        fi
    else
        if [[ ! -e "$JNILIBS/libgpuinfo.so" ]]; then
            fail "the Vulkan APK did not stage the Vulkan GPU probe"
        fi
    fi
    rm -rf "$VERIFY_TMP"
    trap - EXIT
    say "APK created: $APK (renderer $ZH_RENDERER_BACKEND verified)"
fi

if [[ -f "$AAB_PATH" ]]; then
    cp "$AAB_PATH" "$OUT_DIR/ZeroHourReforged.aab"
    say "AAB created: $OUT_DIR/ZeroHourReforged.aab"
fi

say "Packaging complete!"