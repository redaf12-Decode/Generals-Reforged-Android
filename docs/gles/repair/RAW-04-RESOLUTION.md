# RAW 04 — GLES Resolution Negotiation and Back-Buffer Consistency

Task identifier: **RAW 04 — GLES Resolution Negotiation and Back-Buffer Consistency**
Branch: `Kilo/dist-code-link-fix`
Base for this phase: `d86ac89` (RAW 03)
Status: **STATICALLY_REVIEWED** (see §9; the pure-rule host test was compiled and run, nothing
else was built or run)

Companion documents: `docs/gles/repair/RAW-00-BASELINE.md`,
`docs/gles/repair/RAW-01-PERFORMANCE.md`, `docs/gles/repair/RAW-02-FRAMEBUFFER.md`,
`docs/gles/repair/RAW-03-ORIENTATION.md`, `docs/gles/repair/REPAIR-STATUS.md`

---

## 1. What the capture says, and what it does not

| Observation | Value |
| --- | --- |
| Logical game back buffer | 800x600 |
| EGL drawable, initially | 2390x1077 |
| EGL drawable, subsequently | 2640x1200 |
| Display rotation | 90° |
| Surface rotation | 0° |
| Draw calls | 35,340 |
| Presents | 130 |
| Session duration | ~28.258 s |
| Shader programs built / refused | 27 / 0 |
| Depth-size mismatch refusals | 76 |
| Render-target refusal category | 10,657 |

These are observations. 130 presents over 28.258 s is **not** a frame-rate measurement and is not
used as one here (RAW 01 §1 says the same).

The capture does not contain the device's `Options.ini`, the panel's own size, `dumpsys display`
output, or the engine's resolution log lines. So it cannot by itself say *why* the logical size was
800x600; §4 separates what the source proves from what remains a hypothesis.

## 2. The resolution path, end to end

```
GraphicsSettings (Java, launcher setting)
  → LaunchArguments.forEngine(..., resolution)          android/.../LaunchArguments.java
  → SDLActivity.getArguments() → nativeRunMain() → SDL_main argv
  → GameMain(argc, argv)                                GameEngine/Source/Common/GameMain.cpp:37
  → SdlGameEngine::init(argc, argv)                     SdlDevice/Common/SdlGameEngine.cpp:266
       createWindowAndroid() sets ThePlatformDisplays = &TheSdlDisplays
  → GameEngine::init(argc, argv)                        GameEngine/Source/Common/GameEngine.cpp:924
       initSubsystem(TheWritableGlobalData, GlobalData())
            GlobalData::loadFromIni()                   GameEngine/Source/Common/GlobalData.cpp
              m_xResolution = 800, m_yResolution = 600 (constructor defaults, :681-682)
              OptionPreferences::getResolution()        OptionsMenu.cpp:991-1008
                 — starts from the current values, overridden only by Options.ini "Resolution"
              if Options.ini has no "Resolution": firstRunResolution()   GlobalData.cpp:1676-1680
              applyWindowMode()                          GlobalData.cpp:1707-1726
                 — WINDOW_MODE_BORDERLESS only: the monitor's pixel size
       parseCommandLine(argc, argv)                      GameEngine/Source/Common/CommandLine.cpp:3243
              -xres / -yres                              :552-579
              applyResolutionRequest()                   :3198-3241 (new in this phase)
  → W3DDisplay::init                                     W3DDevice/GameClient/W3DDisplay.cpp:1164-1165
       setWidth(TheGlobalData->m_xResolution); setHeight(TheGlobalData->m_yResolution)
  → WW3D::Set_Render_Device(0, getWidth(), getHeight(), ...)   W3DDisplay.cpp:1230
  → D3DPRESENT_PARAMETERS.BackBufferWidth/Height         WWVegas/WW3D2/dx8wrapper.cpp
  → GlesDevice9(parameters)                              PosixDevice/Render/GlesDevice9.cpp:167-172
       FrameWidth/TargetWidth = parameters.BackBufferWidth/Height
  → Present: fit the logical frame into the current EGL drawable (RAW 03)
  → eglSwapBuffers
```

Two facts from that path decide this phase:

1. The engine's logical size is fixed **before** the device exists, from `GlobalData`, and the
   command line is parsed **after** `Options.ini` (`GameEngine.cpp:1152`, and the comment at
   `GlobalData.cpp:1683-1690` says so).
2. On Android the window is always the panel and `sizeWindow` is a no-op
   (`SdlGameEngine.cpp:196-204`), so the *window* never constrains the logical size: only
   `GlobalData` does.

## 3. Root cause, confirmed by reading

**AUTO never reached the engine.** `DisplayResolution.AUTO` was translated by `LaunchArguments` into
"add no argument at all" (`LaunchArguments.java`, the `width > 0 && height > 0` guard), so with
Automatic selected `argv` carried no `-xres`/`-yres`. The engine then used its own precedence:

- `Options.ini` `Resolution`, if the key is present (`GlobalData.cpp:1670-1674`), else
- `firstRunResolution()`, the display's own size (`GlobalData.cpp:1676-1680`), else
- the constructor's 800x600 (`GlobalData.cpp:681-682`).

So "Automatic" was not a request at all; it was the absence of one, and any `Resolution` value left
in `Options.ini` won. A `Resolution = 800 600` line in `Options.ini` reproduces the capture exactly,
and the engine writes that line whenever the player accepts a change on the Options screen while
running at 800x600 — `OptionsMenu.cpp:1841-1860` writes `Resolution` for *any* of
`sizeChanged || modeChanged || vsyncChanged || monitorChanged || scalingChanged`, not only for a size
change. Toggling VSync once at 800x600 therefore freezes 800x600 for every later launch.

This is a defect of the *decision*, not of the renderer: the GLES device faithfully builds an
800x600 back buffer and the presenter faithfully fits it into the drawable (RAW 03). Nothing in the
GLES code needs to change for AUTO to work.

**What is not proven:** whether the captured device's `Options.ini` really carried
`Resolution = 800 600`, or whether its display table answered nothing at load time (which would
also end at 800x600 through `firstRunResolution`'s floor). Both are consistent with the capture; the
first is far more likely because `createWindowAndroid` logged display bounds successfully
(`SdlGameEngine.cpp:493-501`), which means `SDL_GetDisplays` was answering. The phone check in §8
distinguishes them.

## 4. Hypotheses, kept separate from findings

| # | Hypothesis | State |
| --- | --- | --- |
| H4.1 | AUTO passed no argument, so `Options.ini`'s `Resolution` decided the size | **Confirmed by reading** (`LaunchArguments.java` + `GlobalData.cpp:1670-1680`) |
| H4.2 | The captured `Options.ini` carried `Resolution = 800 600` from an earlier Options-screen accept | **Hypothesis.** Consistent with the capture; needs the device's `Options.ini` |
| H4.3 | The display table answered nothing at load time, so `firstRunResolution` fell back to 800x600 | **Hypothesis, unlikely** — `createWindowAndroid` had display bounds |
| H4.4 | `SDL_GetDisplayBounds` on Android is in points and `densityOf` multiplies by the panel density, so `displayResolution` returns the panel's pixels | **Confirmed by reading** the same rule the desktop tests cover (`SdlDisplays.cpp:66-100`, `:39-43`); the Android values themselves are unverified |
| H4.5 | The drawable changing 2390x1077 → 2640x1200 is the window growing to the panel as immersive fullscreen settles, not a resolution change | **Hypothesis.** The present already handles it by fitting (RAW 03); the back buffer does not follow it |

## 5. The change

### 5.1 Rule, in a header, testable without a device

`GeneralsMD/Code/GameEngine/Include/Common/ResolutionRequest.h` (new):

- `readResolutionAxis(value)` — `"auto"` (any case) is `RESOLUTION_AXIS_AUTO`; a whole positive
  number is `RESOLUTION_AXIS_SIZE`; anything else (`"1280x720"`, `"0"`, `"-5"`, `"1280 "`, empty,
  null) is `RESOLUTION_AXIS_NONE` rather than a guess.
- `combineResolutionAxes(x, y)` — one shape for one frame: `auto` on **either** axis asks for the
  display's size on **both**; two sizes are a manual frame, carried through untouched; one size
  alone is `INCOMPLETE`; neither is `NONE` (Options.ini decides, as on the desktop).

### 5.2 Display size, with an honest failure

`GeneralsMD/Code/GameEngine/Include/Common/Monitors.h`:

- POSIX branch: `platformMonitorEntry(device, entry)` — the named monitor or the primary, and
  `false` when the platform layer has no display table. This is the distinction
  `firstRunResolution` could not make. `displayResolution(device, &w, &h)` — the display's own
  pixels, brought down to its panel's where the panel has fewer (`fitToPanel`); `false` when no
  display answers. No floor. `findMonitor` and `firstRunResolution` are expressed in terms of those
  two, with unchanged behaviour (the 800x600 floor still applies only when no display answers).
- Windows branch: `displayResolution` answers the monitor's rectangle one to one (there is no panel
  to fit to), so `-xres auto` compiles and behaves on both platforms rather than the header gaining
  a POSIX-only name that the shared parser calls.

### 5.3 Parser

`GeneralsMD/Code/GameEngine/Source/Common/CommandLine.cpp`:

- `parseXRes` / `parseYRes` keep their in-order behaviour for numbers (so `-xres`/`-yres` still
  beat a `-borderless` that came before them, as their comment promises) and record the axis.
- `applyResolutionRequest()` runs once at the end of `parseCommandLine`:
  - `AUTO` → `displayResolution()`, both axes, with a log line naming the size and its source;
    when no display answers, the `Options.ini`/default size is kept and the log says the request
    was not met — never a silent 800x600;
  - `MANUAL` → logged, already applied;
  - `INCOMPLETE` → logged, the other axis stays;
  - a final guard refuses to hand the device a zero-sized back buffer.

### 5.4 Launcher

`android/app/src/main/java/com/ports/zerohourreforged/LaunchArguments.java`:

- Automatic is now passed on as `-xres auto -yres auto`, a pair, like a manual size.
- A manual preset is unchanged (`-xres 1920 -yres 1080`).
- A developer's own `-xres`/`-yres` in the extras still suppresses the launcher's pair.

No Java measurement of the window or the display is used, before or after fullscreen settles: the
size is resolved natively from the platform's display table, which is the authority the desktop
path already uses.

## 6. Consistency contract

| Layer | Size | Who owns it |
| --- | --- | --- |
| Logical back buffer (the game's frame) | AUTO → the display's own pixels; manual → exactly the preset | `GlobalData` after `applyResolutionRequest` |
| SDL window | the panel; SDL on Android has no `SetWindowSize`, and `sizeWindow` is a no-op | the activity's surface |
| EGL drawable | whatever the surface currently is (2390x1077, then 2640x1200 in the capture) | the platform; re-read at frame boundaries (RAW 01) |
| Presentation | the logical frame fitted into the drawable, aspect preserved, bars if the shapes differ | `GlesDevice9::Present` (RAW 03) |

AUTO therefore means "the game draws at the panel's own resolution", which is the contract
`DisplayResolution.java` documents. The drawable may be smaller while immersive fullscreen settles;
the present fits it, and becomes 1:1 once the drawable reaches the panel. The back buffer is **not**
re-created when the drawable changes — that is a deliberate limitation, recorded as risk R14.

## 7. Tests

Written and run:

- `GeneralsMD/Code/Tests/test_resolution_request.cpp` (new) — eight cases: `auto` in any case; a
  whole positive number only; the pair rule (auto/auto, size/size, auto/size, size/none, none/none);
  AUTO is the display's size and not a preset; the named monitor and the primary; no display keeps
  what it had; the panel is used when it has fewer pixels; `firstRunResolution` still floors at
  800x600 with no display. Compiled with `g++ -std=c++17 -Wall -Wextra` against the engine headers
  and run on the host: **8 tests, 46 checks, 0 failed**.
- `GeneralsMD/Code/CMakeLists.txt` — `test_resolution_request` target, `add_test`ed next to
  `test_sdl_platform` (POSIX-only block).

Written, not run here (no JDK in this environment):

- `GeneralsMD/Code/Tests/android-storage/StorageTests.java` — Automatic is `[-xres, auto, -yres,
  auto]`; an unset or unknown value is Automatic; a manual size keeps both numbers as one pair; a
  developer's `-xres` or `-yres` still wins.

## 8. What still needs a phone

1. `adb logcat` at startup: the `render size auto, the display's own WxH` line from
   `applyResolutionRequest`, next to `primary display bounds: WxH` from `createWindowAndroid`.
   Together they prove H4.2/H4.3 and H4.4 (the panel's pixels, not a double-applied density).
2. `GlesDevice9`'s surface line should then read `logical=2640x1200` (or the panel's size) with the
   drawable following it to the same numbers.
3. `Options.ini` from the device, to confirm H4.2.
4. A manual preset (for example 1280x720) must still produce `logical=1280x720` and a scaled
   picture.

## 9. Verification state

| Claim | State |
| --- | --- |
| AUTO passed no argument and `Options.ini` decided the size | **Proven by reading.** |
| The rule (`auto` / number / pair) is correct | **Tested** — compiled and run on the host, 46 checks pass. |
| The launcher now passes `-xres auto -yres auto` | **Statically reviewed**; the Java host test that checks it was not run (no JDK here). |
| The engine resolves AUTO to the panel's pixels | **Statically reviewed**; the resolver is host-tested against a fake display table, not against SDL on Android. |
| The device now draws at the panel's resolution | **Not verified.** No build, no device. |
| The captured 800x600 came from `Options.ini` | **Not verified** (H4.2). |

## 10. Not available in this environment

- A build, a CMake configure, an emulator or a device.
- A JDK, so the Java host tests could not be run.
- The device's `Options.ini` and its display table.

---

## 11. Phase record

1. **Original problem.** The launcher's resolution setting "Automatic" was recorded while the
   engine drew an 800x600 back buffer on a 2390x1077 drawable.
2. **Root cause confirmed by reading.** Automatic produced no `-xres`/`-yres` at all, so the engine
   kept `Options.ini`'s `Resolution` — written for *any* accepted display change, VSync included —
   and, on a phone that had never written one, `GlobalData`'s 800x600 (`§3`). The GLES device
   builds the size it is given; nothing in the renderer chooses 800x600.
3. **Changes made.** Automatic is now `-xres auto -yres auto`, a pair, resolved once at the end of
   `parseCommandLine` (`applyResolutionRequest`) from the display's own pixels through the new
   `displayResolution`; the rule lives in `ResolutionRequest.h`; a failed display lookup says so
   and keeps the previous size instead of silently using 800x600 (`§5`).
4. **Files modified.** `Common/ResolutionRequest.h` (new), `Common/CommandLine.cpp`,
   `Common/Monitors.h`, `LaunchArguments.java`, `Tests/android-storage/StorageTests.java`,
   `Tests/test_resolution_request.cpp` (new), `GeneralsMD/Code/CMakeLists.txt` (test target),
   `docs/gles/repair/RAW-04-RESOLUTION.md`.
5. **Files deliberately left unchanged.** `GlobalData`'s defaults and the Options screen;
   `W3DDisplay`/`WW3D`/`D3DPRESENT_PARAMETERS`; the GLES device's size handling; no clamp, no
   preset, no fallback to the drawable size (`§6`).
6. **Static verification performed.** The whole path read end to end (`§2`); the resolver's rule
   exercised by a host test.
7. **Tests added.** `test_resolution_request.cpp` — eight cases — **compiled with
   `g++ -std=c++17 -Wall -Wextra` and run: 8 tests, 46 checks, 0 failed** (`§7`). The Java storage
   test was updated but not run: this environment has no JDK.
8. **Device-only verification required.** That Automatic reports the panel's own size in
   `render size auto, the display's own WxH` and draws at it, and that the drawable and the back
   buffer then agree (`§8`).
9. **Items that could not be completed.** The Java host test was not executed; the density
   question (R13) cannot be settled without the phone's log.
10. **Known regressions or remaining risks.** R13 (if Android reports display bounds already in
    pixels, the density multiplication could over-size the back buffer), R14 (the back buffer does
    not follow a later drawable change), R15 (Java test unrun).
11. **Commit SHA.** `3cde3fd` — `fix(gles): negotiate the render size from the launcher`.

Status: **STATICALLY_REVIEWED**.
