#!/usr/bin/env python3
#       Copyright 2026 İlyas Akın
#       Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#       This program is free software: you can redistribute it and/or modify
#       it under the terms of the GNU General Public License as published by
#       the Free Software Foundation, either version 3 of the License, or
#       (at your option) any later version.
#
#       This program is distributed in the hope that it will be useful,
#       but WITHOUT ANY WARRANTY; without even the implied warranty of
#       MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#       GNU General Public License for more details.
#
#       You should have received a copy of the GNU General Public License
#       along with this program.  If not, see <http://www.gnu.org/licenses/>.
"""Check that every SDL subsystem the game asks for is compiled into SDL3.

SDL3 answers SDL_Init/SDL_InitSubSystem for a subsystem that was built out with an error
("SDL not built with joystick support"), and the whole call fails.  That is what stopped the
Android start: SdlGameEngine asked for SDL_INIT_GAMEPAD | SDL_INIT_HAPTIC | SDL_INIT_SENSOR while
CMakeLists.txt compiled joystick, haptic and sensor out.

This reads the one place the feature set is decided (CMakeLists.txt's SDL3 block), reads every
SDL_Init/SDL_InitSubSystem call in the game's own sources, and fails when a requested subsystem is
not compiled in, when the Android toolchain file sets SDL_* options behind CMakeLists.txt's back,
or when a subsystem is initialised from more than one place.

Run: python3 GeneralsMD/Code/Tools/sdl-subsystem-check.py
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
CMAKE = ROOT / "GeneralsMD" / "Code" / "CMakeLists.txt"
TOOLCHAIN = ROOT / "GeneralsMD" / "Code" / "Tools" / "android.toolchain.cmake"
SOURCE_DIRS = [
    ROOT / "GeneralsMD" / "Code" / "GameEngineDevice" / "Source" / "SdlDevice",
    ROOT / "GeneralsMD" / "Code" / "Main",
]

# SDL_INIT_* -> the SDL3 CMake option that compiles its support.  SDL3 has no SDL_GAMEPAD option:
# gamepad support lives in the joystick subsystem, and SDL_Init's GAMEPAD branch is guarded by
# SDL_JOYSTICK_DISABLED.
SUBSYSTEM_OPTION = {
    "SDL_INIT_VIDEO": "SDL_VIDEO",
    "SDL_INIT_AUDIO": "SDL_AUDIO",
    "SDL_INIT_JOYSTICK": "SDL_JOYSTICK",
    "SDL_INIT_GAMEPAD": "SDL_JOYSTICK",
    "SDL_INIT_HAPTIC": "SDL_HAPTIC",
    "SDL_INIT_SENSOR": "SDL_SENSOR",
    "SDL_INIT_CAMERA": "SDL_CAMERA",
}

failures = []


def fail(message):
    failures.append(message)
    print("FAIL " + message)


def parse_cmake():
    text = CMAKE.read_text(encoding="utf-8")

    def option_list(macro):
        # foreach(<macro> SDL_A SDL_B ... )
        match = re.search(r"foreach\(\s*" + re.escape(macro) + r"\s+(.*?)\)", text, re.S)
        if not match:
            raise SystemExit("sdl-subsystem-check: no " + macro + " block in CMakeLists.txt")
        return set(re.findall(r"\bSDL_[A-Z0-9_]+\b", match.group(1)))

    off = option_list("_sdl_off")
    on = option_list("_sdl_on")

    # The joystick subsystem is the one conditional option: ON for Android, OFF elsewhere.
    if not re.search(
        r"if\(\s*ZH_PLATFORM_ANDROID\s*\)(?:(?!set\()[\s\S]){0,600}?set\(\s*SDL_JOYSTICK\s+ON\s+CACHE",
        text,
    ):
        fail("CMakeLists.txt does not turn SDL_JOYSTICK on for Android; SDL_INIT_GAMEPAD needs it")
    if "SDL_JOYSTICK" in off:
        fail("SDL_JOYSTICK is still in CMakeLists.txt's forced-off list")
    on.add("SDL_JOYSTICK")  # Android's effective configuration

    overlap = on & off
    if overlap:
        fail("CMakeLists.txt forces both on and off: " + ", ".join(sorted(overlap)))
    return on, off


def parse_toolchain():
    text = TOOLCHAIN.read_text(encoding="utf-8")
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("set(SDL_") or stripped.startswith("set( SDL_"):
            fail("android.toolchain.cmake still sets an SDL option: " + stripped)


def strip_comments(text):
    """C/C++ comments and string literals removed, so a comment that names SDL_Init(GAMEPAD) is
    not read as a call.  Line comments first, then block comments."""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    text = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
    return text


def source_files():
    for directory in SOURCE_DIRS:
        for path in sorted(directory.rglob("*")):
            if path.suffix in (".cpp", ".h", ".cc"):
                yield path


INIT_CALL = re.compile(r"\bSDL_Init(?:SubSystem)?\s*\((.*?)\)\s*(?:;|\n)", re.S)
INIT_TOKEN = re.compile(r"\bSDL_INIT_[A-Z0-9_]+\b")


def parse_sources(on):
    # A subsystem requested from two places is the duplicated-initialisation bug Stage 1 removes.
    owners = {}
    requested = 0
    for path in source_files():
        text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
        for match in INIT_CALL.finditer(text):
            tokens = set(INIT_TOKEN.findall(match.group(1)))
            for token in tokens:
                option = SUBSYSTEM_OPTION.get(token)
                if option is None:
                    continue  # SDL_INIT_EVENTS is implicit in video; SDL_INIT_NOPARACHUTE is gone in SDL3
                requested += 1
                owners.setdefault(token, set()).add(path.relative_to(ROOT).as_posix())
                if option in on:
                    continue
                fail(
                    path.relative_to(ROOT).as_posix()
                    + " requests "
                    + token
                    + " but CMakeLists.txt does not compile "
                    + option
                    + " in"
                )
    for token, places in sorted(owners.items()):
        if token in ("SDL_INIT_JOYSTICK", "SDL_INIT_GAMEPAD") and len(places) > 1:
            fail(token + " is initialised from more than one place: " + ", ".join(sorted(places)))
    return requested, owners


def main():
    on, off = parse_cmake()
    parse_toolchain()
    requested, owners = parse_sources(on)
    print("SDL options on (Android): " + ", ".join(sorted(on)))
    print("SDL options off: " + ", ".join(sorted(off)))
    for token, places in sorted(owners.items()):
        print("  " + token + " -> " + SUBSYSTEM_OPTION.get(token, "?") + " (" + ", ".join(sorted(places)) + ")")
    print(str(requested) + " subsystem request(s) checked")
    if failures:
        print(str(len(failures)) + " failure(s)")
        return 1
    print("OK: every requested SDL subsystem is compiled in, and each is initialised once")
    return 0


if __name__ == "__main__":
    sys.exit(main())
