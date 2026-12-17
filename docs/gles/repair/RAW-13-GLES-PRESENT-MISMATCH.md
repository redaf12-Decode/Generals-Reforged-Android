# RAW 13 — the frame the surface cannot hold: direct present at a size mismatch

Companion to `RAW-12-GLES-PERF-TRACE-REMOVAL.md`, whose §4 left this out of scope.

## 1. The symptom, from the device's own log

```
GlesDevice9: backend=OpenGL ES frame_target logical=2640x1200 window_points=2640x1200
  sdl_drawable=2390x1077 egl_drawable=2390x1077 ... target=backbuffer_fbo target_id=3
  target_pixels=2640x1200
GlesDevice9: logical back buffer and EGL drawable differ; the target is scaled/letterboxed
  2640x1200 -> 2390x1077 (target=backbuffer_fbo)
```

The engine asks for a 2640x1200 back buffer. The window's surface is 2390x1077: the panel is
2640x1200, and Android's system bars and display cutout take the rest. `Back_Target` refused the
direct path because the two sizes differ, so every frame was drawn into a 2640x1200 FBO (30 %
more pixels than the surface has) and then copied to the drawable by a full-screen
`glBlitFramebuffer`. Two costs, one cause.

The same mismatch had a second effect that is a defect in its own right: the two present paths
disagreed about what to do with it. The direct path's placement fills the drawable
(`Gles_Target_Geometry`), while `Present`'s FBO path letterboxed the frame into it with
`Gles_Fit_Rect`. One frame, two pictures, chosen by which path the surface happened to take —
and a 10 px black bar on each side of every frame on the device above.

## 2. The rule

```cpp
// GlesViewport.h
inline bool Gles_Direct_Frame_Usable(unsigned logicalWidth, unsigned logicalHeight,
        unsigned drawableWidth, unsigned drawableHeight, unsigned rotation)
{
        if (rotation != 0 || logicalWidth == 0 || logicalHeight == 0
                || drawableWidth == 0 || drawableHeight == 0) {
                return false;
        }
        return drawableWidth <= logicalWidth && drawableHeight <= logicalHeight;
}
```

- A drawable **smaller** than the frame is the direct path. The viewport, scissor and clear
  already scale the logical frame into the target placement, so drawing straight into the
  drawable costs the drawable's pixels instead of a larger FBO plus a full-screen blit. This is
  the captured case: 2390x1077 instead of 2640x1200 + 2390x1077.
- A drawable **larger** than the frame keeps the offscreen target. A direct draw rasterizes
  every drawable pixel with the engine's shaders; a 1280x720 frame on a 2390x1077 surface is
  cheaper to draw small and blit up, which is the one case the copy pays for itself.
- A **rotated** surface keeps the offscreen target: a viewport rectangle cannot turn a picture.

`Back_Target` and `Default_Depth_Usable` both ask this one function, so the colour target and the
depth decision cannot disagree.

`Present`'s FBO path now fills the drawable when the engine passes no destination rectangle,
which is what the direct placement does and what the Vulkan backend's swapchain blit does.
`Gles_Fit_Rect` (the letterbox) is gone with its last caller.

## 3. What a mismatch changes elsewhere

Anything that names pixels of the back buffer must know the default framebuffer is the drawable,
not the logical frame:

| Site | Before | Now |
| --- | --- | --- |
| `GetRenderTargetData(BackBuffer, …)` | read `FrameWidth` x `FrameHeight` pixels from a smaller framebuffer | reads the drawable, nearest-samples it back to the surface (`GlesResources::Read_Default_Scaled_Into_Image`) |
| `GetFrontBufferData` | same | same |
| `Blit_To_Target` / `StretchRect` with a back-buffer side | blitted in surface pixels | each default-framebuffer side is scaled into the drawable's pixels (`Gles_Blit_Rect`), and the Y flip uses that side's own height |
| `Sample_Frame` | sampled a `FrameWidth` x `FrameHeight` grid | samples the target's real size (`TargetWidth` x `TargetHeight`) |
| `Report_Frame_Target` | "scaled/letterboxed" | "drawn across the whole drawable" |

The readback is the only place a mismatch costs CPU work, and it happens on a screenshot
(`DX8Wrapper::Read_Back_Frame`, `W3DDisplay`'s capture), not per frame. The smudge system's
copy-rects readback is compiled out (`USE_COPY_RECTS`) and its hardware probe answers "no" on
Linux, so it never reaches it.

## 4. Tests

- `run_gles_validation_test.sh` — `Test_Target_Geometry` now pins the fill rule
  (`Gles_Target_Geometry(2640, 1200, 2390, 1077, 0)` places the frame over the whole drawable),
  the five cases of `Gles_Direct_Frame_Usable`, and `Gles_Blit_Rect`'s scaling and identity.
  317 checks pass.
- `run_gles_orientation_test.sh` — the direct path must remain the else-branch of the rotation
  test and must ask `Gles_Direct_Frame_Usable`, not compare sizes itself.
- The rest of the GLES host suite (architecture, integration, forensics, buffer,
  resource_lifetime, terrain_render, texture_levels, state, capabilities, program_cache,
  shader_failure, surface, probe2d, surface_cache, draw_path_cost, stage_bindings,
  constant_cache, profiler) passes unchanged.

## 5. Status

`CI_VERIFIED` for the host suite; the picture is `IMPLEMENTED_NOT_TESTED` — no device ran this
change. The one thing to watch on a device is the difference between a stretched frame (this
change) and the 10 px bars it replaces: the aspect changes by 0.9 % on the captured geometry.

## 6. How to confirm on device

1. Run with `ZH_GLES_PROFILE=1` on the Adreno 810 and read the frame-target line: it must say
   `target=default target_id=0` with `target_pixels=2390x1077` for a 2640x1200 logical frame,
   and the line must now read "drawn across the whole drawable".
2. Confirm the picture reaches both screen edges with no black bars.
3. Compare the frame-time median/p95 and the present CPU span against the parent branch: the
   full-screen blit and the 30 % larger target are both gone.
4. Take a screenshot and check it is the frame, not a black rectangle: that is the scaled
   readback path.
