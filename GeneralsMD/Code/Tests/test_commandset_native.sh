#!/usr/bin/env bash
# Focused validation of the original EA command-set behavior restored by CMDSET-NATIVE.
#
# The retail CommandSet.ini is game data and is not in this repository, so this test encodes the
# expected retail assignments of the sets that Reforged had rewritten and checks the source for
# the synthetic command paths that were removed.  It runs in the host-tests job of
# build-android.yml and needs no NDK, emulator, or game assets.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)

python3 - "$ROOT" <<'PY'
import re
import sys

root = sys.argv[1]
ini = root + "/GeneralsMD/Code/Data/INI/CommandSetReforged.ini"
header = root + "/GeneralsMD/Code/GameEngine/Include/GameClient/ControlBar.h"
bar = root + "/GeneralsMD/Code/GameEngine/Source/GameClient/GUI/ControlBar/ControlBar.cpp"
command = root + "/GeneralsMD/Code/GameEngine/Source/GameClient/GUI/ControlBar/ControlBarCommand.cpp"
processing = root + "/GeneralsMD/Code/GameEngine/Source/GameClient/GUI/ControlBar/ControlBarCommandProcessing.cpp"
store = root + "/GeneralsMD/Code/GameEngine/Include/Common/CommandStore.h"
ai = root + "/GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIGroup.cpp"
aih = root + "/GeneralsMD/Code/GameEngine/Include/GameLogic/AI.h"
hotkey = root + "/GeneralsMD/Code/GameEngine/Source/GameClient/MessageStream/HotKey.cpp"
wnd = root + "/GeneralsMD/Code/Data/Window/ControlBar.wnd"

failures = []
def fail(message):
    failures.append(message)

def read(path):
    with open(path, encoding="utf-8", errors="replace") as handle:
        return handle.read()

def strip_comment(line):
    index = line.find(";")
    return line[:index] if index >= 0 else line

def parse(path):
    blocks = {}
    order = []
    current = None
    for raw in read(path).splitlines():
        line = strip_comment(raw).strip()
        if not line:
            continue
        match = re.match(r"^(CommandButton|CommandSet)\s+(\S+)\s*$", line, re.I)
        if match:
            current = {}
            blocks[match.group(2)] = {"type": match.group(1), "fields": current}
            order.append((match.group(1), match.group(2)))
            continue
        if current is not None and re.match(r"^End\s*$", line, re.I):
            current = None
            continue
        if current is not None and "=" in line:
            key, value = line.split("=", 1)
            current[key.strip()] = value.strip()
    return blocks, order

blocks, order = parse(ini)

# 1. The seven China sets restored to their complete retail definitions.
expected = {
    "Infa_ChinaCommandCenterCommandSetUpgrade": {
        "1": "Infa_Command_ConstructChinaDozer", "2": "Command_ChinaCarpetBomb",
        "3": "Command_NapalmStrike", "4": "Command_ClusterMines",
        "5": "Infa_Command_Paradrop", "6": "Command_ArtilleryBarrage",
        "7": "Command_EmergencyRepair", "8": "Command_EMPPulse",
        "9": "Command_UpgradeChinaRadar", "12": "Command_UpgradeEMPMines",
        "13": "Command_SetRallyPoint", "14": "Command_Sell",
    },
    "Nuke_ChinaCommandCenterCommandSetUpgrade": {
        "1": "Nuke_Command_ConstructChinaDozer", "2": "Nuke_Command_ChinaCarpetBomb",
        "3": "Command_NapalmStrike", "4": "Command_ClusterMines",
        "5": "Command_CashHack", "6": "Command_ArtilleryBarrage",
        "7": "Early_Command_EmergencyRepair", "8": "Command_EMPPulse",
        "9": "Command_UpgradeChinaRadar", "12": "Command_UpgradeEMPMines",
        "13": "Command_SetRallyPoint", "14": "Command_Sell",
    },
    "Infa_ChinaBarracksCommandSetUpgrade": {
        "1": "Infa_Command_ConstructChinaInfantryMiniGunner",
        "2": "Infa_Command_ConstructChinaInfantryTankHunter",
        "3": "Infa_Command_ConstructChinaInfantryHacker",
        "4": "Infa_Command_ConstructChinaInfantryBlackLotus",
        "7": "Command_UpgradeChinaRedguardCaptureBuilding",
        "12": "Command_UpgradeEMPMines",
        "13": "Command_SetRallyPoint", "14": "Command_Sell",
    },
    "ChinaVehicleECMTankCommandSet": {
        "1": "Command_ChinaTankECMDisableVehicle",
        "13": "Command_Guard", "14": "Command_Stop",
    },
    "Tank_ChinaVehicleECMTankCommandSet": {
        "1": "Command_ChinaTankECMDisableVehicle",
        "13": "Command_Guard", "14": "Command_Stop",
    },
    "ChinaTroopCrawlerCommandSet": {
        "1": "Command_TransportExit", "2": "Command_TransportExit",
        "3": "Command_TransportExit", "4": "Command_TransportExit",
        "5": "Command_TransportExit", "6": "Command_TransportExit",
        "7": "Command_TransportExit", "8": "Command_TransportExit",
        "9": "Command_EmptyCrawler", "11": "Command_AttackMove",
        "14": "Command_Stop",
    },
    "Infa_ChinaTroopCrawlerCommandSet": {
        "1": "Command_TransportExit", "2": "Command_TransportExit",
        "3": "Command_TransportExit", "4": "Command_TransportExit",
        "5": "Command_TransportExit", "6": "Command_TransportExit",
        "7": "Command_TransportExit", "8": "Command_TransportExit",
        "9": "Command_EmptyCrawler", "11": "Command_AttackMove",
        "14": "Command_Stop",
    },
}

for name, slots in expected.items():
    block = blocks.get(name)
    if not block:
        fail("missing restored CommandSet: " + name)
        continue
    actual = {key: value for key, value in block["fields"].items() if key.isdigit()}
    if actual != slots:
        fail("restored CommandSet is not the retail definition: " + name)

# 2. No synthetic command definitions remain.  Command_EvacuateAt is not synthetic: it is the
# targeting button upstream 6.0.0's Evacuate-asks-where feature arms (ControlBar::evacuateSelection),
# so it is expected, not forbidden.
forbidden_names = ("Command_ForceAttack",)
for typ, name in order:
    if name.startswith("GX_Command_Touch"):
        fail("synthetic touch button still defined: " + name)
    if name in forbidden_names:
        fail("non-original button still defined: " + name)

# 3. Original EA sets keep at most 14 visible slots and no new duplicate commands.
for typ, name in order:
    if typ.lower() != "commandset":
        continue
    if name in expected or name.startswith("Demo_") or "Turkiye" in name or name.startswith("Chem_"):
        continue
    fields = blocks[name]["fields"]
    slots = [(int(key), value) for key, value in fields.items() if key.isdigit()]
    if "SCIENCE" not in name.upper():
        for slot, value in slots:
            if not (1 <= slot <= 14):
                fail("%s uses visible slot %d" % (name, slot))
    values = [value for _, value in slots]
    duplicates = sorted({value for value in values if values.count(value) > 1})
    if duplicates:
        fail("%s repeats commands: %s" % (name, ", ".join(duplicates)))

# 4. The synthetic source paths are gone; the native paths remain.
def expect_absent(path, needle, label):
    if needle in read(path):
        fail(label)

def expect_present(path, needle, label):
    if needle not in read(path):
        fail(label)

for needle, label in [
    ("GUI_COMMAND_GX", "ControlBar.h still declares a GX command type"),
    ("initTouchModeButton", "ControlBar.h still declares the touch button builder"),
    ("m_touchForceAttackButton", "ControlBar.h still declares a touch button member"),
    ("m_orderPageTwo", "ControlBar.h still declares the touch page state"),
]:
    expect_absent(header, needle, label)

for needle, label in [
    ("initTouchModeButtons", "ControlBar.cpp still builds touch buttons"),
    ("addTouchOrderButtons", "ControlBar.cpp still injects touch orders"),
    ("toggleOrderPage", "ControlBar.cpp still toggles a touch page"),
]:
    expect_absent(bar, needle, label)

expect_absent(store, "friend_newCommandButton", "CommandStore.h still exposes the touch button factory")
expect_absent(processing, "GUI_COMMAND_GX", "processCommandUI still handles a GX command")
expect_present(ai, "unloadsWhereSent", "AIGroup.cpp lost the targeted-unload helper")
expect_present(aih, "unloadsWhereSent", "AI.h lost the targeted-unload helper")
expect_present(hotkey, "isEvacuateButton", "HotKey.cpp lost the Alt+Evacuate shortcut")

expect_present(processing, "case GUI_COMMAND_EVACUATE:", "processCommandUI lost the native Evacuate case")
expect_present(processing, "void ControlBar::evacuateSelection( Bool isAltHeld )", "processCommandUI lost the Evacuate handler")
expect_present(ai, "void AIGroup::groupEvacuate( CommandSourceType cmdSource, const Coord3D *at )", "AIGroup::groupEvacuate lost its targeted-unload signature")
expect_present(command, "GadgetButtonSetData( m_commandWindows[ i ], NULL );", "populateCommand does not clear a hidden slot")
expect_present(header, "MAX_COMMANDS_PER_SET = 18", "MAX_COMMANDS_PER_SET is not 18")
for index in range(1, 19):
    expect_present(wnd, "ButtonCommand%02d" % index, "ControlBar.wnd is missing ButtonCommand%02d" % index)

# 5. Reforged-only factions keep their own content.
def count(prefix, typ):
    return sum(1 for t, n in order if t.lower() == typ and n.startswith(prefix))

if count("Demo_", "commandset") < 4:
    fail("Demo command sets were removed")
if count("Demo_", "commandbutton") < 5:
    fail("Demo command buttons were removed")
if sum(1 for t, n in order if n.startswith("Chem_")) < 5:
    fail("Chem command buttons were removed")
# Turkiye's command sets went with the army itself when upstream 5.x retired it
# (CHANGELOG: "Turkiye is no longer a playable army"), so there is nothing to count.

if failures:
    for message in failures:
        print("FAIL: " + message, file=sys.stderr)
    sys.exit(1)

print("CMDSET-NATIVE validation passed: %d blocks checked" % len(order))
PY
