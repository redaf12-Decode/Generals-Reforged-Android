# GLES repair — status

Task identifier: **RAW 00 — GLES Repair Baseline, Source Audit and Change-Safety Contract**
Branch: `Kilo/dist-code-link-fix`
Baseline HEAD: `2fbec13f39e77c84c4fb465e4d5f56b89dd18ed1`
Companion document: `docs/gles/repair/RAW-00-BASELINE.md`

Status vocabulary (only these are used): `AUDITED`, `IMPLEMENTED_NOT_TESTED`,
`STATICALLY_REVIEWED`, `CI_VERIFIED`, `DEVICE_VERIFIED`, `BLOCKED`,
`NOT_SUPPORTED_IN_AGENT_ENVIRONMENT`.

`FIXED` and `VERIFIED` are never used without evidence.

---

## 1. Current status

| Phase | Scope | Status | Verification |
| --- | --- | --- | --- |
| RAW 00 | Baseline, source audit, safety contract | **AUDITED** | Static reading only. Not built, not run. |
| RAW 01 | Instrumented device capture (profile + diagnostics) | **BLOCKED** | Needs a device run. Not possible in this environment. |
| RAW 02 | Depth/render-target policy | Not started | — |
| RAW 03 | Resolution selection (AUTO) | Not started | — |
| RAW 04 | Per-draw surface dimension queries | Not started | — |
| RAW 05 | Orientation/present hardening | Not started | — |
| RAW 06 | Push, CI, device acceptance | Not started | — |

### 1.1 Per-problem status

| Problem area | Status | Basis |
| --- | --- | --- |
| A. Performance | **AUDITED** | Call sites and per-call work confirmed in source; no timing evidence. |
| B. Depth and framebuffer | **AUDITED** | Refusal mechanism and D3D9 rule confirmed; which targets hit it is a hypothesis. |
| C. Orientation | **AUDITED** | `surface_rotation=0` confirmed correct for the captured geometry. |
| D. Resolution | **AUDITED** | AUTO-versus-Options.ini independence confirmed; the device's `Options.ini` was not supplied. |

No area is `DEVICE_VERIFIED`. No area is `CI_VERIFIED` for this phase, because nothing was pushed
and no workflow was run.

---

## 2. Source files involved

### Rendering (audited, unmodified)

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.h`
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
- `GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp`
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

### Added by this phase

- `docs/gles/repair/RAW-00-BASELINE.md`
- `docs/gles/repair/REPAIR-STATUS.md`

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
- The depth-size text is produced only by `GlesResources::Depth_Renderbuffer` —
  `GlesResources.cpp:865-895`.
- `Update_Surface_Dimensions` is called from `Gpu_Draw` (`GlesDevice9.cpp:1864`), `Present`
  (`GlesDevice9.cpp:2632`), `Gles_Create_Frame` (`GlesDevice9.cpp:498`), `Ensure_Context`
  (`GlesDevice9.cpp:872`) and `Reset` (`GlesDevice9.cpp:2915`).
- CPU time and swap time are measured separately at `GlesDevice9.cpp:2823`, but only when
  `ZH_GLES_PROFILE` is set.
- The engine binds a 256x256/512x512 colour target with the 800x600 depth surface via
  `Set_Render_Target(surface, true)` — `dx8wrapper.cpp:4556-4558`, `W3DWater.cpp:3347`,
  `W3DProjectedShadow.cpp:299-305`.
- D3D9 requires the depth surface to be **greater than or equal to** the render target (Microsoft
  `IDirect3DDevice9::SetRenderTarget` docs); GL ES requires equal dimensions.
- `surface_rotation=0` is pinned by host tests using the same numbers —
  `GeneralsMD/Code/Tests/gles_surface_test.cpp:96-112`.
- AUTO adds no `-xres`/`-yres` (`LaunchArguments.java:66-80`); `Options.ini`'s `Resolution` wins
  (`OptionsMenu.cpp:991-1008`).

### 3.3 Documentation evidence

- `docs/android-port/GLES-FRAMEBUFFER-AUDIT.md` F-8.4-06 records that a private target-sized depth
  fallback was to be kept. At this HEAD `Depth_Renderbuffer` refuses instead. The discrepancy is
  confirmed; its date cannot be established because the clone is grafted.

---

## 4. Known risks

| # | Risk | Mitigation |
| --- | --- | --- |
| R1 | Attaching a target-sized private depth where D3D9 used the larger shared depth changes depth-buffer contents for water/shadows, and could change what those passes draw. | Implement as one phase (RAW 02) with host tests for equal/larger/smaller depth; compare a device capture before and after. |
| R2 | A per-draw `Update_Surface_Dimensions` change (RAW 04) could miss a resize that arrives without an SDL event, leaving the frame at the old surface size. | Keep the generation-counter rebuild; only move the *query*, never remove it; verify with a resize during play. |
| R3 | Changing where the resolution comes from (RAW 03) could alter the engine's coordinate space and break UI layout or the minimap. | Only change the source of the back-buffer size, not `Render2DClass`'s coordinate range; add host tests. |
| R4 | Any push to `Kilo/dist-code-link-fix` starts a ~3-hour GLES build and a Vulkan build. | Keep all RAW 01–05 commits local; no push and no `workflow_dispatch` before RAW 06. |
| R5 | The repository's earlier audits describe behaviour that no longer exists (the private-depth fallback), so quoting them as current would be wrong. | Cite them only as history; every current claim in RAW-00-BASELINE is read from HEAD. |
| R6 | The local clone is grafted to one commit, so no root cause can be dated or bisected here. | Record the limitation; do not push to work around it. |
| R7 | The 10,657 and 76 counts come from a capture that did not include the refusal strings or target sizes. | Treat the mapping to water/shadow as hypothesis H1/H2 until RAW 01 produces a capture with them. |

---

## 5. Remaining work

1. **RAW 01** — capture with `ZH_GLES_PROFILE=1` and `ZH_GLES_DIAGNOSTICS=1`; record the refusal
   strings with target sizes. Resolve H1 and H2. Status today: `BLOCKED` (needs a device).
2. **RAW 02** — implement the D3D9 depth rule in `GlesResources::Depth_Renderbuffer`; add host
   tests for the equal/larger/smaller matrix.
3. **RAW 03** — make AUTO mean the panel size, or document and enforce the Options.ini precedence.
4. **RAW 04** — move `Update_Surface_Dimensions` off the draw path, justified by the RAW 01 profile.
5. **RAW 05** — re-verify orientation and present geometry on a device, including a forced portrait
   drawable.
6. **RAW 06** — push, run CI, device acceptance.

---

## 6. Verification

- **Verification occurred:** no.
- **Static review occurred:** yes — all files in §2 were read at HEAD.
- **Build executed:** no.
- **Tests executed:** no.
- **Emulator or device used:** no.
- **Phone verification still required:** yes — for every hypothesis in `RAW-00-BASELINE.md` §8 and
  for every phase above.

---

## 7. Change safety contract (in force until RAW 06)

1. No rendering, game-logic, asset, script, map, shader or resource change in RAW 00. This phase
   adds documentation only.
2. No directory or file is replaced wholesale from another repository.
3. The four CI workflows listed in `RAW-00-BASELINE.md` §7 are not modified, and their triggers are
   not weakened.
4. Implementation-phase commits stay local. Nothing is pushed before RAW 06.
5. If this workspace cannot preserve unpushed commits between phases, that is reported rather than
   worked around by pushing early.
