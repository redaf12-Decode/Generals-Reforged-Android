# Android display geometry, rotation, viewport and presentation audit — RAW 10

Branch: `Kilo/dist-code-link-fix`
Device evidence: Qualcomm Adreno 810, OpenGL ES 3.2, SDL3 Android, `GlesDevice9`.
This is a root-cause and implementation record. A successful build, `ENGINE_READY`, `MAIN_LOOP` or a
first draw is not evidence that the picture is correct. The renderer remains unqualified until an
Adreno capture shows the menu, text and world at the four orientations and after a surface recreation.

## 1. The observed values are five different coordinate spaces

| Value | Authoritative source in this branch | Space |
| --- | --- | --- |
| `2640x1200` logical | `D3DPRESENT_PARAMETERS::BackBufferWidth/Height` -> `GlesDevice9::FrameWidth/Height` | Engine's logical D3D9 target. It is not the Android surface. |
| `2640x1200` SDL window points | `SDL_GetWindowSize` | SDL's window coordinate space. On Android SDL may still hold the display-bounds size while the surface has a different pixel size. |
| `2390x1077` Android window pixels | `SDLSurface.surfaceChanged` / `Android_SurfaceWidth/Height`, and the actual EGL drawable | The surface the compositor is showing. |
| `2390x1077` GL viewport | `glGetIntegerv(GL_VIEWPORT)` before the engine sets a viewport, and the actual EGL drawable | GL drawable pixels. This is the only value a GLES viewport may use. |
| `1200x2640` target | `GlesDevice9::Set_Target_Geometry` after `Drawable_Rotated` | A **derived** canvas, not a measured surface. It is only valid if the drawable really is the size the rotation maths assumed. |

`drawable_pixels=2640x1200` in the diagnostic is therefore not a second measurement of the Android
surface. It is the value cached from `SDL_GetWindowSizeInPixels` (or the display-bound fallback) and
it contradicts the actual `GL_VIEWPORT`. Treating it as the drawable is the first defect.

## 2. Root causes

### G-10-01 — Rotation is applied twice: display rotation is not surface rotation

`GlesDevice9::Update_Surface_Dimensions` computes:

```text
SurfaceRotation = currentDisplayOrientation - naturalDisplayOrientation
```

On the reported device the panel's natural orientation is portrait and the current orientation is
landscape, so this returns `270`. Android has already given the app a landscape SurfaceView
(`2390x1077`; the GL viewport is `2390x1077`). The engine then rotates that already-oriented surface
again:

```text
2640x1200 logical
+ 270-degree transform
= 1200x2640 target canvas
```

That is the reported `target_pixels=1200x2640`; it is not the drawable. The D3D viewport stays
`2640x1200`, so the target, viewport, depth surface and GL drawable describe four incompatible
rectangles. The repeated warning is a direct consequence.

The correct rule is: **rotation is the difference between the logical target orientation and the
drawable orientation, not the display's natural-to-current delta.** If both the logical frame and
the drawable are landscape, the surface is already rotated by Android and the effective rotation is
zero. A display delta is used only to choose 90 versus 270 when the drawable orientation genuinely
differs from the logical orientation.

### G-10-02 — SDL's window pixel size is trusted as the drawable size

`Update_Surface_Dimensions` calls `SDL_GetWindowSizeInPixels` and stores the result without checking
it against the actual EGL/GL drawable. On this device SDL reports `2640x1200` while the actual GL
viewport is `2390x1077`. The geometry code then allocates a target and computes a letterbox for a
surface that does not exist.

The GLES backend must use the EGL surface (`eglQuerySurface(EGL_WIDTH/EGL_HEIGHT)`) or the GL
drawable's default viewport as the authoritative drawable size. `SDL_GetWindowSize` is only the
window/point space and must never size a GL viewport.

### G-10-03 — The viewport is set twice, the second time without rotation

`GlesDevice9::Apply_State` does:

```cpp
Viewport_With_Rotation(vx, vy, vw, vh);
State.Viewport(vx, vy, vw, vh);
```

`Viewport_With_Rotation` already sets the rotated rectangle in `State`. The second call overwrites
it with the unrotated mapped rectangle. The cache may suppress or accept it depending on the
previous state, so the actual `GL_VIEWPORT` can be the mapped logical rectangle, the rotated one, or
the driver default. This is exactly the class of defect that produces a menu at the wrong offset or
a black frame while the draw is still submitted.

### G-10-04 — Target, depth, viewport and scissor are not derived from one geometry record

The target canvas is computed by `Set_Target_Geometry`; the viewport and scissor separately apply
`Map_Target_Rect` and `Gles_Rotate_Rect`; Present separately applies `Drawable_Rotated`; and the
depth surface is still the logical D3D9 size. A change in one path does not invalidate the others.
There is no surface generation or drawable-change check, so a resize/recreation can leave an FBO,
placement and viewport from the previous surface.

### G-10-05 — The direct path accepts an incompatible EGL depth buffer

`Default_Depth_Usable` checks the D3D depth format and the EGL depth/stencil bits, but not the
drawable size or rotation. A logical `2640x1200` D3D depth surface cannot be the storage of a
`2390x1077` EGL default framebuffer, and it cannot be the storage of a rotated `1200x2640` target.
The direct path must be used only when the EGL default framebuffer's geometry can represent the D3D
target. Otherwise the back-buffer FBO must own both colour and depth at the logical size.

### G-10-06 — A rotated offscreen frame has no presentation path

`Present` refuses an offscreen target when `SurfaceRotation != 0` because `glBlitFramebuffer` cannot
rotate. That is honest, but it means a rotated surface with a custom depth surface cannot present at
all. The correction is a rotated full-target composition from the FBO colour texture into the
default framebuffer, with the same fitted destination rectangle and black bars.

### G-10-08 — A rotated viewport rectangle does not rotate the picture

The old direct path set a rotated viewport on the default framebuffer and called that "rotated
rendering". A viewport only moves and scales NDC; it has no rotation term. A 90-degree target
therefore received an unrotated image inside a rectangle with its width and height swapped. The
only correct direct-to-window rotation is a vertex/projection transform or an offscreen composition.
This branch uses the offscreen composition: a rotated surface always renders into the logical FBO
and `Present_Rotated` turns the texture with a full 2x2 UV matrix.

### G-10-07 — The diagnostic reports cached values and warns before a draw

`Report_Frame_Target` prints `DrawableWidth/Height` (the cached SDL value), not the queried EGL
surface, and compares the default `GL_VIEWPORT` with the target placement before any draw has set
the engine viewport. On startup that produces a warning that is not a rendering error. The
diagnostic must label and print the actual SDL window size, actual SDL pixel size, actual EGL
surface, actual GL viewport, target, placement, depth and present rectangles separately, and only
validate the full-frame viewport after `Apply_State` has run.

## 3. Reference inspection

The requested reference,
`https://github.com/louay0khaled/zero-hour-reforged-android-mod`, is not publicly resolvable:
GitHub returns 404 and the repository search returns no result. No code was copied or transplanted
from it.

The public `MYSOREZ/GeneralsZH-Android-Port` reference was inspected as a secondary technical
reference only. It sizes its SDL window from `SDL_GetWindowSizeInPixels` and does not apply a
display natural-to-current rotation to the game's GL viewport; it relies on SDL/Android for the
surface orientation. That is consistent with G-10-01. Its D3D8/DXVK architecture is not imported.

## 4. Implementation in this branch

1. `GlesViewport.h` now owns `Gles_Surface_Rotation`, `Gles_Rotated_Canvas`,
   `Gles_Target_Geometry`, `Gles_Map_Rect_To_Target` and `Gles_Rotation_Uv`. The target canvas,
   fitted placement, viewport/scissor rectangle and presentation UVs all come from that one header.
2. `GlesDevice9::Update_Surface_Dimensions` computes `SurfaceRotation` from the logical back buffer
   orientation versus the actual drawable orientation. `DisplayRotation` is stored and printed but
   never applied when the two orientations already agree.
3. `GlesContext::Create` queries the current EGL draw surface with
   `eglQuerySurface(EGL_WIDTH/EGL_HEIGHT)` and uses it as authoritative; `GL_VIEWPORT` is only a
   fallback and a disagreement is logged. `GlesContext::Refresh_Drawable_Size` re-queries EGL at
   frame boundaries. `SDL_GetWindowSizeInPixels` is retained only as `sdl_drawable` for the
   diagnostic.
4. A changed drawable size or effective rotation increments `SurfaceGeneration`, clears
   `ViewportApplied`, drops the back target and re-fits the target placement.
5. `Apply_State` now calls `State.Viewport` exactly once with `Target_Rect_To_GL(Map_Target_Rect(...))`.
   `Apply_Scissor_State`, `Clear` and `Clear_Default_Bars` use the same transform. The duplicate
   `Viewport_With_Rotation` and `Scissor_With_Rotation` paths are gone.
6. `Default_Depth_Usable` rejects the default framebuffer when the drawable size or rotation differs
   from the logical target, forcing the FBO path. A rotated surface always uses the FBO: a viewport
   rectangle cannot rotate NDC content, so the old "rotated viewport" direct path was not a
   rotation at all.
7. `Present` composes a rotated FBO through `Present_Rotated`, a GLES 3.10 full-target textured
   triangle with the same fitted placement and black bars. It no longer refuses the frame, and the
   presentation UVs are a full 2x2 rotation, not a diagonal scale.
8. `Report_Frame_Target` prints `backend`, logical, window points, `sdl_drawable`, `egl_drawable`,
   `display_rotation`, `surface_rotation`, `surface_generation`, target pixels/content, D3D and GL
   viewport, GL scissor, depth surface, default format and present source/destination rectangles.
   It validates the full-frame viewport only after `ViewportApplied`.
9. `gles_surface_test.cpp` covers 0/90/180/270, landscape/portrait, 4:3 and 16:9 placements, a
   rotated FBO UV transform, the reported 2640x1200/2390x1077 case and recreation equivalents.

## 5. What this phase does not claim

- It does not claim the Adreno 810 now renders correctly; no device capture was made.
- It does not claim Vulkan is fixed. Vulkan has no device runtime evidence here.
- It does not change engine shaders or the D3D9 API surface.


## 6. Verification status

Host checks: `bash GeneralsMD/Code/Tests/run_gles_surface_test.sh` passes all 71 pure checks and the
source assertions. The full `run_gles_*_test.sh` set passes.

Native Android CI: workflow `Build Android APK (native GLES)`, run
`46916726008` at commit `46bc984`, completed successfully. It configured the GLES CMake build,
compiled the native game library with the Android NDK, ran the GLES/Vulkan host tests and the
remaining GLES host tests, verified the native ELF, packaged the APK, verified it and uploaded it.
This proves the EGL query, the rotated presentation program and the test sources compile and link
for `arm64-v8a`; it does not prove pixels.

The expected device log after this change names the values instead of conflating them:

```text
GlesDevice9: surface logical=2640x1200 window=...x... sdl_drawable=...x... egl_drawable=2390x1077
             display_rotation=... surface_rotation=0 generation=...
GlesDevice9: logical back buffer and EGL drawable differ; the target is scaled/letterboxed
             2640x1200 -> 2390x1077 (target=2390x1077)
GlesDevice9: frame target backend=gles ... target=2390x1077 content=... d3d_viewport=0,0,2640,1200
             gl_viewport=10,0,2369,1077 ...
```

A device capture is still required to prove the menu, text and world are upright and unscaled at
each orientation and after a surface recreation. This document does not declare the renderer fixed.
