# RAW 00 — GLES repair baseline and change-safety contract

Task: **RAW 00 — GLES Repair Baseline, Source Audit and Change-Safety Contract**
Branch: `Kilo/dist-code-link-fix`
Status of this phase: **AUDITED** (documentation and static source reading only)

This phase changes no rendering code. It records what the branch actually is, what the last
device capture actually said, what the code actually does along four independent paths, and
which parts of that are *confirmed by source* versus *hypotheses that still need a device*.

Nothing here is a claim that the renderer is fixed. The only statuses used in this document and
in `REPAIR-STATUS.md` are the ones the task defines: `AUDITED`, `IMPLEMENTED_NOT_TESTED`,
`STATICALLY_REVIEWED`, `CI_VERIFIED`, `DEVICE_VERIFIED`, `BLOCKED`,
`NOT_SUPPORTED_IN_AGENT_ENVIRONMENT`.

---

## 1. Baseline

| Item | Value |
| --- | --- |
| Branch | `Kilo/dist-code-link-fix` |
| HEAD at the start of this phase | `2fbec13f39e77c84c4fb465e4d5f56b89dd18ed1` ("Fix graphics probe JNI bootstrap crash") |
| Previously inspected HEAD named by the task | `2fbec13f39e77c84c4fb465e4d5f56b89dd18ed1` — identical |
| Working tree before this phase | clean (`git status --porcelain` empty) |
| History available locally | one grafted commit (shallow/grafted clone); `git log --all` shows only `2fbec13` |
| Remote | `origin https://github.com/redaf12-Decode/Generals-Reforged-Android.git` |

The branch has **not** advanced beyond the HEAD named in the task, so no newer work was reset or
overwritten. No reset, rebase, checkout, or fetch was performed.

Because the local clone is grafted to a single commit, this phase could not use `git blame` or
history to date any behaviour described below. Every statement about "current behaviour" is read
from the files at HEAD; every statement about "what changed earlier" is a hypothesis and is
labelled as one.

### 1.1 Build and test constraints observed in this phase

Not built, not run: no Gradle, CMake, Ninja, NDK, native compilation, host test binary, emulator,
or device. All evidence below is source text, repository documentation, and public API
documentation for Direct3D 9.

---

## 2. Device capture — recorded observations

These are the values reported by the last uploaded GLES video and its logs. They are recorded
here **as observations**. They are not treated as proof of any root cause.

| Observation | Value |
| --- | --- |
| Logical game back buffer | 800x600 |
| EGL drawable, initially | 2390x1077 |
| EGL drawable, subsequently | 2640x1200 |
| Display rotation | 90° |
| Surface rotation | 0° |
| Draw calls (session total) | 35,340 |
| Presents (session total) | 130 |
| Session duration | ~28.258 s |
| Shader programs built | 27 |
| Shader program refusals | 0 |
| Depth-size mismatch refusals | 76 |
| Render-target refusal category | 10,657 |

### 2.1 What must not be concluded from these numbers

- **130 presents / 28.258 s ≈ 4.6 presents per second is not a gameplay frame rate.** It is the
  count of swaps the session recorded over a window that includes startup, archive mounting,
  map load, and the transition into the first frame. The device's own frame boundary is the swap
  (see §3.1), so a present count is a *session* statistic, not an FPS measurement. No FPS figure
  is claimed in this document.
- The draw count divided by the present count (≈ 272 draws per present) is likewise not a
  per-frame figure for gameplay, because the first frames after load have a different draw mix.
- The two drawable sizes do not prove a rotation bug. Both are landscape, and the second is a
  surface resize; see §5.

### 2.2 Refusal categories in the code

The numbers above map onto exact code, which is why they are useful:

- `Refusals` is `std::map<std::string, unsigned>` in `GlesDevice9`
  (`GlesDevice9.h:184` declares `Refuse`, `GlesDevice9.cpp:1758` implements it).
- At shutdown the device prints every category:
  `GlesDevice9:   refused %u: %s` (`GlesDevice9.cpp:465-467`).
- The string prefix `"the render target: "` is produced by exactly one site — a failed
  `Bind_Target` inside a draw (`GlesDevice9.cpp:1978-1981`). So "render-target refusal category:
  10,657" means **10,657 draws never reached the driver because the render target could not be
  bound**. That is ~30% of the 35,340 requested draws.
- The depth-size mismatch text comes from `GlesResources::Depth_Renderbuffer`
  (`GlesResources.cpp:865-895`, message at `880`):
  `"the depth surface is %ux%u but the color target is %ux%u; GLES cannot attach a depth surface
  of a different size"`. The same message is also recorded by a failed `Clear`
  (`GlesDevice9.cpp:2371-2374`), so the 76 is a count of *refusals*, not necessarily of distinct
  targets.

---

## 3. Audit A — performance and surface dimensions

### 3.1 The frame boundary and what the profiler can separate

`GlesDevice9::Present` is the frame boundary (`GlesDevice9.cpp:2615-2834`):

- `FrameCpuStart` is set by the first `Clear`/`Draw` of the frame
  (`GlesDevice9.cpp:1886-1887`, `2375-2376`).
- `swapStart` is taken immediately before `Gl.Swap()` (`GlesDevice9.cpp:2794`).
- `cpuMilliseconds = swapStart - FrameCpuStart`, and `swapMilliseconds = swapEnd - swapStart`.
- Both are handed to `Profiler.End_Frame(cpuMilliseconds, swap_ms, swapEnd)`
  (`GlesDevice9.cpp:2823`).

**Confirmed:** the profiler can separate CPU frame time from swap time, because the two spans are
measured separately. **Confirmed limitation:** it only does so when `ZH_GLES_PROFILE` is set —
`Profiler.Enabled()` gates the per-draw clocks and the cold-start summary
(`GlesDevice9.cpp:2825-2828`). A capture taken without that variable cannot attribute time to CPU
versus swap, which is why the recorded session cannot answer the performance question on its own.

### 3.2 `Update_Surface_Dimensions()` — call sites

Definition: `GlesDevice9.cpp:266-366`. Callers:

| Caller | Frequency |
| --- | --- |
| `GlesDevice9::Gles_Create_Frame` (`GlesDevice9.cpp:498`) | once per device creation |
| `GlesDevice9::Ensure_Context` (`GlesDevice9.cpp:805`, call at `872`) | when a lost context is re-created |
| `GlesDevice9::Gpu_Draw` (`GlesDevice9.cpp:1864`) | **once per draw call** |
| `GlesDevice9::Present` (`GlesDevice9.cpp:2632`) | once per present |
| `GlesDevice9::Reset` (`GlesDevice9.cpp:2915`) | per reset |

**Confirmed: dimension updates run for every draw call.** With the recorded session that is
35,340 invocations.

What each invocation does (`GlesDevice9.cpp:266-366`):

1. `SDL_GetWindowSize` and `SDL_GetWindowSizeInPixels` (`GlesDevice9.cpp:271-283`).
2. `Gl.Current()` — `SDL_GL_GetCurrentContext` and `SDL_GL_GetCurrentWindow` — then
   `GlesContext::Refresh_Drawable_Size` (`GlesContext.cpp:262-278`), which calls
   `eglGetCurrentDisplay`, `eglGetCurrentSurface(EGL_DRAW)`, and
   `eglQuerySurface(EGL_WIDTH)` + `eglQuerySurface(EGL_HEIGHT)` (two EGL round trips).
3. `SDL_GetDisplayForWindow`, `SDL_GetNaturalDisplayOrientation`,
   `SDL_GetCurrentDisplayOrientation` (`GlesDevice9.cpp:304-309`).
4. `Gles_Surface_Rotation(...)`.
5. **Unconditionally** `snprintf` into a 192-byte buffer and compare the result to
   `ReportedSurfaceTuple`, which is a `std::string` (`GlesDevice9.h:246`,
   `GlesDevice9.cpp:339-344`). On a mismatch the string is reassigned (allocation) and two
   `fprintf` lines are written.

**Confirmed by source:** the EGL dimensions are queried on every draw and every present, and the
per-draw path formats and compares a string even when nothing changed. **Hypothesis (not
measured):** this is measurable CPU cost per draw on a mobile SoC, because EGL surface queries can
synchronise with the compositor. No timing evidence exists in this phase; the fix must be
justified by a `ZH_GLES_PROFILE` capture, not by this reading alone.

### 3.3 `Refresh_Drawable_Size()`

Definition: `GlesContext.cpp:262` (declared `GlesContext.h:73`). Called from
`GlesDevice9::Update_Surface_Dimensions` at `GlesDevice9.cpp:289`, so it inherits the same
per-draw frequency. It re-reads the EGL draw surface only; it does not resize anything.

### 3.4 Existing resize and orientation event handling

`SdlGameEngine.cpp:60-121` installs an SDL event watch. On `SDL_EVENT_WINDOW_RESIZED`,
`SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED`, `SDL_EVENT_WINDOW_DISPLAY_CHANGED`,
`SDL_EVENT_WINDOW_SHOWN/EXPOSED/OCCLUDED/DESTROYED` it only logs
(`STARTUP stage=ANDROID_SURFACE …`). It does not call `sizeWindow()`.

`sizeWindow()` is a deliberate no-op on Android (`SdlGameEngine.cpp:172-178`): the surface belongs
to the activity and is always the panel; SDL has no `SDL_SetWindowSize` on Android.

**Consequence, confirmed by source:** a surface resize does **not** trigger a device `Reset`. The
only reaction is inside `Update_Surface_Dimensions`: when `DrawableWidth/Height` or
`SurfaceRotation` changes it bumps `SurfaceGeneration`, clears `ReportedFrameTarget`, and
invalidates the viewport (`GlesDevice9.cpp:326-334`). `Back_Target` then rebuilds the offscreen
back-buffer FBO on the next bind because `BackTargetGeneration` no longer matches.

That is a coherent design for the observed 2390x1077 → 2640x1200 transition: same orientation,
new surface size, one rebuild, no reset. It is also the mechanism that makes the present path
recompute its letterbox.

### 3.5 Summary for audit A

- Frame boundary = `Present`. CPU time and swap time are separable, but only with
  `ZH_GLES_PROFILE=1`.
- `Update_Surface_Dimensions` (and therefore two `eglQuerySurface` calls, three SDL display
  queries, an `snprintf`, and a `std::string` compare) runs on **every draw** and every present.
- There is no resize-triggered reset; resize is absorbed by generation counters.
- The recorded capture cannot distinguish CPU-bound from swap-bound frames because profiling was
  not enabled. **No performance root cause is claimed in this phase.**

---

## 4. Audit B — depth and framebuffer

### 4.1 The D3D9 semantics that must be reproduced

Direct3D 9's `IDirect3DDevice9::SetRenderTarget` documents three restrictions between the render
target and the depth-stencil surface:

- the multisample type must match;
- the formats must be compatible (`CheckDepthStencilMatch`);
- **the depth-stencil surface must be greater than or equal to the render target in size.**

Source: Microsoft, *IDirect3DDevice9::SetRenderTarget* (d3d9.h) and
*IDirect3DDevice9::SetDepthStencilSurface* (d3d9.h) — "The size of the depth stencil surface must
be greater than or equal to the size of the render target."

So in D3D9 a 512x512 colour target with the 800x600 auto depth surface is **legal**. GL ES is
stricter: an FBO is incomplete unless every attachment has the same dimensions. This is the
central incompatibility for this audit.

### 4.2 What the engine actually asks for

Every render-target switch goes through `DX8Wrapper::_Set_DX8_Render_Target(colour, depth)`
(`dx8wrapper.cpp:202-209`), which is `SetRenderTarget(0, colour)` followed by
`SetDepthStencilSurface(depth)`.

Three engine paths pass a depth surface that is **larger** than the colour target:

1. `DX8Wrapper::Set_Render_Target(surface, use_default_depth_buffer = true)`
   (`dx8wrapper.cpp:4456-4570`). It reads the current depth with
   `GetDepthStencilSurface(&DefaultDepthBuffer)` and binds it to the new colour target. If the
   back buffer is multisampled it substitutes `_Get_Non_MultiSampled_Depth_Buffer()`
   (`dx8wrapper.cpp:4408-4423`), which returns **NULL when not multisampled** — so the plain
   800x600 depth surface is used.
2. `W3DShaderManager::startRenderToTexture` (`W3DShaderManager.cpp:3526-3556`) does the same:
   `depthSurface = _Get_Non_MultiSampled_Depth_Buffer(); if (depthSurface == NULL)
   depthSurface = m_oldDepthSurface;` — the back buffer's depth, i.e. 800x600.
3. `DX8Wrapper::Set_Render_Target_With_Z(texture, NULL)` (`dx8wrapper.cpp:4360-4386`) falls back
   to `Set_Render_Target(d3d_surf, true)` when no Z texture is given.

The colour targets involved are smaller than 800x600:

| Target | Size | Created at |
| --- | --- | --- |
| Water reflection (sea) | 256x256 | `W3DWater.cpp:131`, `2538` |
| Water reflection (map water) | 512x512 | `W3DWater.cpp:132`, `2544`, `1450-1452` |
| Projected shadow | 512x512 | `W3DProjectedShadow.cpp:86-87`, `299-305` |
| Bloom ping-pong | 800/4 x 600/4 = 200x150 | `W3DShaderManager.cpp:676-685` |

Bloom is the exception: it explicitly passes `NULL` depth (`W3DShaderManager.cpp:741`, `772`),
which is legal in both APIs.

`W3DWater::renderMirror` binds the reflection target with `Set_Render_Target_With_Z((TextureClass*)
m_pReflectionTexture)` and **no Z texture** (`W3DWater.cpp:3347`), then restores with
`Set_Render_Target(NULL)` (`W3DWater.cpp:3414`).

### 4.3 What the GLES backend does with that

- `PosixDevice9::SetRenderTarget` / `SetDepthStencilSurface`
  (`PosixDevice9Resources.cpp:399-432`) store the surfaces and apply **no size check** — faithful
  to D3D9.
- `GlesDevice9::Bind_Target` (`GlesDevice9.cpp:1070-1130`) forwards `DepthStencil` to
  `GlesResources::Framebuffer(colour, DepthStencil, width, height, …)`.
- `GlesResources::Framebuffer` (`GlesResources.cpp:1041-1160`) calls
  `Depth_Renderbuffer(depth, width, height, …)`.
- `Depth_Renderbuffer` (`GlesResources.cpp:865-895`) **refuses** any depth surface whose
  dimensions differ from the colour target, and returns an empty framebuffer.

There is no fallback that allocates a private depth renderbuffer at the target's size. The earlier
audit in this repository (`docs/android-port/GLES-FRAMEBUFFER-AUDIT.md`, finding F-8.4-06) records
that such a fallback existed and was to be kept ("keep the existing private-depth fallback"). At
this HEAD it does not exist: the mismatch is a hard refusal. Because the local clone is grafted,
this phase cannot date the change; the discrepancy itself is confirmed by reading the current
function.

### 4.4 Why this produces the observed numbers

1. The water mirror pass or the projected-shadow pass binds a 256x256 or 512x512 colour target with
   the 800x600 depth surface.
2. `Depth_Renderbuffer` refuses: `"the depth surface is 800x600 but the color target is 512x512;
   GLES cannot attach a depth surface of a different size"` → one count in the depth-size mismatch
   category.
3. `Framebuffer` returns 0, `Bind_Target` returns false, `Gpu_Draw` calls
   `Refuse("the render target: " + refusal)` (`GlesDevice9.cpp:1978-1981`) → one count in the
   render-target category, and the draw is skipped.
4. The refusal is **not cached**. Every draw into the same target repeats the whole sequence,
   including a fresh `snprintf` and two `std::string` allocations.

That is a mechanism consistent with 76 creation-time mismatches and 10,657 refused draws (the
mirror/shadow pass renders the visible scene, so each refused pass refuses many draws). **This is
still a hypothesis about the specific capture**: the log excerpt supplied for this phase records
category counts, not the target sizes or the per-target breakdown. What is *confirmed* is that the
code refuses, and that the engine routinely asks for a larger depth than the colour target, which
D3D9 permits.

### 4.5 Back-buffer depth

The back buffer itself is consistent: `Gles_Create_Frame` sets `FrameWidth/Height` from
`Parameters.BackBufferWidth/Height` and the auto depth surface is created at the same size
(`PosixDevice9.cpp:605-620`, `671-672`). When `DepthStencil != DepthSurface` (an engine-supplied
custom depth), `Bind_Target` forces the offscreen back target so the custom depth can be attached
(`GlesDevice9.cpp:1085-1094`). No defect found on that path in this phase.

### 4.6 The decision that RAW 01/02 must make

The repair must choose an explicit policy, and must state which D3D9 rule it is reproducing:

- **Option 1 — emulate D3D9 exactly:** when the requested depth is *larger or equal*, allocate (or
  reuse) a depth renderbuffer at the **colour target's** size and use it for the pass. This is what
  D3D9 effectively did (the depth buffer is clipped to the render target), it makes water and
  shadows draw again, and it matches the earlier audit's stated intent.
- **Option 2 — refuse only what is genuinely unusable:** keep the refusal for a depth surface
  *smaller* than the target (D3D9 would reject that too), and attach a target-sized private depth
  otherwise.

Both are compatible with D3D9; Option 1 is simpler and keeps one code path. Neither may be
implemented before a device capture shows which targets are refused, because a wrong choice can
hide a real depth-format problem behind a size fix.

---

## 5. Audit C — orientation

Complete path:

1. **Manifest** — `android/app/src/main/AndroidManifest.xml` sets
   `android:screenOrientation="landscape"` and `android:resizeableActivity="false"` on the game
   activities (`:182`, `:186`, `:196`, `:200`), with `configChanges` covering orientation and
   screen size so a rotation does not recreate the activity.
2. **SDLActivity** — `setOrientationBis` maps SDL's orientation hints to
   `ActivityInfo.SCREEN_ORIENTATION_*`; with no hint and a non-resizable window it derives the
   request from `w > h` (`SDLActivity.java:1130-1195`).
3. **SDLSurface** — `surfaceChanged` reports the surface size in pixels
   (`SDLActivity.nativeSetScreenResolution(width, height, deviceW, deviceH, density, refresh)`)
   and calls `onNativeResize` (`SDLSurface.java:146-190`).
4. **SDL window** — `SdlGameEngine::sizeWindow` is a no-op on Android, so SDL's window size is
   whatever the activity's surface reports; `SDL_GetWindowSizeInPixels` and the EGL drawable are
   both landscape here.
5. **GlesContext** — `Create` takes the EGL drawable size as authoritative over SDL's cached size
   and cross-checks `GL_VIEWPORT` (`GlesContext.cpp:170-200`).
6. **GlesDevice9** — `Update_Surface_Dimensions` computes
   `displayRotation = Gles_Rotation_From_Orientation_Degrees(natural, current)` and then
   `Gles_Surface_Rotation(backbufferW, backbufferH, drawableW, drawableH, displayRotation)`.
7. **Presentation** — the rotation is applied only when the default framebuffer is the target
   (`SurfaceRotationApplies`, `GlesDevice9.cpp:1094`, `361-363`). An offscreen FBO is logical
   pixels and is never rotated; `Present` blits (or, when rotated, draws a textured triangle)
   into the drawable.

**Conclusion, confirmed by source and by the repository's own host tests:** Android and SDL have
already oriented the SurfaceView. The drawable is 2390x1077 and the logical buffer is 800x600 —
both landscape — so `Gles_Surface_Rotation` returns **0**, and `surface_rotation=0` is **correct**
for this capture. `display_rotation=90` describes the device relative to its natural portrait
panel; it is a tie-breaker for the 90-versus-270 choice, not an instruction to rotate again.

`GeneralsMD/Code/Tests/gles_surface_test.cpp:96-112` pins exactly these numbers, including
`Gles_Surface_Rotation(2640, 1200, 2390, 1077, 270) == 0` and
`Gles_Surface_Rotation(2640, 1200, 2390, 1077, 90) == 0`.

**Remaining uncertainty:** the capture does not include the `window_points=` field of the same
log line, so this phase cannot confirm what SDL reported as the window's point size, nor whether
the 2390x1077 → 2640x1200 change was an inset change, a cutout change, or a display-mode change.
No orientation defect is claimed.

---

## 6. Audit D — resolution

### 6.1 The path, end to end

| Step | Source |
| --- | --- |
| Launcher setting (`auto` or e.g. `1280x720`) | `DisplayResolution.java` (`AUTO = "auto"`, `width()/height()` return 0 for AUTO) |
| Arguments | `LaunchArguments.forEngine` adds `-xres W -yres H` **only** when the mode is not AUTO and the developer's extras do not already contain them (`LaunchArguments.java:66-80`) |
| Engine command line | `parseXRes`/`parseYRes` write `TheWritableGlobalData->m_xResolution/m_yResolution` (`CommandLine.cpp:545-563`, table at `2956-2957`) |
| Engine defaults and Options.ini | `GlobalData` defaults 800x600 (`GlobalData.cpp:681`); `OptionPreferences::getResolution` reads the `Resolution` key and otherwise keeps the current values (`OptionsMenu.cpp:991-1008`); a first run with no `Resolution` key calls `firstRunResolution` (`GlobalData.cpp:1674-1680`) |
| Borderless mode | `applyWindowMode` sets the resolution to the monitor rectangle (`GlobalData.cpp:1710-1722`) |
| Display | `W3DDisplay::init` → `setWidth(TheGlobalData->m_xResolution)` (`W3DDisplay.cpp:1164`) |
| WW3D | `WW3D::Set_Render_Device(…, getWidth(), getHeight(), …)` → `DX8Wrapper::ResolutionWidth/Height` (`dx8wrapper.cpp:1495-1499`) |
| Present parameters | `_PresentParameters.BackBufferWidth/Height = ResolutionWidth/Height` (`dx8wrapper.cpp:1587-1588`) |
| Device | `PosixDevice9::Reset` stores `Parameters`; `GlesDevice9::Gles_Create_Frame` sets `FrameWidth/Height` from them (`GlesDevice9.cpp:495-498`) |
| GLES back buffer | `Back_Target` builds an offscreen FBO of `FrameWidth x FrameHeight` because the drawable differs (`GlesDevice9.cpp:1085-1100`) |
| Present | blit/letterbox from the logical frame into the drawable (`GlesDevice9.cpp:2660-2800`) |

### 6.2 Why AUTO is recorded while the engine uses 800x600

`AUTO` is the launcher's own value. It means "add no `-xres`/`-yres`", nothing more. The
`DisplayResolution` header comment ("'Automatic' asks for no buffer at all — the game draws at the
panel's own resolution") and the `LaunchArguments` comment ("'Automatic' adds nothing, which leaves
the panel's size in place") describe an intent that the engine does not implement on this path:

- With no `-xres`/`-yres`, the engine uses `OptionPreferences::getResolution`. If `Options.ini`
  contains `Resolution = 800 600` — which the in-game Options menu writes as `"%d %d"`
  (`OptionsMenu.cpp:1858-1860`, `MainMenu.cpp:966-969`) — the engine uses **800x600** regardless of
  the panel.
- Only when the `Resolution` key is absent does `firstRunResolution` run, and only then does the
  panel size influence the result (`Monitors.h:317-325`). On Android `SdlPanel_nativePixels`
  returns false (`SdlPanel.cpp:68-71`, non-Apple stub), so `firstRunResolution` falls back to the
  monitor rectangle as enumerated by `sdlListMonitors` (`SdlDisplays.cpp:73-110`), which for SDL on
  Android is the display bounds rather than a guaranteed native panel size.

**Confirmed by source:** the two stores are independent, and a persisted `Resolution = 800 600`
wins over the launcher's AUTO. That is the most likely explanation for the observed pair, and it is
consistent with the 800x600 logical buffer and the 2390x1077 drawable. **Not confirmed:** the
contents of the device's `Options.ini`. That file was not part of the capture supplied to this
phase.

### 6.3 Secondary observation — aspect ratio

The logical frame is 4:3 (1.333) and the drawable is 2390x1077 (2.219). The present path fits the
frame into the drawable preserving aspect, so roughly 40% of the panel is letterbox bars and the
image is upscaled about 3x. This is not a defect in the present code — it is the consequence of a
4:3 back buffer on a 20:9 panel — but it is a quality issue that RAW 03/04 must consider, and it
must not be "fixed" by stretching, which would change the game's coordinate space.

---

## 7. GitHub Actions audit

| Workflow | Triggers | Builds GLES? | Notes |
| --- | --- | --- | --- |
| `.github/workflows/build-android-gles.yml` | `push` to `Kilo/dist-code-link-fix` and `Kilo/Android-Port-Completion`; `pull_request` to `main`; `workflow_dispatch` | yes — `-DANDROID_RENDERER_BACKEND=GLES` | Runs the GLES host tests (`run_gles_*_test.sh`), the ELF check, the APK package, and the identity check `backend=gles`. |
| `.github/workflows/build-android.yml` | `push` to the same two branches; `pull_request` to `main`; `workflow_dispatch` with version/release inputs | no — `-DANDROID_RENDERER_BACKEND=VULKAN` | Also runs a subset of the `run_gles_*` host tests. |
| `.github/workflows/android-ci.yml` | `push` to `main`/`develop` with path filters; `pull_request` to `main`/`develop` with path filters; `workflow_dispatch` | builds the APK on an emulator | Does not trigger on this branch. |
| `.github/workflows/android-test-build.yml` | `workflow_dispatch`, plus `push` to the dedicated throwaway branch `test-build` | no | Launcher-only test APK, `ANDROID_TEST_BUILD=true`. Not triggered by this branch. |

**Confirmed:** both the GLES and the Vulkan build workflows have an automatic `push` trigger on
`Kilo/dist-code-link-fix`. Any commit pushed to this branch during RAW 01–05 would start a
~3-hour GLES build and a Vulkan build, and would produce artifacts that could be mistaken for the
phase's result.

### 7.1 Safety contract for this repair

1. **Every implementation-phase commit stays local until RAW 06.** No `git push`, no PR, no
   `workflow_dispatch` on these workflows before RAW 06 is accepted.
2. These workflows are **not** to be edited to suppress or bypass the builds. The triggers are
   correct; the discipline is on the branch, not on the workflow.
3. If this workspace cannot preserve unpushed commits between phases, that limitation is to be
   reported rather than worked around by pushing early.

### 7.2 A note on the task text

The task states that the GLES and Vulkan workflows "currently have automatic Push triggers on the
target branch". That is true for `build-android-gles.yml` and `build-android.yml`, as recorded
above. `android-ci.yml` does not trigger on this branch (its push/pull_request branches are
`main`/`develop`), and `android-test-build.yml` triggers only on manual dispatch or a push to the
throwaway `test-build` branch. The contract in §7.1 is written for the two workflows that do
trigger, and holds for all four.

---

## 8. Confirmed findings versus hypotheses

### Confirmed by source in this phase

| # | Finding | Evidence |
| --- | --- | --- |
| C1 | `Update_Surface_Dimensions` runs on every draw call, including two `eglQuerySurface` calls, three SDL display queries, an `snprintf` and a `std::string` compare. | `GlesDevice9.cpp:1864`, `266-366` |
| C2 | The frame boundary is `Present`; CPU and swap time are measured separately but only when `ZH_GLES_PROFILE` is set. | `GlesDevice9.cpp:2615-2834` |
| C3 | A surface resize does not reset the device; it bumps `SurfaceGeneration` and rebuilds the back target. | `GlesDevice9.cpp:326-334`, `1085-1100`; `SdlGameEngine.cpp:60-121`, `172-178` |
| C4 | D3D9 permits a depth-stencil surface **larger than or equal to** the render target; GL ES requires equal dimensions. | Microsoft `SetRenderTarget` / `SetDepthStencilSurface` docs; `GlesResources.cpp:865-895` |
| C5 | The engine routinely binds a 256x256 or 512x512 colour target with the 800x600 back-buffer depth surface (water mirror, projected shadow), which D3D9 allows and the GLES backend refuses. | `W3DWater.cpp:131-132`, `3347`, `3414`; `W3DProjectedShadow.cpp:86-87`, `299-305`; `dx8wrapper.cpp:4360-4386`, `4456-4570`, `4408-4423` |
| C6 | A refused target is not cached: each draw re-runs the failure path, and each refusal allocates strings and updates a `std::map`. | `GlesDevice9.cpp:1978-1981`; `GlesResources.cpp:865-895` |
| C7 | `surface_rotation=0` is correct for a landscape drawable with a landscape logical buffer; the display rotation is a tie-breaker only. | `GlesDevice9.cpp:302-361`; `gles_surface_test.cpp:96-112` |
| C8 | The launcher's AUTO and the engine's resolution are independent; a persisted `Options.ini` `Resolution` value wins over AUTO. | `LaunchArguments.java:66-80`; `OptionsMenu.cpp:991-1008`, `1858-1860`; `GlobalData.cpp:1669-1680` |
| C9 | The GLES and Vulkan build workflows auto-run on push to the target branch. | `.github/workflows/build-android-gles.yml:9-14`; `.github/workflows/build-android.yml:4-10` |

### Hypotheses — not confirmed by this phase

| # | Hypothesis | Why it is not confirmed | How to confirm |
| --- | --- | --- | --- |
| H1 | The 76 depth-size mismatches are the water mirror and/or projected-shadow targets refusing because the 800x600 depth is attached to a 256x256/512x512 colour target. | The capture records category counts, not the target sizes or the call sites. | `ZH_GLES_DIAGNOSTICS=1` with the per-target `GLES_DIAGNOSTICS` line, plus a log of the refusal text. |
| H2 | The 10,657 render-target refusals are the per-draw consequence of H1. | Same; the refusal text is not in the supplied excerpt. | As H1; the refusal strings are printed at shutdown. |
| H3 | The per-draw `Update_Surface_Dimensions` is a significant part of frame time. | No profiling capture exists. | `ZH_GLES_PROFILE=1` and compare CPU vs swap time; then measure with the call moved to the frame boundary. |
| H4 | 800x600 came from a persisted `Options.ini` `Resolution` key. | The device's `Options.ini` was not supplied. | Read `Options.ini` from the device's game data directory. |
| H5 | The present-time letterbox is the only reason the 4:3 frame does not fill the panel. | Not exercised on a device in this phase. | Compare a capture at a 16:9 launcher mode with AUTO. |

---

## 9. Recommended implementation order for RAW 01–05

The order is chosen so that each phase can be judged on its own evidence, and so that no phase
depends on an unproven one.

1. **RAW 01 — measurement first.** Make the existing diagnostics sufficient: one capture with
   `ZH_GLES_PROFILE=1` and `ZH_GLES_DIAGNOSTICS=1`, and record the refusal strings with their
   target sizes. No rendering change. Exit criterion: H1 and H2 are either confirmed or refuted.
2. **RAW 02 — depth policy.** Implement the D3D9 rule (depth ≥ target, attach at the target's
   size; refuse only a smaller depth), replacing the hard refusal in
   `GlesResources::Depth_Renderbuffer`. This is the highest-value change because it restores ~30%
   of the draws. Add host tests for the size matrix (equal, larger, smaller) in
   `gles_resource_lifetime_test.cpp` or a new `gles_depth_policy_test.cpp`.
3. **RAW 03 — resolution.** Make the launcher's AUTO mean what its documentation says: either pass
   the panel's size explicitly, or have the engine fall back to the drawable size when no
   resolution is named. Do not change the engine's 4:3 coordinate space; change only where the
   back-buffer size comes from. Add host tests for the argument builder and for the fallback rule.
4. **RAW 04 — per-draw surface queries.** Move `Update_Surface_Dimensions` off the draw path
   (frame boundary + surface events only) and cache the tuple instead of formatting a string per
   draw. Must be justified by the RAW 01 profile, and must keep the resize-without-reset behaviour
   of C3.
5. **RAW 05 — orientation and present hardening.** Only after the above: re-verify the rotation
   path against a device capture (including a forced portrait drawable), and decide whether the
   present letterbox needs an aspect policy. This is last because C7 shows the current behaviour is
   correct for the observed capture, so any change here is risk without evidence.

RAW 06 is the point at which the branch may be pushed and CI may be run.

**Note added in RAW 05 (the order actually executed).** The phases were issued with different
numbers than this plan: orientation became RAW 03, resolution RAW 04, and diagnostics/documentation
RAW 05, while the device capture this section calls "RAW 01" moved into RAW 06. The engineering
order this section argues for was kept — measurement and the cheap structural fixes first, the
riskier orientation work once the depth and resolution behaviour was understood — and the mapping
is recorded in `REPAIR-STATUS.md` §1 so the two numbering schemes cannot be confused.

---

## 10. Verification statement

- **Verification occurred:** no. Nothing was built, run, or installed in this phase.
- **Static review occurred:** yes, against the files listed in §11.
- **Phone verification still required:** yes, for every hypothesis in §8 and for every phase in
  §9.
- **Rendering source changed:** no. This phase adds two documentation files only.

---

## 11. Files inspected

Rendering (read, not modified):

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
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesProfiler.h`

Platform and engine:

- `GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlGameEngine.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlDisplays.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/SdlDevice/Common/SdlPanel.cpp`
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/dx8wrapper.cpp`
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/dx8wrapper.h`
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DShaderManager.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DDisplay.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/Water/W3DWater.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/Shadow/W3DProjectedShadow.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/CommandLine.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/GlobalData.cpp`
- `GeneralsMD/Code/GameEngine/Include/Common/Monitors.h`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/OptionsMenu.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/MainMenu.cpp`
- `GeneralsMD/Code/Libraries/Include/Platform/RenderTypes.h` (searched; no display-size contract found
  that changes the above)

Android:

- `android/app/src/main/AndroidManifest.xml`
- `android/app/src/main/java/com/ports/zerohourreforged/NativeActivity.java`
- `android/app/src/main/java/com/ports/zerohourreforged/LaunchArguments.java`
- `android/app/src/main/java/com/ports/zerohourreforged/DisplayResolution.java`
- `android/app/src/main/java/com/ports/zerohourreforged/GraphicsSettings.java`
- `android/app/src/main/java/org/libsdl/app/SDLActivity.java`
- `android/app/src/main/java/org/libsdl/app/SDLSurface.java`

Build, tests and CI (read only):

- `GeneralsMD/Code/CMakeLists.txt` (GLES host-test registration, `ZH_POSIX_RENDER_DIR`,
  `POSIXDEVICE_SOURCES`, backend selection)
- `GeneralsMD/Code/Tests/gles_surface_test.cpp`
- `GeneralsMD/Code/Tests/gles_resource_lifetime_test.cpp` and `run_gles_resource_lifetime_test.sh`
- `GeneralsMD/Code/Tests/gles_validation_test.cpp`
- `.github/workflows/build-android-gles.yml`
- `.github/workflows/build-android.yml`
- `.github/workflows/android-ci.yml`
- `.github/workflows/android-test-build.yml`

Repository documentation cross-checked:

- `docs/android-port/GLES-FRAMEBUFFER-AUDIT.md` (F-8.4-06, F-8.4-09)
- `docs/android-port/ANDROID-DISPLAY-GEOMETRY-AUDIT.md`
- `docs/gles/GLES-RAW02-RENDER-COMPATIBILITY.md` … `GLES-RAW06-RESOURCE-LIFETIME.md`

---

## 12. Phase record

The eleven items this series requires of every phase, answered for RAW 00 and pointing at the
sections above rather than repeating them.

1. **Original problem.** The branch had a GLES backend that drew at the wrong size, refused
   render targets thousands of times and had an orientation question, but no reliable statement of
   what the code actually did. Nothing could be changed safely without that.
2. **Root cause confirmed from source.** None was claimed. What the phase did confirm: the surface
   query ran once per draw (`§3.2`), D3D9 allows a depth surface at least as large as the render
   target while GL ES requires equality (`§4.1`), the launcher's Automatic delivered no
   `-xres`/`-yres` so `Options.ini` decided the size (`§6.2`), and `surface_rotation=0` was correct
   for the captured geometry, not a missing turn (`§5`).
3. **Changes made.** Documentation only. No source file was modified.
4. **Files modified.** `docs/gles/repair/RAW-00-BASELINE.md`, `docs/gles/repair/REPAIR-STATUS.md`.
5. **Files deliberately left unchanged.** Every rendering, engine, platform and build file; the
   four CI workflows were read and left untouched (`§7`).
6. **Static verification performed.** A read-only audit of the files in `§11`, with a line
   reference for every claim; hypotheses were kept apart from confirmed findings (`§8`).
7. **Tests added but not executed.** None.
8. **Device-only verification required.** Every hypothesis in `§8` — H1 and H2 above all, which
   need `ZH_GLES_PROFILE=1` and `ZH_GLES_DIAGNOSTICS=1` on the device.
9. **Items that could not be completed.** No root cause could be dated or bisected: the clone is
   grafted to one commit (R6). No capture was taken (no device, no build allowed).
10. **Known regressions or remaining risks.** R5 (older audits describe behaviour that no longer
    exists) and R6 (no history). The phase itself introduced no risk: it changed no code.
11. **Commit SHA.** `71dc535` — `docs(gles): establish repair baseline and safety contract`.

Status: **AUDITED**.
