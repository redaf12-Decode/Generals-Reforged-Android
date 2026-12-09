#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
"""Regenerate gles_gl_constants.inc from the Khronos OpenGL Registry.

GlesApi.h defines the slice of OpenGL ES the renderer calls.  Its numeric values are not a
matter of taste: they are the registry's.  This script reads gl.xml, the authoritative source
(https://github.com/KhronosGroup/OpenGL-Registry), and writes one GLES_EXPECT line per constant
GlesApi.h defines, so gles_api_constants_test.cpp can check the header against an oracle that is
not the header itself.

Usage:
    python3 generate_gles_gl_constants.py [path/to/gl.xml]

With no argument the registry is fetched over the network; a checked-in or vendored gl.xml can be
passed instead for an offline regeneration.
"""

import re
import sys
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path

REGISTRY_URL = "https://raw.githubusercontent.com/KhronosGroup/OpenGL-Registry/main/xml/gl.xml"

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent.parent
HEADER = ROOT / "GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesApi.h"
OUTPUT = HERE / "gles_gl_constants.inc"


def load_registry(path):
    if path:
        return ET.parse(path).getroot()
    with urllib.request.urlopen(REGISTRY_URL, timeout=60) as response:
        return ET.fromstring(response.read())


def main():
    registry = load_registry(sys.argv[1] if len(sys.argv) > 1 else None)
    values = {}
    for enum in registry.iter("enum"):
        name, value = enum.get("name"), enum.get("value")
        if name and value is not None:
            values.setdefault(name, set()).add(value)

    source = HEADER.read_text()
    defines = re.findall(r"#define\s+(GL_[A-Z0-9_]+)\s+(0x[0-9A-Fa-f]+|\d+)", source)

    lines = [
        "// Generated from the Khronos OpenGL Registry (gl.xml) for the constants GlesApi.h defines.",
        "// This is an independent oracle: the test compares GlesApi.h to these values, so a",
        "// mistaken constant cannot pass by agreeing with the implementation it lives in.",
        "// Regenerate with Tests/generate_gles_gl_constants.py.",
        "",
    ]
    missing = []
    for name, text in defines:
        wanted = int(text, 16)
        candidates = values.get(name)
        if not candidates:
            missing.append(name)
            continue
        if not any(_equals(candidate, wanted) for candidate in candidates):
            missing.append("%s (header 0x%X, registry %s)" % (name, wanted, ", ".join(sorted(candidates))))
            continue
        lines.append("GLES_EXPECT(%s, 0x%04Xu);" % (name, wanted))

    if missing:
        for entry in missing:
            print("not in the registry: %s" % entry, file=sys.stderr)
        return 1

    OUTPUT.write_text("\n".join(lines) + "\n")
    print("wrote %u constants to %s" % (len(defines), OUTPUT))
    return 0


def _equals(candidate, wanted):
    try:
        return int(candidate, 0) == wanted
    except ValueError:
        return False


if __name__ == "__main__":
    raise SystemExit(main())
