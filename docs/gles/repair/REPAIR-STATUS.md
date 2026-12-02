# GLES repair — status

Task identifier: **RAW 02 — GLES Depth Attachment and Framebuffer Compatibility Repair**
Series start: RAW 00 — GLES Repair Baseline, Source Audit and Change-Safety Contract
Branch: `Kilo/dist-code-link-fix`
Baseline HEAD for RAW 00: `2fbec13f39e77c84c4fb465e4d5f56b89dd18ed1`
Commits: `71dc535` (RAW 00), `f4d0b44` (RAW 01), RAW 02 (this phase)
Companion documents: `docs/gles/repair/RAW-00-BASELINE.md`,
`docs/gles/repair/RAW-01-PERFORMANCE.md`, `docs/gles/repair/RAW-02-FRAMEBUFFER.md`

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
| RAW 03 | Resolution selection (AUTO vs `-xres`/`-yres`) | Not started | — |
| RAW 04 | Orientation/present hardening | Not started | — |
| RAW 05 | Device capture and refusal-string evidence | **BLOCKED** | Needs a device run. Not possible in this environment. |
| RAW 06 | Push, CI, device acceptance | Not started | — |

The phase numbering follows the repair brief. The earlier RAW 00 document used a different
numbering (its "RAW 01" was the device capture); the rows above are authoritative.

### 1.1 Per-problem status

| Problem area | Status | Basis |
| --- | --- | --- |
| A. Performance | **STATICALLY_REVIEWED** | Per-draw query removed and replaced by a cached frame-boundary read; no timing evidence yet. |
| B. Depth and framebuffer | **STATICALLY_REVIEWED** | The `>=` D3D9 rule and the two callers (water, projected shadow) are confirmed from source; the renderbuffer is now keyed by target size. Device result unproven. |
| C. Orientation | **AUDITED** | `surface_rotation=0` confirmed correct for the captured geometry. |
| D. Resolution | **AUDITED** | AUTO-versus-Options.ini independence confirmed; the device's `Options.ini` was not supplied. |

No area is `DEVICE_VERIFIED`. No area is `CI_VERIFIED` for this phase, because nothing was pushed
and no workflow was run.

---

## 2. Source files involved

### Rendering (modified by RAW 01 and RAW 02)

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.cpp` (RAW 02)
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.h` (RAW 02)
- `GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp`
- `GeneralsMD/Code/CMakeLists.txt` (one host-test target)

### Rendering (audited, unmodified)

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesViewport.h`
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
- `GeneralsMD/Code/GameEngine/Source/Common/CommandLine.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/GlobalData.cpp`
- `GeneralsMD/Code/GameEngine/Include/Common/Monitors.h`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/OptionsMenu.cpp`
- `GeneralsMD/Code/Libraries/Include/Platform/RenderTypes.h`

### Android (audited, unmodified)

- `android/app/src/main/AndroidManifest.xml`
- `android/app/src/main/java/com/ports/zerohourreforged/NativeActivity.java`
- `android/app/src/main/java/com/ports/zerohourreforged/LaunchArguments.java`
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
- AUTO adds no `-xres`/`-yres` (`LaunchArguments.java:66-80`); `Options.ini`'s `Resolution` wins
  (`OptionsMenu.cpp:991-1008`).

### 3.3 Documentation evidence

- `docs/android-port/GLES-FRAMEBUFFER-AUDIT.md` F-8.4-06 records that a private target-sized depth
  fallback was to be kept. Before RAW 02 `Depth_Renderbuffer` refused instead; RAW 02 restores the
  documented behaviour (a private renderbuffer at the target size, keyed by that size). The date of
  the divergence cannot be established because the clone is grafted.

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

---

## 5. Remaining work

1. **RAW 01** — done as far as this environment allows: the per-draw query is gone, the rule is
   host-testable, and the counters exist. Remaining: compile it (RAW 06), and confirm on a device
   that the refresh count falls and a mid-play resize is picked up.
2. **RAW 02** — done as far as this environment allows: the renderbuffer is keyed by
   (surface, lifetime, size, format, stencil) and the dimension refusal is gone. Remaining: build
   it (RAW 06) and confirm on a device that the 10,657 refusals become a handful of depth lines.
3. **RAW 03** — make AUTO mean the panel size, or document and enforce the `Options.ini`
   precedence.
4. **RAW 04** — re-verify orientation and present geometry on a device, including a forced portrait
   drawable.
5. **RAW 05** — device capture with `ZH_GLES_PROFILE=1` and `ZH_GLES_DIAGNOSTICS=1`; record the
   refusal strings with target sizes. Resolve H1 and H2. Status: `BLOCKED` (needs a device).
6. **RAW 06** — push, run CI, device acceptance; wire
   `run_gles_surface_cache_test.sh` into `build-android-gles.yml` at the same time.

---

## 6. Verification

- **Verification occurred:** no.
- **Static review occurred:** yes — all files in §2 were read at HEAD, and every RAW 01 hunk was
  re-read after the edit.
- **Build executed:** no.
- **Tests executed:** no. `gles_surface_cache_test.cpp`, `run_gles_surface_cache_test.sh`, the new
  depth cases in `gles_validation_test.cpp` and its four source pins were written and desk-checked,
  never compiled or run.
- **Emulator or device used:** no.
- **Phone verification still required:** yes — for every hypothesis in `RAW-00-BASELINE.md` §8 and
  for every phase above.

---

## 7. Change safety contract (in force until RAW 06)

1. RAW 00 added documentation only. RAW 01 changes the GLES device's surface-dimension *query
   schedule* and its instrumentation. RAW 02 changes the GLES depth-resource identity and its
   diagnostics. Neither touches game logic, assets, scripts, maps, shaders or game resources, and
   neither disables depth testing or removes depth/stencil support.
2. No directory or file is replaced wholesale from another repository.
3. The four CI workflows listed in `RAW-00-BASELINE.md` §7 are not modified, and their triggers are
   not weakened.
4. Implementation-phase commits stay local. Nothing is pushed before RAW 06.
5. If this workspace cannot preserve unpushed commits between phases, that is reported rather than
   worked around by pushing early.
