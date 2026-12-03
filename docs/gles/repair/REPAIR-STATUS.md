# GLES repair — status

Task identifier: **RAW 05 — GLES Diagnostics Accuracy, Performance Evidence and Repair Documentation**
Series start: RAW 00 — GLES Repair Baseline, Source Audit and Change-Safety Contract
Branch: `Kilo/dist-code-link-fix`
Baseline HEAD for RAW 00: `2fbec13f39e77c84c4fb465e4d5f56b89dd18ed1`
Commits: `71dc535` (RAW 00), `f4d0b44` (RAW 01), `0655e12` (RAW 02), `d86ac89` (RAW 03),
`3cde3fd` (RAW 04), `9672b61` (RAW 05), `17ff484` (RAW 06, CI correction),
`51d9b00` (RAW 07), `ad1a727` (RAW 08), `ead7b0e` (RAW 08, build correction)
Companion documents: `docs/gles/repair/RAW-00-BASELINE.md`,
`docs/gles/repair/RAW-01-PERFORMANCE.md`, `docs/gles/repair/RAW-02-FRAMEBUFFER.md`,
`docs/gles/repair/RAW-03-ORIENTATION.md`, `docs/gles/repair/RAW-04-RESOLUTION.md`,
`docs/gles/repair/RAW-05-DIAGNOSTICS.md`, `docs/gles/repair/RAW-07-DEVICE-EVIDENCE.md`,
`docs/gles/repair/RAW-08-DEVICE-FIXES.md`

Status vocabulary (only these are used): `AUDITED`, `IMPLEMENTED_NOT_TESTED`,
`STATICALLY_REVIEWED`, `CI_VERIFIED`, `DEVICE_VERIFIED`, `BLOCKED`,
`NOT_SUPPORTED_IN_AGENT_ENVIRONMENT`.

`FIXED` and `VERIFIED` are never used without evidence.

---

## 1. Current status

| Phase | Scope | Status | Verification |
| --- | --- | --- | --- |
| RAW 00 | Baseline, source audit, safety contract | **AUDITED** | Static reading only. Not built, not run. |
| RAW 01 | Frame-boundary surface query optimization | **STATICALLY_REVIEWED** | Code implemented; every hunk read back. Not built, not run, no device. |
| RAW 02 | Depth attachment / framebuffer compatibility | **STATICALLY_REVIEWED** | Size-aware depth key implemented; tests written, not built or run. |
| RAW 03 | Orientation synchronisation (Android/SDL/EGL/GLES) | **STATICALLY_REVIEWED** | Two defects proven from source and fixed; the rotation is single-sourced and logged. Not built, not run, no device. |
| RAW 04 | Resolution negotiation and back-buffer consistency | **STATICALLY_REVIEWED** | AUTO never reached the engine (proven by reading); it is now a pair of `auto` axes resolved from the display table. The rule's host test was compiled and run (46 checks); nothing else was built or run. |
| RAW 05 | Diagnostics accuracy, performance evidence, repair documentation | **STATICALLY_REVIEWED** | The frame-target format bug and a dead summary line are corrected, every format string in the device path was checked mechanically, and each phase carries an eleven-item record. Not built, not run, no device. |
| RAW 06 | Final CI validation and failure resolution | **CI_VERIFIED** | Both target-branch workflows green at `17ff484`: GLES run `47002556184`, Vulkan run `47002556081`. One CI failure (storage host tests) found and corrected in `17ff484`. Device acceptance is still `BLOCKED`. |
| RAW 07 | Device evidence and a reachable profiler | **AUDITED** / **CI_VERIFIED** | Two real sessions read: RAW 01–04 mechanics confirmed on the device (egl queries 2 for 224 presents, refusals 0, depth keyed by target size, `auto` = 2640x1200). The frame is CPU-bound and resolution-independent, so the GLES layer is not the bottleneck; the profiler could not be switched on from a phone, so `--ez gles_profile true` and a frame-time distribution were added. See `RAW-07-DEVICE-EVIDENCE.md`. Both workflows green at `51d9b00`; the new session line and the profiler still need one device capture. |
| RAW 08 | Third session: per-upload driver queries, and the panel's own mode | **STATICALLY_REVIEWED** / **CI_VERIFIED** | A 113 s session with 235 presents, 129,779 draws and 105 s of CPU inside the frame. Two defects found and fixed: every upload was bracketed by two `glGetError` queries (the per-draw cost tracked the GPU's work, 0.42 ms at 800x600 and 0.81 ms at 2640x1200), and the adapter's fixed mode list does not contain 2640x1200, so `Find_Color_And_Z_Mode` failed and the depth format fell back to `D16` (the 800x600 session, whose size is listed, got `D24S8`). Checks bounded to the first 512 uploads; the display's own mode is now enumerated. See `RAW-08-DEVICE-FIXES.md`. Both workflows green at `ead7b0e`: GLES run `47019852084`, Vulkan run `47019852097`. Device result unproven. |

The phase numbering follows the repair brief as issued for each phase: RAW 03 is the orientation
phase, resolution moved to RAW 04, and diagnostics/documentation is RAW 05. The earlier RAW 00
document used a different numbering (its "RAW 01" was the device capture, and its RAW 05 was
orientation hardening); the rows above are authoritative, and RAW 00's §9 carries a note saying so.
The device capture the earlier plan called "RAW 05" is now part of RAW 06.

### 1.1 Per-problem status

| Problem area | Status | Basis |
| --- | --- | --- |
| A. Performance | **STATICALLY_REVIEWED** | Per-draw query removed and replaced by a cached frame-boundary read; no timing evidence yet. |
| B. Depth and framebuffer | **STATICALLY_REVIEWED** | The `>=` D3D9 rule and the two callers (water, projected shadow) are confirmed from source; the renderbuffer is now keyed by target size. Device result unproven. |
| C. Orientation | **STATICALLY_REVIEWED** | `surface_rotation=0` is correct for the captured geometry; two separate defects found and fixed (direct path bypassed the rotation; the UV table was a reflection). Device picture unproven. |
| D. Resolution | **STATICALLY_REVIEWED** | AUTO passed no argument, so `Options.ini` decided the size (proven by reading); it is now `-xres auto -yres auto`, resolved from the display's own pixels at the end of `parseCommandLine`. Manual sizes are untouched. The resolver's rule is host-tested; the device result is unproven. |
| E. Diagnostics | **STATICALLY_REVIEWED** | The frame-target line had 47 conversions for 48 arguments, so `present_src`/`present_dst` were wrong in every capture; the depth summary was dead code. Both corrected, and every format string in `GameEngineDevice` was checked mechanically. No capture has been re-taken with the corrected line. |
| F. Performance evidence | **STATICALLY_REVIEWED** | Every number the brief lists is a counter kept where the work happens and printed as one session summary; CPU spans are labelled as CPU, and no frame rate is derived from session totals. The numbers themselves have not been observed on a device. |

No area is `DEVICE_VERIFIED`. No area is `CI_VERIFIED` for this phase, because nothing was pushed
and no workflow was run. The only code actually executed in RAW 04 is the pure-header resolution
test (`test_resolution_request`), compiled and run on the host; see §6.

---

## 2. Source files involved

### Rendering (modified by RAW 01, RAW 02, RAW 03 and RAW 05)

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.cpp` (RAW 02)
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.h` (RAW 02)
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesViewport.h` (RAW 03)
- `GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp`
- `GeneralsMD/Code/CMakeLists.txt` (host-test targets)

### Android (modified by RAW 03)

- `android/app/src/main/java/com/ports/zerohourreforged/NativeActivity.java` (orientation logging)
- `android/app/src/main/java/com/ports/zerohourreforged/LaunchArguments.java` (RAW 04: `auto`)

### Rendering (audited, unmodified)

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesContext.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesContext.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixDevice9.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixDevice9Resources.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDiagnostics.cpp`

### Engine and platform (audited, unmodified)

- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/dx8wrapper.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DShaderManager.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DDisplay.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/Water/W3DWater.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/Shadow/W3DProjectedShadow.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlDisplays.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlPanel.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/CommandLine.cpp` (RAW 04: `auto` and the resolver)
- `GeneralsMD/Code/GameEngine/Source/Common/GlobalData.cpp`
- `GeneralsMD/Code/GameEngine/Include/Common/Monitors.h` (RAW 04: `platformMonitorEntry`, `displayResolution`)
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/OptionsMenu.cpp`
- `GeneralsMD/Code/Libraries/Include/Platform/RenderTypes.h`

### Android (audited, unmodified)

- `android/app/src/main/AndroidManifest.xml`
- `android/app/src/main/java/com/ports/zerohourreforged/DisplayResolution.java`
- `android/app/src/main/java/com/ports/zerohourreforged/GraphicsSettings.java`
- `android/app/src/main/java/org/libsdl/app/SDLActivity.java`
- `android/app/src/main/java/org/libsdl/app/SDLSurface.java`

### Added by RAW 00

- `docs/gles/repair/RAW-00-BASELINE.md`
- `docs/gles/repair/REPAIR-STATUS.md`

### Added by RAW 01

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesSurfaceCache.h`
- `GeneralsMD/Code/GameEngineDevice/Include/SdlDevice/Common/SdlSurfaceEvents.h`
- `GeneralsMD/Code/Tests/gles_surface_cache_test.cpp`
- `GeneralsMD/Code/Tests/run_gles_surface_cache_test.sh`
- `docs/gles/repair/RAW-01-PERFORMANCE.md`

### Changed by RAW 02

- `GeneralsMD/Code/Tests/gles_validation_test.cpp` (four new depth tests, one replaced)
- `GeneralsMD/Code/Tests/run_gles_validation_test.sh` (four source pins)
- `docs/gles/repair/RAW-02-FRAMEBUFFER.md` (new)

### Added or changed by RAW 04

- `GeneralsMD/Code/GameEngine/Include/Common/ResolutionRequest.h` (new; the rule)
- `GeneralsMD/Code/Tests/test_resolution_request.cpp` (new; eight cases)
- `GeneralsMD/Code/Tests/android-storage/StorageTests.java` (AUTO is now a pair of `auto` axes)
- `GeneralsMD/Code/CMakeLists.txt` (`test_resolution_request` target)
- `docs/gles/repair/RAW-04-RESOLUTION.md` (new)

### Added or changed by RAW 05

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`
  (`Report_Frame_Target`'s format and fields, the session summary, the rebuild counter)
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.h`
  (`FrameDepthKey`, `BackTargetRebuilds`)
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.cpp`,
  `GlesResources.h` (`Depth_Storage_Size`)
- `docs/gles/repair/RAW-05-DIAGNOSTICS.md` (new)
- a "Phase record" section appended to `RAW-00-BASELINE.md` … `RAW-04-RESOLUTION.md`

### Added or changed by RAW 03

- `GeneralsMD/Code/Tests/gles_orientation_test.cpp` (new; four-corner calibration)
- `GeneralsMD/Code/Tests/run_gles_orientation_test.sh` (new; compile + source pins)
- `GeneralsMD/Code/Tests/gles_surface_test.cpp` (UV expectations corrected)
- `GeneralsMD/Code/Tests/run_gles_surface_test.sh` (RAW 02 depth pins fixed, rotation pins added)
- `docs/gles/repair/RAW-03-ORIENTATION.md` (new)

---

## 3. Evidence

### 3.1 Device capture (observations only)

800x600 logical back buffer; EGL drawable 2390x1077 then 2640x1200; display rotation 90; surface
rotation 0; 35,340 draws; 130 presents; ~28.258 s; 27 programs built; 0 program refusals; 76
depth-size mismatch refusals; 10,657 render-target refusals.

**130 presents over 28.258 s is not a frame-rate measurement** and is not used as one anywhere in
this repair.

### 3.2 Source evidence

- Refusal categories are `std::map<std::string, unsigned>` printed at shutdown —
  `GlesDevice9.cpp:457-468`.
- `"the render target: "` is produced only by a failed `Bind_Target` in a draw —
  `GlesDevice9.cpp:1978-1981`.
- The depth-size text was produced only by `GlesResources::Depth_Renderbuffer`; at RAW 02 that
  refusal is gone and the renderbuffer is keyed by the target size (`Gles_Depth_Key`).
- `Set_Render_Target(surface, true)` attaches the back buffer's depth (`dx8wrapper.cpp:4556-4557`), the
  water target clears it (`W3DWater.cpp:3353`), and the shadow target does not
  (`texproject.cpp:1160`, `zclear = ztarget != NULL` → false) but runs before the scene flush
  (`W3DScene.cpp:1261`).  Depth is never read back.
- At RAW 00's HEAD, `Update_Surface_Dimensions` was called from `Gpu_Draw`, `Present`,
  `Gles_Create_Frame`, `Ensure_Context` and `Reset`. After RAW 01 it has one caller,
  `Ensure_Surface_Dimensions` (`GlesDevice9.cpp:380`), reached from `Gles_Create_Frame` (564),
  `Ensure_Context` (940), `Bind_Target`'s back-buffer branch (1151), `Gpu_Draw` (1949), `Clear`
  (2465), `Present` (2732) and `Reset` (3020).
- CPU time and swap time are measured separately at the swap, but only when `ZH_GLES_PROFILE` is
  set. RAW 01 adds always-on session totals (`CpuMillisecondsTotal`, `SwapMillisecondsTotal`).
- The engine binds 256x256 and 512x512 colour targets with the 800x600 depth surface via
  `Set_Render_Target(surface, true)` — `dx8wrapper.cpp:4556-4558`, `W3DWater.cpp:3347`
  (`SEA_REFLECTION_SIZE` 256, `WATER_REFLECTION_SIZE` 512), and `texproject.cpp:1142`
  (`Set_Render_Target_With_Z(rtarget, NULL)`) for the projected-shadow target created at
  `W3DProjectedShadow.cpp:299-305` with `DEFAULT_RENDER_TARGET_WIDTH/HEIGHT` 512.
- D3D9 requires the depth surface to be **greater than or equal to** the render target (Microsoft
  `IDirect3DDevice9::SetRenderTarget` docs); GL ES requires equal dimensions.
- `surface_rotation=0` is pinned by host tests using the same numbers —
  `GeneralsMD/Code/Tests/gles_surface_test.cpp:96-112`.
- At RAW 03, AUTO added no `-xres`/`-yres` (`LaunchArguments.java`), so `Options.ini`'s `Resolution`
  won (`OptionsMenu.cpp:991-1008`). RAW 04 §3 records this as the resolution defect and replaces it.

### 3.3 Orientation evidence (RAW 03)

- `surface_rotation=0` for a landscape frame on a landscape drawable is the designed answer:
  `Gles_Rotation_Source` returns `DRAWABLE` when the orientation classes agree, and
  `Gles_Surface_Rotation` answers from it (`GlesViewport.h`).  It is not evidence of a missing turn.
- `Back_Target` chose the default framebuffer when the *rotated canvas* matched the logical size
  (`GlesDevice9.cpp:1044-1052` before this phase).  At 90/270 the canvas is the physical drawable
  with its axes swapped, so a portrait drawable of a landscape frame took the direct path and was
  presented unrotated.  The function's own comment already forbade it.  Fixed: the rotation test
  now precedes the direct-path decision (`GlesDevice9.cpp:1035-1057`).
- `Gles_Rotation_Uv` had one sign of the v row inverted in all four turns (determinant -0.25): a
  reflection, not a rotation.  The source texture's v=1 is the logical top, which
  `GlesProgramText.cpp:293-300` states and the rotation-0 blit path relies on.  Fixed, and the old
  `test_presentation_uv` expectations that encoded the mirror were corrected.
- The manifest keeps `android:screenOrientation="landscape"` on both game activities; since Android
  12 (API 31) a manufacturer-configured large screen may ignore it, which is the reachable route to
  a portrait drawable (`developer.android.com` — "Device compatibility mode").  `targetSdk` is 34.
- `fingerToGame` maps SDL's window-normalised touch coordinates straight onto the logical size
  (`SdlTouchGesture.cpp:510-528`); it carries no renderer rotation.  Fine while the rotation is 0.

### 3.4 Documentation evidence

- `docs/android-port/GLES-FRAMEBUFFER-AUDIT.md` F-8.4-06 records that a private target-sized depth
  fallback was to be kept. Before RAW 02 `Depth_Renderbuffer` refused instead; RAW 02 restores the
  documented behaviour (a private renderbuffer at the target size, keyed by that size). The date of
  the divergence cannot be established because the clone is grafted.

### 3.5 Resolution evidence (RAW 04)

- The engine's logical size is settled before the device exists: `GlobalData`'s constructor defaults
  are 800x600 (`GlobalData.cpp:681-682`), `OptionPreferences::getResolution` starts from those values
  and overrides them only when `Options.ini` carries `Resolution` (`OptionsMenu.cpp:991-1008`),
  `firstRunResolution` runs only when that key is absent (`GlobalData.cpp:1676-1680`), and
  `parseCommandLine` runs afterwards (`GameEngine.cpp:1152`) — `-xres`/`-yres` are the only later
  word. `W3DDisplay::init` then takes the values (`W3DDisplay.cpp:1164-1165`) into
  `WW3D::Set_Render_Device` (`W3DDisplay.cpp:1230`), which is `D3DPRESENT_PARAMETERS.BackBufferWidth`
  and the GLES device's `FrameWidth`/`TargetWidth` (`GlesDevice9.cpp:167-172`).
- At RAW 03 the launcher's Automatic produced no `-xres`/`-yres` at all, so Automatic could not
  beat `Options.ini`. That is the resolution defect (RAW-04 §3).
- `Options.ini`'s `Resolution` is written for any accepted display change, not only a size change
  (`OptionsMenu.cpp:1841-1860`), so a VSync toggle at 800x600 freezes 800x600 for later launches.
- The display's own pixels are the platform table's, in points multiplied by the desktop mode's
  `pixel_density` (`SdlDisplays.cpp:66-100`, `:39-43`) — the same rule the desktop tests cover. On
  Android the resulting numbers are unverified; RAW-04 §8 names the log lines that prove them.
- RAW 04 makes Automatic `-xres auto -yres auto` (`LaunchArguments.java`) and resolves it in
  `applyResolutionRequest` (`CommandLine.cpp:3198-3241`) through
  `displayResolution` (`Monitors.h`), which reports failure instead of falling back to 800x600.

### 3.6 Diagnostics evidence (RAW 05)

- `Report_Frame_Target`'s format string carried 47 conversions for 48 arguments
  (`GlesDevice9.cpp`, before this phase): `default_rgba=%d/%d/%d/%d` consumed the RGBA8 flag and
  three channel widths, and everything after it shifted by one. `present_src` therefore printed the
  alpha width, then the source x, y and width; `present_dst` printed the source height, then the
  destination x, y and width; the destination height was never consumed. **No `present_src` or
  `present_dst` value from a capture made before RAW 05 is valid evidence**, and none is used
  anywhere in this repair.
- The shutdown block deleted `Resources` before testing `Resources != NULL`, so the
  depth-renderbuffer summary could never print (`GlesDevice9.cpp` destructor). It is now read
  before the registry dies.
- A mechanical audit of every `printf`-family call in `GameEngineDevice` found exactly this one
  mismatch before the fix and none after; the five remaining reports are macro-concatenated
  formats that were read by hand and are correct. Detail: `RAW-05-DIAGNOSTICS.md` §4.
- The corrected line prints `rotation_applies`, `target_id`, `depth_renderbuffer` (from the
  registry that allocated it, not from the target size), `default_rgba8` and
  `default_bits=r/g/b/a`, so each of the fifteen spaces in the brief has its own name.

---

## 4. Known risks

| # | Risk | Mitigation |
| --- | --- | --- |
| R1 | Attaching a target-sized private depth where D3D9 used the larger shared depth changes depth-buffer contents for water/shadows, and could change what those passes draw. | Implement as one phase (RAW 02) with host tests for equal/larger/smaller depth; compare a device capture before and after. |
| R2 | A cached surface size could miss a resize that arrives without an SDL event, leaving the frame at the old size. | The query was moved, not removed: `Reset`, context re-creation and the SDL event watcher all invalidate, and a periodic re-read every 120 presents bounds any missed event. Still unverified on a device. |
| R3 | Changing where the resolution comes from (RAW 03) could alter the engine's coordinate space and break UI layout or the minimap. | Only change the source of the back-buffer size, not `Render2DClass`'s coordinate range; add host tests. |
| R4 | Any push to `Kilo/dist-code-link-fix` starts a ~3-hour GLES build and a Vulkan build. | Keep all RAW 01–05 commits local; no push and no `workflow_dispatch` before RAW 06. |
| R8 | The new host test and its script have never been compiled or run, so a compile error in either would only surface at RAW 06. | Read back line by line; the test drives the production header and uses no library beyond `<stdio.h>`. |
| R5 | The repository's earlier audits describe behaviour that no longer exists (the private-depth fallback), so quoting them as current would be wrong. | Cite them only as history; every current claim in RAW-00-BASELINE is read from HEAD. |
| R6 | The local clone is grafted to one commit, so no root cause can be dated or bisected here. | Record the limitation; do not push to work around it. |
| R7 | The 10,657 and 76 counts come from a capture that did not include the refusal strings or target sizes. | The dimension text itself proves at least one 800x600-to-512x512 binding; RAW 02 removes that refusal and adds the sizes to every line. |
| R9 | One D3D9 depth surface now backs several GLES renderbuffers, so depth contents no longer alias across target sizes. | Every audited pass either clears depth after binding or runs before the scene writes it; the shadow ordering is the one case recorded as unproven (RAW-02 §6). |
| R10 | The corrected UV convention assumes the offscreen colour texture's v=1 is the logical top. If a driver or a future target flipped it, the rotated present would be upside down. | The convention is stated twice in the codebase (the 2D vertex shader's Y negation and the rotation-0 blit path) and is what a GL framebuffer is; the calibration test checks the four corners through both routes. Still unverified on a device. |
| R11 | When `SurfaceRotation != 0` the picture is turned but the touch mapping is not, so taps are offset. | Documented, not changed: an input transform is a control-semantics change that needs a device. The configuration only arises when Android ignores the landscape lock; the fix belongs there. |
| R12 | Android 12L+ may ignore `android:screenOrientation="landscape"` on a large screen, so a portrait drawable is possible even though the manifest asks for landscape. | The renderer now handles it (RAW 03 §3.1). Do not "fix" it by forcing a rotation when the drawable is landscape. |
| R13 | `displayResolution` multiplies SDL's display bounds by the desktop mode's `pixel_density`. If Android reported bounds already in pixels with a density above 1, Automatic would ask for a back buffer several times the panel and could exhaust the GPU. | The multiplication is the existing desktop rule and is already exercised by `firstRunResolution` and the options menu on Android; the phone log's `primary display bounds: WxH` next to `render size auto, the display's own WxH` shows the factor immediately (RAW-04 §8). No arbitrary clamp is added: a wrong density is a bug to fix, not a size to cut. |
| R14 | Automatic fixes the logical size once, at startup. The EGL drawable can still change afterwards (2390x1077 to 2640x1200 in the capture); the back buffer does not follow it. | Deliberate: the present fits the frame into the drawable (RAW 03) and becomes 1:1 once the drawable reaches the panel. Re-creating the back buffer on every drawable change is the resource churn RAW 01 removed. Unverified on a device. |
| R15 | The Java host test that pins `-xres auto -yres auto` was not run: this environment has no JDK. | The change is four lines and was read back against the test's expectations; CI runs `run_android_storage_tests.sh`. |
| R16 | The frame-target line's field names changed (`default_rgba8`, `default_bits`, plus `rotation_applies`, `target_id`, `depth_renderbuffer`). A log parser that keyed on the old positions would misread the line. | The old positions were wrong anyway (R16's cause), so nothing correct is lost; the new names are distinct, so a name-matching parser fails loudly. No in-repo parser keys on them. |
| R17 | `depth_renderbuffer` reads the registry's storage; a depth attachment made outside `GlesResources` would report `none`. | Every GLES depth attachment goes through `GlesResources`; the borrow path is not taken by any engine call. |
| R18 | The mechanical format audit is a source reading, not a compiler, so a correct-count line with a wrong type would not be caught. | Every conversion in the frame-target and session lines was matched to its argument and type by hand; RAW 06's build with `-Wformat` is the real check. |

---

## 5. Remaining work

1. **RAW 01** — done as far as this environment allows: the per-draw query is gone, the rule is
   host-testable, and the counters exist. Remaining: compile it (RAW 06), and confirm on a device
   that the refresh count falls and a mid-play resize is picked up.
2. **RAW 02** — done as far as this environment allows: the renderbuffer is keyed by
   (surface, lifetime, size, format, stencil) and the dimension refusal is gone. Remaining: build
   it (RAW 06) and confirm on a device that the 10,657 refusals become a handful of depth lines.
3. **RAW 03** — done as far as this environment allows: the rotation has one authority, the
   direct path can no longer bypass it, the presentation UVs are a rotation, and both ends log
   their orientation values. Remaining: compile (RAW 06), and confirm on a device that a landscape
   window reports `rotation_source=drawable_matches_logical` with an upright picture.
4. **RAW 04** — done as far as this environment allows: Automatic is an explicit pair of `auto`
   axes, resolved from the display's own pixels after the command line is parsed, with a manual
   size carried through untouched and no silent 800x600. Remaining: build it (RAW 06) and confirm
   on a device that Automatic reports the panel's size and draws at it (RAW-04 §8).
5. **RAW 05** — done as far as this environment allows: the frame-target line is correct and
   names every space the brief lists, the session summary prints every counter the brief lists with
   the CPU/GPU distinction stated, and each phase carries its eleven-item record. Remaining: build
   it (RAW 06) so the compiler checks the formats, and re-take the capture that the old, wrong
   `present_src`/`present_dst` cannot provide.
6. **RAW 06** — push, run CI, device acceptance. The device run is now also the capture: start with
   `ZH_GLES_PROFILE=1` and `ZH_GLES_DIAGNOSTICS=1`, record the refusal strings with their target
   sizes, the `NativeActivity`/`GlesDevice9` orientation lines and the new
   `depth_renderbuffer`/`present_src`/`present_dst` values, and resolve H1 and H2 (and R11's input
   question if a swapped drawable is seen). Wire `run_gles_surface_cache_test.sh` and
   `run_gles_orientation_test.sh` into `build-android-gles.yml` at the same time.

---

## 6. Verification

- **Verification occurred:** no — not on a device, and not through the application's build.
- **Static review occurred:** yes — all files in §2 were read at HEAD, and every RAW 01–04 hunk was
  re-read after the edit.
- **Build executed:** no. No Gradle, CMake, Ninja, NDK or native application build was run.
- **Tests executed:** one, and only one: `test_resolution_request` — the pure-header resolution rule
  — was compiled on the host with `g++ -std=c++17 -Wall -Wextra` and run: 8 tests, 46 checks, 0
  failed. Everything else was written and desk-checked, never compiled or run:
  `gles_surface_cache_test.cpp`, `run_gles_surface_cache_test.sh`, the new depth cases in
  `gles_validation_test.cpp` and its four source pins, the corrected `gles_surface_test.cpp` UV
  cases, `gles_orientation_test.cpp` and its runner, and the Java storage tests (no JDK here). The
  Python source pins of the runner scripts were executed against HEAD and pass; the C++
  compilation they guard was not run.
- **Emulator or device used:** no.
- **Format audit (RAW 05):** a mechanical check of every `printf`-family call in
  `GeneralsMD/Code/GameEngineDevice` (about 300 calls) was run before and after the fix. Before: one
  mismatch (`Report_Frame_Target`, 47 conversions for 48 arguments). After: none in the GLES
  backend; five macro-concatenated formats elsewhere were read by hand and are correct. This is a
  source reading, not a compilation.
- **Phone verification still required:** yes — for every hypothesis in `RAW-00-BASELINE.md` §8 and
  for every phase above.

---

## 7. Change safety contract (in force until RAW 06)

1. RAW 00 added documentation only. RAW 01 changes the GLES device's surface-dimension *query
   schedule* and its instrumentation. RAW 02 changes the GLES depth-resource identity and its
   diagnostics. RAW 03 changes the orientation decision's single source, the presentation UVs and
   the direct-path guard, and adds logging on both ends. None touches game logic, assets, scripts,
   maps, shaders or game resources; none disables depth testing or removes depth/stencil support;
   none changes UI layout, the camera or the controls.
   RAW 04 changes where the logical resolution comes from (Automatic resolves to the display's own
   pixels after the command line is parsed) and how the launcher spells it; it does not change the
   renderer, the device's size handling, the UI layout, the camera or the controls, and it adds no
   clamp or preset.
   RAW 05 changes log statements and the counter reads behind them, plus one read-only registry
   accessor; no draw, state, target, viewport, depth, present or shader path is touched, and the
   `GLES_DIAGNOSTICS` line's parsed format is left as it is.
2. No directory or file is replaced wholesale from another repository.
3. The four CI workflows listed in `RAW-00-BASELINE.md` §7 are not modified, and their triggers are
   not weakened.
4. Implementation-phase commits stay local. Nothing is pushed before RAW 06.
5. If this workspace cannot preserve unpushed commits between phases, that is reported rather than
   worked around by pushing early.

---

## 8. Source safety audit (RAW 05, over `2fbec13..HEAD`)

Every file the series touched was listed from git and checked against the brief's prohibitions.

| Check | Result |
| --- | --- |
| Original game assets deleted | None. No file under any game data tree is added, deleted or modified. |
| Game data folders replaced | None. |
| Map files or BIG archives modified | None — no `.map`, `.big` or archive path appears in the diff. |
| Original game scripts modified | None. |
| Gameplay systems rewritten | None. `GameEngine` changes are `CommandLine.cpp` (a resolution request) and `Monitors.h` (display lookup); no simulation, AI, weapon, pathfinding or economy file. |
| Camera behaviour altered | None. No camera or view file is in the diff. |
| Game UI layout redesigned | None. `OptionsMenu.cpp` was read, not edited; no WND/ layout file changed. |
| Vulkan renderer files modified | None — no Vulkan path appears in the diff. |
| SDL_GPU code in the GLES path | None. No `Gles*` file includes `SdlGpu*`, `SdlProgramCache`, `SdlResourceMirror` or `SdlGpuFrame`; the backend selects `GlesDevice9` in `Direct3DCreate9` and nothing else. |
| Build configuration broadly replaced | No. `CMakeLists.txt` gained three test targets and nothing else; the workflow files are unchanged (verified: no `.github` path in the diff). |
| Unrelated Java/Kotlin UI changes | None. `NativeActivity.java` gained one log method; `LaunchArguments.java` is the render-size arguments; `StorageTests.java` follows them. No layout, activity or composable was touched. |

Two modified files deserve a note because they sit outside `PosixDevice/Render`:

- `SdlGameEngine.cpp` gained the `SdlSurfaceEvents` counter and four event types in the Android
  watcher (RAW 01). It is platform plumbing, not a renderer, and the Vulkan/SDL_GPU backends never
  read the counter.
- `GlesViewport.h` (RAW 03) holds the rotation arithmetic and the presentation UV table, both
  GLES-only.

---

## 9. Final CI outcome (RAW 06)

Both target-branch workflows were run and are green at `17ff484`:

- **Build Android APK (native GLES)** — run `47002556184`: configure asserts
  `Renderer backend: GLES` and `SDL_GPU=OFF SDL_VULKAN=OFF SDL_OPENGLES=ON`; every GLES host test
  passes; the ELF check reports no `libvulkan.so`, no DXVK/ANGLE, no SDL_GPU entry point; the APK
  packages with `backend=gles` and `commit=17ff484`.
- **Build Android APK** (Vulkan) — run `47002556081`: all steps green, APK packaged and validated.

One failure was found and corrected: the Vulkan workflow's storage host tests (run `46999951148`)
still expected the pre-RAW-04 argument list in two `LaunchArguments` cases; `17ff484` updates the
expectations to the documented contract without weakening them. Detail:
`docs/gles/repair/FINAL-CI-REPORT.md` §7.

Two RAW 01/03 host-test runners are not invoked by the GLES workflow (its script list is fixed);
the headers they cover are compiled by the Android build regardless. See `FINAL-CI-REPORT.md` §8.

The section below is the readiness judgement written before the runs; it is kept for the record.

## 10. Was the project ready for final CI?

Ready to *run* CI, with the caveats below. Not ready to be called verified.

- The tree builds from the last green state plus four local commits; every source change is in
  files the GLES build compiles (`PosixDevice/Render`, `SdlDevice/Common`, `GameEngine/Common`,
  `android/…/java`, the test targets). The Windows-only `displayResolution` was added so the
  shared parser still compiles there.
- The risks that CI itself can expose are: a compile error in a file this environment could not
  compile (R8, R18), the three new CMake test targets, and the Java storage tests (R15). All four
  are exactly what RAW 06's build and test steps exist to catch.
- Nothing was pushed, so no workflow has run; the GLES and Vulkan workflows still trigger on push
  to this branch, which is why every commit is local (R4).
- No phase is `CI_VERIFIED`, none is `DEVICE_VERIFIED`, and the GLES renderer is not device-verified
  by anything in this document.
