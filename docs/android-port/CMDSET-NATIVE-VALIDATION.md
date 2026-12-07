# CMDSET-NATIVE-VALIDATION — original command system

Branch: `Kilo/dist-code-link-fix`

Status: source, data, and static validation complete. Runtime verification on a
device is **not** performed by this task; the items in section 7 require a real
Android device or emulator.

## 1. What was validated and how

| Layer | Method | Where |
| --- | --- | --- |
| Retail baseline | Parsed the retail Zero Hour `CommandButton.ini` (817 buttons) and `CommandSet.ini` (472 sets) and compared every Reforged block against the same-named retail block. | `CMDSET-NATIVE-AUDIT.md` |
| Restored sets | Exact field-for-field comparison of the seven China sets against retail, plus a hardcoded expectation in the validation suite. | `GeneralsMD/Code/Tests/test_commandset_native.sh` |
| Data integrity | Effective-data scan: every original EA set has at most 14 visible slots, no Reforged-introduced duplicate commands, and every referenced button exists. | Local audit script, results in section 3 |
| Synthetic paths | Source scan for the removed `GX_Command_Touch*` buttons, `GUI_COMMAND_GX_*` enum values, touch-mode methods, targeted-unload helper, and Alt+Evacuate shortcut. | `test_commandset_native.sh` |
| Native paths | Source scan that `GUI_COMMAND_EVACUATE`, `NEED_TARGET_POS`, `AIGroup::groupEvacuate(CommandSourceType)`, and the 14 `ButtonCommandNN` windows still exist. | `test_commandset_native.sh` |
| Reforged factions | Count of Demo, Chem, and Turkiye blocks remains above the pre-task minimum. | `test_commandset_native.sh` |
| Build | `build-android.yml` (Vulkan + GLES) on the pushed branch. | CI, results in section 6 |

The retail INI files are game data and are not committed to this repository.
The hardcoded expectations in `test_commandset_native.sh` are the durable copy
of the retail assignments for the seven sets that were restored.

## 2. Original sets checked

Expected visible slots are 1–14. “Slots” lists the occupied visible slots; the
empty ones must stay empty and hidden. Results are from the restored
`CommandSetReforged.ini`, which was compared field-for-field with retail.

| Original EA set | Expected visible slots | Occupied slots | Result |
| --- | --- | --- | --- |
| `Infa_ChinaCommandCenterCommandSetUpgrade` | 12 | 1,2,3,4,5,6,7,8,9,12,13,14 | Pass |
| `Nuke_ChinaCommandCenterCommandSetUpgrade` | 12 | 1,2,3,4,5,6,7,8,9,12,13,14 | Pass |
| `Infa_ChinaBarracksCommandSetUpgrade` | 8 | 1,2,3,4,7,12,13,14 | Pass |
| `ChinaVehicleECMTankCommandSet` | 3 | 1,13,14 | Pass |
| `Tank_ChinaVehicleECMTankCommandSet` | 3 | 1,13,14 | Pass |
| `ChinaTroopCrawlerCommandSet` | 11 | 1,2,3,4,5,6,7,8,9,11,14 | Pass |
| `Infa_ChinaTroopCrawlerCommandSet` | 11 | 1,2,3,4,5,6,7,8,9,11,14 | Pass |
| `ChinaCommandCenterCommandSet` (retail, not overridden) | 13 | 1,2,3,4,5,6,7,8,9,10,12,13,14 | Pass |
| `ChinaCommandCenterCommandSetUpgrade` (retail, not overridden) | 13 | 1,2,3,4,5,6,7,8,9,10,12,13,14 | Pass |
| `ChinaBarracksCommandSet` (retail, not overridden) | 8 | 1,2,3,4,7,12,13,14 | Pass |
| `ChinaWarFactoryCommandSet` (retail, not overridden) | 14 | 1–14 | Pass |
| `ChinaAirfieldCommandSet` (retail, not overridden) | 6 | 1,2,3,12,13,14 | Pass |
| `AmericaCommandCenterCommandSet` (retail, not overridden) | 11 | 1,2,4,5,6,7,8,9,10,13,14 | Pass |
| `GLACommandCenterCommandSet` (retail, not overridden) | 8 | 1,4,5,6,7,8,13,14 | Pass |

The five USA science sets (`AirF_SCIENCE_AMERICA_CommandSetRank3`,
`Lazr_SCIENCE_AMERICA_CommandSetRank1`, `Lazr_SCIENCE_AMERICA_CommandSetRank3`,
`SupW_SCIENCE_AMERICA_CommandSetRank1`, `SupW_SCIENCE_AMERICA_CommandSetRank3`)
are excluded from the 14-slot rule on purpose: the science interface has its
own layout and up to 15 Rank 3 windows. They were audited separately and kept.

## 3. Effective-data integrity

The effective data is the retail `CommandSet.ini` overlaid with
`CommandSetReforged.ini` (a Reforged set replaces the whole retail set).

| Check | Result |
| --- | --- |
| Effective sets / buttons | 496 / 921 |
| Seven restored sets equal retail | Pass |
| Original EA sets with a visible slot outside 1–14 | None |
| Reforged-introduced duplicate command in an original EA set | None |
| Original EA set referencing a button that does not exist | None |
| Retail duplicate exit commands (transport, structure, bunker) preserved | Yes — they are retail data, not Reforged additions |

## 4. Command functionality matrix

Static evidence is from the source and data. “Device” means the behavior still
needs a real device or emulator to be seen and felt.

| Area | Command | Static evidence | Device |
| --- | --- | --- | --- |
| Production | Dozer / worker construction | Construction buttons are the retail `Command_Construct*` entries in the restored sets. | Required |
| Production | Barracks infantry | `Infa_ChinaBarracksCommandSetUpgrade` restored to retail slots 1–4; other barracks sets untouched. | Required |
| Production | War Factory vehicles | `ChinaWarFactoryCommandSet` untouched; 14 retail slots. | Required |
| Production | Airfield aircraft | `ChinaAirfieldCommandSet` untouched; 6 retail slots. | Required |
| Production | Production queue / cancel | `ControlBarCommand.cpp` queue and cancel paths untouched. | Required |
| Production | Cancel upgrades | `processCommandUI` `GUI_COMMAND_CANCEL_UPGRADE` untouched. | Required |
| Combat | Attack | `GUI_COMMAND_ATTACK` untouched. | Required |
| Combat | Attack Move | Retail `Command_AttackMove` remains where retail puts it; the ECM/Crawler additions were removed. | Required |
| Combat | Guard | Retail `Command_Guard` remains in the sets that name it; cursor override is metadata only. | Required |
| Combat | Stop | Retail `Command_Stop` remains in slots 13/14. | Required |
| Combat | Hold Position | `GUI_COMMAND_HOLD_POSITION` untouched. | Required |
| Combat | Force attack (native input) | `GUI_COMMAND_FORCE_ATTACK` enum and `MSG_FORCE_ATTACK` path untouched; only the synthetic bar button was removed. | Required |
| Combat | Waypoints (native input) | Alt waypoint mode and `GUI_COMMAND_WAYPOINTS` untouched; only the synthetic bar button was removed. | Required |
| Building | Set Rally Point | `Command_SetRallyPoint` remains in retail slots 13 (CC/Barracks) and 11 (Crawler). | Required |
| Building | Sell | `Command_Sell` remains in retail slot 14. | Required |
| Building | Upgrade | `Command_Upgrade*` retail entries untouched except the restored Barracks capture upgrade. | Required |
| Building | Special power | `GUI_COMMAND_SPECIAL_POWER` and the retail science/power buttons untouched. | Required |
| Building | China Command Center | 12 retail slots, including Carpet Bomb / Napalm / Paradrop / Frenzy as retail defines them. | Required |
| Building | China Barracks | 8 retail slots; slot 7 is `Command_UpgradeChinaRedguardCaptureBuilding`. | Required |
| Transport | Transport inventory | `MAX_STRUCTURE_INVENTORY_BUTTONS` and the inventory windows untouched. | Required |
| Transport | Enter / exit | `GUI_COMMAND_EXIT_CONTAINER` and `MSG_EXIT` untouched; troop-crawler exit slots 1–8 are retail duplicates by design. | Required |
| Transport | Evacuate | `GUI_COMMAND_EVACUATE` restored to retail: `NEED_TARGET_POS` only cancels GUI mode; otherwise it sends `MSG_EVACUATE`. `AIGroup::groupEvacuate(CommandSourceType)` empties at the current location, or moves an airborne transport to its own drop point. | Required |
| Transport | Building evacuation | The structure branch of `groupEvacuate` calls `orderAllPassengersToExit` unchanged. | Required |
| Selection | Single / multi selection | `populateCommand` and `getCommandPlaces` untouched except clearing a hidden slot’s stale data. | Required |
| Selection | Context changes | `populateCommand` runs on every selection change; empty slots now clear `GadgetButtonSetData` before `winHide`. | Required |
| Selection | Production → combat unit | Same path; no synthetic buttons are added to either. | Required |
| Selection | Faction → faction | Same path; Reforged faction sets are separate by name. | Required |

## 5. Synthetic and non-original command removal

| Removed | Verification |
| --- | --- |
| `ControlBar::initTouchModeButtons()` and `CommandButton::initTouchModeButton()` | No reference remains in `ControlBar.h` / `ControlBar.cpp`. |
| `ControlBar::addTouchOrderButtons()` | No reference remains; `populateCommand` no longer injects into empty slots. |
| `ControlBar::toggleOrderPage()` and `m_orderPageTwo` / `m_orderPageObject` | No reference remains. |
| `GX_Command_TouchForceAttack`, `GX_Command_TouchWaypoints`, `GX_Command_TouchBuilderPageMore`, `GX_Command_TouchBuilderPageBack` | No block in `CommandSetReforged.ini`; no runtime factory. |
| `GUI_COMMAND_GX_FORCE_ATTACK`, `GUI_COMMAND_GX_WAYPOINT`, `GUI_COMMAND_GX_BUILDER_PAGE` | Removed from the enum and `TheGuiCommandNames[]`; `GUI_COMMAND_NUM_COMMANDS` stays last. |
| `CommandStore::friend_newCommandButton()` | Removed; `newCommandButton` is still used by the INI parser. |
| `Command_ForceAttack` | Removed from the INI; `GUI_COMMAND_FORCE_ATTACK` and the Ctrl input path remain. |
| `Command_EvacuateAt` | Removed from the INI; `GUI_COMMAND_EVACUATE` remains. |
| Targeted unload (`processCommandUI` lookup, `AIGroup::unloadsWhereSent`, `groupEvacuate(..., at)`, location argument in `MSG_EVACUATE`, tooltip override, Alt+Evacuate hotkey) | All references removed; the native evacuate path is restored. |
| `SUFakeToggle` as a substitute command image | No longer used by any Reforged command; the image itself is still retail GLA worker art. |

The native force-attack and waypoint engine logic was not deleted: only the
touchscreen presentation was removed. `HotKeyTranslator` still maps the
Ctrl/Alt input to the engine's force-attack and waypoint modes.

## 6. Tests and CI

| Check | Result |
| --- | --- |
| `bash GeneralsMD/Code/Tests/test_commandset_native.sh` (local) | Pass — 159 blocks checked |
| `bash GeneralsMD/Code/Tests/test_ci_invariants.sh` (local) | Pass |
| `build-android.yml` host-tests job | Runs `test_commandset_native.sh` as “Validate the original command sets” |
| `build-android.yml` Vulkan + GLES build | **Not run.** GitHub Actions did not assign a runner (see below). |

### CI blocker (infrastructure, not a build failure)

The push run `47887346958` (head `0e85531`) and two manual runs,
`47888066799` (`build-android.yml`) and `47888225885`
(`android-test-build.yml`, the launcher-only workflow that this task did not
modify), all failed in about two seconds with `runner_name` empty and zero
steps. A job that never receives a runner cannot have compiled or tested
anything. The launcher-only workflow failing the same way isolates the cause
to runner provisioning / account Actions quota, not to this change or to the
workflow edit.

The workflow edit itself is clean: `actionlint 1.7.12` reports no issues and
`test_ci_invariants.sh` passes locally. The build and the new host test must be
re-run after the account's Actions runner quota is restored; until then no
build or CI pass is claimed.

No device or emulator was available. No gameplay or visual result is claimed.

## 7. Remaining verification for a real device

1. China Command Center (base, Infantry, Nuke, Tank): confirm the bar shows the
   retail buttons in slots 1–9, 12–14 and that slots 10/11 are genuinely empty
   for the Infantry/Nuke upgrade sets (Frenzy is retail-only on the non-upgrade
   sets).
2. China Barracks (base, Infantry): confirm slot 7 is the Redguard capture
   upgrade and that no extra button appears.
3. ECM Tank and Troop Crawler: confirm the removed Attack Move / Guard
   injections are gone and the retail Guard/Stop buttons remain.
4. Transport Evacuate: confirm the button empties at the transport's current
   location (or the airborne drop point) and does not enter a targeting mode.
5. Touch input: confirm force attack and waypoints are still reachable through
   the native Ctrl/Alt behavior after the synthetic buttons are gone.
6. Reforged factions: confirm Demo, Chem, and Turkiye production, upgrades,
   special powers, and science windows still work through their own sets.
7. Multiplayer: confirm the INI CRC still matches between peers built from the
   same commit (the Reforged file is part of the CRC).
