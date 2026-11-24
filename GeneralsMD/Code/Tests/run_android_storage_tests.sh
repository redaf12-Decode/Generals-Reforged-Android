#!/usr/bin/env bash
# Host tests for the Android storage rules (staging plan, layout, deployment policy, install-folder
# validator, SAF URI shapes, picker decision, storage preflight).
#
# The classes under test are pure Java on purpose - no android.* types - so these run anywhere a
# JDK is, with no device, no emulator and no JUnit jar.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
SRC="$ROOT/GeneralsMD/Code/Main/java/io/github/olcayseygan/ZeroHourReforged"
TEST="$HERE/android-storage/StorageTests.java"

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

SOURCES=(
    "$SRC/GameDataStaging.java"
    "$SRC/InternalStorageLayout.java"
    "$SRC/GameFolderValidator.java"
    "$SRC/SafTreeUri.java"
    "$SRC/SafPickerResult.java"
    "$SRC/StoragePreflight.java"
    "$SRC/LaunchArguments.java"
    "$TEST"
)

for source in "${SOURCES[@]}"; do
    if [[ ! -f "$source" ]]; then
        echo "missing source: $source" >&2
        exit 2
    fi
done

javac -Xlint:all -d "$OUT" "${SOURCES[@]}" || exit 2
java -cp "$OUT" io.github.olcayseygan.ZeroHourReforged.StorageTests
