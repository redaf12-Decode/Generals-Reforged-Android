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
ASSETS_GAMEDATA="$ANDROID_PROJECT/app/src/main/assets/gamedata"
ASSETS_OVERLAY="$ANDROID_PROJECT/app/src/main/assets/overlay"

# Clean and create directories
rm -rf "$JNILIBS" "$JAVA_SDL" "$JAVA_GAME" "$ASSETS_GAMEDATA" "$ASSETS_OVERLAY"
mkdir -p "$JNILIBS" "$JAVA_SDL" "$JAVA_GAME" "$ASSETS_GAMEDATA" "$ASSETS_OVERLAY"
mkdir -p "$ANDROID_PROJECT/app/src/main/res/values" "$ANDROID_PROJECT/app/src/main/res/xml" "$ANDROID_PROJECT/app/src/main/res/mipmap-hdpi" "$ANDROID_PROJECT/app/src/main/res/mipmap-mdpi" "$ANDROID_PROJECT/app/src/main/res/mipmap-xhdpi" "$ANDROID_PROJECT/app/src/main/res/mipmap-xxhdpi" "$ANDROID_PROJECT/app/src/main/res/mipmap-xxxhdpi"

# --- 1. Native Libraries ---
say "Staging native libraries..."

# Find the main game library (libgenerals.so)
GAME_LIB=$(find "$BUILD_DIR" -name "libgenerals.so" -not -path "*/_deps/*" 2>/dev/null | head -1)
if [[ -z "$GAME_LIB" ]]; then
    fail "libgenerals.so not found — run CMake build first."
fi
cp "$GAME_LIB" "$JNILIBS/libgenerals.so"
say "Packaging game library: libgenerals.so ($(du -h "$GAME_LIB" | cut -f1))"

# Required runtime libraries (DT_NEEDED by libgenerals.so)
declare -a REQUIRED_LIBS=(
    "libSDL3.so:_deps/sdl3-build/libSDL3.so"
    "libSDL3_image.so:_deps/sdl3_image-build/libSDL3_image.so"
    "libfreetype.so:_deps/freetype-build/libfreetype.so"
    "libglslang.so:_deps/glslang-build/glslang/libglslang.so"
    "libspirv_cross.so:_deps/spirv-cross-build/libspirv_cross.so"
    "libspirv_cross_c.so:_deps/spirv-cross-build/libspirv_cross_c.so"
    "libspirv_cross_glsl.so:_deps/spirv-cross-build/libspirv_cross_glsl.so"
    "libmbedtls.so:_deps/mbedtls-build/library/libmbedtls.so"
    "libmbedx509.so:_deps/mbedtls-build/library/libmbedx509.so"
    "libmbedcrypto.so:_deps/mbedtls-build/library/libmbedcrypto.so"
    "libminiaudio.so:libminiaudio.so"  # Built as part of main lib
    "libgamespy.so:libgamespy.so"  # GamespySDK puts it at build root
)

for entry in "${REQUIRED_LIBS[@]}"; do
    name="${entry%%:*}"
    primary_rel="${entry#*:}"
    src="$BUILD_DIR/$primary_rel"
    if [[ ! -f "$src" ]]; then
        # Search more broadly
        src=$(find "$BUILD_DIR" -maxdepth 6 -name "$name" 2>/dev/null | head -1)
    fi
    if [[ -z "$src" || ! -f "$src" ]]; then
        # Some libraries might be linked statically, check if it's actually needed
        say "WARNING: $name not found — may be linked statically"
        continue
    fi
    cp "$src" "$JNILIBS/"
    say "  Staged: $name"
done

# libc++_shared.so from the NDK (ANDROID_STL=c++_shared)
LIBCXX=$(ls "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so 2>/dev/null | head -1)
if [[ -z "$LIBCXX" ]]; then
    fail "libc++_shared.so not found in the NDK sysroot."
fi
cp "$LIBCXX" "$JNILIBS/"
say "  Staged: libc++_shared.so"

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
# subclass), NativeBridge and NativeApplication.  They used to live in Main/java and never reached
# the APK, which left the manifest naming classes that did not exist.
say "Staging the game's Java classes..."
JAVA_GAME_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/java/io/github/olcayseygan/ZeroHourReforged"
if [[ ! -d "$JAVA_GAME_SRC" ]]; then
    fail "the game's Java sources are missing at $JAVA_GAME_SRC"
fi
cp "$JAVA_GAME_SRC"/*.java "$JAVA_GAME/"
say "  Staged $(ls "$JAVA_GAME" | wc -l) Java files"

# --- 3. Runtime Assets (fonts, dxvk.conf, DefaultOptions.ini) ---
say "Staging runtime assets..."

# Fonts: Android has no fontconfig, so the ones in the APK are the only ones GlyphRasteriserClass
# can use.  They go into the overlay, which AndroidMain extracts and registers at start-up.
FONTS_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/res/fonts"
mkdir -p "$ASSETS_OVERLAY/fonts"
if [[ -d "$FONTS_SRC" ]]; then
    cp -R "$FONTS_SRC"/. "$ASSETS_OVERLAY/fonts/"
    say "  Staged $(find "$ASSETS_OVERLAY/fonts" -maxdepth 1 -name '*.ttf' -o -name '*.otf' | wc -l) font files"
else
    say "  WARNING: no fonts at $FONTS_SRC; the game will draw no text"
fi

# dxvk.conf — tuned translation-layer defaults (even though we use SDL3 GPU, keep for compatibility)
cat > "$ASSETS_GAMEDATA/dxvk.conf" <<'EOF'
# DXVK configuration for Zero Hour Reforged on Android.
dxvk.logLevel = none
d3d9.samplerAnisotropy = 16
dxvk.enableMemoryDefrag = False
EOF
say "  Staged: dxvk.conf"

# DefaultOptions.ini — seed full detail on first run
cat > "$ASSETS_GAMEDATA/DefaultOptions.ini" <<'EOF'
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
    cp "$PROJECT_ROOT/GeneralsMD/Code/Main/gamecontrollerdb.txt" "$ASSETS_GAMEDATA/gamecontrollerdb.txt"
    say "  Staged: gamecontrollerdb.txt"
fi

# The fork's own data (P1's staged overlay): the game reads it through PosixPath_Set_Overlays, and
# AndroidMain extracts it from assets/overlay on first run.  AAssetManager cannot list
# subdirectories, so the file list is written beside it.
OVERLAY_SRC="$BUILD_DIR/overlay"
if [[ ! -d "$OVERLAY_SRC" ]]; then
    fail "no staged overlay at $OVERLAY_SRC — build the zh_overlay target first; without it the APK
      carries none of the fork's Data/ or Art/, and the game starts on the retail files alone."
fi
cp -R "$OVERLAY_SRC"/. "$ASSETS_OVERLAY/"
say "  Staged the game overlay ($(du -sh "$ASSETS_OVERLAY" | cut -f1))"

(
    cd "$ASSETS_OVERLAY"
    find . -type f ! -name '.extracted' -printf '%P\n' | LC_ALL=C sort > "$ANDROID_PROJECT/app/src/main/assets/overlay-manifest.txt"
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

# --- 5. strings.xml ---
cat > "$ANDROID_PROJECT/app/src/main/res/values/strings.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <string name="app_name">Zero Hour Reforged</string>
</resources>
EOF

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

# --- 7. themes.xml ---
cat > "$ANDROID_PROJECT/app/src/main/res/values/themes.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <!-- The game: fullscreen, no title bar, nothing of the platform on screen. -->
    <style name="Theme.ZeroHourReforged" parent="android:Theme.NoTitleBar.Fullscreen">
        <item name="android:windowFullscreen">true</item>
        <item name="android:windowContentOverlay">@null</item>
        <item name="android:windowBackground">@android:color/black</item>
    </style>

    <!--
      The launcher (SetupActivity): an ordinary screen with the system bars, in the game's own
      colours.  It must not use the game's fullscreen theme - that theme hides the bars the setup
      screen needs, and the two activities have to look like different places.
    -->
    <style name="Theme.ZeroHourReforged.Setup" parent="android:Theme.Material.NoActionBar">
        <item name="android:windowBackground">@android:color/black</item>
        <item name="android:colorAccent">#FFD8A62A</item>
        <item name="android:statusBarColor">#FF0B0F0B</item>
        <item name="android:navigationBarColor">#FF0B0F0B</item>
        <item name="android:windowLightStatusBar">false</item>
    </style>
</resources>
EOF

# --- 7b. Launcher icon ---
# The manifest names @mipmap/ic_launcher and ic_launcher_round; nothing shipped them, so aapt2
# failed the build with "resource mipmap/ic_launcher not found".  minSdk is 34, so the adaptive
# form alone is enough: no per-density PNG has to be generated or checked in.
mkdir -p "$ANDROID_PROJECT/app/src/main/res/mipmap-anydpi-v26" "$ANDROID_PROJECT/app/src/main/res/drawable"
for icon in ic_launcher ic_launcher_round; do
    cat > "$ANDROID_PROJECT/app/src/main/res/mipmap-anydpi-v26/$icon.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@color/ic_launcher_background" />
    <foreground android:drawable="@drawable/ic_launcher_foreground" />
</adaptive-icon>
EOF
done

cat > "$ANDROID_PROJECT/app/src/main/res/values/colors.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <color name="ic_launcher_background">#FF1B2B18</color>
</resources>
EOF

# A gold chevron on the background colour: recognisable at 48dp, and it needs no binary asset.
cat > "$ANDROID_PROJECT/app/src/main/res/drawable/ic_launcher_foreground.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<vector xmlns:android="http://schemas.android.com/apk/res/android"
    android:width="108dp"
    android:height="108dp"
    android:viewportWidth="108"
    android:viewportHeight="108">
    <path
        android:fillColor="#FFD8A62A"
        android:pathData="M34,30 L74,30 L74,38 L34,38 Z M34,50 L74,50 L74,58 L34,58 Z M34,70 L58,70 L58,78 L34,78 Z" />
</vector>
EOF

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
// No Kotlin sources here: the game's Java classes are plain Java, so only AGP is needed.
plugins {
    id("com.android.application") version "8.5.0" apply false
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
}

android {
    namespace = "io.github.olcayseygan.ZeroHourReforged"
    compileSdk = 34

    defaultConfig {
        applicationId = "io.github.olcayseygan.ZeroHourReforged"
        minSdk = 34
        targetSdk = 34
        versionCode = 1
        versionName = "1.0"

        ndk {
            abiFilters.add("arm64-v8a")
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

    packaging {
        jniLibs {
            // Keep the manifest's extractNativeLibs=false: the libraries are mapped straight out of
            // the APK, which is what lets SDLActivity find libgenerals.so in nativeLibraryDir.
            useLegacyPackaging = false
        }
    }
}

dependencies {
    // SDLActivity needs androidx.core for ContextCompat only; nothing else here uses AndroidX.
    implementation("androidx.core:core:1.13.1")
}
EOF

# --- 10. local.properties ---
cat > "$ANDROID_PROJECT/local.properties" <<EOF
sdk.dir=$ANDROID_HOME
ndk.dir=$ANDROID_NDK_HOME
EOF

# --- 11. gradle.properties ---
cat > "$ANDROID_PROJECT/gradle.properties" <<'EOF'
org.gradle.jvmargs=-Xmx4g -Dfile.encoding=UTF-8
android.useAndroidX=true
android.enableJetifier=true
android.nonTransitiveRClass=true
kotlin.code.style=official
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
gradle wrapper --gradle-version 8.9 || fail "Failed to generate Gradle wrapper"
chmod +x gradlew

# --- 14. Build with Gradle ---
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