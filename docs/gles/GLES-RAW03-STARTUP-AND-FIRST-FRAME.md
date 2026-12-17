# Startup rendering, the loading screen, and what "running" may claim

This document traces how a frame reaches the screen on Android, what the launcher is allowed to
report about it, and what the device itself can prove. It is the record of RAW 03: *restore loading
UI and first-frame reliability*.

The short version: the engine used to report `ENGINE_READY` and `RUNNING` without anything behind
them proving a picture had been handed to the display, the GLES backend never emitted
`FIRST_FRAME_PRESENTED` at all, and nothing anywhere checked that a 2D draw produced pixels. All
three are addressed below; what still needs a real device is listed at the end.

## 1. The path a frame takes

```
GameEngine::update()                      GameEngine/Source/Common/GameEngine.cpp
  └─ TheDisplay->draw()                   W3DDevice/GameClient/W3DDisplay.cpp
       ├─ DX8Wrapper::Begin_Render()      WWVegas/WW3D2/dx8wrapper.cpp
       ├─ scene + 2D draws                (W3DScene / GameWindowManager -> Display::drawFillRect…)
       ├─ DX8Wrapper::End_Render()
       │    └─ IDirect3DDevice9::Present()  PosixDevice/Render/GlesDevice9.cpp (GLES)
       │                                    PosixDevice/Render/SdlGpuFrame.cpp (Vulkan, default)
       │         └─ GlesContext::Swap()  ->  SDL_GL_SwapWindow
       └─ FrameCount++  only when Present returned success
```

The loading screen is the engine's own in-game screen, not the launcher's:

```
LoadScreen::update(percent)               GameEngine/Source/GameClient/GUI/LoadScreen.cpp
  ├─ TheWindowManager->update()
  ├─ TheDisplay->update()
  └─ TheDisplay->draw()                   <- the picture the player sees while a map loads
```

and the progress value it shows comes from `LoadScreenBoard::setProgress()` /
`setLocalProgress()`, whose bar is drawn as flat fills by the board's `draw()` — i.e. through the
same 2D path (`Display::drawFillRect`) as every other interface rectangle. There is no separate
progress-bar widget in this path: `GadgetProgressBarSetProgress` and `GPM_SET_PROGRESS` belong to
the gadget-based screens (the shell's own bars), and neither of them draws anything either — the
gadget stores a value and the draw callback fills a rectangle.

The important consequence: **a load screen that does not appear is a 2D draw problem, not a
loading-progress problem.** If fills, images, glyphs and blending work, the screen appears; if the
progress value never advances, the screen appears but stays at zero. The two failures look similar
on a phone and are diagnosed differently, which is why the probe below tests the shapes rather than
the percentages.

## 2. The five systems, kept apart

| System | Where | What it can prove |
| --- | --- | --- |
| Native engine load screen | `LoadScreen.cpp`, `LoadScreenBoard` | the map load's progress, drawn by the engine |
| Launcher (Compose) UI | `android/app/src/main/java/.../SetupActivity.kt` | its own screens only; it cannot see the engine's |
| Native run journal | `GameRunJournal.java` + `AndroidRunStage()` | which stages the game process reported, in order |
| Graphics probe | `GraphicsProbe.cpp`, `GraphicsProbeActivity` | what a real device does when asked to draw |
| Startup stage log | `AndroidStartupStage()` in `AndroidMain.cpp` | timings and failures of the start itself |

Nothing in the launcher may claim a frame: `FIRST_FRAME_PRESENTED` is written by the native engine,
from the device, after a swap returned.

## 3. What changed

### 3.1 The device names its firsts (`GlesMilestones`, `GlesDevice9`)

`GlesMilestones` (pure, host-tested) counts three facts that used to be one:

* a draw the engine **asked for** (`FIRST_DRAW_REQUEST`, with FVF, primitive, count, viewport),
* a draw that **reached the driver** (`FIRST_DRAW_SUBMITTED`, with the program's key),
* a draw that was **refused** (`FIRST_DRAW_REFUSED`, once per reason, with the reason and counters).

and separates a present that was **entered** (`FIRST_PRESENT_BEGIN`) from a swap that **returned**
(`FIRST_PRESENT_RETURNED`). Only the last is evidence that a picture was handed over.

`GlesDevice9` emits, once each:

| Stage | Emitted from | Meaning |
| --- | --- | --- |
| `GLES_CONTEXT_READY` | `Reset`, `Ensure_Context` | a context is current; the number counts re-creations |
| `GLES_DEVICE_READY` | `Reset` | surfaces made, state reset, can draw |
| `FIRST_CLEAR` | `Clear` | the first clear that reached the frame's target |
| `FIRST_DRAW_REQUEST` | `Gpu_Draw` entry | the engine asked for a draw |
| `FIRST_DRAW_SUBMITTED` | `Gpu_Draw` tail | the driver was given it |
| `FIRST_DRAW_REFUSED` | `Gpu_Draw` refusals | it was refused, and why |
| `FIRST_PRESENT_BEGIN` | `Present` entry | a finished frame is being presented |
| `FIRST_PRESENT_RETURNED` | after `Gl.Swap()` | the swap came back |

`FIRST_PRESENT_RETURNED` is also what emits the journal's `FIRST_FRAME_PRESENTED` on the GLES
backend. Before this, only the Vulkan backend (`SdlGpuFrame.cpp`) emitted it, so a GLES session could
run indefinitely with the launcher never learning that a frame had been presented.

### 3.2 The first frame is sampled once, and only once

`GlesDevice9::Sample_Frame()` reads nine 32x32 blocks (corners, edges, centre) of the frame that is
about to be swapped and reports how many of those 9216 pixels are not black. It runs once per
context — armed by `Reset`, disarmed by the present that follows — never per frame, and it uses no
`glFinish`: the read-back synchronises by itself. Those nine `glReadPixels` are nine synchronisations
with the GPU, so the sample is a diagnostic and runs only when `ZH_GLES_DIAGNOSTICS` is set; a
normal launch does not wait for the frame it has just drawn.

Its result is part of the `FIRST_PRESENT_RETURNED` line, so one log line answers both questions:

```
GlesDevice9: FIRST_PRESENT_RETURNED frame=1 draw requests=812 submitted=812 refused=0 …
             presents=1 swaps=1; sample: 9216 of 9216 pixels in 9 blocks of 32x32 are not black
```

A frame that swapped but sampled black is a black screen that the device *did* hand over — exactly
the case the old reporting could not distinguish from success.

### 3.3 `RUNNING` names its frames (`GameEngine`, `Display`, `W3DDisplay`)

`GameEngine` used to report `RUNNING` when the first pass of its loop completed, whatever the pass
had drawn. It now reports how many frames the device accepted:

```
RUNNING: the engine's main loop is iterating; 0 frame(s) presented
```

`Display` gained `getPresentedFrameCount()` (default 0, "not tracked"), and `W3DDisplay` answers with
`DX8Wrapper::Get_FrameCount()`, which WW3D2 increments only when `Present` returned success. The
count is not proof that the pixels are visible or non-black — that is the backend's own evidence —
but it does tell "the loop iterates" from "the loop iterates and frames are being taken".

### 3.4 The launcher no longer takes `RUNNING` for a frame

`GameRunJournal` set `reachedFirstFrame` for `RUNNING` as well as for `FIRST_FRAME_PRESENTED`, so a
session that never presented anything was reported as having shown its first frame. Now only
`FIRST_FRAME_PRESENTED` sets it; `RUNNING` sets `reachedRunning` and nothing else.

## 4. The 2D test

`GraphicsProbe` already drew a triangle, a textured quad and a render target. It now also draws the
shapes the interface is made of, into a 64x64 render target, and reads every case back
(`GlesProbe2D.h/.cpp` holds the plan; `Probe_2D_Cases()` in `GraphicsProbe.cpp` executes it):

| Case | What it draws | What is checked |
| --- | --- | --- |
| solid rectangle | one untextured quad | the fill, and the background outside it |
| filled progress bar | a bar plus its fill at a third | the fill where it is, the bar's own colour where it is not |
| outlined rectangle | four border quads | the top edge, and the hollow inside |
| textured image | a quad with a red/blue/green texture | three texels' worth of the image |
| text | a glyph sheet (one opaque mark on transparency) | the stroke, and the transparent space |
| alpha blending | half-white over blue | the blend's arithmetic, and the untouched background |
| viewport and scaling | a full-view quad through a half-size viewport | the drawn half, and the half that must stay background |

Every case fails with the sample named and the pixel printed, e.g.

```
FAIL
backend: OpenGL ES
stage: filled progress bar
error: the empty part of the bar: pixel (45,32) is 0x00000000, expected 0xff202020
```

The plan and the verdict are pure and are checked on the host
(`GeneralsMD/Code/Tests/run_gles_probe2d_test.sh`), so the device run confirms the plan instead of
being the only evidence for it. The report is written beside the launcher's configuration and shown
by the launcher's graphics test, so a user can see which of the seven shapes their device gets wrong.

None of the seven needs terrain, a model, lighting or a shadow map: a 2D draw that depends on those
is a bug, and this test says so by drawing nothing else.

## 5. What this does and does not prove

Proven on a host, by `ci-android-app.yml`'s steps:

* `run_gles_milestones_test.sh` — the stages fire once, refusals are named once per reason and
  counted every time, requests/submits/presents/swaps are kept apart, and the outcome sentence
  claims no picture before a swap returned.
* `run_gles_probe2d_test.sh` — each 2D case's samples fall where the case says, the blend is the
  blend, and a wrong pixel is named.
* `run_android_storage_tests.sh` — a session whose journal has `RUNNING` but no
  `FIRST_FRAME_PRESENTED` has not reached a first frame and is still not a failed start.

**Not proven here, and needing a device or a Vulkan-capable emulator:**

1. that a particular phone's GLES driver actually draws the seven shapes correctly — run the
   launcher's graphics test and read its report;
2. that the engine's own load screen appears during a real map load — the milestones say
   `FIRST_DRAW_SUBMITTED` and the sample says the frame was not black, but only a person can say
   the *right* picture appeared;
3. that a frame is visible after a context loss — the log's `GLES_CONTEXT_READY context=2` followed
   by a `PRESENT_RETURNED` line with a non-black sample is the evidence to look for;
4. that the Vulkan backend's first frame is non-black — it has its own
   `FIRST_FRAME_PRESENTED`, and the same sample would have to be added to `SdlGpuFrame` to match
   this backend's evidence.

A green CI run is a build and host-test result. It is not a picture on a screen.
