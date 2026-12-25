#!/usr/bin/env python3
"""Checks the Android launcher resources that a compile cannot see.

Covers the transparent official icon, the adaptive layers, the Arabic resource set (including every
format placeholder), RTL support, and the version/release wiring in the packaging script and the
GitHub Actions workflow.  Standard library only, so it runs in the host test job.
"""
from __future__ import annotations

import re
import struct
import sys
import xml.etree.ElementTree as ET
import zlib
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
RES = ROOT / "android" / "app" / "src" / "main" / "res"
STRINGS = RES / "values" / "strings.xml"
ARABIC = RES / "values-ar" / "strings.xml"
MANIFEST = ROOT / "android" / "app" / "src" / "main" / "AndroidManifest.xml"
PACKAGES = ROOT / "GeneralsMD" / "Code" / "Tools" / "android-packages.sh"
APP_BUILD = ROOT / "android" / "app" / "build.gradle.kts"
WORKFLOW = ROOT / ".github" / "workflows" / "build-android.yml"
VALIDATOR = ROOT / "GeneralsMD" / "Code" / "Tools" / "validate-android-apk.sh"

failures: list[str] = []


def fail(message: str) -> None:
    failures.append(message)


def parse_strings(path: Path) -> dict[str, str]:
    try:
        root = ET.parse(path).getroot()
    except (OSError, ET.ParseError) as exc:
        fail(f"{path.relative_to(ROOT)} is not readable XML: {exc}")
        return {}
    return {node.get("name", ""): node.text or "" for node in root.findall("string")}


def placeholders(value: str) -> Counter[str]:
    return Counter(re.findall(r"%\d+\$[sd]|%%|%[sd]", value))


def png_alpha(path: Path) -> tuple[int, int, int, list[list[int]]]:
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos = 8
    width = height = bit_depth = color_type = 0
    idat = bytearray()
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            width, height, bit_depth, color_type = struct.unpack(">IIBB", chunk[:10])
        elif kind == b"IDAT":
            idat.extend(chunk)
        elif kind == b"IEND":
            break
    if bit_depth != 8 or color_type != 6:
        raise ValueError(f"expected 8-bit RGBA, got depth {bit_depth} colour type {color_type}")
    raw = zlib.decompress(bytes(idat))
    stride = width * 4
    rows: list[list[int]] = []
    previous = [0] * stride
    at = 0
    for _ in range(height):
        filter_type = raw[at]
        at += 1
        line = list(raw[at:at + stride])
        at += stride
        for i in range(stride):
            left = line[i - 4] if i >= 4 else 0
            up = previous[i]
            upper_left = previous[i - 4] if i >= 4 else 0
            if filter_type == 1:
                line[i] = (line[i] + left) & 0xFF
            elif filter_type == 2:
                line[i] = (line[i] + up) & 0xFF
            elif filter_type == 3:
                line[i] = (line[i] + ((left + up) // 2)) & 0xFF
            elif filter_type == 4:
                estimate = left + up - upper_left
                pa, pb, pc = abs(estimate - left), abs(estimate - up), abs(estimate - upper_left)
                predictor = left if pa <= pb and pa <= pc else (up if pb <= pc else upper_left)
                line[i] = (line[i] + predictor) & 0xFF
            elif filter_type != 0:
                raise ValueError(f"unknown PNG filter {filter_type}")
        rows.append(line)
        previous = line
    return width, height, color_type, rows


def check_icons() -> None:
    densities = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}
    for density, expected in densities.items():
        for name in ("ic_launcher.png", "ic_launcher_round.png"):
            path = RES / f"mipmap-{density}" / name
            if not path.is_file():
                fail(f"missing launcher icon {path.relative_to(ROOT)}")
                continue
            try:
                width, height, _, rows = png_alpha(path)
            except (OSError, ValueError) as exc:
                fail(f"{path.relative_to(ROOT)}: {exc}")
                continue
            if (width, height) != (expected, expected):
                fail(f"{path.relative_to(ROOT)} is {width}x{height}, expected {expected}x{expected}")
            for x, y in ((0, 0), (width - 1, 0), (0, height - 1), (width - 1, height - 1)):
                if rows[y][x * 4 + 3] != 0:
                    fail(f"{path.relative_to(ROOT)} has an opaque background corner at {x},{y}")

    foreground = RES / "drawable-nodpi" / "ic_launcher_foreground.png"
    if not foreground.is_file():
        fail("missing adaptive foreground drawable-nodpi/ic_launcher_foreground.png")
    else:
        try:
            width, height, _, rows = png_alpha(foreground)
        except (OSError, ValueError) as exc:
            fail(f"{foreground.relative_to(ROOT)}: {exc}")
        else:
            if (width, height) != (432, 432):
                fail(f"adaptive foreground is {width}x{height}, expected 432x432")
            if rows[0][3] != 0 or rows[-1][-1] != 0:
                fail("adaptive foreground does not have a transparent background")

    for name in ("ic_launcher.xml", "ic_launcher_round.xml"):
        path = RES / "mipmap-anydpi-v26" / name
        if not path.is_file():
            fail(f"missing adaptive icon {path.relative_to(ROOT)}")
            continue
        text = path.read_text(encoding="utf-8")
        if 'android:drawable="@color/ic_launcher_background"' not in text:
            fail(f"{path.relative_to(ROOT)} does not use ic_launcher_background")
        if 'android:drawable="@drawable/ic_launcher_foreground"' not in text:
            fail(f"{path.relative_to(ROOT)} does not use ic_launcher_foreground")

    colours = (RES / "values" / "colors.xml").read_text(encoding="utf-8")
    if not re.search(r'name="ic_launcher_background">#00000000<', colours):
        fail("ic_launcher_background is not transparent")


def check_string_escapes() -> None:
    """aapt2 only rejects a bad escape once Gradle has merged every resource, which is a full
    build cycle away from the typo.  The rule it applies is narrow: an apostrophe must be written
    \\' inside a string resource, and a backslash must begin one of aapt2's own escapes."""
    for path in (STRINGS, ARABIC):
        try:
            root = ET.parse(path).getroot()
        except (OSError, ET.ParseError) as exc:
            fail(f"{path.relative_to(ROOT)} is not readable XML: {exc}")
            continue
        for node in root.findall("string"):
            name = node.get("name", "")
            value = node.text or ""
            if re.search(r"(?<!\\)'", value):
                fail(f"{name} has an unescaped apostrophe; aapt2 wants \\'")
            for match in re.finditer(r"\\(.)", value, re.S):
                if match.group(1) not in "'\"\\ntu":
                    fail(f"{name} has the escape \\{match.group(1)}, which aapt2 does not know")


def check_localization() -> None:
    base = parse_strings(STRINGS)
    arabic = parse_strings(ARABIC)
    if not base or not arabic:
        return
    missing = sorted(set(base) - set(arabic))
    extra = sorted(set(arabic) - set(base))
    if missing:
        fail(f"Arabic strings missing: {', '.join(missing)}")
    if extra:
        fail(f"Arabic strings not in the base resources: {', '.join(extra)}")
    # Technical tokens and brand names are intentionally identical in both languages.
    brand = {"app_name", "setup_title", "compat_check_vulkan", "compat_label_vulkan",
             "compat_check_gles", "compat_label_gles", "compat_detail_android_ok",
             "compat_value_gb", "language_arabic", "graphics_backend_vulkan",
             "graphics_backend_gles",
             # A number and its per-cent sign, nothing else: the row's words are its own strings.
             "graphics_camera_percent"}
    for name in sorted(set(base) & set(arabic)):
        if not arabic[name].strip():
            fail(f"Arabic string {name} is empty")
        if placeholders(base[name]) != placeholders(arabic[name]):
            fail(f"Arabic string {name} changes the format placeholders")
        if name not in brand and arabic[name] == base[name]:
            fail(f"Arabic string {name} was not translated")
    if not re.search(r"[\u0600-\u06FF]", arabic.get("language_arabic", "")):
        fail("Arabic language label is not Arabic")
    if "supportsRtl=\"true\"" not in MANIFEST.read_text(encoding="utf-8"):
        fail("AndroidManifest.xml does not enable supportsRtl")


def check_version_and_release_wiring() -> None:
    # The build file is a checked-in source file, not a template the packages script fills in: it
    # reads the version from the environment, and the script is what exports it.  The check follows
    # the value across that boundary rather than looking for a placeholder in either one alone.
    app_build = APP_BUILD.read_text(encoding="utf-8")
    for needle in ("ZH_VERSION_CODE", "ZH_VERSION_NAME", "versionCode", "versionName"):
        if needle not in app_build:
            fail(f"android/app/build.gradle.kts does not read {needle!r}")
    if "@ZH_VERSION" in app_build:
        fail("android/app/build.gradle.kts still holds a @ZH_VERSION placeholder")
    packages = PACKAGES.read_text(encoding="utf-8")
    for needle in ("ZH_VERSION_NAME", "ZH_VERSION_CODE", "export ZH_VERSION",
                   "values-ar", "mipmap-anydpi-v26", "drawable-nodpi"):
        if needle not in packages:
            fail(f"android-packages.sh does not contain {needle!r}")
    if "A gold chevron" in packages:
        fail("android-packages.sh still generates the placeholder chevron icon")

    workflow = WORKFLOW.read_text(encoding="utf-8")
    for needle in ("version_name:", "version_code:", "publish_release:",
                   "contents: write", "gh release create",
                   '--version-code "${ZH_VERSION_CODE}"', '--version-name "${ZH_VERSION_NAME}"'):
        if needle not in workflow:
            fail(f"build-android.yml does not contain {needle!r}")
    validator = VALIDATOR.read_text(encoding="utf-8")
    for needle in ("versionCode='${VERSION_CODE}'", "versionName='${VERSION_NAME}'"):
        if needle not in validator:
            fail(f"validate-android-apk.sh does not verify {needle!r}")


def main() -> int:
    check_icons()
    check_string_escapes()
    check_localization()
    check_version_and_release_wiring()
    if failures:
        for failure in failures:
            print(f"FAIL: {failure}", file=sys.stderr)
        return 1
    print("Android resources OK: transparent official icon, string escapes, Arabic parity, RTL, "
          "version/release wiring")
    return 0


if __name__ == "__main__":
    sys.exit(main())
