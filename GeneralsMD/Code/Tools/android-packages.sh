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

# --- Parse arguments ---
BUILD_DIR=""
CONFIG="Release"
OUT_DIR=""

while [ $# -gt 0 ]; do
    case "$1" in
        --build) BUILD_DIR="$2"; shift 2 ;;
        --config) CONFIG="$2"; shift 2 ;;
        --out) OUT_DIR="$2"; shift 2 ;;
        *) fail "Unknown argument: $1" ;;
    esac
done

[ -n "$BUILD_DIR" ] || fail "--build <dir> required"
[ -d "$BUILD_DIR" ] || fail "Build directory not found: $BUILD_DIR"
[ -n "$OUT_DIR" ] || fail "--out <dir> required"

# Version values come from the workflow (or a local build).  They are embedded in the generated
# Gradle defaultConfig, not just in the APK filename, so the package manager reports them too.
VERSION_NAME="${ZH_VERSION_NAME:-1.0}"
VERSION_CODE="${ZH_VERSION_CODE:-1}"
[[ "$VERSION_CODE" =~ ^[1-9][0-9]*$ ]] \
    || fail "ZH_VERSION_CODE must be a positive integer, got '$VERSION_CODE'"
[[ "$VERSION_NAME" =~ ^[0-9A-Za-z][0-9A-Za-z._+-]*$ ]] \
    || fail "ZH_VERSION_NAME contains characters that are not valid in a version/tag, got '$VERSION_NAME'"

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
PROJECT_ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
ANDROID_PROJECT="$PROJECT_ROOT/android"
JNILIBS="$ANDROID_PROJECT/app/src/main/jniLibs/arm64-v8a"
JAVA_SDL="$ANDROID_PROJECT/app/src/main/java/org/libsdl/app"
JAVA_GAME="$ANDROID_PROJECT/app/src/main/java/io/github/olcayseygan/ZeroHourReforged"
KOTLIN_GAME="$ANDROID_PROJECT/app/src/main/kotlin/io/github/olcayseygan/ZeroHourReforged"
KOTLIN_TEST="$ANDROID_PROJECT/app/src/test/kotlin/io/github/olcayseygan/ZeroHourReforged"
RES_VALUES="$ANDROID_PROJECT/app/src/main/res/values"
RES_VALUES_NIGHT="$ANDROID_PROJECT/app/src/main/res/values-night"
RES_VALUES_AR="$ANDROID_PROJECT/app/src/main/res/values-ar"
ASSETS_OVERLAY="$ANDROID_PROJECT/app/src/main/assets/overlay"
ASSETS_STALE="$ANDROID_PROJECT/app/src/main/assets/gamedata"

# Clean and create directories
rm -rf "$JNILIBS" "$JAVA_SDL" "$JAVA_GAME" "$KOTLIN_GAME" "$KOTLIN_TEST" "$ASSETS_OVERLAY" "$ASSETS_STALE"
rm -rf "$ANDROID_PROJECT/app/src/main/res"
mkdir -p "$JNILIBS" "$JAVA_SDL" "$JAVA_GAME" "$KOTLIN_GAME" "$KOTLIN_TEST" "$ASSETS_OVERLAY"
mkdir -p "$RES_VALUES" "$RES_VALUES_NIGHT" "$RES_VALUES_AR" "$ANDROID_PROJECT/app/src/main/res/xml"

# --- 1. Native Libraries ---
say "Staging native libraries..."

# Find the main game library (libgenerals.so)
GAME_LIB=$(find "$BUILD_DIR" -name "libgenerals.so" -not -path "*/_deps/*" 2>/dev/null | head -1)
if [[ -z "$GAME_LIB" ]]; then
    fail "libgenerals.so not found — run CMake build first."
fi
cp "$GAME_LIB" "$JNILIBS/libgenerals.so"
say "Packaging game library: libgenerals.so ($(du -h "$GAME_LIB" | cut -f1))"

# The NDK tools are the only reliable way to read an AArch64 Android ELF here.  They also make the
# dependency decision below evidence-based: a hard-coded list of .so names cannot tell a static
# archive from a missing shared library, and that guess is what produced the old warnings.
NDK_TOOL_BIN=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" -maxdepth 2 -type d -name bin 2>/dev/null | head -1)
[[ -n "$NDK_TOOL_BIN" ]] || fail "no LLVM toolchain under $ANDROID_NDK_HOME"
READELF="$NDK_TOOL_BIN/llvm-readelf"
NM="$NDK_TOOL_BIN/llvm-nm"
[[ -x "$READELF" && -x "$NM" ]] || fail "llvm-readelf/llvm-nm not found in $NDK_TOOL_BIN"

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

# --- 2b. The game's own Java classes ---
# The launcher (SetupActivity and its folder/validation/audio helpers), NativeActivity (SDLActivity's
# subclass), NativeApplication and the launch arguments it hands SDL.  They used to live in Main/java and never reached
# the APK, which left the manifest naming classes that did not exist.
say "Staging the game's Java classes..."
JAVA_GAME_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/java/io/github/olcayseygan/ZeroHourReforged"
if [[ ! -d "$JAVA_GAME_SRC" ]]; then
    fail "the game's Java sources are missing at $JAVA_GAME_SRC"
fi
cp "$JAVA_GAME_SRC"/*.java "$JAVA_GAME/"
say "  Staged $(ls "$JAVA_GAME" | wc -l) Java files"

# --- 2c. The launcher's Kotlin (Jetpack Compose) sources ---
# The Material 3 launcher, the compatibility screen and the shared design system are Kotlin: a
# Compose tree is built by @Composable functions, which Java cannot express. They are staged into
# their own source root and compiled by the Kotlin plugin together with the Java above, so the two
# halves see each other's classes.
say "Staging the launcher's Kotlin sources..."
KOTLIN_GAME_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/kotlin/io/github/olcayseygan/ZeroHourReforged"
if [[ ! -d "$KOTLIN_GAME_SRC" ]]; then
    fail "the launcher's Kotlin sources are missing at $KOTLIN_GAME_SRC"
fi
cp -R "$KOTLIN_GAME_SRC"/. "$KOTLIN_GAME/"
say "  Staged $(find "$KOTLIN_GAME" -name '*.kt' | wc -l) Kotlin files"

# The launcher's host-JVM tests: the appearance rules, the status-tone mapping, the byte formatting,
# the WCAG contrast of the palette, the layout breakpoints and the compatibility presentation. They
# are pure Kotlin with no Android types, so they run on the build host before packaging.
KOTLIN_TEST_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/test/kotlin/io/github/olcayseygan/ZeroHourReforged"
if [[ ! -d "$KOTLIN_TEST_SRC" ]]; then
    fail "the launcher's Kotlin tests are missing at $KOTLIN_TEST_SRC"
fi
cp -R "$KOTLIN_TEST_SRC"/. "$KOTLIN_TEST/"
say "  Staged $(find "$KOTLIN_TEST" -name '*.kt' | wc -l) Kotlin test files"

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
FONTS_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/res/fonts"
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

# dxvk.conf — tuned translation-layer defaults (even though we use SDL3 GPU, keep for compatibility)
cat > "$ASSETS_OVERLAY/dxvk.conf" <<'EOF'
# DXVK configuration for Zero Hour Reforged on Android.
dxvk.logLevel = none
d3d9.samplerAnisotropy = 16
dxvk.enableMemoryDefrag = False
EOF
say "  Staged: dxvk.conf"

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
# AndroidMain extracts it from assets/overlay on first run.  The packaged defaults above live in the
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
    hash_file() {
        if command -v sha256sum >/dev/null 2>&1; then
            sha256sum "$1" | cut -d' ' -f1
        else
            shasum -a 256 "$1" | cut -d' ' -f1
        fi
    }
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
say "Staging AndroidManifest.xml..."
MANIFEST_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/AndroidManifest.xml"
if [[ -f "$MANIFEST_SRC" ]]; then
    cp "$MANIFEST_SRC" "$ANDROID_PROJECT/app/src/main/AndroidManifest.xml"
else
    fail "AndroidManifest.xml not found at $MANIFEST_SRC"
fi

# --- 5. Resources the launcher draws from ---
# The Compose screens hold no English and no colours of their own: every string, the window colours
# and the window themes live in the repository (Main/res), so a wording change is a source change
# and the two Activities cannot drift from the design system.  The official launcher icon and its
# adaptive layers are copied from source as well; no artwork is generated here.
say "Staging the launcher's resources..."
RES_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/res"
for resource in strings.xml themes.xml colors.xml; do
    if [[ ! -f "$RES_SRC/values/$resource" ]]; then
        fail "the launcher's resource values/$resource is missing at $RES_SRC"
    fi
    cp "$RES_SRC/values/$resource" "$RES_VALUES/$resource"
done
for resource in "$RES_SRC/values-night"/*.xml; do
    [[ -f "$resource" ]] || fail "the launcher's dark-theme resources are missing at $RES_SRC/values-night"
    cp "$resource" "$RES_VALUES_NIGHT/"
done
for resource in "$RES_SRC/values-ar"/*.xml; do
    [[ -f "$resource" ]] || fail "the launcher's Arabic resources are missing at $RES_SRC/values-ar"
    cp "$resource" "$RES_VALUES_AR/"
done
say "  Staged $(ls "$RES_VALUES" | wc -l) values files, $(ls "$RES_VALUES_NIGHT" | wc -l) night files and $(ls "$RES_VALUES_AR" | wc -l) Arabic files"

# The launcher icon is the official Generals artwork from the reference repository, with a real
# alpha channel.  Copy every density and the adaptive layers instead of generating a placeholder.
for density in mdpi hdpi xhdpi xxhdpi xxxhdpi; do
    mkdir -p "$ANDROID_PROJECT/app/src/main/res/mipmap-$density"
    for icon in ic_launcher.png ic_launcher_round.png; do
        source_icon="$RES_SRC/mipmap-$density/$icon"
        [[ -f "$source_icon" ]] || fail "launcher icon missing at $source_icon"
        cp "$source_icon" "$ANDROID_PROJECT/app/src/main/res/mipmap-$density/$icon"
    done
done
mkdir -p "$ANDROID_PROJECT/app/src/main/res/mipmap-anydpi-v26" \
         "$ANDROID_PROJECT/app/src/main/res/drawable-nodpi"
for icon in ic_launcher.xml ic_launcher_round.xml; do
    source_icon="$RES_SRC/mipmap-anydpi-v26/$icon"
    [[ -f "$source_icon" ]] || fail "adaptive launcher icon missing at $source_icon"
    cp "$source_icon" "$ANDROID_PROJECT/app/src/main/res/mipmap-anydpi-v26/$icon"
done
source_foreground="$RES_SRC/drawable-nodpi/ic_launcher_foreground.png"
[[ -f "$source_foreground" ]] || fail "adaptive launcher foreground missing at $source_foreground"
cp "$source_foreground" "$ANDROID_PROJECT/app/src/main/res/drawable-nodpi/ic_launcher_foreground.png"
say "  Staged the official launcher icon at five densities plus the adaptive layers"

# The touch overlay brings its own artwork: the floating toolbox icon and the editor's backdrop.
# Staged with the launcher icon, so a drawable the Java code names is never missing from the APK.
mkdir -p "$ANDROID_PROJECT/app/src/main/res/drawable"
for artwork in "$RES_SRC/drawable"/*.xml; do
    [[ -f "$artwork" ]] || continue
    cp "$artwork" "$ANDROID_PROJECT/app/src/main/res/drawable/"
done
for artwork in "$RES_SRC/drawable-nodpi"/*.png; do
    [[ -f "$artwork" ]] || continue
    cp "$artwork" "$ANDROID_PROJECT/app/src/main/res/drawable-nodpi/"
done
say "  Staged $(ls "$ANDROID_PROJECT/app/src/main/res/drawable" | wc -l) overlay drawables"


# --- 6. network_security_config.xml ---
cat > "$ANDROID_PROJECT/app/src/main/res/xml/network_security_config.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<network-security-config>
    <base-config cleartextTrafficPermitted="false">
        <trust-anchors>
            <certificates src="system" />
        </trust-anchors>
    </base-config>
</network-security-config>
EOF

# --- 7. (themes.xml, colors.xml and strings.xml are staged from Main/res in step 5) ---

# --- 7b. Launcher icon ---
# The icon is staged from Main/res in step 5: official artwork, five PNG densities and the adaptive
# foreground/background layers.  Nothing is generated here, so the launcher cannot fall back to a
# placeholder design.

# --- 8. file_paths.xml for FileProvider ---
mkdir -p "$ANDROID_PROJECT/app/src/main/res/xml"
cat > "$ANDROID_PROJECT/app/src/main/res/xml/file_paths.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<paths xmlns:android="http://schemas.android.com/apk/res/android">
    <files-path name="logs" path="." />
    <cache-path name="cache" path="." />
    <external-files-path name="external_files" path="." />
    <external-cache-path name="external_cache" path="." />
</paths>
EOF

# --- 9. build.gradle.kts ---
say "Creating Gradle build files..."
cat > "$ANDROID_PROJECT/build.gradle.kts" <<'EOF'
// AGP 8.5.0 and Gradle 8.9 are the destination's pinned toolchain; Kotlin 2.1.0 is the release whose
// Gradle plugin covers both (it supports AGP 7.3.1 and newer, and Gradle up to 8.11).  From Kotlin
// 2.0 the Compose compiler is a Gradle plugin of its own - org.jetbrains.kotlin.plugin.compose - and
// it must carry exactly the Kotlin version; composeOptions.kotlinCompilerExtensionVersion is gone.
plugins {
    id("com.android.application") version "8.5.0" apply false
    id("org.jetbrains.kotlin.android") version "2.1.0" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.1.0" apply false
}

tasks.register("clean", Delete::class) {
    delete(buildDir)
}
EOF

cat > "$ANDROID_PROJECT/settings.gradle.kts" <<'EOF'
pluginManagement {
    repositories {
        gradlePluginPortal()
        google()
        mavenCentral()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}
rootProject.name = "ZeroHourReforged"
include(":app")
EOF

cat > "$ANDROID_PROJECT/app/build.gradle.kts" <<'EOF'
plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "io.github.olcayseygan.ZeroHourReforged"
    compileSdk = 34

    defaultConfig {
        applicationId = "io.github.olcayseygan.ZeroHourReforged"
        minSdk = 34
        targetSdk = 34
        versionCode = @ZH_VERSION_CODE@
        versionName = "@ZH_VERSION_NAME@"

        // The commit this APK was built from. NativeApplication logs it as its first line, so an
        // installed APK identifies itself instead of being trusted to be the newest artifact; the
        // workflow passes the commit in, and an unset value says so rather than guessing.
        val sourceCommit = System.getenv("ZH_SOURCE_COMMIT") ?: "unknown"
        buildConfigField("String", "SOURCE_COMMIT", "\"${sourceCommit}\"")

        ndk {
            abiFilters.add("arm64-v8a")
        }
    }

    sourceSets {
        getByName("main") {
            // Staged by android-packages.sh: the game's Java (SDL3's glue lands in java/org/libsdl/app,
            // which is why there is no second Java root) and the launcher's Kotlin.  Both are compiled
            // together, so the Java Activities can host the Compose tree and the Kotlin screens can
            // read the Java storage classes.
            java.srcDirs("src/main/java")
            kotlin.srcDirs("src/main/kotlin")
        }
        getByName("test") {
            kotlin.srcDirs("src/test/kotlin")
        }
    }

    signingConfigs {
        getByName("debug") {
            storeFile = file("debug.keystore")
            storePassword = "android"
            keyAlias = "androiddebugkey"
            keyPassword = "android"
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            isShrinkResources = false
            signingConfig = signingConfigs.getByName("debug")
        }
        debug {
            isDebuggable = true
            isMinifyEnabled = false
            isShrinkResources = false
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    buildFeatures {
        // Turns on the Compose compiler for this module.  The compiler itself comes from the
        // org.jetbrains.kotlin.plugin.compose plugin, not from a dependency.
        compose = true
        // BuildConfig.SOURCE_COMMIT: the commit the APK was built from.
        buildConfig = true
    }

    testOptions {
        // Robolectric launches the real Activities against the packaged manifest and resources, so
        // the launcher's startup path is executed in CI instead of only compiled.
        unitTests.isIncludeAndroidResources = true
    }

    // Both halves are compiled for JDK 17; the Kotlin plugin fails the build when the Java target
    // disagrees, so they are set together.
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    packaging {
        jniLibs {
            // Keep the manifest's extractNativeLibs=false: the libraries are mapped straight out of
            // the APK, which is what lets SDLActivity find libgenerals.so in nativeLibraryDir.
            useLegacyPackaging = false
            // libandroidx.graphics.path.so comes from androidx.graphics:graphics-path, a dependency
            // of Compose's ui-graphics.  It is the native half of the PathIterator backport:
            // ConicConverter's JNI is reached only from Compose's Path.iterator(), and Compose only
            // takes that backport below API 34 - from API 34 on it uses the platform's
            // android.graphics.PathIterator.  minSdk is 34 here, so the library is unreachable, and
            // no screen in this app touches androidx.compose.ui.graphics.Path at all
            // (ComposePathUsageTest fails if one starts to).
            //
            // Re-enable it by deleting this line when either changes: minSdk drops below 34, or a
            // screen iterates a Path (Path.iterator(), PathMeasure over a Path, PathParser output).
            // Then the APK must carry the library, or any build with a lower minSdk dies with
            // UnsatisfiedLinkError the first time such a screen iterates a path.  build-android.yml
            // accepts it as an allowed optional library and still requires it to be AArch64, so
            // re-enabling needs no change to the workflow.
            excludes.add("**/libandroidx.graphics.path.so")
        }
    }
}

kotlin {
    compilerOptions {
        // jvmTarget is a Property<JvmTarget>, so it is set through the setter rather than assigned a
        // string.
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

// The theme-contract and Compose-dependency tests read the staged manifest, resources and build file
// rather than a copy of them, so the module directory is handed over explicitly instead of being
// inferred from the JVM's working directory.
tasks.withType<Test>().configureEach {
    systemProperty("zerohour.module.dir", projectDir.absolutePath)
}

dependencies {
    // SDLActivity needs androidx.core for ContextCompat; the Compose hosts need ComponentActivity.
    implementation("androidx.core:core:1.13.1")
    implementation("androidx.activity:activity-compose:1.9.2")

    // Jetpack Compose, pinned by the BOM so every Compose artifact resolves to one tested set
    // (material3 1.3.0, ui/foundation/runtime 1.7.3 - the newest set that builds against
    // compileSdk 34).
    implementation(platform("androidx.compose:compose-bom:2024.09.03"))
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-graphics")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("androidx.compose.material3:material3")
    // Icons.Filled.CheckCircle/Warning/Info/Close and the auto-mirrored back arrow.
    implementation("androidx.compose.material:material-icons-core")

    // Compose's own tooling (the @Preview annotation and the layout inspector) is debug-only: it is
    // not part of the shipped app.
    debugImplementation("androidx.compose.ui:ui-tooling")

    // The launcher's host-JVM tests (appearance, status tones, byte formatting, palette contrast,
    // layout breakpoints, compatibility presentation). Pure Kotlin, no Android types, so they run on
    // the build host.
    testImplementation("junit:junit:4.13.2")
    // LauncherStartupTest builds the real SetupActivity/CompatibilityActivity and composes the real
    // screens.  That is the only check that would have caught the launcher dying on its first frame
    // because Compose cannot decode an adaptive-icon XML, which no compile-time or resource check
    // sees.
    testImplementation("org.robolectric:robolectric:4.14.1")
    // The Compose test rule: Robolectric runs the launcher's real composition on the host, so the
    // bottom bar, the help dialogs and the page switch can be driven by their semantics (found by
    // label, not by pixel) instead of only compiled. Test-only: nothing here reaches the APK.
    testImplementation("androidx.compose.ui:ui-test-junit4")
}
EOF

python3 - "$ANDROID_PROJECT/app/build.gradle.kts" "$VERSION_CODE" "$VERSION_NAME" <<'PY'
import pathlib
import sys
path = pathlib.Path(sys.argv[1])
code = sys.argv[2]
name = sys.argv[3]
text = path.read_text(encoding="utf-8")
if "@ZH_VERSION_CODE@" not in text or "@ZH_VERSION_NAME@" not in text:
    raise SystemExit("version placeholders are missing from the generated build.gradle.kts")
path.write_text(text.replace("@ZH_VERSION_CODE@", code).replace("@ZH_VERSION_NAME@", name),
                encoding="utf-8")
PY

# --- 10. local.properties ---
cat > "$ANDROID_PROJECT/local.properties" <<EOF
sdk.dir=$ANDROID_HOME
ndk.dir=$ANDROID_NDK_HOME
EOF

# --- 11. gradle.properties ---
cat > "$ANDROID_PROJECT/gradle.properties" <<'EOF'
org.gradle.jvmargs=-Xmx4g -Dfile.encoding=UTF-8
android.useAndroidX=true
# Every dependency is already an AndroidX artifact; Jetifier would only rewrite Compose's own jars.
android.enableJetifier=false
android.nonTransitiveRClass=true
kotlin.code.style=official
# Reuse task outputs between invocations (CI restores ~/.gradle through gradle/actions/setup-gradle),
# and run independent tasks in parallel.  Neither changes what is produced, only how long it takes.
org.gradle.caching=true
org.gradle.parallel=true
EOF

# --- 12. Debug keystore ---
if [[ ! -f "$ANDROID_PROJECT/app/debug.keystore" ]]; then
    say "Generating debug keystore..."
    keytool -genkey -v -keystore "$ANDROID_PROJECT/app/debug.keystore" \
        -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=Android Debug,O=Android,C=US" \
        -storepass android -keypass android
fi

# --- 13. Generate Gradle wrapper ---
say "Generating Gradle wrapper..."
cd "$ANDROID_PROJECT"
# The wrapper is pinned to the published checksum of the 8.9 binary distribution, so ./gradlew
# verifies what it downloads and every machine builds with the same Gradle.
GRADLE_DISTRIBUTION_SHA256="d725d707bfabd4dfdc958c624003b3c80accc03f7037b5122c4b1d0ef15cecab"
# Retried, because generating the wrapper resolves the plugin's own dependencies from Maven Central
# and a rate-limited mirror (HTTP 429) fails the step before a single line of this project is
# compiled.  Three attempts with a pause between them turn a transient refusal into a slower build
# instead of a red run.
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

# --- 14. Test and build with Gradle ---
# The launcher's host tests run first: they are pure Kotlin and need no device, and a failing one must
# stop the APK rather than ship a screen whose rules are broken.
say "Running the launcher's host tests..."
./gradlew testReleaseUnitTest --no-daemon || fail "The launcher's host tests failed"

say "Building APK with Gradle..."
./gradlew assembleRelease --no-daemon || fail "Gradle build failed"

# --- 15. Copy output ---
APK_PATH="$ANDROID_PROJECT/app/build/outputs/apk/release/app-release.apk"
AAB_PATH="$ANDROID_PROJECT/app/build/outputs/bundle/release/app-release.aab"

if [[ -f "$APK_PATH" ]]; then
    cp "$APK_PATH" "$OUT_DIR/ZeroHourReforged.apk"
    say "APK created: $OUT_DIR/ZeroHourReforged.apk"
fi

if [[ -f "$AAB_PATH" ]]; then
    cp "$AAB_PATH" "$OUT_DIR/ZeroHourReforged.aab"
    say "AAB created: $OUT_DIR/ZeroHourReforged.aab"
fi

say "Packaging complete!"