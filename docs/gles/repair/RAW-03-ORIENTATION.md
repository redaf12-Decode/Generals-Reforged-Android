# RAW 03 — Android, SDL3, EGL and GLES orientation synchronisation

Task identifier: **RAW 03 — Android, SDL3, EGL and GLES Orientation Synchronization**
Branch: `Kilo/dist-code-link-fix`
Predecessors: `71dc535` (RAW 00), `f4d0b44` (RAW 01), `0655e12` (RAW 02)

**Status: `STATICALLY_REVIEWED`.** Two defects were proven from source and fixed; the rotation
contract is now single-sourced and logged at both ends.  Not built, not run, **not seen on a
device**.  Whether the captured picture was wrong because of either defect is not established.

---

## 1. What the capture recorded, and what it does not prove

| Value | Recorded | Meaning |
| --- | --- | --- |
| Logical back buffer | 800x600 | landscape |
| EGL drawable | 2390x1077, later 2640x1200 | landscape both times; the surface changed size mid-session |
| `display_rotation` | 90 | the display's natural-to-current delta is a quarter turn |
| `surface_rotation` | 0 | the renderer applied no turn |

`surface_rotation=0` is **correct** for those numbers.  `Gles_Surface_Rotation` turns a frame only
when the drawable's orientation class (landscape/portrait) differs from the logical frame's; a
landscape frame on a landscape drawable needs no turn because Android/SDL have already oriented the
SurfaceView.  A 90-degree display delta on a portrait-native panel is exactly the normal phone case
and must not be applied a second time.

What the capture does **not** contain: the activity's requested orientation, the configuration
orientation Android actually gave the activity, the panel's natural size, or the SDL natural/current
orientation pair.  It therefore cannot distinguish "Android turned the surface and the renderer
correctly did nothing" from "Android did not turn the surface and the renderer failed to".  Section
7 lists the values the next capture must carry; this phase adds the logging that produces them.

Two defects were found by reading the code, and both produce a wrongly oriented picture in
configurations the capture's numbers do not exclude (and one of them in a configuration the capture
*does* contain).  They are described in §3.

## 2. The path, layer by layer

| Layer | What it does | Source |
| --- | --- | --- |
| Manifest | `android:screenOrientation="landscape"` on `NativeActivity` and `GraphicsProbeActivity`; `configChanges` includes `orientation|screenSize|...`, so a rotation is handled in place and never recreates the activity. | `android/app/src/main/AndroidManifest.xml:182, 196` |
| Android | The window manager decides the activity's orientation; since Android 12 (API 31) a manufacturer-configured device (foldable inner screen, large tablet) **may ignore** the request. `targetSdk` is 34. | `android/app/build.gradle.kts:24-25` |
| SDL (Java) | `SDLActivity.getNaturalOrientation()` reads `Configuration.orientation`; `SDLSurface` reads `Display.getRotation()` and reports changes through `onNativeRotationChanged`. | `SDLActivity.java:464, 572-586`; `SDLSurface.java:354-380` |
| SDL (native) | `SDL_GetNaturalDisplayOrientation` / `SDL_GetCurrentDisplayOrientation`; `SDL_GetWindowSize` (points), `SDL_GetWindowSizeInPixels` (pixels). | used in `GlesDevice9.cpp:280-395` |
| Window | `SDL_CreateWindow(bounds.w, bounds.h, FULLSCREEN|BORDERLESS|HIGH_PIXEL_DENSITY|OPENGL)` from the primary display's bounds. No orientation hint is set, so the manifest decides. | `SdlGameEngine.cpp:493-511` |
| EGL | `eglQuerySurface` is authoritative for the drawable size; SDL's pixel size is kept only as a diagnostic. | `GlesContext.cpp` (`Refresh_Drawable_Size`), `GlesDevice9.cpp:296-306` |
| GLES | `Gles_Rotation_Source` decides the effective rotation; `Gles_Surface_Rotation` returns it. Viewport, scissor, clear and the default framebuffer's geometry use `Gles_Map_Rect_To_Target`; the present uses `Target_Rect_To_GL` and `Gles_Rotation_Uv`. | `GlesViewport.h`, `GlesDevice9.cpp:280-505, 1300-1450, 2712-2746` |
| Present | Three paths: direct (drawable == logical, no turn), one `glBlitFramebuffer` (drawable != logical, no turn), textured full-screen triangle (turn applied by the UVs). | `GlesDevice9.cpp:2747-2920` |
| Compositor | Android composites the surface with the display transform. It does not rotate an app surface's content. | — |

**The final rotation is owned by the renderer only when the drawable's orientation class differs
from the logical frame's.**  In every other case the layer that owns it is Android: it has already
put the SurfaceView in the display's current orientation, and the renderer's job is to do nothing.

## 3. The two defects, and why they are defects

### 3.1 A rotated surface could take the direct path (`Back_Target`)

`Back_Target` chose the default framebuffer when the *rotated canvas* matched the logical size:

```cpp
if (!force_offscreen && drawableWidth == FrameWidth && drawableHeight == FrameHeight
        && Gl.DefaultFramebufferRGBA8() && defaultDepthUsable) { Release_Back_Target(); return 0; }
```

`drawableWidth/Height` are the canvas, and at 90/270 the canvas is the physical drawable with its
axes swapped.  A **portrait drawable of a landscape frame** (1200x2640 for 800x600) therefore
produced a canvas of 800x600 — equal to the logical size — and the frame was drawn straight into a
portrait framebuffer, unrotated.  The comment immediately below the check already said "A rotated
surface always uses the offscreen target"; the condition did not implement it.

The case is reachable: Android 12L+ may ignore `screenOrientation` on a large screen, and a
manufacturer-configured foldable can present a portrait window to a landscape-locked app.  It is
also the only case in which the renderer's rotation is needed at all.

**Fix:** the rotation test now precedes the direct-path decision, and the direct path is its
`else` branch (`GlesDevice9.cpp:1035-1057`).

### 3.2 The presentation UV table was a reflection, not a rotation

`Gles_Rotation_Uv` maps the full-screen triangle's NDC position to a texture coordinate.  The source
is the offscreen frame's colour texture, whose **v=1 is the logical top**: the engine draws the
logical top-left at the GL top-left (`Gles_Rotate_Rect` flips Y once), and the 2D vertex shader says
so explicitly ("The Y negation puts D3D's top-left origin at GL's top edge",
`GlesProgramText.cpp:293-300`).  Under that convention the correct table for a clockwise turn is

| rotation | u | v |
| --- | --- | --- |
| 0 | `0.5x + 0.5` | `0.5y + 0.5` |
| 90 | `-0.5y + 0.5` | `0.5x + 0.5` |
| 180 | `-0.5x + 0.5` | `-0.5y + 0.5` |
| 270 | `0.5y + 0.5` | `-0.5x + 0.5` |

Every row has determinant +0.25.  The table in the code had one sign of the v row inverted in each
of the four cases (`Yx` at 90 and 270, `Yy` at 0 and 180), which gives determinant -0.25: a
**reflection**.  A reflected 90-degree turn still puts every corner on a corner, so a symmetric test
picture looks plausible; the game does not.  This is the same convention error that made the
existing `test_presentation_uv` expectations wrong — they asserted the mirrored mapping, and are
corrected with the derivation in the same commit.

**Fix:** `GlesViewport.h`'s `Gles_Rotation_Uv`, and the expectations in
`GeneralsMD/Code/Tests/gles_surface_test.cpp`.

### 3.3 What was *not* changed

- `Gles_Surface_Rotation`'s answer for the captured numbers (0).  It is right.
- The direct path, the blit path and their clamping.
- The letterbox placement rule.
- Nothing in the engine, the camera, the UI layout or the controls.

## 4. One rotation convention

There is now exactly one place that decides, and one name for the answer:

- `Gles_Rotation_Source(logical, drawable, displayRotation)` returns `DRAWABLE`, `DISPLAY`,
  `FALLBACK` or `UNKNOWN`; `Gles_Rotation_Source_Name` gives the log string.
- `Gles_Surface_Rotation` is implemented **as** a switch on that source, so the two cannot drift.
- Everything that turns a rectangle goes through `Gles_Map_Rect_To_Target` →
  `Gles_Scale_Rect` then `Gles_Rotate_Rect`; `Target_Rect_To_GL` is `Gles_Rotate_Rect` on a
  rectangle already in canvas space.  Viewport (`Apply_State`), scissor (`Apply_Scissor_State`),
  `Clear` (`apply_clear_region`), the default framebuffer's bars (`Clear_Default_Bars`) and the
  present's destination all use it.
- The presentation triangle uses `Gles_Rotation_Uv(SurfaceRotation)` with the same rotation value.
- An offscreen target is never turned: `Set_Target_Geometry(false)` keeps the target's own size and
  `SurfaceRotationApplies = false`.  The frame keeps its logical orientation until the present.

## 5. Four-state verification (arithmetic, not a device)

`GeneralsMD/Code/Tests/gles_orientation_test.cpp` labels the four corners of the logical frame and
checks, for each quarter turn, where each label lands on the physical drawable — once through the
rectangle transform and once through the presentation UVs — and that both agree.  Expected corner
movement for a clockwise turn:

| rotation | TOP-LEFT | TOP-RIGHT | BOTTOM-LEFT | BOTTOM-RIGHT |
| --- | --- | --- | --- | --- |
| 0 | TL | TR | BL | BR |
| 90 | TR | BR | TL | BL |
| 180 | BR | BL | TR | TL |
| 270 | BL | TL | BR | TR |

Cases exercised: landscape/landscape (the captured shape) at 0 and 180, landscape/portrait at 90 and
270 (the shape §3.1 fixes), portrait/landscape, exact-size, and a letterboxed 4:3 frame on a
portrait drawable.  The test also checks that every UV row is a rotation (determinant +0.25), that
90 and 270 are different turns, that an offscreen target maps by the Y flip alone, and that the
rotation source names what decided it.

Normal landscape and reverse landscape are both "landscape" and are **not** the same orientation:
the 0 and 180 rows above differ in every corner.  The renderer treats both as "the drawable is
already oriented" (rotation 0) because Android turns the SurfaceView for both — the test proves the
0 and 180 mappings differ, so if the surface ever arrives unrotated at 180 the picture is wrong in a
way a corner-labelled pattern would show at once.  That is why §7 keeps the pattern.

The calibration pattern is a test fixture only: nothing draws it in the game.

## 6. Manifest

**Unchanged.**  `android:screenOrientation="landscape"` stays on both game activities.

- Nothing in this phase showed that reverse landscape is wanted.  `sensorLandscape` would let the
  window flip 180 degrees; the renderer's rotation stays 0 in both directions, and SDL normalises
  touch against the window, so the change would be safe in principle — but it is a behaviour change
  with no defect behind it, and it would need a device run to confirm the compositor and the touch
  path agree at 180 degrees.
- The manifest is not a guarantee on Android 12L+ large screens, which may ignore it.  That is
  exactly why the renderer must handle a swapped drawable (§3.1) rather than assume landscape.
- Immersive fullscreen (`hideSystemUI`) and the lifecycle are untouched.  The activity keeps
  handling the rotation in place (`configChanges`), so the surface is not recreated.

## 7. Instrumentation added

Android (`NativeActivity.logOrientation`, at create and on every configuration change):

```
orientation@create requested=…(getRequestedOrientation) configured=…(Configuration.orientation)
  display_rotation=…(Display.getRotation) natural=…x…(Display.Mode physical)
```

Native (`GlesDevice9`, once per changed tuple):

```
GlesDevice9: surface logical=WxH window_points=WxH sdl_drawable=WxH egl_drawable=WxH
  display_natural=D display_current=D display_rotation=R surface_rotation=S
  rotation_source=… surface_generation=N
```

Each value names its source.  `display_natural`/`display_current` are SDL's two orientation enums in
degrees; `rotation_source` says whether the drawable already matched, the display delta decided, or
the fallback was used.  Together the two lines separate an Android-side turn from a renderer-side
one: if `requested` is landscape but `configured`/`egl_drawable` is portrait, Android ignored the
request and the renderer must turn; if both are landscape and `surface_rotation` is 0, the picture is
Android's to orient.

## 8. Input

`fingerToGame` (`SdlTouchGesture.cpp:510-528`) multiplies SDL's normalised `tfinger.x/y` by the
logical display size.  SDL normalises against the **window**, which is in the display's current
orientation, so when the renderer applies no turn (every landscape case) the mapping already matches
the picture.

When `SurfaceRotation != 0` — a portrait drawable of a landscape frame — the picture is turned by the
present and the touch mapping is not: taps would be rotated relative to the image.  That case is
today unplayable for a different reason (the image was unrotated, §3.1); after §3.1 the image is
upright and the touch offset becomes visible.  No input code was changed: an input transform is a
control-semantics change, it needs a device to verify, and the right fix for that configuration is
for Android to honour the landscape lock.  Recorded as risk R11.

## 9. Verification state

| Claim | State |
| --- | --- |
| The direct path bypassed the rotation for a swapped drawable | **Proven by reading** the condition and its own comment. |
| The UV table was a reflection | **Proven by arithmetic** (determinant sign) against the framebuffer convention, which the 2D vertex shader and the blit path both state. |
| The corrected table is a rotation for all four turns | **Statically reviewed** by the calibration test's derivation; the test itself has not been compiled or run. |
| The captured picture was wrong because of either defect | **Not established.** The capture's numbers give rotation 0, where neither defect applies to the present. |
| The picture is upright on a phone | **Not verified.** No device, emulator or build was available, and this phase may not build or run one. |
| Touch matches the picture when the renderer turns | **Known not to**, §8. |

## 10. Tests written, not executed

- `GeneralsMD/Code/Tests/gles_orientation_test.cpp` — new; the four-corner calibration above.
- `GeneralsMD/Code/Tests/run_gles_orientation_test.sh` — new; compiles the test with
  `-Wall -Wextra -Werror` and pins the single authority, the log fields, the direct-path guard and
  the landscape manifest.  The pins were exercised by reading (all pass); the compile was not run.
- `GeneralsMD/Code/Tests/gles_surface_test.cpp` — `test_presentation_uv` corrected to the
  non-reflected convention.
- `GeneralsMD/Code/Tests/run_gles_surface_test.sh` — the stale `surface_identity(depthSurface)` pin
  from RAW 02 is replaced by the current depth-key pins, and the UV/rotation pins are added.  That
  script runs in `build-android-gles.yml`, so the stale pin would have failed the next GLES build.
- `GeneralsMD/Code/CMakeLists.txt` — `gles_orientation_selfcheck` target, `add_test`ed.

## 11. Not available in this environment

- Any Android display information beyond the capture's four numbers: the activity's requested and
  actual orientation, the panel's natural size, `dumpsys display` / `wm size` output.
- A build, a test run, an emulator or a device.
- The device's `Options.ini`, so the logical 800x600 is known but the resolution decision behind it
  is not (RAW 04).

---

## 12. Phase record

1. **Original problem.** The capture showed `display_rotation=90` with `surface_rotation=0`, and
   the question was whether the renderer was missing a turn — or whether a turn was being applied
   where it must not be.
2. **Root cause confirmed from source.** Two defects, both proven from the code: (a) `Back_Target`
   chose the direct default-framebuffer path by comparing the *rotated canvas* with the logical
   size, so a portrait drawable of a landscape frame took the direct path and was presented
   unrotated — the function's own comment already forbade it; (b) `Gles_Rotation_Uv` had one sign
   inverted in all four turns (determinant −0.25), so the offscreen present was a reflection, not a
   rotation (`§3`). `surface_rotation=0` itself is correct for the captured geometry (`§1`, `§4`).
3. **Changes made.** The rotation test now precedes the direct-path decision; the presentation UV
   table is a rotation; one rotation authority (`Gles_Rotation_Source`) with its name logged; the
   Android side logs its own orientation contract so the two logs can be read together (`§3`,
   `§4`, `§7`).
4. **Files modified.** `GlesViewport.h`, `GlesDevice9.cpp`, `NativeActivity.java` (logging only),
   `Tests/gles_orientation_test.cpp` (new), `Tests/run_gles_orientation_test.sh` (new),
   `Tests/gles_surface_test.cpp` (corrected UV expectations), `Tests/run_gles_surface_test.sh`,
   `docs/gles/repair/RAW-03-ORIENTATION.md`.
5. **Files deliberately left unchanged.** `AndroidManifest.xml` keeps `screenOrientation`
   `landscape` (`§6`); the touch mapping (`fingerToGame`) is not given a rotation — a
   control-semantics change that needs a device (R11); the camera and UI layout are untouched.
6. **Static verification performed.** The four-corner arithmetic checked by hand and encoded in the
   test; every hunk read back; the runner's source pins executed against HEAD (`§5`, `§9`).
7. **Tests added but not executed.** `gles_orientation_test.cpp` — four corner labels through four
   quarter turns, through both the rectangle transform and the presentation UVs — and its runner.
8. **Device-only verification required.** That a landscape window reports
   `rotation_source=drawable_matches_logical` with an upright picture, and that a forced portrait
   drawable is turned rather than drawn sideways (`§8`, `§11`).
9. **Items that could not be completed.** No device, so neither the upright picture nor the
   portrait-drawable path was observed. The input offset in that configuration is documented and
   deliberately not fixed here.
10. **Known regressions or remaining risks.** R10 (the corrected UV convention assumes the offscreen
    colour texture's v=1 is the logical top), R11 (taps are not rotated with the picture), R12
    (Android 12L+ may ignore the landscape lock).
11. **Commit SHA.** `d86ac89` — `fix(gles): synchronize Android and GLES orientation`.

Status: **STATICALLY_REVIEWED**.
