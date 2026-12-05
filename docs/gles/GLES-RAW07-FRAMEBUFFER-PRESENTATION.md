# GLES RAW 07 — Framebuffer and presentation pipeline

Audit and repair pass for the existing native GLES renderer.  This pass does not add a second
renderer and does not replace the D3D9 compatibility layer.  The SuperTuxKart files named in the
request are architectural references only; no STK renderer code is copied.

Base: `Kilo/dist-code-link-fix`, commit `e0f5218`.

## Verdict key

| Class | Meaning |
| --- | --- |
| **A** | Implemented and host-tested. |
| **B** | Implemented, host-tested at the rule/source level, not yet exercised on Android hardware. |
| **C** | Partially implemented; a concrete defect or missing branch was found. |
| **D** | Stub / not implemented. |
| **E** | Unsupported by design, with a named refusal. |
| **F** | Cannot be verified without a real EGL/GLES device or panel. |

The device-dependent part of every B is also **F** until captured on hardware.  No host test can
prove an EGLConfig, an FBO completeness result, a swap-chain alpha or a panel rotation.

## Dimension model

Five different numbers are now kept apart everywhere:

| Name | Owner | Meaning |
| --- | --- | --- |
| Logical back buffer | `D3DPRESENT_PARAMETERS::BackBufferWidth/Height` | D3D9 pixels the engine draws. |
| SDL window | `SDL_GetWindowSize` | Points, not pixels; diagnostics only. |
| SDL drawable | `SDL_GetWindowSizeInPixels` | SDL's pixel estimate; diagnostics and fallback. |
| EGL drawable | `eglQuerySurface(EGL_WIDTH/EGL_HEIGHT)` | Authoritative physical surface size. |
| Target canvas | `Gles_Target_Geometry` | EGL drawable with 90/270 axes swapped. |
| Placement | `Gles_Target_Geometry::Placement` | Fitted logical frame inside the target canvas. |

`GlesDevice9::Update_Surface_Dimensions` reads all of them, logs the tuple once per change, and
uses the EGL drawable when SDL disagrees.  `Gles_Surface_Rotation` is the one rotation authority;
viewport, scissor, clear and present take their answer from it.

## Findings

### F-01 — Back target was sized from the last render target, not the D3D9 back buffer

- **Class before:** C.  **After:** A/B.
- **Source:** `GlesDevice9::Back_Target` and `GlesDevice9::Default_Depth_Usable`.
- **Current:** the back target now reads `Parameters.BackBufferWidth/Height` into `backWidth` and
  `backHeight` and uses those for the colour texture, depth key, size check, FBO completeness and
  cache generation.  `Default_Depth_Usable` compares the EGL drawable with the same back-buffer
  dimensions.
- **Why it mattered:** `GetRenderTargetData(BackBuffer, ...)` and `StretchRect(BackBuffer, ...)`
  can run while `FrameWidth/Height` still name a custom render target.  The old code could build a
  back target at the custom target's size, or return a target made for another size.
- **Dependencies:** `Parameters`, `BackTargetWidth/Height`, `BackTargetGeneration`,
  `Resources::Depth_Renderbuffer`.
- **Tests:** `run_gles_surface_test.sh` source assertions; `run_gles_validation_test.sh` depth-key
  assertion; all resource/framebuffer host scenes.
- **Regression risk:** low.  The normal `Bind_Target(BackBuffer)` path already set `FrameWidth` to
  the same values, so only the cross-target readback/blit paths change.

### F-02 — Back target always used `GL_RGBA8`, ignoring the logical back-buffer format

- **Class before:** C.  **After:** A/B for A8/X8/R5G6B5; B for packed targets.
- **Source:** `GlesDevice9::Back_Target`; `GlesTexture.cpp`, `Gles_Target_Storage_Of`.
- **Current:** `Back_Target` normalizes `D3DFMT_UNKNOWN` to `X8R8G8B8` and asks
  `Gles_Target_Storage_Of` for the internal format, external format and type.  `R5G6B5` gets
  `GL_RGB565`, `A1R5G5B5` gets `GL_RGB5_A1`, `A4R4G4B4` gets `GL_RGBA4`, and 8888 formats get
  `GL_RGBA8`.  A format the GLES backend cannot store is a named refusal, not a silent RGBA8
  fallback.
- **Dependencies:** `Gles_Target_Storage_Of`, `Gles_Texture_Storage`, `GlesApi::TexImage2D`.
- **Tests:** `run_gles_texture_test.sh` (170 checks) now covers 8888, 565, 4444, 5551 and X
  variants; `run_gles_surface_test.sh` pins the call site.
- **Regression risk:** medium-low.  A 565 back buffer now really has 565 storage; the previous
  RGBA8 storage was a format change, not a rendering improvement.

### F-03 — A 565 logical back buffer could take the 8888 direct path

- **Class before:** C.  **After:** A/B.
- **Source:** `GlesDevice9::Back_Target`.
- **Current:** the direct default-framebuffer path requires `backFormat` to be `A8R8G8B8` or
  `X8R8G8B8`, in addition to `Gl.DefaultFramebufferRGBA8()`, an exact drawable size and usable
  depth.  A 565 logical back buffer always takes the offscreen target, even when the EGL default
  happens to be RGBA8.
- **Expected:** the D3D9 back buffer's channel widths and the presented channel widths are not
  silently upgraded or downgraded by the fallback.
- **Tests:** `run_gles_surface_test.sh` source assertion
  `backFormat == D3DFMT_A8R8G8B8 || backFormat == D3DFMT_X8R8G8B8`.
- **Regression risk:** low.  It costs one FBO for a 565 logical back buffer on an 8888 default;
  that is the price of preserving the requested format.

### F-04 — Default depth was accepted when it was merely "at least" as deep

- **Class before:** C.  **After:** A/B.
- **Source:** `GlesDevice9::Default_Depth_Usable`.
- **Current:** the EGL default depth bits must equal the D3D9 depth surface's required bits.  A
  `D16` surface no longer rides on a 24-bit default, and a `D24` surface no longer rides on a
  16-bit default.  Stencil still requires at least 8 bits when the surface has stencil.
- **Expected:** a custom depth surface's precision is not silently changed by the direct path.
- **Tests:** `run_gles_surface_test.sh` source assertion `Gl.DepthBits() != requiredDepth`.
- **Regression risk:** low.  Typical `D24S8` on a 24/8 EGLConfig keeps the direct path.

### F-05 — A missing EGL drawable silently fell back to an undefined default framebuffer

- **Class before:** C.  **After:** E (named refusal).
- **Source:** `GlesDevice9::Back_Target`.
- **Current:** when the rotated canvas has no positive size, `Back_Target` reports
  `the EGL drawable has no positive size` through `refusal` and returns 0.  `Bind_Target` turns
  that into a named draw/clear refusal instead of drawing into a target with no defined geometry.
- **Tests:** `run_gles_surface_test.sh` source assertion.
- **Regression risk:** low.  Startup already logs the missing drawable once; it now refuses the
  target rather than continuing with stale geometry.

### F-06 — Rotated present ignored the D3D9 source and destination rectangles

- **Class before:** C.  **After:** A/B.
- **Source:** `GlesDevice9::Present_Rotated`, `GlesDevice9::Present`; pure rules in
  `GlesViewport.h`.
- **Current:** the rotated shader path takes a top-left source rectangle and a GL bottom-left
  destination.  `Gles_Rotation_Uv_Rect` composes the quarter turn with the source crop; it returns
  exactly `Gles_Rotation_Uv` for a full source.  `Gles_Present_Destination` fits the source aspect
  into the rotated canvas when `dest` is null, or flips an explicit physical destination once.
  The whole default framebuffer is cleared before the shader writes, so bars and an explicit
  destination are defined.
- **Expected:** a source crop keeps its own corners and does not sample the whole FBO; an explicit
  destination is not silently replaced by the full-frame placement.
- **Dependencies:** `Gles_Rotation_Uv`, `Gles_Target_Geometry`, `Gles_Fit_Rect`,
  `Gles_Rotate_Rect`, `Gles_Clamp_Rect`.
- **Tests:** `gles_surface_test.cpp` covers full-source equivalence, a top-left crop, null and
  explicit destinations, clipping, and agreement with `Gles_Map_Rect_To_Target`.
  `run_gles_surface_test.sh` and `run_gles_orientation_test.sh` pin the call site.
- **Regression risk:** low.  A null/null present produces the same full-frame placement as before.

### F-07 — Direct-path Present silently ignored non-null rectangles

- **Class before:** C.  **After:** E (named refusal).
- **Source:** `GlesDevice9::Present`.
- **Current:** if the frame went straight to the default framebuffer and `source` or `dest` is
  non-null, `Present` logs a named refusal and returns `D3DERR_NOTAVAILABLE`.  The default
  framebuffer cannot be sampled as a texture or used as both read and draw in one blit.  The
  offscreen path honours the rectangles.
- **Expected:** no silent full-frame presentation when the caller asked for a crop.
- **Tests:** `run_gles_surface_test.sh` source assertion.
- **Regression risk:** low.  The engine's `WW3D::End_Render` passes null/null; only a caller using
  the rectangle form on an exact-size 8888 direct frame is affected.

### F-08 — StretchRect to the back buffer wrote a never-presented texture

- **Class before:** C.  **After:** A/B.
- **Source:** `GlesDevice9::Blit_To_Target`, `GlesDevice9::StretchRect`.
- **Current:** when `dest == BackBuffer`, the blit uses the offscreen back target when one exists,
  or the default framebuffer on the direct path, and records `FrameBackTarget` so the next
  `Present` reads the same storage.  It no longer makes a texture from `BackBuffer`'s CPU image.
- **Expected:** a back-buffer `StretchRect` is visible at swap.  If the GPU blit fails, the
  back-buffer destination is refused by name instead of falling back to a CPU copy that `Present`
  cannot see.
- **Dependencies:** `Back_Target`, `FrameBackTarget`, `Resources::Blit_Target`.
- **Tests:** `run_gles_surface_test.sh` source assertions for `dest == BackBuffer` and
  `FrameBackTarget = drawFramebuffer`.
- **Regression risk:** medium-low.  This changes a path that previously produced no visible
  result; it is not used by the current engine's screenshot path, which targets a separate
  render target.

### F-09 — GPU blit rectangles were not bounds-checked

- **Class before:** C.  **After:** A/B.
- **Source:** `GlesDevice9::Blit_To_Target`.
- **Current:** source and destination rectangles are rejected when negative, reversed or outside
  their images before `glBlitFramebuffer` is called.  The base class's `posixRegionOf` remains the
  CPU fallback's validator.
- **Expected:** an invalid D3D9 rectangle returns `D3DERR_INVALIDCALL`, not undefined GL reads.
- **Tests:** source assertion in `run_gles_surface_test.sh`; existing host surface tests.
- **Regression risk:** low.

### F-10 — UpdateSurface into a GPU render target only changed the CPU copy

- **Class before:** C.  **After:** A/B for non-back-buffer targets; E for the back buffer.
- **Source:** `GlesDevice9::UpdateSurface`; `GlesResources::Upload_Target`.
- **Current:** the destination is downloaded to its CPU image, the base class performs the
  rectangular copy, and `Upload_Target` decodes that region to RGBA8 and pushes it back with
  `glTexSubImage2D`.  The target texture is never reallocated, so the framebuffer's other pixels
  stay intact.  `Upload_Target` is shader storage, not a D3D9 upload, so no sampler swizzle is
  applied.
- **Back buffer:** named refusal.  The default framebuffer has no texture to update; use
  `StretchRect`, which now writes the storage `Present` swaps.
- **Tests:** `run_gles_surface_test.sh` source assertions for `Upload_Target` and the named
  back-buffer refusal; resource tests compile/run the resource layer.
- **Regression risk:** medium-low.  The old path left the GPU sampling stale pixels; the new path
  costs one readback plus one sub-image upload for a GPU destination.

### F-11 — X8 targets could expose a shader-written alpha

- **Class before:** C.  **After:** A/B.
- **Source:** `GlesTexture.cpp`, `Gles_Target_Storage_Of`; `GlesResources::Chain`;
  `GlesDevice9::Back_Target`.
- **Current:** `X8R8G8B8`, `X8B8G8R8`, `X1R5G5B5` and `X4R4G4B4` targets use the same storage
  widths as their A variants but set a sampler swizzle with `alpha = GL_ONE`.  A shader's unused
  alpha therefore reads as 1 when the target is sampled, as D3D9's X formats do.  A8 targets keep
  their alpha and do not swizzle.
- **Tests:** `run_gles_texture_test.sh` asserts the X/A distinction for 8888, 5551 and 4444.
- **Regression risk:** low.  The swizzle affects sampling only, not framebuffer writes.

### F-12 — Multisample render targets are not implemented

- **Class:** D/F.
- **Source:** `GlesDevice9::CreateRenderTarget`, `CreateDepthStencilSurface`, `Reset`;
  `GlesResources::Framebuffer`.
- **Current:** the limits are checked and the D3D9 surface object records the requested
  multisample type, but the GLES FBO is a single-sample texture/renderbuffer.  There is no
  multisample renderbuffer, resolve blit or sample-count query.
- **Expected for D3D9:** a multisampled render target, or a named refusal at creation.
- **Missing:** sample-count capability, multisample renderbuffer storage, resolve to a
  single-sample texture, and a `D3DMULTISAMPLE_TYPE` to GL sample-count mapping.
- **Dependencies:** `GlesApi` entry points, `GlesCapabilities`, `GlesResources`.
- **Related tests:** none.
- **Required repair:** refuse a non-`D3DMULTISAMPLE_NONE` target with a named error, or implement
  the MSAA resolve path.  Do not silently return a single-sample target.
- **Regression risk:** medium if implemented; low if refused.

### F-13 — Gamma is still a no-op on the GLES present path

- **Class:** D (carried from the master audit; not changed by RAW 07).
- **Source:** `W3DDisplay` gamma option; `GlesDevice9::Present`.
- **Current:** the ramp is stored but never applied.  A present-time LUT pass would be the place to
  add it, after the final composition and before `Make_Default_Opaque`.
- **Tests:** none.
- **Regression risk:** low for a present-time LUT, but it is a separate feature from the
  framebuffer/presentation correctness in this pass.

## Component classification

### 1. GLES device

| Component | Class | Basis |
| --- | --- | --- |
| `GlesApi` | A | X-macro loader; required entry points include `glBlitFramebuffer`, `glTexSubImage2D`, `glGenSamplers`, `glDrawBuffers`, `glInvalidateFramebuffer`. |
| `GlesContext` | A/B/F | Requests ES 3.1, reads the actual EGLConfig with `SDL_GL_GetAttribute`, validates the drawable, queries capabilities.  Actual config is F. |
| `GlesDevice9` | A/B/F | This pass; back target, present, blit and UpdateSurface repairs.  Device pixels F. |
| `GlesDirect3D9` | A/B | Format/device-type contract; device F. |
| `GraphicsBackend` | A | Backend selection and capability probe; host architecture test. |
| `GraphicsProbe` | B/F | 2D cases are host-checked; device pixel probe F. |

### 2. Shader pipeline

The shader pipeline is outside this pass except where presentation uses its own program.
`GlesDevice9::Ensure_Present_Program` compiles the presentation vertex/fragment pair, validates
all uniforms and refuses a link failure by name.  The general `GlesShaders`, `GlesProgramText`,
`GlesProgramKey`, `GlesProgramCache`, `EngineShader`, `FFShader`, `FFVertex`,
`sdl3shadercompile`, `glslang` and SPIRV-Cross paths are covered by their own tests; no
presentation change requires a new shader key or a new pipeline.

### 3. Resources

| Component | Class | Basis |
| --- | --- | --- |
| `GlesResources` | A/B/F | FBO/depth registry, readback, blit target, target upload; device F. |
| `GlesTexture` | A | Format/storage table, including X8 alpha swizzle and 565/4444/5551 targets. |
| `GlesState` | A/B | FBO/texture binding cache; host state tests. |
| `GlesSurfaceCache` | A | Event-driven refresh; host cache tests. |
| `GlesStageBindings` | A | Resolve-then-bind contract; host tests. |
| `PosixResources9` | A/B/F | Surface/texture lifetime; device F. |
| `PosixImage` | A | Layout and conversion host tests. |
| `PosixPixelCodec` | A | Decode/encode and DXT host tests. |

### 4. Rendering

| Component | Class | Basis |
| --- | --- | --- |
| `PosixDevice9` | A/B/F | Base device and surface front end; device F. |
| `PosixDevice9Draw` | A/B/F | Draw description/combiner; host tests; device F. |
| `PosixDevice9Lighting` | A/B/F | Lighting description; host tests; device F. |
| `PosixDevice9Resources` | A/B/F | Surface copy/readback base; device F. |
| `GlesWaterFactories` | D/E | Explicit unsupported stubs. |
| `GlesEffectStubs` | D/E | Explicit not-available answers. |

### 5. Presentation

| Functionality | Class | Basis |
| --- | --- | --- |
| Logical back buffer | A/B | `Parameters.BackBufferWidth/Height`; FBO size independent of last target. |
| Actual EGL drawable | A/B/F | `eglQuerySurface`; actual pixels F. |
| Default framebuffer | A/B/F | Direct path only for 8888 logical + RGBA8 EGL; F. |
| Offscreen RGBA8 / packed target | A/B | `Gles_Target_Storage_Of`; 565/4444/5551 preserved. |
| Depth attachment | A/B | Shared registry, target-size key, exact direct-path precision. |
| Stencil attachment | A/B | `GL_DEPTH24_STENCIL8` when the D3D surface has stencil. |
| FBO attachment validation | A/B | Colour image size must equal target; depth renderbuffer at target size. |
| FBO completeness | A/B/F | `CheckFramebufferStatus`; named refusal includes attachments. |
| Depth ownership | A/B | Shared renderbuffer reference count; release only last reference. |
| Stencil ownership | A/B | Carried by the depth resource key. |
| Resource destruction | A/B | `Delete_Target`, `Release_Depth`, `Release_Back_Target`, `Release_All`. |
| Recreation after resize | A/B | `SurfaceGeneration`, `BackTargetGeneration`, `TargetPlacement` recompute. |
| Context loss | B/F | `Ensure_Context`, `State.Reset`, `Resources->Release_All`, target names zeroed. |
| Render-target creation | A/B | Texture target with null upload; no stale CPU bytes. |
| `SetRenderTarget` | A/B | Base bind; viewport/scissor reset; target geometry. |
| Depth surface selection | A/B | `DepthStencil` vs `DepthSurface`; custom depth forces offscreen. |
| Screen/offscreen switching | A/B | `FrameBackTarget`, `Bind_Target`, `Set_Target_Geometry`. |
| Target sampling | A/B | Target texture retained; no re-upload; X alpha swizzle. |
| Readback | A/B | `GetRenderTargetData`, `Read_Framebuffer_Into_Image`, `Download`. |
| StretchRect | A/B | GPU blit, back-buffer destination, bounds checks. |
| UpdateSurface | A/B/E | GPU target sub-image upload; back buffer named refusal. |
| Source rectangle | A/B | `Gles_Clamp_Rect`, `Gles_Rotation_Uv_Rect`. |
| Destination rectangle | A/B | `Gles_Present_Destination`. |
| Scaling / aspect | A/B | `Gles_Fit_Rect`, explicit destination honoured. |
| Letterbox / pillarbox | A/B/F | `Gles_Target_Geometry`, `Clear_Default_Bars`, full clear on rotated path; pixels F. |
| Rotation | A/B/F | `Gles_Surface_Rotation`, `Gles_Rotate_Rect`, `Gles_Rotation_Uv_Rect`; panel F. |
| Scissor conversion | A/B | `Map_Target_Rect` then `Target_Rect_To_GL`; one Y flip. |
| Viewport conversion | A/B | Same `Gles_Map_Rect_To_Target`; `Gles_Viewport_Valid`. |
| Clear regions | A/B | Viewport/scissor/rect intersection; masks opened then restored. |
| Alpha handling | A/B/F | `Make_Default_Opaque`; actual `GL_ALPHA_BITS`; compositor F. |
| Present and swap | A/B/F | Guarded blit/shader, `Check_Gpu_Error`, `SDL_GL_SwapWindow`; F. |

### 6. RGBA / BGRA and RGB565

- **Texture upload:** `A8R8G8B8`/`X8R8G8B8` are uploaded as RGBA with a sampler swizzle
  (`B,G,R,A` or `B,G,R,1`); `A8B8G8R8`/`X8B8G8R8` need no swizzle.  This is the upload path and is
  host-tested.
- **Render-target output:** `Gles_Target_Storage_Of` deliberately has no upload swizzle or
  repack.  A shader writes logical RGBA into the framebuffer; the texture is sampled with identity
  RGB.  The X variants only force alpha to 1.  This is the distinction the request asked for.
- **RGB565:** `GlesContext` requests RGBA8888 but reads the actual EGLConfig.  A 565/444 default is
  accepted as a valid colour floor but is not treated as RGBA8888; the internal target uses the
  logical back-buffer format and the present blits into the default.  The actual config and the
  banding are F.

### 7. Rotated surfaces

The direct-to-default path is never used when `SurfaceRotation != 0`.  The offscreen target holds
the logical frame; `Present` composes it through `PRESENT_VERTEX`/`PRESENT_PIXEL` with
`Gles_Rotation_Uv_Rect`, a fitted destination and a full default-framebuffer clear.  There is no
`glBlitFramebuffer` rotation.  The four quarter turns, source crops and letterboxed rotations are
host-tested; a real panel is F.

### 8. Custom depth

`DepthStencil != DepthSurface` forces the offscreen target; the custom surface is attached through
`Resources::Depth_Renderbuffer` at the target size.  It is never replaced by the back-buffer depth.
The direct path accepts only the exact depth precision and the exact back-buffer size.  Host tests
cover the key, sharing, target-size difference and owner lifetime; a device is F.

### 9. No silent incompatible fallback

- A missing drawable: `the EGL drawable has no positive size`.
- An unsupported logical target format: `Gles_Target_Storage_Of` refusal.
- An incomplete FBO: named status, dimensions, colour image, depth storage and owner.
- A failed depth attachment: named refusal from `Depth_Renderbuffer`.
- Direct Present with rectangles: named `D3DERR_NOTAVAILABLE`.
- UpdateSurface to the back buffer: named refusal pointing at `StretchRect`.
- MSAA remains the one known silent limitation (F-12); it must be refused or implemented.

## Tests

| Test | Checks | Coverage added in this pass |
| --- | --- | --- |
| `run_gles_surface_test.sh` | 91 | Clamp/source/destination rectangles, crop UVs, rotated destination agreement, back-target format/size/depth source pins, StretchRect back buffer, UpdateSurface. |
| `run_gles_orientation_test.sh` | 117 | Same four-quarter-turn labels, now through `Gles_Rotation_Uv_Rect`; source pin for the 8888 direct guard. |
| `run_gles_probe2d_test.sh` | 76 | 2D plans plus source pins for `Make_Default_Opaque` and actual EGLConfig readback. |
| `run_gles_validation_test.sh` | 310 | Depth key now back-buffer sized; all existing framebuffer/depth scenes. |
| `run_gles_texture_test.sh` | 170 | X8/X8B8/X1/X4 alpha-one swizzle; A variants keep alpha; 565/4444/5551 target storage. |
| `run_gles_resource_lifetime_test.sh` | 27 | Resource lifetime after `Upload_Target` addition. |
| `run_gles_texture_levels_test.sh` | 89 | 565 target allocation and target-size limits. |
| Other GLES host tests | 116/151/34/... | All pass unchanged. |

All 19 `run_gles_*_test.sh` scripts pass on the host.  `GlesDevice9.cpp` and
`PosixDevice9Draw.cpp` also pass a host `-fsyntax-only` with the SDL stub and
`ZH_RENDERER_GLES_ONLY`.

## Device-dependent and unverified

The following are explicitly **F**, not claimed as working:

- the actual EGLConfig channel sizes and alpha on each Android GPU;
- 565 banding and 565 target sampling on a real driver;
- FBO completeness for every packed target on Adreno/Mali/PowerVR;
- a 90/180/270 panel rotation, a foldable, and a cutout/inset drawable;
- letterbox/pillarbox pixels and the default-framebuffer alpha as seen by the compositor;
- custom depth attachment and stencil shadow volumes;
- readback and `StretchRect` from an offscreen back target;
- `UpdateSurface` into a GPU target;
- MSAA (not implemented);
- gamma (not implemented).

The next evidence is an Android capture of the `surface logical=... egl_drawable=...` line,
the `framebuffer ... complete` lines, the `PRESENT_RETURNED` sample, and the 2D probe.

## Files changed

- `GlesDevice9.cpp/.h` — back target dimensions/format, exact depth, named drawable refusal,
  rotated present source/destination, direct rectangle refusal, back-buffer StretchRect,
  `UpdateSurface`.
- `GlesResources.cpp/.h` — `Upload_Target` sub-image upload.
- `GlesTexture.cpp` — X8/X1/X4 target alpha swizzle.
- `GlesViewport.h` — `Gles_Clamp_Rect`, `Gles_Rotation_Uv_Rect`, `Gles_Present_Destination`.
- `Tests/gles_surface_test.cpp`, `gles_texture_test.cpp` and the four test scripts above.

## Regression risk summary

Low for the pure rules and the source-only refusals.  Medium-low for the back-target format change
and the StretchRect/UpdateSurface repairs, because they replace paths that previously produced
wrong or invisible output.  No cache or surface-generation mechanism was replaced; the existing
generation counters and the shared depth registry remain the owners of recreation and lifetime.
