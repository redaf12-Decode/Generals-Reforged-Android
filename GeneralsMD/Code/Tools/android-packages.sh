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

mkdir -p "$OUT_DIR"

# --- Locate Android SDK ---
: "${ANDROID_HOME:?Set ANDROID_HOME to your Android SDK root}"
[ -d "$ANDROID_HOME" ] || fail "Android SDK not found at $ANDROID_HOME"

# Find build-tools
BUILD_TOOLS_DIR=$(find "$ANDROID_HOME/build-tools" -maxdepth 1 -type d | sort -V | tail -1)
[ -n "$BUILD_TOOLS_DIR" ] || fail "No build-tools found in $ANDROID_HOME/build-tools"

# Find platform
PLATFORM_DIR=$(find "$ANDROID_HOME/platforms" -maxdepth 1 -name "android-34" -type d | head -1)
[ -n "$PLATFORM_DIR" ] || fail "Android platform android-34 not found in $ANDROID_HOME/platforms"

# --- Project Structure ---
PROJECT_ROOT=$(cd "$(dirname "$0")/../.." && pwd)
ANDROID_PROJECT="$PROJECT_ROOT/android"
GRADLE_WRAPPER="$ANDROID_PROJECT/gradlew"

# Create Android project structure if not exists
if [ ! -d "$ANDROID_PROJECT" ]; then
    say "Creating Android project structure..."
    mkdir -p "$ANDROID_PROJECT/app/src/main"
    mkdir -p "$ANDROID_PROJECT/app/src/main/jniLibs/arm64-v8a"
    mkdir -p "$ANDROID_PROJECT/app/src/main/assets/overlay"
    mkdir -p "$ANDROID_PROJECT/app/src/main/res/values"
    mkdir -p "$ANDROID_PROJECT/app/src/main/res/xml"
    mkdir -p "$ANDROID_PROJECT/app/src/main/res/mipmap-hdpi"
    mkdir -p "$ANDROID_PROJECT/app/src/main/res/mipmap-mdpi"
    mkdir -p "$ANDROID_PROJECT/app/src/main/res/mipmap-xhdpi"
    mkdir -p "$ANDROID_PROJECT/app/src/main/res/mipmap-xxhdpi"
    mkdir -p "$ANDROID_PROJECT/app/src/main/res/mipmap-xxxhdpi"
    mkdir -p "$ANDROID_PROJECT/gradle/wrapper"

    # Copy Gradle wrapper
    if [ -f "$PROJECT_ROOT/gradlew" ]; then
        cp "$PROJECT_ROOT/gradlew" "$ANDROID_PROJECT/"
        cp "$PROJECT_ROOT/gradle/wrapper/gradle-wrapper.jar" "$ANDROID_PROJECT/gradle/wrapper/"
        cp "$PROJECT_ROOT/gradle/wrapper/gradle-wrapper.properties" "$ANDROID_PROJECT/gradle/wrapper/"
    else
        say "Downloading Gradle wrapper..."
        cd "$ANDROID_PROJECT"
        gradle wrapper --gradle-version 8.5
        cd - >/dev/null
    fi
fi

# --- Copy native libraries ---
say "Copying native libraries..."
LIB_DIR="$BUILD_DIR/lib/arm64-v8a"
if [ -d "$LIB_DIR" ]; then
    cp "$LIB_DIR"/lib*.so "$ANDROID_PROJECT/app/src/main/jniLibs/arm64-v8a/" 2>/dev/null || true
fi

# Copy the main executable as libgenerals.so (NativeActivity expects a shared library)
EXECUTABLE="$BUILD_DIR/bin/generals"
if [ -f "$EXECUTABLE" ]; then
    # For NativeActivity, we need a shared library, not an executable
    # The CMake build should produce libgenerals.so
    cp "$LIB_DIR/libgenerals.so" "$ANDROID_PROJECT/app/src/main/jniLibs/arm64-v8a/" 2>/dev/null || {
        say "Warning: libgenerals.so not found, NativeActivity may not work"
    }
fi

# Copy SDL3 library
if [ -f "$LIB_DIR/libSDL3.so" ]; then
    cp "$LIB_DIR/libSDL3.so" "$ANDROID_PROJECT/app/src/main/jniLibs/arm64-v8a/"
fi

# --- Copy assets (overlay) ---
say "Copying overlay assets..."
OVERLAY_SRC="$BUILD_DIR/overlay"
if [ -d "$OVERLAY_SRC" ]; then
    cp -r "$OVERLAY_SRC"/* "$ANDROID_PROJECT/app/src/main/assets/overlay/" 2>/dev/null || true
fi

# --- Copy AndroidManifest.xml ---
say "Copying AndroidManifest.xml..."
MANIFEST_SRC="$PROJECT_ROOT/GeneralsMD/Code/Main/AndroidManifest.xml"
if [ -f "$MANIFEST_SRC" ]; then
    cp "$MANIFEST_SRC" "$ANDROID_PROJECT/app/src/main/AndroidManifest.xml"
fi

# --- Copy strings.xml ---
say "Creating strings.xml..."
cat > "$ANDROID_PROJECT/app/src/main/res/values/strings.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <string name="app_name">Zero Hour Reforged</string>
</resources>
EOF

# --- Copy network_security_config.xml ---
say "Creating network_security_config.xml..."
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

# --- Create themes.xml ---
say "Creating themes.xml..."
cat > "$ANDROID_PROJECT/app/src/main/res/values/themes.xml" <<'EOF'
<?xml version="1.0" encoding="utf-8"?>
<resources>
    <style name="Theme.ZeroHourReforged" parent="android:Theme.NoTitleBar.Fullscreen">
        <item name="android:windowFullscreen">true</item>
        <item name="android:windowContentOverlay">@null</item>
        <item name="android:windowBackground">@android:color/black</item>
    </style>
</resources>
EOF

# --- Create build.gradle.kts ---
say "Creating build.gradle.kts..."
cat > "$ANDROID_PROJECT/app/build.gradle.kts" <<'EOF'
plugins {
    id("com.android.application") version "8.5.0" apply false
    id("org.jetbrains.kotlin.android") version "1.9.20" apply false
}
EOF

cat > "$ANDROID_PROJECT/build.gradle.kts" <<'EOF'
plugins {
    id("com.android.application") version "8.5.0" apply false
    id("org.jetbrains.kotlin.android") version "1.9.20" apply false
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

        // NativeActivity doesn't need Java/Kotlin source
        // But we need a dummy class for the application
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
        }
    }

    // Native library packaging
    packagingOptions {
        jniLibs {
            useLegacyPackaging = true
        }
    }

    // Don't strip native libraries (we want debug symbols for crash reports)
    // But we can strip in release
    externalNativeBuild {
        // CMake is handled externally
    }
}

dependencies {
    // No Kotlin/Java dependencies needed for pure NativeActivity
    // implementation("androidx.core:core-ktx:1.12.0")
    // implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.7.0")
    // implementation("androidx.activity:activity-compose:1.8.2")
}
EOF

# --- Create local.properties ---
say "Creating local.properties..."
cat > "$ANDROID_PROJECT/local.properties" <<EOF
sdk.dir=$ANDROID_HOME
ndk.dir=$ANDROID_NDK_HOME
EOF

# --- Create gradle.properties ---
say "Creating gradle.properties..."
cat > "$ANDROID_PROJECT/gradle.properties" <<'EOF'
org.gradle.jvmargs=-Xmx4g -Dfile.encoding=UTF-8
android.useAndroidX=true
android.enableJetifier=true
android.nonTransitiveRClass=true
kotlin.code.style=official
EOF

# --- Build with Gradle ---
say "Building APK with Gradle..."
cd "$ANDROID_PROJECT"
chmod +x gradlew
./gradlew assembleRelease --no-daemon || fail "Gradle build failed"

# --- Copy output ---
APK_PATH="$ANDROID_PROJECT/app/build/outputs/apk/release/app-release.apk"
AAB_PATH="$ANDROID_PROJECT/app/build/outputs/bundle/release/app-release.aab"

if [ -f "$APK_PATH" ]; then
    cp "$APK_PATH" "$OUT_DIR/ZeroHourReforged.apk"
    say "APK created: $OUT_DIR/ZeroHourReforged.apk"
fi

if [ -f "$AAB_PATH" ]; then
    cp "$AAB_PATH" "$OUT_DIR/ZeroHourReforged.aab"
    say "AAB created: $OUT_DIR/ZeroHourReforged.aab"
fi

say "Packaging complete!"