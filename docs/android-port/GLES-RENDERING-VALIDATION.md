# GLES3 rendering validation and regression (RAW 5)

Status: implementation complete; host validation and the Android ARM64 build are green; the Adreno
810 device run is the remaining gate. This document records what is automated, what is still
device-only, and why a green CI run is not the same thing as a correct frame.

Branch: `Kilo/dist-code-link-fix`
Host date: 2026-12-01
Renderer: `GlesDevice9` (D3D9 API -> GLES 3.x), SDL3 Android window

## 1. What this phase changed

RAW 5 does not change rendering decisions. It adds observability and reproducible checks around the
decisions already repaired in RAW 2, RAW 3 and RAW 4.

Changed:

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDiagnostics.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDiagnostics.cpp`
  - Opt-in diagnostic line, enabled by `ZH_GLES_DIAGNOSTICS`, interval from
    `ZH_GLES_DIAGNOSTICS_FRAMES`.
- `GlesDevice9.h` / `GlesDevice9.cpp`
  - `Report_Diagnostics()` snapshots counters already kept by `GlesMilestones`, `GlesState`,
    `GlesShaders`, `GlesResources` and `GlesDevice9`.
  - Emits at the first present, every configured interval, and at shutdown. It issues no GL query and
    no per-draw work.
- `GlesResources.h` / `GlesResources.cpp`
  - `Texture_Upload_Failures()`, `Framebuffer_Checks()`, `Framebuffer_Failures()` counters. They only
    increment where the existing refusal already happens.
- `GlesState.h`
  - Read-only viewport/scissor getters for the diagnostic line.
- `GlesProbe2D.cpp`
  - Three device probe cases: main menu panel, options menu controls, command bar and build icons.
- `android/app/src/main/java/com/ports/zerohourreforged/NativeActivity.java`
  - `--ez gles_diagnostics true` and `--ei gles_diagnostics_frames N` launch extras set the native
    environment before `SDL_main`; otherwise the variables are unset.
- `GeneralsMD/Code/Tests/gles_validation_test.cpp`
- `GeneralsMD/Code/Tests/run_gles_validation_test.sh`
- `.github/workflows/build-android.yml` (one new host-test step)

No shader text, state translation, texture upload path, target path or present path was altered.

## 2. The claim this validation can and cannot make

Automated host checks prove:

- Every named 2D scene has a deterministic composition and its sample points hold.
- The fixed-function GLSL generators produce text for the scene shapes used by the twelve scenes, and
  `glslangValidator` accepts that text as GLSL ES 3.10 when the CI image provides it.
- Texture uploads either produce a GL name or are refused and counted; a failed upload is not silently
  sampled as unit 0.
- A framebuffer that is not complete is refused and counted; a complete one is returned, and a changed
  depth attachment makes a different target.
- The state cache reaches the driver on a changed viewport, suppresses an unchanged scissor, and is
  usable after `Reset()`.
- A texture is re-uploaded after `Release_All()`.
- The diagnostic formatter's fields are stable and the device integrates it at present and shutdown.

They do not prove:

- That an Adreno 810 driver accepts the same GL calls.
- That a frame is visually correct, or that a black screen is gone.
- That `RGB565` window pixels and an `RGBA8888` engine surface are presented with the intended colour
  values; that is a device observation.
- That menu text has the right glyphs, model skinning is correct, water is transparent, shadows line up,
  or particles composite correctly. Those need a captured frame from the device.

The original rule stands: a successful initialisation or a successful first draw is not a fix.

## 3. Test inventory

Host run:

```bash
bash GeneralsMD/Code/Tests/run_gles_validation_test.sh
```

Local result (2026-12-01, no `glslangValidator` installed):

```text
OK 187 checks passed across 12 GLES validation scenes
SKIP glslangValidator is not installed: the generated scene GLSL was not compiled
OK diagnostic integration points are present
```

CI result (run 46598794763, commit 4b34889, `Build Android APK` -> `arm64-v8a`):

```text
OK 187 checks passed across 12 GLES validation scenes
OK 24 scene programs compiled as GLSL ES 3.10
OK diagnostic integration points are present
```

The same run completed the native `arm64-v8a` library build, Gradle unit tests, `assembleDebug`, the
APK/ABI/manifest validation and the artifact upload. The final summary still says "Physical-device
testing is still required"; that remains true.

The complete GLES host suite also runs, including the shader front-end in
`run_gles_texcoord_test.sh` and the new validation suite:

```bash
for test in GeneralsMD/Code/Tests/run_gles_*.sh; do bash "$test" || exit 2; done
```

`run_gles_validation_test.sh` compiles the shipping sources rather than copies of them:

- `GlesProgramText.cpp` (fixed-function GLSL for the vertex and pixel halves)
- `GlesState.cpp` (the state cache)
- `GlesResources.cpp`, `GlesTexture.cpp`, `PosixResources9.cpp`, `PosixImage.cpp`,
  `PosixPixelCodec.cpp` (texture upload, target and readback mirror)
- `GlesProbe2D.cpp` (device probe plan, also exercised by `GraphicsProbe.cpp`)
- `GlesMilestones.cpp` and `GlesDiagnostics.cpp`

## 4. Twelve-scene matrix

Each row names the automated check and what still needs a device. "Host" means the test in
`gles_validation_test.cpp`; "device probe" means `GraphicsProbe.cpp` draws the `Probe2D` cases and
reads the target back on the phone.

| # | Scene | Automated evidence | Device-only evidence still required |
|---|-------|--------------------|-------------------------------------|
| 1 | Startup and first frame | `Test_Startup_And_Lifecycle`: request, submit, present and swap counters; `GlesMilestones::Outcome`; `GLES_DIAGNOSTICS` line shape | `adb logcat` shows `GLES_CONTEXT_READY`, `FIRST_DRAW_REQUEST`, `FIRST_DRAW_SUBMITTED`, `FIRST_PRESENT` for one session; first frame is not black |
| 2 | Main menu | Probe case `main menu panel`; software reference samples title bar, button, desktop; `Test_Main_Menu` | Menu opens; title, buttons and background are visible; screenshot is not black/corrupt |
| 3 | Options menus | Probe case `options menu controls`; reference samples slider fill, slider empty part and checked box; `Test_Options_Menu` | Options page opens; every control is readable and interactive |
| 4 | Text rendering | `GlesProbe2D` case `text`; `Test_Text` samples a glyph stroke and its transparent space; the generated pixel programs compile when glslang is present | Menu text, tooltips and in-game text are legible and not white boxes |
| 5 | Command bar and build icons | Probe case `command bar and build icons`; reference samples both icon colours and the bar; `Test_Command_Bar` | Command bar appears; build icons are in the right slots; icons are not stretched or swapped |
| 6 | Unit models and terrain | `Test_Scene_Programs` generates a lit, two-stage, fogged vertex/pixel program for unit/terrain and checks a second coordinate is named | Load a skirmish; units, terrain, fog and lighting render; no missing triangles |
| 7 | Water and transparency | `Test_Scene_Programs` generates the two-stage water shape; `Test_Resources_And_Targets` checks upload/readback; `gles_texture_test` covers alpha formats | Water is translucent, shore blending is correct, no opaque black water, no unit disappearing behind water |
| 8 | Shadows | `Test_Render_Target_Transitions` creates colour+depth targets, switches depth and refuses an incomplete target; `GlesResources` depth/stencil tracking from RAW 4 | Shadows appear under units/buildings, line up with the sun, do not cover the HUD |
| 9 | Particles and explosions | `Test_Scene_Programs` generates the two-stage particle shape; alpha blend state is exercised by `gles_state_test` | Explosions, smoke and fire composite; no black squares or opaque smoke |
| 10 | Render-target transitions | `Test_Render_Target_Transitions`: complete/incomplete targets, depth switch, re-creation, `Collect_Dead`; `Test_Resources_And_Targets`: readback path | Entering/leaving the shadow and water passes does not leave the scene stretched or black; no `FBO` refusal in the diagnostic line |
| 11 | Screen resize and orientation | `Test_Resize_And_Scissor`: landscape/portrait viewport changes reach the driver, an unchanged scissor is suppressed, `2640x1200` logical viewport is recorded | Rotate device, enter split-screen, change display size; HUD, menus and `glScissor` remain aligned; no one-frame black flash |
| 12 | Background and resume lifecycle | `Test_Background_Resume`: `GlesState::Reset()` plus `GlesResources::Release_All()` then a texture re-upload; lifecycle milestones | Home then resume, lock/unlock, GPU context loss; engine reaches `MAIN_LOOP` again and the first frame after resume is not black |

`Test_Scene_Programs` also asserts:

- exactly twelve unique scene ids;
- every scene generates both halves without a refusal;
- both halves have non-empty text;
- the pixel half has a fragment output;
- a two-stage scene names its second coordinate.

When `gles_validation_test` is given an output directory it writes `scene00.vert`/`.frag` through
`scene11.vert`/`.frag`. The runner sends all 24 through `glslangValidator -S vert|frag` when the tool is
installed; CI installs `glslang-tools` (`.github/workflows/build-android.yml`, "Run the GLES
texture-coordinate host tests" and the new validation step).

## 5. Offscreen reference images and their limits

`Make_Menu_Reference()`, `Make_Options_Reference()`, `Make_Text_Reference()` and
`Make_Command_Bar_Reference()` paint a 64x64 `0xAARRGGBB` picture with the same primitive shapes the GUI
uses: filled rectangles, a texture-backed glyph sheet (`Probe2D_Texture_Colour(2, ...)`) and the image
texture (`Probe2D_Texture_Colour(1, ...)`). `Check_Picture()` then reuses `Probe2D_Verify()` to check
named pixels.

This is a **composition regression test**, not a GPU rendering test. It catches a changed menu palette,
a moved button, a lost glyph mark or an icon quad that reads the wrong part of the image; it cannot
catch a driver that ignores a blend mode. The same `Probe2D` plan is drawn on the device through
`GraphicsProbe.cpp`, which is where the GL behaviour is actually tested.

The device probe cases added in this phase are:

- `main menu panel`: panel, title bar and one button.
- `options menu controls`: panel, slider track, slider fill and checked box.
- `command bar and build icons`: command bar plus two textured icon quads.

The device probe reads the target back and runs `Probe2D_Verify`; a failed sample is a device-visible
failure, not a host-only failure.

## 6. Diagnostic mode

Default: off. A normal session pays one `getenv` at device construction and nothing else.

Enable on a device build:

```bash
adb shell am start -n com.ports.zerohourreforged/.NativeActivity \
  --ez gles_diagnostics true \
  --ei gles_diagnostics_frames 30
```

`--ei gles_diagnostics_frames 1` records every frame after the first; `30` records frames 1, 30, 60, ...
A missing or non-positive value falls back to 60. `NativeActivity.applyNativeStorageEnvironment()`
sets both variables before `SDL_main`; it unsets them when the extra is absent.

Capture:

```bash
adb logcat -c
adb shell am start -n com.ports.zerohourreforged/.NativeActivity \
  --ez gles_diagnostics true --ei gles_diagnostics_frames 30
adb logcat -v threadtime > /tmp/zh-gles.log
adb exec-out screencap -p > /tmp/zh-frame.png
grep 'GLES_DIAGNOSTICS' /tmp/zh-gles.log
```

Line shape:

```text
GLES_DIAGNOSTICS where=present frame=1 context=1 draws=req:1/sub:1/refused:0 presents=1 swaps=1 state_changes=... texture_binds=... target_switches=... programs=built:.../refused:0 draw_refusal_reasons=0 texture_upload_failures=0 framebuffer=checks:2/failures:0 gpu_errors=kinds:0/count:0 viewport=0,0,2390,1077 scissor=off,0,0,0,0
```

What each field means:

- `draws=req/sub/refused`: `GlesMilestones` requests, submissions and refusals. `refused` non-zero with
  `draw_refusal_reasons` explains why a draw never reached the driver.
- `presents` / `swaps`: entered and returned. `presents` without `swaps` means the swap never came back.
- `state_changes`, `texture_binds`, `target_switches`: `GlesState` counters; a sudden drop after a
  context reset is expected, a drop without a reset is not.
- `programs=built/refused`: `GlesShaders` cache. `refused` non-zero is a shader path that will draw
  nothing or use the fallback; record the first refusal text from the existing log lines.
- `texture_upload_failures`: `GlesResources::Upload_Level` failures, including a GL error, a bad row
  pitch or a missing pixel buffer.
- `framebuffer=checks/failures`: `GlesResources::Framebuffer` completeness checks and refusals. A
  non-zero failure means a shadow/water/readback target was never used.
- `gpu_errors=kinds/count`: `GlesDevice9::GpuErrors`, the existing `Check_Gpu_Error` sites.
- `viewport` is the logical D3D9 viewport (`Viewport.X/Y/Width/Height`), not the drawable's pixels.
  Compare it with `SDL_GetWindowSizeInPixels` / the `SDL_WINDOW` log to reproduce the reported
  `2390x1077` RGB565 window versus `2640x1200` RGBA8888 viewport discrepancy. A difference is a
  presentation/inset issue, not proof that the surface is wrong.
- `scissor` is the stored D3D9 rectangle, top-left origin, plus whether `D3DRS_SCISSORTESTENABLE` is on.

The formatter is host-tested (`Test_Startup_And_Lifecycle`) so a missing or renamed field breaks CI
before it breaks a device log parser.

## 7. CI gate

`.github/workflows/build-android.yml` runs on pushes to `Kilo/dist-code-link-fix` and always builds
`ANDROID_ABI=arm64-v8a` with NDK `27.2.12479018`. The new step is:

```yaml
- name: Run the GLES scene validation host tests
  run: bash GeneralsMD/Code/Tests/run_gles_validation_test.sh
```

Existing steps in the same workflow remain the surrounding gate: Gradle unit tests, the native
`arm64-v8a` build, `assembleDebug`, the APK/manifest assertions, every other `run_gles_*_test.sh`, and
the final artifact upload.

The retired emulator workflow (`.github/workflows/android-ci.yml`) used to build and install the
APK but never ran the GLES host tests; it was removed because it pinned an older NDK and never
completed a run.  `build-android.yml` runs the GLES host suite in its host-tests job, before either
native build.

CI is the shader-language gate: `glslang-tools` is installed, so all 24 generated scene programs must
compile as GLSL ES 3.10. A local machine without `glslangValidator` prints `SKIP` and is not a green
shader gate. Run 46598794763 proved the CI gate on commit 4b34889; its job URL is
`https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/46598794763`.

## 8. Required device pass

**Not yet run.** The following must be captured from the reported Adreno 810 / OpenGL ES 3.2 device
before this phase is called complete. A screenshot of a non-black game screen is the minimum; the
diagnostic line is the evidence that the draw path was actually exercised.

1. Cold start with diagnostics, no saved game.
   - Pass: `GLES_CONTEXT_READY`, one `FIRST_DRAW_REQUEST`, one `FIRST_DRAW_SUBMITTED`,
     one `FIRST_PRESENT`; `draws=req:1/sub:1/refused:0`; `gpu_errors=kinds:0/count:0`.
2. Main menu, options, text, command bar.
   - Pass: no black screen; title, buttons, sliders, glyphs and icons visible; device probe
     `Probe2D_Verify` reports no failed sample.
3. Enter a skirmish; rotate the camera; select a unit and open a build menu.
   - Pass: units, terrain, fog, shadows, command bar icons and selection markers all render.
4. Find water and an explosion.
   - Pass: water transparent, explosion/smoke composited, no opaque black quads.
5. Rotate the screen and enter split-screen while the game is running.
   - Pass: HUD and menus reflow; no persistent letterbox or shifted scissor; no black first frame.
6. Home, resume, lock/unlock.
   - Pass: `ContextSerial` increments only if the context was lost; after a reset the first frame is
     still drawn and `texture_upload_failures` does not grow without a matching upload.
7. Capture one screenshot and the diagnostic lines for each state.

## 9. Known limitations and remaining work

- The host suite cannot instantiate `GlesDevice9` (it needs SDL3 and a GLES context), so the diagnostic
  call sites are checked by source assertions in `run_gles_validation_test.sh`; the real compile is the
  Android ARM64 CI build.
- The 2D reference pictures are software paintings. They are not read back from GL.
- The device probe's three new cases test untextured panels and textured icon quads; they do not test
  the full GUI widget tree or a real font atlas.
- The reported `D3DXCompileShader` unavailability is unchanged: the GLES path uses
  `GlesProgramText.cpp`, not D3DX. The diagnostic `programs=refused` counter is the runtime signal to
  use if a scene still falls back.
- If CI cannot install `glslang-tools`, the runner prints `SKIP` and the shader text is not gated; the
  Android device and the existing texcoord test remain the fallback.

## 10. Reproduction summary

```bash
# host
bash GeneralsMD/Code/Tests/run_gles_validation_test.sh

# all host GLES tests
for test in GeneralsMD/Code/Tests/run_gles_*.sh; do bash "$test" || exit 2; done

# Android ARM64 CI (also runs on a push to this branch)
gh workflow run build-android.yml --ref Kilo/dist-code-link-fix

# device
adb logcat -c
adb shell am start -n com.ports.zerohourreforged/.NativeActivity \
  --ez gles_diagnostics true --ei gles_diagnostics_frames 30
adb logcat -v threadtime > /tmp/zh-gles.log
adb exec-out screencap -p > /tmp/zh-frame.png
grep 'GLES_DIAGNOSTICS' /tmp/zh-gles.log
```

## 11. RAW 8.2 texture follow-up

RAW 8.2 changed the texture upload path that RAW 5 deliberately left alone. The format/DXT/upload
audit, the defects, and the corrected code are in `GLES-TEXTURE-AUDIT.md`. The relevant host results
are `gles_texture_test` 109 checks, `gles_texture_levels_test` 55 checks and `gles_state_test` 83
checks; every `run_gles_*.sh` script still exits 0. The device checks above are still required: a
successful texture upload or first draw is not evidence that a render-to-texture result, a DXT5 HUD
texture, or an `A4R4G4B4` font atlas is correct on the Adreno 810.

The new texture cases specifically exercise a render-target texture being sampled after its
framebuffer was built, a driver that advertises S3TC but refuses a compressed upload, a refused
level in the middle of a mip chain, truncated DXT input, mip counts past the dimensions' chain, and
all D3D9 min/mip filter combinations.

## 12. RAW 8.3 dynamic vertex/index buffer follow-up

RAW 8.3 fixes the dynamic-buffer update path, not the texture or framebuffer path. The full audit is
in `GLES-DYNAMIC-BUFFER-AUDIT.md`; the new focused test is
`bash GeneralsMD/Code/Tests/run_gles_buffer_test.sh` (49 checks). It proves that a partial lock
before a draw uses `glBufferSubData`, a partial lock after a draw re-specifies the whole CPU shadow
instead of losing untouched vertices, a `DISCARD` lock replaces the whole store, a refused upload
returns 0 and is rebuilt from the intact shadow, and vertex/index range checks reject offsets,
start indices, zero strides and overflow. `gles_validation_test` now also checks the
`buffer_upload_failures=` diagnostic field.

All 14 `run_gles_*.sh` scripts pass on the host. The device gate is unchanged: a green host test,
an upload count or `ENGINE_READY` is not evidence that the Adreno 810 drew the intended geometry.

## 13. RAW 8.5 fixed-function compatibility follow-up

The full audit and findings are in `GLES-RENDERING-AUDIT.md` section 17.16. RAW 8.5 adds
host checks for the D3D9 flat-shading first-vertex convention, GLES flat primitive rewrites,
range fog, `D3DRS_NORMALIZENORMALS`, the fixed-eye direction, dither state, and the GLES
string cache keys that the shared D3D9/D3D11 keys do not carry.

Host results in this container:

- `run_gles_texcoord_test.sh` — 126 checks passed (`glslangValidator` absent).
- `run_gles_state_test.sh` — 85 checks passed.
- `run_gles_validation_test.sh` — 221 checks passed across 12 scenes.
- `run_gles_program_cache_test.sh` — 93 checks passed and 32 generator fields keyed.
- All other `run_gles_*.sh` suites passed.

The device gate is unchanged. A successful `ENGINE_READY`, `MAIN_LOOP`, first draw or upload is
not evidence that the Adreno 810 composited the menu, text, alpha or depth correctly. The
RGB565/RGBA8888 and logical/drawable questions remain open pending a captured frame and
`GLES_DIAGNOSTICS` record.
