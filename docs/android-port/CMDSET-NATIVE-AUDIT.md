# CMDSET-NATIVE-AUDIT — Original EA CommandSet baseline

Branch: `Kilo/dist-code-link-fix`

Status: Phase 0 complete. This document records the audit that preceded every
source and data change in the CMDSET-NATIVE task. It is the reference for the
Phase 1 restorations, the Phase 2 removals, and the Phase 4 validation.

## 1. Baseline and method

| Item | Value |
| --- | --- |
| Engine under audit | `GeneralsMD/Code` (Android build), not the legacy Windows copy |
| Reforged data under audit | `GeneralsMD/Code/Data/INI/CommandSetReforged.ini` |
| Retail CommandButton baseline | Zero Hour `Data/INI/CommandButton.ini` (817 buttons) |
| Retail CommandSet baseline | Zero Hour `Data/INI/CommandSet.ini` (472 sets) |
| Baseline source | `TheSuperHackers/GeneralsGamePatch`, `Patch104pZH/GameFilesOriginalZH/Data/INI/` — a byte-faithful mirror of the retail Zero Hour data files, cross-checked against an independent retail copy (`FreemanZY/Command_And_Conquer_INI`, Zero Hour `Data/INI`). The seven restored sets match both copies field-for-field. |
| Comparison method | Parse both files into `block -> field -> value`, then compare every Reforged block against the retail block of the same name. Slot fields are numeric (`1`…`18`); non-numeric fields are button metadata. |

The retail INI files are game data and are not committed to this repository.
They were downloaded for the audit only; the audit tables below are the
durable record. No Reforged block is classified as original merely because it
uses an EA icon or an EA command type.

## 2. Actual loading order in `CommandStore::init()`

`TheCommandStore` is created and initialized in `GameEngine::init()` before the
game logic exists. The INI files are parsed in this order:

1. `Data/INI/Default/CommandButton.ini` — default button definitions.
2. `Data/INI/CommandButton.ini` — retail button definitions.
3. `Data/INI/CommandSet.ini` — retail command sets.
4. `Data/INI/CommandSetReforged.ini` — Reforged overrides, loaded with
   `INI_LOAD_MULTIFILE` after `CommandSet.ini`.

`GameEngine::init()` also folds the bytes of `CommandSet.ini` and
`CommandSetReforged.ini` into the multiplayer INI CRC, so every edit to the
Reforged file changes the CRC. That is expected and is why the file is kept in
the data tree rather than generated at runtime.

## 3. Parsing behavior that matters

`CommandStore::parseCommandButtonDefinition` (`INICommandButton.cpp`) and
`CommandStore::parseCommandSetDefinition` (`INICommandSet.cpp`) behave
differently for an existing block under `INI_LOAD_MULTIFILE`:

| Block | Existing name | New name |
| --- | --- | --- |
| `CommandButton` | Edits the existing button in place. Only the named fields change; unnamed fields keep their retail values. | Creates an additional button. |
| `CommandSet` | **Clears the existing slot list and replaces the whole definition.** A partial block therefore deletes every slot it does not name. | Creates an additional set. |

Consequence: a Reforged `CommandSet` block is a full replacement, not a patch.
Every restored block must contain the complete intended definition, including
the rally-point and sell slots. Deleting single lines from a replacement block
would silently empty the remaining slots.

The Reforged file is loaded after `CommandSet.ini`, so a set block that matches
retail is a no-op in content but still changes the INI CRC. Restoring a set to
its exact retail definition is therefore safe for gameplay and only moves the
CRC back to a known value.

## 4. Classification key

| Class | Meaning |
| --- | --- |
| A | Original EA button with a harmless metadata correction (label, tooltip, cursor, sound). No command type, availability, or slot change. |
| B | Original EA button or set whose behavior, availability, or slot assignment was changed. |
| C | Newly introduced button or set, not present in retail. |
| D | Reforged-only faction content (Demo, Chem, Turkiye) that must stay isolated from original EA factions. |
| E | Android-only synthetic button created at runtime or added for the touch UI. |
| F | Unused or obsolete definition. |

## 5. Original EA CommandButtons modified by Reforged

All rows below exist in the retail `CommandButton.ini`. “Changed fields” are the
fields the Reforged block names; unnamed fields keep their retail values.

| Button | Class | Changed fields | Effect | Primary consumers |
| --- | --- | --- | --- | --- |
| `NonCommand_Beacon` | A | `TextLabel`, `DescriptLabel` | Appearance / text only | ControlBar beacon button (non-command) |
| `Command_ChinookUnload` | A | `CursorName` | Cursor only | `AmericaVehicleChinookCommandSet`, `Lazr_…Chinook…`, `SupW_…Chinook…` |
| `Command_Guard` | A | `CursorName` | Cursor only | All combat sets that name Guard; `fixedCommandPlace` / `GUI_COMMAND_GUARD` |
| `Command_GuardWithoutPursuit` | A | `CursorName` | Cursor only | Button definition; no set names it in the retail/Reforged files |
| `Command_GuardFlyingUnitsOnly` | A | `CursorName` | Cursor only | `AmericaJetRaptorCommandSet`, `ChinaJetMIGCommandSet` |
| `Command_ChinaInfantryBlackLotusCaptureHack` | A | `CursorName` | Cursor only | China Black Lotus sets |
| `AirF_Command_SpectreGunship` | A | `DescriptLabel` | Tooltip only | `AirF_AmericaCommandCenterCommandSet`, `SupW_AmericaCommandCenterCommandSet` |
| `AirF_Command_SpectreGunshipFromShortcut` | A | `DescriptLabel` | Tooltip only | `AirF_SpecialPowerShortcutUSA`, `SupW_SpecialPowerShortcutUSA` |
| `AirF_Command_CarpetBomb` | A | `DescriptLabel` | Tooltip only | `AirF_AmericaStrategyCenterCommandSet` |
| `AirF_Command_CarpetBombFromShortcut` | A | `DescriptLabel` | Tooltip only | Air Force shortcut sets |
| `Slth_Command_GPSScrambler` | A | `DescriptLabel` | Tooltip only | Stealth GPS Scrambler sets |
| `Slth_Command_GPSScramblerFromShortcut` | A | `DescriptLabel` | Tooltip only | Stealth shortcut sets |
| `Command_ChinaInfantryHackerDisableBuilding` | A | `UnitSpecificSound` | Voice only | China Hacker sets |
| `Chem_Command_PurchaseScienceRebelAmbush1` | D | `Science` | Chem faction science | `Chem_SCIENCE_GLA_CommandSetRank3` (retail) |
| `Chem_Command_PurchaseScienceRebelAmbush2` | D | `Science` | Chem faction science | Chem science sets |
| `Chem_Command_PurchaseScienceRebelAmbush3` | D | `Science` | Chem faction science | Chem science sets |
| `Chem_Command_Ambush` | D | `Science`, `SpecialPower` | Chem faction power | `Chem_GLACommandCenterCommandSet` (retail) |
| `Chem_Command_AmbushFromShortcut` | D | `Science`, `SpecialPower` | Chem faction power | Chem shortcut sets |
| `Command_UpgradeChinaTacticalNukeMig` | B | `Options` (`IGNORES_UNDERPOWERED`) | Availability: the Nuke MiG upgrade could be started while low on power, unlike its retail definition. **Removed in Phase 1**; the button now keeps the retail options. | China tank/silo upgrade sets |

No original EA button had its `Command` type, `Object`, `Upgrade`, `Science`, or
`SpecialPower` changed by a Reforged block except the Chem buttons above, which
are deliberately Reforged faction content.

## 6. Original EA CommandSets modified by Reforged

These sets exist in retail `CommandSet.ini`. The “Retail → Reforged (HEAD)”
column is the state **before** this task; the “Action” column is what Phase 1
did.

### 6.1 China Command Center / Barracks / ECM / Crawler (restored)

The Reforged file had rewritten these sets from other sets. Because a set block
replaces the whole definition, the rewrite both added commands to empty slots
and moved or replaced original commands.

| Set | Retail → Reforged (HEAD) | Class | Action |
| --- | --- | --- | --- |
| `Infa_ChinaCommandCenterCommandSetUpgrade` | slot 2 `Command_ChinaCarpetBomb` → `Early_Command_ChinaCarpetBomb`; slot 3 `Command_NapalmStrike` → `Infa_Command_Paradrop`; slot 5 `Infa_Command_Paradrop` → empty; slot 10 empty → `Early_Command_Frenzy` | B | Restored to retail exactly. |
| `Nuke_ChinaCommandCenterCommandSetUpgrade` | slot 10 empty → `Command_Frenzy` | B | Restored to retail exactly. |
| `Infa_ChinaBarracksCommandSetUpgrade` | slot 7 `Command_UpgradeChinaRedguardCaptureBuilding` → `Infa_Command_UpgradeChinaRedguardCaptureBuilding` | B | Restored to retail exactly. |
| `ChinaVehicleECMTankCommandSet` | slot 11 empty → `Command_AttackMove` | B | Restored to retail exactly. |
| `Tank_ChinaVehicleECMTankCommandSet` | slot 11 empty → `Command_AttackMove` | B | Restored to retail exactly. |
| `ChinaTroopCrawlerCommandSet` | slot 13 empty → `Command_Guard` | B | Restored to retail exactly. |
| `Infa_ChinaTroopCrawlerCommandSet` | slot 13 empty → `Command_Guard` | B | Restored to retail exactly. |

Important finding: the retail `Nuke_ChinaCommandCenterCommandSetUpgrade` and
`Infa_ChinaCommandCenterCommandSetUpgrade` deliberately do **not** carry Frenzy
in slot 10, even though the matching non-upgrade sets do. Both retail mirrors
agree on this. The restoration follows retail. The Reforged copies had added
Frenzy to slot 10 and, for the Infantry set, had replaced the upgrade-specific
Carpet Bomb / Napalm Strike with the non-upgrade set's Early Carpet Bomb /
Paradrop. That is the “written from other sets” defect described in the task.
If the intent is to keep Frenzy on the upgrade sets as a deliberate Reforged
enhancement, that would be a deviation from retail and is not what Phase 1
asks for; it is recorded here so the choice is explicit.

### 6.2 USA science command sets (retained, audited separately)

These are original sets whose general-specific science buttons were replaced by
new general-specific purchase-science buttons. They are part of the Reforged
science interface (15 Rank 3 windows), not the main command grid, and were
retained.

| Set | Retail → Reforged | Class | Action |
| --- | --- | --- | --- |
| `AirF_SCIENCE_AMERICA_CommandSetRank3` | slot 1 `Command_PurchaseSciencePathfinder` → `AirF_Command_PurchaseSciencePathfinder` | B | Retained; science interface only. |
| `Lazr_SCIENCE_AMERICA_CommandSetRank1` | slot 2 `Command_PurchaseScienceStealthFighter` → `Lazr_Command_PurchaseScienceStealthFighter` | B | Retained; science interface only. |
| `Lazr_SCIENCE_AMERICA_CommandSetRank3` | slot 1 `Command_PurchaseSciencePathfinder` → `Lazr_Command_PurchaseSciencePathfinder` | B | Retained; science interface only. |
| `SupW_SCIENCE_AMERICA_CommandSetRank1` | slot 2 `Command_PurchaseScienceStealthFighter` → `SupW_Command_PurchaseScienceStealthFighter` | B | Retained; science interface only. |
| `SupW_SCIENCE_AMERICA_CommandSetRank3` | slot 1 `Command_PurchaseSciencePathfinder` → `SupW_Command_PurchaseSciencePathfinder` | B | Retained; science interface only. |

### 6.3 Demo faction sets (retained, isolated)

| Set | Retail → Reforged | Class |
| --- | --- | --- |
| `Demo_SCIENCE_GLA_CommandSetRank3` | slots 4–6 point at `Demo_Command_PurchaseScienceRebelAmbush1/2/3` | D |
| `Demo_SpecialPowerShortcutGLA` | slot 1 `Command_AmbushFromShortcut` → `Demo_Command_AmbushFromShortcut` | D |
| `Demo_GLACommandCenterCommandSet` | slot 5 `Command_Ambush` → `Demo_Command_Ambush` | D |
| `Demo_GLACommandCenterCommandSetUpgrade` | slot 5 `Command_Ambush` → `Demo_Command_Ambush` | D |

These names carry the `Demo_` prefix and are used only by Demo faction units
and buildings. They do not touch original EA factions.

## 7. Newly introduced buttons (Class C)

These names do not exist in retail. None of them is assigned to an original EA
CommandSet.

| Button | Purpose | Consumers |
| --- | --- | --- |
| `NonCommand_IdleInfantry` | Idle-cycle tooltip | ControlBar idle button (non-command) |
| `NonCommand_IdleVehicle` | Idle-cycle tooltip | ControlBar idle button (non-command) |
| `NonCommand_IdleAircraft` | Idle-cycle tooltip | ControlBar idle button (non-command) |
| `NonCommand_SelectArmy` | Select-army tooltip | ControlBar select-army button (non-command) |
| `AirF_Command_PurchaseSciencePathfinder` | Air Force general-specific science button | `AirF_SCIENCE_AMERICA_CommandSetRank3` |
| `Lazr_Command_PurchaseSciencePathfinder` | Laser general-specific science button | `Lazr_SCIENCE_AMERICA_CommandSetRank3` |
| `SupW_Command_PurchaseSciencePathfinder` | Superweapon general-specific science button | `SupW_SCIENCE_AMERICA_CommandSetRank3` |
| `Lazr_Command_PurchaseScienceStealthFighter` | Laser general-specific science button | `Lazr_SCIENCE_AMERICA_CommandSetRank1` |
| `SupW_Command_PurchaseScienceStealthFighter` | Superweapon general-specific science button | `SupW_SCIENCE_AMERICA_CommandSetRank1` |

The `NonCommand_*` buttons have no `Command` field, so they cannot be executed
as orders. The five `*_Command_PurchaseScience*` buttons exist only to give each
USA general a distinct science button on the science interface; they replace
retail buttons only inside the science sets listed in section 6.2.

## 8. Android-only synthetic buttons (Class E)

| Button | Origin | Fate |
| --- | --- | --- |
| `GX_Command_TouchForceAttack` | Runtime `CommandButton` created by `ControlBar::initTouchModeButtons()` (`ControlBar.cpp`), typed `GUI_COMMAND_GX_FORCE_ATTACK` | Removed in Phase 2. |
| `GX_Command_TouchWaypoints` | Runtime button, typed `GUI_COMMAND_GX_WAYPOINT` | Removed in Phase 2. |
| `GX_Command_TouchBuilderPageMore` | Runtime button, typed `GUI_COMMAND_GX_BUILDER_PAGE`, image `SUFakeToggle` | Removed in Phase 2. |
| `GX_Command_TouchBuilderPageBack` | Runtime button, typed `GUI_COMMAND_GX_BUILDER_PAGE`, image `SUFakeToggle` | Removed in Phase 2. |
| `Command_ForceAttack` | INI button (`FORCE_ATTACK`) added by Reforged, not in retail | Removed in Phase 2. The native force-attack message path is untouched. |
| `Command_EvacuateAt` | INI button (`EVACUATE` + `NEED_TARGET_POS`) added by Reforged, not in retail | Removed in Phase 2, together with the targeted-unload mode in `ControlBar::processCommandUI` and the Alt shortcut in `HotKey.cpp`. |

The four `GX_Command_Touch*` buttons were not original EA definitions. They
were inserted into empty CommandSet slots by `ControlBar::addTouchOrderButtons()`
and, when no free slot existed, replaced the last original command with a page
arrow. They also displayed `SUFakeToggle` as a stand-in for a missing original
command. All of that injection is removed; the engine's native Ctrl force-attack
and Alt waypoint input remains.

## 9. Reforged-only faction content (Class D)

The following blocks are deliberately added Reforged content. They are retained
and are isolated by name prefix (`Demo_`, `Turkiye`, `Chem_`). No original EA
unit or building names them.

### 9.1 Demo faction (buttons and sets)

Buttons: `Demo_Command_PurchaseScienceRebelAmbush1/2/3`, `Demo_Command_Ambush`,
`Demo_Command_AmbushFromShortcut`. Sets: the four `Demo_*` sets in section 6.3.
These are complete definitions; the Demo faction keeps its own production,
upgrades, and special powers.

### 9.2 Chem faction (buttons)

`Chem_Command_PurchaseScienceRebelAmbush1/2/3`, `Chem_Command_Ambush`,
`Chem_Command_AmbushFromShortcut`. The Chem faction's own sets come from retail
`CommandSet.ini`; the Reforged blocks edit only the science/power fields of
those buttons in place.

### 9.3 Turkiye faction

**Command sets (20)**

- `TurkiyeDozerCommandSet`
- `TurkiyeDozerCommandSetMines`
- `TurkiyeStructureCommandSet`
- `TurkiyeHarekatMerkeziCommandSet`
- `TurkiyeKapalicarsiCommandSet`
- `TurkiyeKarguBaseCommandSet`
- `TurkiyeSiperCommandSet`
- `TurkiyeMehmetcikCommandSet`
- `TurkiyeCobraCommandSet`
- `TurkiyeKirpiCommandSet`
- `TurkiyeVehicleCommandSet`
- `TurkiyeAltayCommandSet`
- `TurkiyeAircraftCommandSet`
- `TurkiyeMaroonBeretCommandSet`
- `TurkiyeCommandCenterCommandSet`
- `TurkiyeSupplyCenterCommandSet`
- `TurkiyeBarracksCommandSet`
- `TurkiyeWarFactoryCommandSet`
- `TurkiyeAirfieldCommandSet`
- `TurkiyeRadarTowerCommandSet`

**Science command sets (3)**

- `SCIENCE_Turkiye_CommandSetRank1`
- `SCIENCE_Turkiye_CommandSetRank3`
- `SCIENCE_Turkiye_CommandSetRank8`

**Shortcut command set (1)**

- `SpecialPowerShortcutTurkiye`

**Construction buttons (32)**

- `Command_ConstructTurkiyeCommandCenter`
- `Command_ConstructTurkiyePowerPlant`
- `Command_ConstructTurkiyeSupplyCenter`
- `Command_ConstructTurkiyeBarracks`
- `Command_ConstructTurkiyeWarFactory`
- `Command_ConstructTurkiyeAirfield`
- `Command_ConstructTurkiyePatriotBattery`
- `Command_ConstructTurkiyeInfantryMehmetcik`
- `Command_ConstructTurkiyeInfantryEngineer`
- `Command_ConstructTurkiyeInfantrySungur`
- `Command_ConstructTurkiyeInfantryAlpagu`
- `Command_ConstructTurkiyeInfantrySpotter`
- `Command_ConstructTurkiyeInfantryMaroonBeret`
- `Command_ConstructTurkiyeVehicleSupplyTruck`
- `Command_ConstructTurkiyeVehicleCobra`
- `Command_ConstructTurkiyeVehicleKirpi`
- `Command_ConstructTurkiyeTankAltay`
- `Command_ConstructTurkiyeVehicleKorkut`
- `Command_ConstructTurkiyeVehicleFirtina`
- `Command_ConstructTurkiyeVehicleSakarya`
- `Command_ConstructTurkiyeTankKoral`
- `Command_ConstructTurkiyeVehicleBayraktar`
- `Command_ConstructTurkiyeVehicleGokbey`
- `Command_ConstructTurkiyeJetAkinci`
- `Command_ConstructTurkiyeJetKizilelma`
- `Command_ConstructTurkiyeRadarTower`
- `Command_ConstructTurkiyeSiper`
- `Command_ConstructTurkiyeLandMine`
- `Command_ConstructTurkiyeVehicleMobileRadar`
- `Command_ConstructTurkiyeHarekatMerkezi`
- `Command_ConstructTurkiyeKapalicarsi`
- `Command_ConstructTurkiyeKarguBase`

**Upgrade buttons (19)**

- `Command_UpgradeTurkiyeExtendedRange`
- `Command_UpgradeTurkiyePrecisionGuidance`
- `Command_UpgradeTurkiyeArmorPack`
- `Command_UpgradeTurkiyeMineKit`
- `Command_UpgradeTurkiyeTargetClassification`
- `Command_UpgradeTurkiyeAkkor`
- `Command_UpgradeTurkiyeGokdogan`
- `Command_UpgradeTurkiyeSiperReinforced`
- `Command_UpgradeTurkiyeThermal`
- `Command_UpgradeTurkiyeFuelCell`
- `Command_UpgradeTurkiyeSwarmSoftware`
- `Command_UpgradeTurkiyeMpt76`
- `Command_UpgradeTurkiyeCbrn`
- `Command_UpgradeTurkiyeSelfProtection`
- `Command_UpgradeTurkiyeFortification`
- `Command_UpgradeTurkiyeExportContracts`
- `Command_UpgradeTurkiyeWarheads`
- `Command_UpgradeTurkiyeAltaySarp`
- `Command_UpgradeTurkiyeKirpiRepairKit`

**Science purchase buttons (16)**

- `Command_PurchaseScienceTurkiyeLaserDesignation`
- `Command_PurchaseScienceTurkiyeEarlyWarning`
- `Command_PurchaseScienceTurkiyeUavRecon`
- `Command_PurchaseScienceTurkiyeMobileRadar`
- `Command_PurchaseScienceTurkiyeAkinciAesa`
- `Command_PurchaseScienceTurkiyeSwarmMunition2`
- `Command_PurchaseScienceTurkiyeSwarmMunition3`
- `Command_PurchaseScienceTurkiyeRapidDeployment2`
- `Command_PurchaseScienceTurkiyeRapidDeployment3`
- `Command_PurchaseScienceTurkiyeSatelliteGuidance`
- `Command_PurchaseScienceTurkiyeTayfun`
- `Command_PurchaseScienceTurkiyeSwarmMunition`
- `Command_PurchaseScienceTurkiyeElectronicBlinding`
- `Command_PurchaseScienceTurkiyeRapidDeployment`
- `Command_PurchaseScienceTurkiyeCommandoRaid`
- `Command_PurchaseScienceTurkiyeAllyAid`

**Special-power buttons (11)**

- `Command_TurkiyeUavRecon`
- `Command_TurkiyeSatelliteGuidance`
- `Command_TurkiyeTayfun`
- `Command_TurkiyeSwarmMunition`
- `Command_TurkiyeElectronicBlinding`
- `Command_TurkiyeRapidDeployment`
- `Command_TurkiyeAllyAid`
- `Command_TurkiyeCommandoRaid`
- `Command_TurkiyeKarguSwarm`
- `Command_TurkiyeBeretDesignate`
- `Command_TurkiyeBeretKarguSwarm`

**Special-power shortcut buttons (9)**

- `Command_TurkiyeUavReconFromShortcut`
- `Command_TurkiyeSatelliteGuidanceFromShortcut`
- `Command_TurkiyeTayfunFromShortcut`
- `Command_TurkiyeSwarmMunitionFromShortcut`
- `Command_TurkiyeElectronicBlindingFromShortcut`
- `Command_TurkiyeRapidDeploymentFromShortcut`
- `Command_TurkiyeAllyAidFromShortcut`
- `Command_TurkiyeCommandoRaidFromShortcut`
- `Command_TurkiyeKarguSwarmFromShortcut`

All Turkiye blocks are complete definitions and are reachable only from
Turkiye units, buildings, and the Turkiye science interface. They do not appear
in any original EA CommandSet.

## 10. Unused or obsolete definitions (Class F)

| Definition | Finding | Action |
| --- | --- | --- |
| `Command_ForceAttack` | Not in retail. No CommandSet named it; only the launcher's hotkey page and the removed touch code referred to it. | Removed from `CommandSetReforged.ini`. Native `GUI_COMMAND_FORCE_ATTACK` and `MSG_FORCE_ATTACK` handling untouched. |
| `Command_EvacuateAt` | Not in retail. No CommandSet named it; only `ControlBar::processCommandUI` and the tooltip override referred to it. | Removed from `CommandSetReforged.ini`. |
| `CONTROLBAR:ToolTipEvacuateAt` | Game-text key left in `Patch.str` and the localized `*.str` files after the button was removed. | Kept as unreferenced text. It has no code path and cannot appear in the bar; removing it would touch five localized data files for no behavioral gain. |
| `Command_UpgradeChinaTacticalNukeMig` override | Not obsolete as a button, but the Reforged `Options` override changed availability. | Override removed; the retail button definition is used again. |
| `Command_GuardWithoutPursuit` | Original retail button, but no set in the retail or Reforged files names it. | Kept; it is EA data and may be used by map scripts. Not a Reforged injection. |

## 11. Source references that consume the command data

| Source | Role |
| --- | --- |
| `Common/System/CommandStore.cpp` | Loads and stores buttons and sets; `init()` fixes the load order. |
| `Common/INI/INICommandButton.cpp` | `parseCommandButtonDefinition`: in-place edit for an existing button under `INI_LOAD_MULTIFILE`, new button for a new name. |
| `Common/INI/INICommandSet.cpp` | `parseCommandSetDefinition`: clears and replaces an existing set under `INI_LOAD_MULTIFILE`. |
| `GameClient/ControlBar/ControlBar.cpp` | `init()`, `postProcessCommands()`, `setControlCommand()`, `fixedCommandPlace()`, `ControlBar_commandGroup()`, `ControlBar_namedCommandPlace()`, `ControlBar_commandPlaces()`, `getCommandPlaces()`, `resolveCommandSlot()`, `pressCommandButton()`. |
| `GameClient/ControlBar/ControlBarCommand.cpp` | `populateCommand()`: maps the selected object's CommandSet into the 14 visible windows; hides empty slots. |
| `GameClient/ControlBar/ControlBarCommandProcessing.cpp` | `processCommandUI()`: executes the command type of the pressed button. |
| `GameClient/GUI/GUICallbacks/ControlBarPopupDescription.cpp` | Builds the button tooltip from the button's `DescriptLabel`. |
| `GameClient/MessageStream/HotKey.cpp` | Maps keyboard letters to visible bar buttons; does not create or replace CommandSet slots. |
| `GameLogic/System/GameLogic.cpp` / `GameLogicDispatch.cpp` | Consumes `MSG_EVACUATE`, `MSG_FORCE_ATTACK`, and the other order messages. |
| `GameLogic/AI/AIGroup.cpp` | `groupEvacuate()`: empties a transport at its current location, or moves an airborne transport to the drop point. |

## 12. Actions taken in this task

| Phase | Action |
| --- | --- |
| 0 | This audit. No source change before it. |
| 1 | Restored the seven China Command Center / Barracks / ECM / Crawler sets to their complete retail definitions. Removed the `Command_UpgradeChinaTacticalNukeMig` options override. |
| 2 | Removed `ControlBar::initTouchModeButtons()`, `addTouchOrderButtons()`, `toggleOrderPage()`, the four `GX_Command_Touch*` buttons, the three `GUI_COMMAND_GX_*` enum values and names, the `CommandButton::initTouchModeButton()` helper, and the `CommandStore::friend_newCommandButton()` accessor. Removed `Command_ForceAttack` and `Command_EvacuateAt` from the INI. Restored `GUI_COMMAND_EVACUATE` to retail (`NEED_TARGET_POS` only cancels GUI mode) and restored `AIGroup::groupEvacuate(CommandSourceType)` and the `MSG_EVACUATE` dispatch. Removed the Alt+Evacuate hotkey shortcut and the targeted-unload tooltip override. |
| 3 | `populateCommand()` now clears `GadgetButtonSetData` on a hidden empty slot so a switched selection cannot leave stale command data or input behind. Keyboard place mapping was not changed: it maps keys to visible buttons and does not create, remove, duplicate, or replace CommandButtons. |
| 4 | `CMDSET-NATIVE-VALIDATION.md` records the sets checked, expected slot counts, and results. |
| 5 | Final build/CI attempted on `build-android.yml`; GitHub Actions assigned no runner (account quota / runner provisioning), so no build result is claimed. See `CMDSET-NATIVE-VALIDATION.md` section 6. |

## 13. Remaining items for real-device verification

* Visual confirmation that the 14-window bar shows the retail buttons in the
  retail slots for China Command Center, Barracks, ECM Tank, and Troop Crawler.
* Confirmation that the Android touch UI still exposes force attack and
  waypoints through the native Ctrl/Alt input path now that the synthetic
  buttons are gone.
* Confirmation that transport Evacuate empties at the transport's current
  location (or the airborne drop point) and that building evacuation still
  works.
* Confirmation that the Reforged-only factions (Demo, Chem, Turkiye) still
  produce, upgrade, and fire their special powers through their own sets.
