#!/usr/bin/env bash
# Host tests for the Android storage rules (the three storage roots, the install-folder validator
# over real directories, the shared layout contract with the C++ engine, the launcher arguments and
# the directory probe).
#
# The classes under test are pure Java on purpose - no android.* types - so these run anywhere a
# JDK is, with no device, no emulator and no JUnit jar.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
SRC="$ROOT/android/app/src/main/java/com/ports/zerohourreforged"
TEST="$HERE/android-storage/StorageTests.java"

# The install-layout cases are shared with the C++ test (test_install_root); both read this file.
export ZH_INSTALL_CASES_FILE="${ZH_INSTALL_CASES_FILE:-$HERE/install-layout-cases.txt}"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

SOURCES=(
    "$SRC/AppStorage.java"
    "$SRC/GameFolderValidator.java"
    "$SRC/GameFolderPath.java"
    "$SRC/StoragePreflight.java"
    "$SRC/BigArchive.java"
    "$SRC/GameDataRequirements.java"
    "$SRC/ReforgedArt.java"
    "$SRC/UserDataMigration.java"
    "$SRC/LogFiles.java"
    "$SRC/GameRunJournal.java"
    "$SRC/LaunchArguments.java"
    "$SRC/CameraLimits.java"
    "$SRC/OnlineAccountFile.java"
    "$SRC/DisplayResolution.java"
    "$SRC/DisplayScaling.java"
    "$TEST"
)

for source in "${SOURCES[@]}"; do
    if [[ ! -f "$source" ]]; then
        echo "missing source: $source" >&2
        exit 2
    fi
done

javac -Xlint:all -d "$OUT" "${SOURCES[@]}" || exit 2
java -cp "$OUT" com.ports.zerohourreforged.StorageTests || exit 2

# The Android build's SDL feature set and its SDL_Init calls must agree (Stage 1).
python3 "$ROOT/GeneralsMD/Code/Tools/sdl-subsystem-check.py"

# The launcher's icon, Arabic resources, RTL flag and version/release wiring are static resources;
# compile-time checks cannot see a missing translation or an opaque icon corner.
python3 "$ROOT/GeneralsMD/Code/Tools/verify-android-resources.py"
