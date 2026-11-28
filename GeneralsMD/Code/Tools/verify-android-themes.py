#!/usr/bin/env python3
#       Copyright 2026 Ilyas Akin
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

"""Verify the theme and manifest contract in a packaged APK.

A theme is a resource reference resolved at runtime, so a wrong one is a green build: an Activity can
name a style that was never packaged, the night configuration can be dropped so the launcher falls
back to the light window, or the game surface can inherit the presentation theme. `aapt dump xmltree`
prints only the compiled resource id, which is why the ids are resolved back to names here.

What this checks, in the APK that will be installed:

  * the four styles exist: the game theme, the presentation base, and the two screens;
  * every <activity> names its own theme, and each names the one it should;
  * the two screens inherit the presentation base, and the game theme inherits a framework theme;
  * the night configuration is packaged and moves the base to a different parent and different
    window colours;
  * the launcher's strings are packaged.

Usage: verify-android-themes.py --apk ZeroHourReforged.apk --aapt <sdk>/build-tools/34.0.0/aapt
"""

import argparse
import re
import subprocess
import sys

GAME_THEME = "Theme.ZeroHourReforged"
BASE_THEME = "Theme.ZeroHourReforged.Presentation.Base"
SETUP_THEME = "Theme.ZeroHourReforged.Setup"
COMPATIBILITY_THEME = "Theme.ZeroHourReforged.Compatibility"
REQUIRED_STYLES = (GAME_THEME, BASE_THEME, SETUP_THEME, COMPATIBILITY_THEME)
REQUIRED_STRINGS = ("setup_select_folder", "setup_select_generals_folder", "compat_title")
WINDOW_COLOUR = "window_background"

PACKAGE_ID = "com.ports.zerohourreforged"

PACKAGE_ACTIVITY_THEMES = {
    "SetupActivity": SETUP_THEME,
    "CompatibilityActivity": COMPATIBILITY_THEME,
    "NativeActivity": GAME_THEME,
}

SPEC_RE = re.compile(r"spec resource 0x([0-9a-f]+) [^:]+:(style|string|color)/(\S+?): flags=")
CONFIG_RE = re.compile(r"^\s+config (?P<qualifiers>.+):$")
ENTRY_RE = re.compile(r"^\s+resource 0x([0-9a-f]+) [^:]+:(style|string|color)/(\S+?): (?P<value>.*)$")
PARENT_RE = re.compile(r"Parent=0x([0-9a-f]+)")
COLOUR_VALUE_RE = re.compile(r"d=(0x[0-9a-f]+)")
ELEMENT_RE = re.compile(r"^(?P<indent> *)E: (?P<tag>\w+) \(line=\d+\)$")
ATTR_NAME_RE = re.compile(r'^\s+A: android:name\(0x01010003\)="(?P<value>[^"]*)"')
ATTR_THEME_RE = re.compile(r"^\s+A: android:theme\(0x01010000\)=@0x([0-9a-f]+)")

problems = []


def check(condition, message):
    if not condition:
        problems.append(message)
    return condition


def aapt(aapt_path, *args):
    result = subprocess.run(
        [aapt_path, *args], capture_output=True, text=True, check=False
    )
    if result.returncode != 0:
        sys.stderr.write(result.stderr)
        sys.exit("aapt failed: %s" % " ".join(args))
    return result.stdout


def parse_resources(dump):
    """Return (specs, entries).

    specs:   resource id -> "type/name"
    entries: (config, "type/name") -> parent id or colour value
    """
    specs = {}
    entries = {}
    config = ""
    current = None
    for line in dump.splitlines():
        match = SPEC_RE.search(line)
        if match:
            specs[int(match.group(1), 16)] = "%s/%s" % (match.group(2), match.group(3))
            continue
        match = CONFIG_RE.match(line)
        if match:
            # `config (default):` and `config night:`; the parentheses are aapt's, not a qualifier.
            config = match.group("qualifiers").strip("()")
            current = None
            continue
        match = ENTRY_RE.match(line)
        if match:
            current = (config, "%s/%s" % (match.group(2), match.group(3)))
            value = match.group("value")
            parent = PARENT_RE.search(value)
            colour = COLOUR_VALUE_RE.search(value)
            entries[current] = (
                int(parent.group(1), 16) if parent else (colour.group(1) if colour else None)
            )
            continue
        parent = PARENT_RE.search(line)
        if parent and current is not None:
            entries[current] = int(parent.group(1), 16)
    return specs, entries


def parse_manifest(dump):
    """Return (application theme id, {activity name: theme id}) from `aapt dump xmltree`."""
    application_theme = None
    activities = {}
    stack = []
    for line in dump.splitlines():
        element = ELEMENT_RE.match(line)
        if element:
            stack.append((len(element.group("indent")), element.group("tag")))
            if element.group("tag") == "activity":
                activities[("activity", len(activities))] = {"name": None, "theme": None}
            continue
        theme = ATTR_THEME_RE.match(line)
        name = ATTR_NAME_RE.match(line)
        if not stack:
            continue
        tag = stack[-1][1]
        if tag == "application" and theme:
            application_theme = int(theme.group(1), 16)
        elif tag == "activity":
            record = activities[("activity", len(activities) - 1)]
            if tag == "activity" and theme and record["theme"] is None:
                record["theme"] = int(theme.group(1), 16)
            elif name and record["name"] is None:
                record["name"] = name.group("value")
    named = {}
    for record in activities.values():
        if record["name"] and record["name"].startswith(PACKAGE_ID + "."):
            named[record["name"].rsplit(".", 1)[-1]] = record
    return application_theme, named


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apk", required=True)
    parser.add_argument("--aapt", required=True)
    args = parser.parse_args()

    specs, entries = parse_resources(aapt(args.aapt, "dump", "--values", "resources", args.apk))
    application_theme, activities = parse_manifest(
        aapt(args.aapt, "dump", "xmltree", args.apk, "AndroidManifest.xml")
    )

    # 1. Every theme is packaged, exactly once as a name.
    packages = {name: rid for rid, name in specs.items()}
    for style in REQUIRED_STYLES:
        check("style/%s" % style in packages, "the APK does not package style/%s" % style)

    # 2. The screens keep their own names in the manifest and each is one of ours.
    check(application_theme is not None, "<application> has no android:theme")
    if application_theme is not None:
        check(
            specs.get(application_theme) == "style/%s" % GAME_THEME,
            "the application theme is %s, not the game theme"
            % specs.get(application_theme, "0x%08x" % application_theme),
        )
    for activity in ("SetupActivity", "CompatibilityActivity", "NativeActivity"):
        check(activity in activities, "the manifest declares no %s" % activity)
    for activity, expected in PACKAGE_ACTIVITY_THEMES.items():
        record = activities.get(activity)
        if record is None:
            continue
        check(
            record["theme"] is not None,
            "%s does not name its own theme; it would inherit the application default" % activity,
        )
        if record["theme"] is not None:
            check(
                specs.get(record["theme"]) == "style/%s" % expected,
                "%s uses %s, expected %s"
                % (activity, specs.get(record["theme"], "0x%08x" % record["theme"]), expected),
            )
    for activity, record in activities.items():
        if activity in PACKAGE_ACTIVITY_THEMES:
            continue
        check(
            record["theme"] is not None,
            "%s does not name its own theme; it would inherit the application default" % activity,
        )

    # 3. Inheritance is what the source says it is.
    default = "default"
    night = [config for config in {key[0] for key in entries} if "night" in config]
    check(bool(night), "the APK packages no night configuration at all")

    def parent_of(style, config):
        return entries.get((config, "style/%s" % style))

    check(
        parent_of(SETUP_THEME, default) == packages.get("style/%s" % BASE_THEME),
        "style/%s does not inherit %s in the packaged resources" % (SETUP_THEME, BASE_THEME),
    )
    check(
        parent_of(COMPATIBILITY_THEME, default) == packages.get("style/%s" % BASE_THEME),
        "style/%s does not inherit %s in the packaged resources"
        % (COMPATIBILITY_THEME, BASE_THEME),
    )
    game_parent = parent_of(GAME_THEME, default)
    check(
        game_parent is not None and game_parent not in specs,
        "the game theme must inherit a framework theme, not one of this app's styles",
    )

    # 4. The night configuration reaches the window the screens inherit.
    if night:
        for config in night:
            night_base = parent_of(BASE_THEME, config)
            if night_base is None:
                continue
            check(
                night_base != parent_of(BASE_THEME, default),
                "the night configuration keeps the light parent theme",
            )
    check(
        parent_of(BASE_THEME, night[0]) is not None if night else False,
        "the night configuration does not define style/%s" % BASE_THEME,
    )
    colours = {
        config: value
        for (config, name), value in entries.items()
        if name == "color/%s" % WINDOW_COLOUR
    }
    check(len(colours) >= 2, "color/%s has no night variant" % WINDOW_COLOUR)
    if len(colours) >= 2:
        check(
            len(set(colours.values())) > 1,
            "color/%s has the same value in every configuration" % WINDOW_COLOUR,
        )

    # 5. The launcher's strings, so a missing translation cannot ship a blank screen.
    for string in REQUIRED_STRINGS:
        check(
            "string/%s" % string in packages,
            "the APK does not package string/%s" % string,
        )

    if problems:
        for problem in problems:
            print("::error::%s" % problem)
        return 1
    print(
        "Theme contract OK: %d styles, %d activities with explicit themes, %d night configuration(s)"
        % (len(REQUIRED_STYLES), len(activities), len(night))
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
