# GLES framebuffer, depth/stencil and display-coordinate audit — RAW 8.4

Branch: `Kilo/dist-code-link-fix`
Device under test: Qualcomm Adreno 810, OpenGL ES 3.2, SDL3 Android, renderer `GlesDevice9`.
This phase is deliberately an audit plus a small set of fixes for defects that can be shown from the
code. It does **not** claim that the Adreno 810 now draws correctly: no device frame was produced
during this work, and a successful device initialization, `ENGINE_READY`, `MAIN_LOOP`, or first draw
is not evidence of a correct picture.

## 1. What the reported sizes actually mean

The four sizes in the device capture come from four different spaces. They are not four disagreeing
measurements of one buffer.

| Reported value | Source in this branch | Space and role |
|---|---|---|
| `1920x1080` | `TheGlobalData->m_xResolution/m_yResolution` -> `WW3D::Set_Render_Device` -> `D3DPRESENT_PARAMETERS::BackBufferWidth/Height`; `GlesDevice9::FrameWidth/FrameHeight`; `DepthStencil` image | Logical D3D9 back buffer. The depth surface is its size, and a full D3D9 viewport is this size. It is **not** the Android drawable when the launcher selected a fixed render size. |
| `2640x1200` | `SdlGameEngine::createWindowAndroid` takes `SDL_GetDisplayBounds(SDL_GetPrimaryDisplay())`; `Report_Frame_Target` reads `SDL_GetWindowSize` | SDL window size in screen coordinates ("points"). On Android SDL created the window at the panel bounds; this is not the GL drawable's pixel size. |
| `2390x1077` | `SDL_GetWindowSizeInPixels` in `GlesDevice9::Update_Surface_Dimensions` | The actual GL drawable/default-framebuffer pixels after Android insets/density. The old diagnostic labelled its `GL_VIEWPORT` query simply `viewport=...`; before the first draw GL's default viewport is the drawable, which is why `2390x1077` appeared beside logical `1920x1080`. It was not the engine's D3D9 viewport. |
| `512x512` | A render-target texture's `PosixImage`; `Bind_Target` sets `FrameWidth/Height` to 512 and `GlesResources::Framebuffer` attaches a private depth at 512x512 | A render-to-texture pass, not the back buffer. Its D3D9 viewport is 512x512 and its depth attachment must be 512x512, not the 1920x1080 back-buffer depth. |

The corrected diagnostic now names every space:

```
GlesDevice9: frame target logical=1920x1080 window_points=2640x1200 drawable_pixels=2390x1077
  rotation=0 target=backbuffer_fbo target_pixels=1920x1080 target_content=0,0,1920,1080
  d3d_viewport=0,0,1920,1080 gl_viewport=0,0,1920,1080
  depth_surface=1920x1080/0x... default_rgba=5/6/5/0
```

For a back-buffer FBO the target is 1920x1080 and the present blit scales/letterboxes it to
2390x1077. If the back-buffer FBO cannot be made (for example a rotated surface, or a GL failure),
the direct path places the same logical frame in the drawable at `target_content=238,0,1914,1077`:
a 16:9 frame on a 2390x1077 drawable, with 238-pixel side bars.

## 2. Findings

### F-8.4-01 — Viewport, scissor and clear rectangles used logical coordinates on a drawable target

- **Exact source:** `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`,
  `GlesDevice9::Apply_State` (formerly around line 915), `GlesDevice9::Apply_Scissor_State` (around
  line 883), `GlesDevice9::Clear` (the per-rectangle loop), and `Viewport_With_Rotation` /
  `Scissor_With_Rotation`.
- **Actual behavior before the change:** the GL viewport was passed the D3D9 viewport in logical
  pixels, then Y-flipped with `FrameHeight`. Scissor and per-rectangle clears were also passed in
  logical pixels. When the active target was the default framebuffer and `DrawableWidth/Height`
  differed from `FrameWidth/Height`, GL clipped the logical viewport at the top-left of the
  drawable, and the scissor used the wrong height for its Y conversion.
- **Expected D3D9 behavior:** the viewport and scissor are relative to the active render target. A
  1920x1080 logical target presented into a 2390x1077 drawable must be scaled/letterboxed as one
  frame, and its scissor and clear rectangles must move with it.
- **Why it can cause the observed defect:** menus and 2D UI are drawn with a full-screen or
  sub-rectangle viewport. A logical viewport on a wider drawable leaves the upper-left region only,
  so menu panels, text and backgrounds are cropped or offset; the wrong `FrameHeight` also puts
  bottom-anchored UI at the wrong Y.
- **Evidence and confidence:** code path is direct: `Back_Target()` returns 0 for a rotated or
  failed FBO, and the direct path did no mapping. High confidence for the coordinate error; the
  exact amount of the Adreno frame's crop was not captured.
- **Proposed correction (implemented):** added `GlesViewport.h` with pure `Gles_Fit_Rect`,
  `Gles_Scale_Rect` and `Gles_Flip_Rect_Y`; `GlesDevice9::Set_Target_Geometry` records
  `TargetWidth/Height` and `TargetPlacement`; `Apply_State`, `Apply_Scissor_State` and `Clear` map
  logical rectangles into that placement before the Y flip/rotation. `Viewport_With_Rotation` and
  `Scissor_With_Rotation` now use the actual target height/width, not the logical size.
- **Regression risk:** low for FBO targets (placement is the full target, so the mapping is the
  identity). Medium for the direct fallback: it now scales/letterboxes instead of cropping. A
  sub-viewport still maps proportionally; a scissor rectangle is clamped to the logical target
  first, preserving D3D9 clipping.

### F-8.4-02 — The old “viewport” was the GL default viewport, not the D3D9 viewport

- **Exact source:** `GlesDevice9::Report_Frame_Target`, called at device creation and after Present.
- **Actual behavior:** the function queried `GL_VIEWPORT` and printed it as `viewport`, beside
  `window=` and `drawable=`. At device creation no `Bind_Target`/`Apply_State` has run, so
  `GL_VIEWPORT` is GL's default: the full drawable (2390x1077). The D3D9 viewport (`Viewport`,
  normally 1920x1080 after `SetRenderTarget`) was not printed. The line therefore made a correct
  logical target look like a 2390x1077 viewport.
- **Expected D3D9 behavior:** D3D9's viewport is in logical render-target pixels; the drawable's
  default viewport is an implementation detail and must not be used as the engine viewport.
- **Why it can cause the observed defect:** it is a diagnostic defect, not a rendering defect. It
  sent this investigation after a viewport mismatch that did not exist, while the real target/FBO
  dimensions were hidden.
- **Evidence and confidence:** `Gles_Create_Frame` calls `Report_Frame_Target` before any draw;
  `Apply_State` is the only place the D3D9 viewport reaches GL. High confidence.
- **Proposed correction (implemented):** the line now prints `logical`, `window_points`,
  `drawable_pixels`, `target`, `target_pixels`, `target_content`, `d3d_viewport`,
  `gl_viewport` and `depth_surface` separately. A warning is emitted only when the full D3D9
  viewport is outside its target, or when a full-frame GL viewport does not equal the target
  placement.
- **Regression risk:** none to rendering; diagnostics are opt-in or one line per distinct
  combination. The existing `ZH_GLES_DIAGNOSTICS` record still reports the D3D9 viewport.

### F-8.4-03 — Letterbox bars retained the previous frame

- **Exact source:** `GlesDevice9::Present`, the `presentTarget != 0` branch; `Make_Default_Opaque`.
- **Actual behavior:** Present computed a fitted destination rectangle (or accepted `dest`) and
  blitted only that rectangle. The default framebuffer was not cleared before the blit.
  `Make_Default_Opaque` clears only the alpha channel (`ColorMask(false,false,false,true)`), so RGB
  in the bars remained whatever the previous swap left there. The old comment claimed every pixel
  was written, which is false whenever the source aspect does not fill the drawable.
- **Expected D3D9 behavior:** a present replaces the whole presented surface; letterbox bars are
  black and cannot contain stale pixels.
- **Why it can cause the observed defect:** on a 2390x1077 drawable with a 1920x1080 frame there are
  about 238 pixels of bar on each side. Menus that change between frames, or a previous scene, leave
  ghost columns/trails in those bars; this reads as corrupted graphics or a partially refreshed
  menu.
- **Evidence and confidence:** arithmetic from `Gles_Fit_Rect(1920,1080,2390,1077)` is
  `238,0,1914,1077`; the code path and the missing clear are direct. High confidence.
- **Proposed correction (implemented):** `Clear_Default_Colour` clears the default framebuffer to
  black with color writes and scissor opened, before the scaled blit. `Present` uses the same
  integer fit rule as the direct target geometry and uses the recorded back-target size for the
  source Y flip.
- **Regression risk:** low. It adds one full-drawable color clear on the scaled-present path; the
  full-frame direct path is unchanged. A caller-supplied `dest` smaller than the drawable now gets
  black around it, which is the expected letterbox rather than stale pixels.

### F-8.4-04 — A surface reset kept a deleted frame target and stale target state

- **Exact source:** `GlesDevice9::Reset`, `GlesDevice9::Release_Back_Target`.
- **Actual behavior:** `Reset` re-created the back buffer/depth, freed the back target, and reset
  `Viewport`, but did not clear `FrameBackTarget`, `FrameBackTargetKnown`, `BackTargetHasStencil`
  or the new target geometry. `Release_Back_Target` also left `BackTargetHasStencil` unchanged.
  If the surface was lost/resized between a back-buffer draw and Present, Present could blit a GL
  framebuffer name that belonged to the old context/surface, or describe the new frame with the old
  target's dimensions.
- **Expected D3D9 behavior:** a reset invalidates the old swap chain and its implicit depth/stencil
  storage; no draw or present may reference them afterwards. D3D9 also resets the viewport to the
  new back buffer.
- **Why it can cause the observed defect:** resize/rotation/background-resume is exactly when
  Android recreates the EGL surface. A stale target produces a black or corrupted frame after
  resume, and stale backing dimensions can crop the first frames after a resize.
- **Evidence and confidence:** `Reset` destructively recreates surfaces; the missing assignments
  are visible in the function. High confidence for stale state; whether the Adreno capture included
  a reset was not recorded.
- **Proposed correction (implemented):** `Reset` clears `FrameBackTarget`/`Known`, resets the
  full-target scissor, clears `BackTargetHasStencil`, clears the reported signature, and sets the
  target geometry from the new drawable. `Release_Back_Target` clears the stencil flag.
- **Regression risk:** low. It only removes references to storage that no longer exists and chooses
  the correct new full-target scissor. A reset still leaves the engine in the same draw state except
  for the D3D9-mandated viewport/scissor reset.

### F-8.4-05 — D24X8 was attached as packed depth/stencil

- **Exact source:** `GlesResources::Framebuffer`, depth attachment selection.
- **Actual behavior before the change:** `stencil` was true for `D3DFMT_D24S8 || D3DFMT_D24X8` and
  `GL_DEPTH24_STENCIL8` was attached for both. D3DFMT_D24X8 has 24 depth bits and **no** stencil.
- **Expected D3D9 behavior:** a D24X8 depth surface has no stencil; stencil state must not write or
  test through it.
- **Why it can cause the observed defect:** stale stencil values in the extra 8 bits can make
  subsequent stencil-tested draws disappear or appear in the wrong place, especially after a target
  transition. It is not the black-screen cause by itself, but it is a real compatibility mismatch.
- **Evidence and confidence:** D3D9 format table and `PosixDevice9Resources` already use
  `D24S8/D24X4S4/D15S1` as the stencil formats. High confidence.
- **Proposed correction (implemented):** stencil is now true only for `D24S8`, `D24X4S4` and
  `D15S1`; D24X8 gets `GL_DEPTH_COMPONENT24`/`GL_DEPTH_ATTACHMENT`. The framebuffer completeness
  line names `depth-only` or `with-stencil`.
- **Regression risk:** low. Targets that genuinely use stencil keep the packed attachment; D24X8
  targets lose a stencil buffer they never had in D3D9.

### F-8.4-06 — A target's private depth is the target's size (verified)

- **Exact source:** `GlesResources::Framebuffer`, `GlesDevice9::Bind_Target` (`depthCreated`,
  `borrowDepth`).
- **Actual behavior:** when the passed depth surface's dimensions do not match the colour target,
  `Framebuffer` declines the borrow and creates `GL_DEPTH_COMPONENT*` storage at the colour target's
  `width x height`. The 512x512 offscreen target therefore has a 512x512 depth attachment, not the
  1920x1080 back-buffer depth. `Bind_Target` clears that new depth to 1.0 before the first draw.
- **Expected D3D9 behavior:** a render target and its depth/stencil surface must have matching
  dimensions; a mismatched depth surface is not usable for the target.
- **Why it matters:** an FBO whose depth attachment is 1920x1080 and colour attachment is 512x512 is
  incomplete or mis-sized on real drivers. The old implementation already declined the borrow, but
  there was no explicit colour-size check and no success diagnostic.
- **Evidence and confidence:** code path and the new host test (`GlesResources: target 8x8 uses a
  16x16 depth surface; a private 8x8 depth buffer replaces it`) show the private depth dimensions.
  High confidence that the renderer uses a 512 depth for the 512 target.
- **Proposed correction (implemented):** refuse a colour image whose own dimensions differ from the
  requested target size; keep the existing private-depth fallback; log the private depth and the
  completeness result. This does not change a correct back-buffer target.
- **Regression risk:** low. A caller that passed inconsistent dimensions was already producing an
  incomplete/misrendered target; it is now refused early with a named reason.

### F-8.4-07 — Rotation is inferred as only 0 or 90 degrees, and from the primary display

- **Exact source:** `GlesDevice9::Update_Surface_Dimensions`.
- **Actual behavior:** when the display bounds orientation differs from the drawable orientation it
  sets `SurfaceRotation = 90`; otherwise 0. It cannot distinguish a 90-degree and a 270-degree
  rotation. It queries `SDL_GetPrimaryDisplay`, not necessarily the window's display. If the bounds
  query fails, the previous rotation was retained.
- **Expected D3D9 behavior:** the back buffer is presented upright in the window's current
  orientation; the viewport/scissor transform must match the drawable exactly.
- **Why it can cause the observed defect:** if a device/window is rotated 270 degrees, the picture is
  180 degrees wrong; a preceding display's rotation can persist across a surface change. On the
  observed device the manifest is locked to landscape, so the drawable and bounds are both
  landscape and the rotation is normally 0.
- **Evidence and confidence:** the branch logic is explicit and cannot produce 180/270. Medium
  confidence that this affected the Adreno capture; high confidence that the detection is
  incomplete.
- **Proposed correction (partial, implemented):** failed display bounds now clear the rotation to 0
  rather than keeping an earlier display's value. The target geometry and Y flip now use the actual
  target dimensions. A complete fix should query SDL's current display orientation (or the window's
  display) and cover 180/270; that API was not present in the vendored SDL headers available in this
  workspace, so it is left as a device-verification item rather than guessed.
- **Regression risk:** low for the current landscape-only manifest. A future orientation change
  needs a real 90/180/270 test; changing rotation without a device capture could double-rotate an
  already-oriented SDL surface.

### F-8.4-08 — RGB565 default framebuffer vs RGBA8888 render target (configuration, not a fixable hardcode)

- **Exact source:** SDL's EGL window configuration (`GlesContext`/`SdlGameEngine`); `Back_Target`
  creates `GL_RGBA8` color textures; `Report_Frame_Target` queries `default_rgba`.
- **Actual behavior:** the SDL/EGL default framebuffer reports 5/6/5 RGB (no alpha), while the
  offscreen back target is RGBA8. The present blit converts RGBA8 to RGB565. The engine's logical
  format is X8R8G8B8.
- **Expected D3D9 behavior:** an X8R8G8B8 back buffer. Android's window configuration belongs to
  SDL/EGL, not to this renderer; forcing an RGBA8 EGL config would mean creating a second EGL
  surface, which the GLES design explicitly forbids.
- **Why it can cause the observed defect:** RGB565 explains color banding or slight tinting, but not
  black screens or corrupted geometry. It must not be “fixed” by hardcoding a format that the
  chosen EGL config does not provide.
- **Evidence and confidence:** the capture reports RGB565 and the code's `GL_RED_BITS` query
  confirms the default framebuffer; `Back_Target` uses `GL_RGBA8`. High confidence in the format
  difference, high confidence it is not the primary geometry defect.
- **Proposed correction (implemented as diagnostics):** the frame-target line reports
  `default_rgba` and the target kind/pixels. No format is forced and no shader conversion was added.
- **Regression risk:** none from the audit. Any future attempt to change the EGL config must be
  tested on the Adreno device and against the SDL window lifecycle; it is intentionally not done
  here.

### F-8.4-09 — Back-buffer draws use the back target's depth, not an explicitly bound depth surface

- **Exact source:** `GlesDevice9::Bind_Target`, the `colour == BackBuffer` branch.
- **Actual behavior:** the branch calls `Back_Target()` and uses `BackTargetDepth`; it does not
  consult `DepthStencil`. Custom render targets do consult `DepthStencil`.
- **Expected D3D9 behavior:** the current depth/stencil surface is independent of render target 0;
  a `SetDepthStencilSurface` before a back-buffer draw should be used.
- **Why it matters:** an engine path that binds a custom depth surface to the back buffer would
  silently test against the implicit back-buffer depth instead. No such path was observed in the
  Android capture or in the W3DDisplay initialization, so this is recorded as an open risk, not a
  confirmed cause.
- **Evidence and confidence:** code path is direct; engine usage of a non-implicit back-buffer depth
  was not found in this audit. Medium confidence that it can occur.
- **Proposed correction:** not changed in this phase. A safe follow-up is to attach the bound depth
  to the back target (or refuse/rebuild with a diagnostic) when `DepthStencil != DepthSurface`,
  with a device regression test. Changing it now without an observed caller would add an untested
  FBO rebuild path.
- **Regression risk of leaving it:** low for the current engine; medium if a future renderer path
  binds custom depth to the back buffer.

## 3. What was not changed

- No shader generation, shader translation, cache key, linking, or uniform binding was changed.
- No FVF/vertex declaration, primitive, texture, blending, depth-test, stencil-test, culling,
  fog or texture-stage translation was changed. Those were audited in prior phases and are outside
  this framebuffer/coordinate phase.
- No second EGL context/surface, no SDL_GPU path, and no Vulkan object was introduced.
- FBO color formats remain `GL_RGBA8`; the default framebuffer format is SDL's choice.

## 4. Host verification performed

All commands run in this workspace:

```
bash GeneralsMD/Code/Tests/run_gles_validation_test.sh   # 203 checks across 12 scenes
bash GeneralsMD/Code/Tests/run_gles_texture_levels_test.sh # 55 checks
bash GeneralsMD/Code/Tests/run_gles_architecture_test.sh   # source/link boundary checks
# plus the remaining run_gles_*.sh suites
```

New checks in `gles_validation_test.cpp`:

- `Gles_Fit_Rect(1920, 1080, 2390, 1077)` is `238,0,1914,1077`; a full logical viewport maps to
  that placement; a 512x512 target maps one-to-one; a top-left rectangle flips to GL's bottom-left;
  a zero-sized frame does not divide by zero.
- D24X8 attaches `GL_DEPTH_ATTACHMENT` with `GL_DEPTH_COMPONENT24`, while D24S8 attaches
  `GL_DEPTH_STENCIL_ATTACHMENT` with `GL_DEPTH24_STENCIL8`.
- An 8x8 colour target paired with a 16x16 depth surface creates a private 8x8 depth buffer.

These are host tests. They do not prove an Adreno 810 frame. `glslangValidator` was not installed
in this container, so the generated scene GLSL compile check was skipped, as in prior phases. The
Android NDK was not available locally; the GLES CI build is the compile/link gate.

## 5. Device verification still required

Run the existing diagnostic capture and compare the new line with the expected geometry:

```
adb shell am start -n com.ports.zerohourreforged/.NativeActivity \
  --ez gles_diagnostics true --ei gles_diagnostics_frames 60
adb logcat -d | grep -E 'GlesDevice9: frame target|GlesResources: framebuffer|GlesDevice9: logical'
```

Acceptance for this phase:

1. On a 1920x1080 logical render size and a 2390x1077 drawable, the line reports
   `target=backbuffer_fbo`, `target_pixels=1920x1080`, `d3d_viewport=0,0,1920,1080`,
   `gl_viewport=0,0,1920,1080`, and `depth_surface=1920x1080`.
2. The bars on both sides are black every frame, including after a menu transition.
3. A 512x512 render-to-texture pass reports `depth_surface=1920x1080` as the engine surface but
   the framebuffer completeness line says `private-depth`; no incomplete framebuffer is logged and
   the pass draws its own 512x512 content.
4. Resize/background-resume does not log a GL error at present and the next frame retains the
   target kind and dimensions.
5. Rotation/insets: if the device is rotated or the drawable changes, `target_content` and the
   presented bars stay consistent and the image is upright. A 270-degree case remains the open
   item named in F-8.4-07.

Until those device checks pass, the renderer is not declared fixed. The code-level corrections
above remove the confirmed coordinate, letterbox, reset and depth-format mismatches; they do not
replace a captured frame.
