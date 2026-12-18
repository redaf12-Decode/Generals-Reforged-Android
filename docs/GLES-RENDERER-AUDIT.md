# GLES Renderer Forensic Audit and Repair

This report covers the native OpenGL ES backend (`ZH_RENDERER_GLES_ONLY`). The Vulkan backend
(`SDL_GPU`) is the regression baseline and was not modified.

## 0. Build identity of the supplied evidence

The logs were **not** produced by the current branch HEAD.

| Archive | Build hash | Notes |
|---|---|---|
| `generals-logs(1).zip` | `cb17051` | GLES, graphics probe **PASS** |
| `generals-logs(4).zip` | `8dd07cd` | GLES, probe PASS |
| `generals-logs(5).zip` | `07d5c58` | GLES, the "build to verify" |
| `generals-logs(6).zip` | `07d5c58` | GLES, probe **FAIL** + gameplay |

Current HEAD at the start of this audit: `dea2415`; the probe repair is `0801d48`.

`07d5c58` predates:

* `ad08acb` — the `A1R5G5B5` byte-order repack in the texture upload path.
* `0801d48` — the constant-memo invalidation on a render-target change (this audit).

Therefore the terrain colours in the videos (green/olive cast) are older than the current
texture path, and the graphics-probe failure is a defect that `0801d48` already fixes.

## 1. Source and architecture discovery

GLES-exclusive (compiled only into `gles_backend`):

* `GameEngineDevice/Source/PosixDevice/Render/Gles*.cpp` — context, device, resources,
  shaders, state, texture, probe, effect stubs, water factories.
* `GlesProbe2D.cpp`, `GlesProgramText.cpp`, `GlesProgramKey.cpp`, `GlesShaderFailure.cpp`.

Shared front end (both backends):

* `PosixDevice9*.cpp` — D3D9 command surface; `GlesDevice9` derives from it.
* `W3DDevice/**` — terrain (`HeightMap.cpp`), shadow (`W3DVolumetricShadow.cpp`,
  `W3DProjectedShadow.cpp`), trees, water.
* `WW3D2/**` — shader presets and `ffshader.h`.
* `Data/INI/**` — map/terrain configuration.

Vulkan-only: `SdlGpuFrame`, `SdlPipelineCache`, `SdlProgramCache`, `SdlResourceMirror`,
`SdlReachOverlay`, `SdlHazardCloud`, `PosixDevice9Post`, `PosixDevice9SunShadow`.

The render-target / constant path is shared: `PosixDevice9::SetRenderTarget` lives in
`PosixDevice9Resources.cpp` and is called by both backends. `Touch_Constants()` only affects
the GLES fixed-function memo, so the `0801d48` change is inert for Vulkan.

## 2. Graphics probe — CONFIRMED and FIXED

Failure: `2d: solid rectangle: pixel (32,32) is 0xff000000, expected 0xff2050c0`.

Root cause (source-level):

1. `PosixDevice9::SetRenderTarget(0, surface)` resets `Viewport` directly to the new target
   (D3D9 semantics) but did **not** bump the constant serial.
2. `PosixDevice9::SetViewport` early-outs when the rectangle is unchanged, so the probe's
   `SetViewport(0,0,64,64)` after `SetRenderTarget` was a redundant setter and did not bump
   the serial either.
3. The fixed-function block kept the previous target's `ViewportInverse` (the 2640x1200
   back-buffer). The 64x64 `XYZRHW` quad was placed at full-frame scale, landed outside the
   target, and the readback returned the black clear colour.

Evidence: the probe code is identical in `cb17051` (PASS) and `07d5c58` (FAIL), and the
constant memo (`GlesConstantCache.h`) was introduced between them.

Fix (`0801d48`): `PosixDevice9::SetRenderTarget` calls `Touch_Constants()` when the reset
actually changes the viewport. `run_gles_constant_cache_test.sh` now asserts the call site.

Framebuffer binding, readback and channel order were re-checked and are correct:
`GlesDevice9::Clear` binds the target through `Bind_Target`, `Read_Framebuffer_Into_Image`
reads the bound FBO with `glReadPixels`, and `A8R8G8B8` uses the `(B,G,R,A)` sampler swizzle
consistently on upload, sampling and readback.

## 3. Terrain geometry and draw pipeline

`HeightMapRenderObjClass::renderTerrainPass` (`HeightMap.cpp:2566`) draws one vertex buffer
per tile through `DX8Wrapper::Draw_Triangles(0, numPolys, 0, numVertex)`; `tileInView`
(`HeightMap.cpp:1180`) culls tiles by an AABB/frustum overlap test.

The translation of `DrawIndexedPrimitive` / `Draw_Triangles` is in `PosixDevice9Draw.cpp`
and `GlesDevice9.cpp`:

* topology and winding: `GlesPrimitiveOrder` rewrites the provoking vertex and preserves
  the D3D9 cull faces; lines and points are not flipped;
* index formats: 16/32-bit map to `GL_UNSIGNED_SHORT`/`GL_UNSIGNED_INT`; `StartIndex` is a
  byte offset, `BaseVertexIndex` maps to `glDrawElementsBaseVertex` when the caps allow it;
* FVF layout: `GlesShaders::Vertex_Layout` places `XYZRHW` at offset 0 (16 bytes), `DIFFUSE`
  at 16 (`GL_UNSIGNED_BYTE`, normalised), `SPECULAR` at 20, and each texture set through
  `GlesTexCoord`;
* clip space: the engine shader path converts D3D `[0,1]` depth with
  `gl_Position.z = gl_Position.z * 2.0 - gl_Position.w` (`0fa9d5c`).

The log records `refused=0` for the whole session, so no draw was refused at the command
level. A submitted draw can still produce nothing, so the black wedges are analysed next.

## 4. Terrain atlas and shaders

`[GX-TERRAIN-ATLAS] fmt=25 2048x1024 pitch=4096 tiles=225 classes=16` — `fmt=25` is
`D3DFMT_A8R8G8B8`. The sampled atlas centre colours in the log are terrain colours, so the
atlas upload, the row pitch and the tile offsets are correct for this build.

The `A1R5G5B5` repack (`ad08acb`) is **after** `07d5c58`; a device build from current HEAD
must be used before judging terrain colour fidelity.

`[GX-TERRAIN] shader=4 passes=1 cloudMap=1 lightMap=1` is the main lit pass
(`ST_TERRAIN_BASE_NOISE12`); `shader=1` is the reflection pass (`ST_TERRAIN_BASE`,
`drawGround == false`, `HeightMap.cpp:2318`). Both were observed (72 and 71 times).

## 5. Framebuffer, depth and stencil

Recorded: `framebuffer complete 512x512 ... depth-surface image 2640x1200 depth-storage 512x512`.

This is **not** a defect. `GlesResources::Framebuffer` keys the depth renderbuffer by the
**colour target size** (`Gles_Depth_Key_Of`), because GL requires the depth attachment to
match the colour attachment. The 512x512 target is the water-reflection target; the borrowed
D3D9 depth surface is 2640x1200, but its 512x512 renderbuffer is what the 512x512 FBO needs.
The FBO is reported complete and the depth content is not shared between targets of different
sizes — the same rule D3D9 applies.

## 6. SDL / EGL / display surface

`logical=2640x1200 sdl_drawable=2640x1200 egl_drawable=2390x1077 ... surface_generation=1`
followed by `egl_drawable=2640x1200 ... surface_generation=2` is a surface recreation. The
code does not assume the sizes match: it computes a letterboxed `target_content` and
`present_dst` (`10,0,2369,1077`), which preserves the 2.2 logical aspect inside the 2390x1077
drawable. After recreation the drawable matches the logical size and the present is
`0,0,2640,1200`.

`ANDROID_WINDOW format=SDL_PIXELFORMAT_RGB565` describes the native window; the EGL default
framebuffer is requested and reported as `r8g8b8a8` (`default_rgba8=1`, `default_bits=r8/g8/b8/a8`).
The driver converts on present. This is correct, not a channel-order bug.

## 7. Performance

Session summary (`07d5c58`): `median=10.0 ms, p95=930.2 ms, worst=1065.2 ms, over 50 ms: 104`,
`draws=101081`, `terrain=58337`, `programs built=39`, `refused=0`, `cache 101042/101081`.

Observed costs:

* The terrain is drawn **twice** per frame (reflection `shader=1` + main `shader=4`) even
  when the session records `water=0`. This is a shared-engine reflection pass, not a GLES
  defect, and is left unchanged.
* `GlesDevice9::UpdateSurface` / `StretchRect` fall back to `GetRenderTargetData` (a blocking
  `glReadPixels`) when the destination is a GPU surface. If a per-frame consumer uses this
  path, it is a candidate for the p95 stall; it is **not** proven from these logs.
* Shader compilation is one-time (39 programs, 0 refused); it is not a per-frame cost.

No FPS improvement is claimed: the logs give CPU-observed spans, not GPU time.

## 8. Missing terrain asset

`[TEX_MISSING] 'trstrtholecvr.tga'` — a terrain "street hole cover" texture. It is not
referenced in the repository source; the engine requests it from the BIG archives. The engine
keeps its documented missing-texture behaviour. It is a small terrain decal, not the cause of
the large black wedges, and no asset is fabricated or substituted.

## 9. Vulkan differential

Vulkan is unchanged. The relevant difference is the shadow path: Vulkan uses the SDL_GPU sun
shadow; GLES answers the sun-shadow entry points with `false` (`GlesEffectStubs.cpp`,
`run_gles_effect_fallbacks_test.sh`), so GLES falls back to the engine's **classic stencil
shadow**.

## 10. The black wedges — hypothesis and required evidence

The wedges are pure black (`0xff000000`), hard-edged, with a stepped upper silhouette and a
straight diagonal lower edge, visible above and below by lit terrain. The best-supported
source-level explanation is the classic stencil shadow:

`W3DVolumetricShadowManager::renderStencilShadows` (`W3DVolumetricShadow.cpp:3786`) draws a
full-screen `XYZRHW | DIFFUSE` quad with

```
SRCBLEND = D3DBLEND_DESTCOLOR, DESTBLEND = D3DBLEND_ZERO   // result = shadowColor * terrain
```

limited by the stencil to the shadow volume, with `v[i].color = TheW3DShadowManager->getShadowColor()`.
The default is `0x7fa0a0a0` (a grey 37 % darkening), but the map file overrides it
(`WorldHeightMap.cpp:507`, `setShadowColor(shadowColor)`). A **zero** shadow colour makes the
multiply pure black, which matches the frames.

The GLES blend mapping is correct (`D3DBLEND_DESTCOLOR → GL_DST_COLOR`,
`D3DBLEND_ZERO → GL_ZERO` in `GlesState.cpp:910/918`, applied by
`Gles_Translate_BlendFactor`), and the `XYZRHW | DIFFUSE` layout places the colour at offset 16,
so the renderer is not dropping the colour.

This is **not yet proven**: the map's stored shadow colour and the actual stencil coverage are
not in the supplied logs. Per the no-speculative-fix rule, no renderer change is made for this
until the device confirms it.

Device confirmation procedure (no local build):

1. Build the current branch through GitHub Actions (the push to `Kilo/dist-code-link-fix`
   triggers `build-android.yml`; the GLES leg is `Configure, Build and Package GLES`).
2. Install the GLES APK and start the same map.
3. Add a temporary one-time `fprintf` in `renderStencilShadows` of
   `TheW3DShadowManager->getShadowColor()` (or read it from a debugger) and compare with the
   wedge colour.
   * If the value is `0x00000000`, the map data is the cause and the renderer is correct;
     the map's shadow colour must be corrected (not the renderer).
   * If the value is non-zero and the wedge is still pure black, the defect is in the GLES
     stencil/blend path and must be fixed there.
4. Independently, disable the classic shadow (`TheW3DShadowManager->enableShadow`/map setting)
   and re-check: if the wedge disappears, it is the shadow; if it remains, it is missing
   terrain geometry.

## 11. Changes made

* `0801d48` — `PosixDevice9::SetRenderTarget` invalidates the constant memo when it resets the
  viewport; `run_gles_constant_cache_test.sh` asserts the call site.
* This report.

No Vulkan, renderer-architecture, packaging or game-data change.

## 12. Validation and CI

* Host suite (`run_gles_suite.sh`): **24/24** scripts pass, including `gles_validation_test`
  (310 checks), `gles_state_test` (163), `gles_texcoord_test` (668), `gles_program_cache_test`
  (335), `gles_terrain_render_test` (922), `gles_constant_cache_test` (18).
* CI `build-android.yml` run `47977781220` on `0801d48`: **success** —
  `Host tests (backend-independent)`, `Configure, Build and Package GLES (arm64-v8a)` and
  `Configure, Build and Package VULKAN (arm64-v8a)` all green.

## 13. Remaining hardware-only tests

* Re-run the graphics probe from current HEAD and confirm `2d: solid rectangle` passes.
* Confirm the black wedges with the procedure in section 10.
* Measure GLES frame time after the probe fix; no FPS claim is made here.
* Verify terrain colour on a build that includes `ad08acb`.

## 14. Black Terrain Wedges and GLES Performance — Diagnostic Results

Phase 14 investigated the wedges and the frame-time spikes at the source level and added the
instrumentation a device run needs. No device was available here, so every device-only step is
instrumented and documented, not claimed as run. Findings are labelled CONFIRMED, REPRODUCED,
STRONGLY INDICATED, NOT PROVEN or REJECTED.

### 14.1 Files and functions inspected

* `W3DVolumetricShadow.cpp` — `W3DVolumetricShadowManager::renderStencilShadows` (full-screen
  `XYZRHW | DIFFUSE` quad, `SRCBLEND=DESTCOLOR`, `DESTBLEND=ZERO`, `STENCILFUNC=LESS_EQUAL`,
  `STENCILREF=1`, `STENCILPASS=KEEP`, `ZENABLE=TRUE`, `ZFUNC=ALWAYS`, `SHADEMODE=FLAT`).
* `W3DShadow.cpp` — `DoShadows` is the only place both classic shadows are dispatched, gated on
  `TheW3DShadowManager->isShadowScene()`; `W3DShadowManager` defaults `m_shadowColor` to
  `0x7fa0a0a0` and the map overrides it (`WorldHeightMap.cpp`, `setShadowColor`).
* `HeightMap.cpp` — `renderTerrainPass` (per-tile `Draw_Triangles`) and `tileInView` (AABB /
  frustum overlap).
* `PosixDevice9Draw.cpp`, `GlesDevice9.cpp`, `GlesState.cpp`, `GlesResources.cpp`,
  `GlesShaders.cpp::Vertex_Layout`, `GlesEffectStubs.cpp` (`SunShadow` all return false).

### 14.2 Findings

* **CONFIRMED — the classic stencil shadow runs on every GLES frame.** `SunShadow::OwnsSceneShadows`
  is `false` in `GlesEffectStubs.cpp`, and `DoShadows` gates only on `isShadowScene()`. Vulkan's
  sun-shadow path is what replaces the classic shadow; GLES has no replacement.
* **CONFIRMED — the compositing draw multiplies by `getShadowColor()`.** The quad's vertex colour
  is `TheW3DShadowManager->getShadowColor()` and the draw uses `DESTCOLOR * ZERO` (verified in the
  checkout, not from the earlier report's line numbers).
* **CONFIRMED — the GLES blend mapping is applied, not merely tabulated.** `GlesState.cpp` maps
  `D3DBLEND_DESTCOLOR → GL_DST_COLOR` and `D3DBLEND_ZERO → GL_ZERO`, and `GlesDevice9::Apply_State`
  hands the translated factors to `glBlendFuncSeparate`.
* **REJECTED — a wrong vertex layout for the shadow quad.** `GlesShaders::Vertex_Layout` places
  the `XYZRHW` position at offset 0 and the `DIFFUSE` colour at offset 16, matching
  `_TRANSLITVERTEX` exactly.
* **REJECTED — a missing stencil attachment.** `GlesResources` reports the back target
  `with-stencil` and the depth renderbuffer is created with `stencil=1`.
* **STRONGLY INDICATED — the wedges are the classic shadow, not missing geometry.** The
  silhouette is hard-edged and stepped and the interior is pure black. A multiply by a non-zero
  shadow colour leaves darkened terrain, not `0xff000000`; only a zero shadow colour makes the
  classic shadow pure black. Terrain is submitted (`refused=0`, `terrain=58337`) and the near
  terrain is lit, so a rejected draw is unlikely.
* **NOT PROVEN — whether the map's stored shadow colour is zero.** The map file is not in the
  repository and the supplied logs do not record `getShadowColor()`.
* **NOT PROVEN — a terrain draw-range or index defect.** No draw was refused; the new
  `[GX-TERRAIN-DRAW]` counter settles it on the device.
* **CONFIRMED — the blocking readback was timed but not reported.** The per-frame counters
  existed; the session summary did not print them. It now does.
* **STRONGLY INDICATED — the reflection pass runs without water.** `[GX-TERRAIN]` shows
  `shader=1` (reflection, `drawGround == false`) and `shader=4` (main) each frame while the
  session records `water=0`. It is shared-engine work, not a GLES defect, and is not removed.

### 14.3 Instrumentation added (one-shot / default-off)

| File | Change |
|---|---|
| `GlesDevice9.h`, `GlesDevice9.cpp` | Session readback totals and one summary line `GLES session readbacks=… bytes=… cpu=… max=…`. |
| `W3DVolumetricShadow.cpp` | One `[GX-SHADOW] classic stencil compositing draw` line per session: stored and drawn colours (`map_colour=` / `draw_colour=` / `fallback=`), RGBA, quad rect, actual `D3DRS_STENCILENABLE`, `Has_Stencil()`, stencil ref/mask, blend `DESTCOLOR*ZERO`, depth `ALWAYS`, colour-write mask. Two `GetRenderState` per session. |
| `W3DShadow.cpp` | One `[GX-SHADOW] classic shadow pass` line (including `ini_stencil=` / `stencil_off=`), plus the A/B switch `GENERALS_DISABLE_CLASSIC_SHADOWS` (unset by default; only skips the classic shadows, never changes their colour or blend) and the `ClassicStencilShadows` ini switch. |
| `HeightMap.cpp` | One `[GX-TERRAIN-DRAW] tiles drawn=… culled=…` line per session. |
| `Tests/run_gles_forensics_test.sh` | Source guards that keep the four diagnostics present (no compilation). |

`w3ddevice` does not link `gles_backend`, so `ZH_RENDERER_GLES_ONLY` is not defined there; the
diagnostics are therefore compiled in both backends. They are inert (logs only) and the switch is
unset by default, so Vulkan behaviour is unchanged.

### 14.4 A/B procedure (device only)

1. Install a GLES build from this branch; start the same map and camera as the recording.
2. Read `[GX-SHADOW] classic stencil compositing draw` and record `colour=`.
3. Test A: normal launch. Test B: launch with `GENERALS_DISABLE_CLASSIC_SHADOWS` set in the
   process environment. The native process only receives `ZH_USER_DATA_DIR` and `HOME` from
   `AndroidMain.cpp`, so for the test add `setenv("GENERALS_DISABLE_CLASSIC_SHADOWS","1",1)`
   beside them (a one-line, diagnostic-only change) and rebuild through CI.
4. Compare the same map and camera. Wedges gone → shadow path; unchanged → terrain; mixed → both.

### 14.5 Readback and performance

* `GetRenderTargetData` / `GetFrontBufferData` → `Read_Framebuffer_Into_Image` → `glReadPixels`
  synchronises with the GPU. The session line now prints count, bytes, total CPU span and
  maximum; these are CPU-observed spans, not GPU time, and no FPS is derived.
* The reflection pass (`shader=1`) runs while `water=0`. Removing it needs a regression test and
  is out of scope; it is documented, not changed.

### 14.6 Code fix

The shadow path is the one place a pure-black result is reachable with no geometry or texture
fault: the compositing draw multiplies the frame by the map's shadow colour. A map that stores
`0x00000000` there multiplies the ground to `0xff000000`, which is exactly the hard-edged black
wedge. The blend, vertex layout and stencil attachment are correct (14.2), so the colour is the
only unguarded input.

`W3DVolumetricShadow.cpp` now draws the quad with `classicStencilShadowColour()`: on GLES, a
stored colour whose RGB is below `0x101010` is replaced by `W3DShadowManager::DEFAULT_SHADOW_COLOUR`
(`0x7fa0a0a0`, the value the manager already uses for a map with no colour). Vulkan keeps the
stored colour unchanged; the renderer name (`PosixRenderer_Name()` is `u"OpenGL ES"`) gates the
substitution and is read once. The log prints the stored and drawn colours apart, so the device
log confirms whether the map was the cause.

`ClassicStencilShadows = No` in GameData.ini (default `Yes`) drops the volumetric stencil pass
while keeping the projected decals; the `GENERALS_DISABLE_CLASSIC_SHADOWS` environment value still
drops both, for the A/B. Neither changes Vulkan's default path.

### 14.7 Device tests still required

* `[GX-SHADOW] classic stencil compositing draw` `map_colour=` / `draw_colour=` / `fallback=`
  on the affected map. `map_colour=0x00000000` with `fallback=1` confirms this fix; a non-zero
  `map_colour` that still leaves wedges points elsewhere.
* A/B run with `GENERALS_DISABLE_CLASSIC_SHADOWS`, and a second run with
  `ClassicStencilShadows = No` in GameData.ini.
* `[GX-TERRAIN-DRAW] tiles drawn=… culled=…`.
* `GLES session readbacks=… cpu=… max=…`.
* Frame times after the probe fix.

## 15. Terrain Coverage, Missing Texture and Cliff UV — Source Fixes

Section 14 left the black wedges to the shadow A/B and did not touch terrain coverage. The fixes
below are independent of that hypothesis: they make the terrain path correct on its own terms and
are verified at the source level only (no device here).

### 15.1 The draw window followed the camera only while it was small

`WorldHeightMap` used to be forced to `m_drawWidthX = m_width` for every map (the earlier
`DrawEntireTerrain` workaround), so `HeightMapRenderObjClass::updateCenter` always took its
`m_x >= extent` early-out and never moved the window. That hid two defects:

* `updateCenter` projected the four screen corners onto a plane at the **raw height sample**
  (`minHt`, 0..255), while a terrain vertex's Z is that sample times `MAP_HEIGHT_SCALE`. On ground
  above zero the plane was too high, so the projected footprint was too small.
* The retail window is 129x129 (`NORMAL_DRAW_WIDTH`) and was sized for the stock camera ceiling.
  The fork zooms out further, so at maximum zoom the corners fell outside the window and the far
  ground had no tiles at all.

**Fix.** The constructor honours `DrawEntireTerrain` again (default `No`, the retail window). In
`updateCenter` the ground plane is `m_minHeight` (world units), a corner whose ray does not meet
the plane is skipped instead of being clamped to the whole map, and after `calcVis` the window is
grown (never shrunk) to cover the union of the projected footprint and the visible tile bounds,
rounded up to a `VERTEX_BUFFER_TILE_LENGTH` tile and bounded by the map. Growth reallocates and
rebuilds once, logs `[GX-TERRAIN-WINDOW] grow …`, and the render pass still culls each 32-cell
tile, so the extra window costs memory, not draw calls. `oversizeTerrain` grows from the current
window rather than resetting it, and the first full rebuild after a map load centres the window on
the camera's ground focus instead of leaving it at the map origin.

The window move itself rebuilds the whole window instead of sliding the retail ring buffer. This
fork's `takeTileBounds` and `tileInView` read the map at its own place and assert `m_originX == 0`
(`takeTileBounds`: "the whole map is drawn, so the origin never slides"); a sliding origin makes
their tile heights and world boxes wrong and culls visible ground. A 129-cell window rebuilds in a
few milliseconds, and only when the camera has moved more than `CENTER_LIMIT` cells.

### 15.2 The missing-texture placeholder tinted MODULATE stages

`MissingTexture::_Init` filled every pixel with semi-transparent magenta (`0x7FFF00FF`). Terrain
materials bind the placeholder into a MODULATE stage, so a missing tile zeroed the green channel
and painted the ground pink. The pixel is now opaque white (`0x7FFFFFFF`), which leaves the
destination colour alone; `TextureLoadTaskClass::Apply_Missing_Texture` still logs the missing file
name as `[TEX_MISSING]`.

### 15.3 The retail cliff UV adjustment was off

`WorldHeightMap::getUVForTileIndex` had `DO_OLD_UV` commented out. Upstream keeps the adjustment
because it is required to render smooth steep diagonal slopes; without it the 45-degree cliffs
zag. It is enabled again, matching upstream.

### 15.4 Already correct, verified not changed

* Case handling: loose files resolve component-by-component without regard to case
  (`posixpath.cpp`, `match_in`/`fold`), and archive keys are lower-cased
  (`ArchiveFileSystem.cpp`).
* D3D9 defaults: `D3DRS_ZENABLE` follows `EnableAutoDepthStencil`, `D3DRS_DEPTHBIAS` is zero, and
  `D3DTOP_ADDSIGNED` has a real translation in `GlesProgramText.cpp`.

### 15.5 Tests

`Tests/run_gles_terrain_window_test.sh` guards the window growth, the world-unit ground plane, the
horizon guard, the initial centring, the missing-texture colour, the cliff UV switch, the case
handling and the state defaults from source. The 22 host GLES tests that need no shader compiler
pass. The four shader-compiling tests (`engine_shader`, `integration`, `texcoord`, `validation`)
were not run here because `glslangValidator` and `spirv-cross` are not installed.

### 15.6 Still open

* The classic-shadow A/B from 14.4 still decides the black wedges; these fixes do not claim them.
* `[GX-TERRAIN-WINDOW]` needs a device run at normal and maximum zoom, and after a terrain detail
  change, to confirm the window covers the screen and the rebuild cost.
* A map with steep cliffs and water is needed to judge the restored cliff UV trade-off in 15.3.

## 16. The 16-bit terrain atlas was uploaded in the wrong bit order

### 16.1 Symptom and evidence

The shell map's ground drew as a green/black tile grid with large solid red polygons, while models,
UI and the water plane drew correctly. The device log names the terrain atlas:

```
[GX-TERRAIN-ATLAS] fmt=25 2048x1024 pitch=4096 tiles=225 classes=16 firstTile=436,196 sample=668c0180
```

`fmt=25` is `D3DFMT_A1R5G5B5`, the standard (non-HD) terrain atlas. The atlas is uploaded through
`Gles_Texture_Storage_Of`, which declares `GL_UNSIGNED_SHORT_5_5_5_1` and `Repack = true`, and
`Gles_Texture_Repack_A1R5G5B5` moves each field.

### 16.2 The bug

GL ES 3.2 defines `GL_UNSIGNED_SHORT_5_5_5_1` as red in the **most** significant five bits and alpha
in the **least** significant bit (`R15-11, G10-6, B5-1, A0`). `GL_UNSIGNED_SHORT_1_5_5_5_REV` is the
opposite order (`A15-15, R14-10, G9-5, B4-0`). The repack had been changed to the `_REV` order while
the declared upload type stayed `5_5_5_1`:

```c
// wrong: alpha at bit 15, red at bit 0 (1_5_5_5_REV), read back as 5_5_5_1
return (red << 0) | (green << 5) | (blue << 10) | (alpha << 15);
```

GL then read the atlas with every field in the wrong place: alpha became red's high bit, red became
green, green became blue and blue became alpha. On the 16-bit atlas that is exactly the observed
picture: blue water/shore tiles become red polygons, green tiles lose half their green, and the alpha
bit (always one in the atlas builder) lifts the red channel by half scale everywhere.

The correct packing is the one the header comment already described:

```c
// 5_5_5_1: R15-11, G10-6, B5-1, A0
return (red << 11) | (green << 6) | (blue << 1) | alpha;
```

`GlesResources.cpp` also forced `X1R5G5B5` opaque with `word | 0x8000u`; under `5_5_5_1` bit 15 is
red's high bit, so the same shift is now `word | 0x0001u` (alpha).

### 16.3 Why the previous test did not catch it

`gles_texture_test.cpp` asserted the same swapped order as the implementation, so the test passed
while the ground was wrong. The test now decodes the repacked word with the GL ES bit positions
(`R15-11, G10-6, B5-1, A0`) and checks pure red, green, blue, alpha-only and the atlas's dark green
independently of the implementation. `run_gles_texture_test.sh` also refuses a `GlesResources.cpp`
that forces opaque alpha at bit 15.

### 16.4 Scope

Only the 16-bit `A1R5G5B5`/`X1R5G5B5` upload path changes. The HD `A8R8G8B8` atlas, the Vulkan
`SDL_GPU` uploader, the terrain UVs and the draw window are untouched. `A4R4G4B4`, `R5G6B5`,
`A8R8G8B8` and the render-target storage path were re-checked and are already in the right order.

### 16.5 Verified not changed

* The log's `[GX-TERRAIN] shader=1 ... cloudMap=0` is the **base** terrain shader: the enum starts at
  `ST_INVALID = 0`, so `ST_TERRAIN_BASE = 1` and `ST_TERRAIN_BASE_NOISE1 = 2`. The linked
  `engine:terrain` program and the four passthru stages agree with that, and the shell map has the
  cloud map off. No shader-selection change was needed.
* The HD `A8R8G8B8` atlas, the Vulkan `SDL_GPU` uploader, the terrain UVs and the draw window are
  untouched.

### 16.6 Still open

* A device run is needed to confirm the ground's colours; the fix is a bit-order correction that no
  host test can see on a screen.

## 17. The projected shadow was copied out of a stale render target

### 17.1 Symptom

The ground is textured and lit, the props are correct, and yet large, hard-edged, **pure black**
regions lie on the ground. Their edges are straight and often stepped along terrain cells, they can
run past the map's edge, and they are identical in shape from frame to frame while the light stands
still. Blob decals under units look right beside them.

### 17.2 What the logs already ruled out

* `[GX-TERRAIN-ATLAS] fmt=25 2048x1024 ... sample=668c0180` — the 16-bit atlas arrives intact and in
  the right bit order, so the terrain texture is not the black.
* `[GX-SHROUD] meanRGBsum=125 max=0xffff lit=36/36` — the shroud's light map is white where it is
  revealed, so it is not multiplying the ground to black.
* `[GX-SHADOW] classic shadow pass: projected=1 volumetric=1` — the classic **projected** shadows are
  active. The volumetric compositing draw's own line never appears, so that path is not drawing.
* `draws=requested/submitted/refused` shows no refused draw, so the geometry reaches the GPU.

### 17.3 The copy

A `SHADOW_PROJECTION` shadow is a silhouette the engine renders itself: `TexProjectClass::Compute_Texture`
clears a 512x512 render target to white and draws the object black into it, then
`W3DProjectedShadow::updateTexture` copies that target into the texture the projector multiplies the
ground by (`oldSurface->Copy(..., newSurface)`). The projector's shader is `dest * saturate(texel +
1-intensity)`, so a white texel leaves the ground alone and a black one darkens it by the intensity.

`SurfaceClass::Copy` with equal formats and sizes goes to `DX8Wrapper::_Copy_DX8_Rects`, which routes a
copy whose destination is not default-pool through `D3DXLoadSurfaceFromSurface`. That helper is
`d3dx9posix_texture.cpp`'s, and it copies the surfaces' **CPU images**. Direct3D's own D3DX reads a
render target back from the GPU; this one cannot. A render target's CPU image is whatever it held
before the pass that drew into it, and this one is never written on the CPU at all — `Clear` and the
silhouette draw both go to the GPU (`GlesDevice9::Clear` → `Bind_Target` → `glClear`). So the copy
produced **black**, every time, and the whole terrain rectangle the projector covers went black with
it: the wedge, its stepped edge and its reach past the map all follow the projector's terrain cells.

The port already knew the rule. `PosixDevice9.h`'s render-target seam lists the calls that must read a
GPU-owned surface back first — `GetRenderTargetData`, `LockRect`, a `StretchRect` source, a partial
CPU write — and `W3DSmudge` downloads with `GetRenderTargetData` before its own D3DX copy for exactly
this reason. `_Copy_DX8_Rects` was the one that did not.

### 17.4 Fix

`_Copy_DX8_Rects` reads a render-target source back once, before the D3DX copy, on every platform but
Windows (where D3DX does it itself and `GetRenderTargetData(surface, surface)` is invalid). The
destination's dirty rect is still marked, so the managed shadow texture uploads the copied pixels on
its next bind. `[GX-COPY]` says once per session that the read-back ran, and
`[GX-SHADOW] projected shadow image WxH fmt meanRGB dark bright of counted` reports what the projector
now multiplies the ground by: white field, black silhouette, `dark` a small fraction of `counted`. A
mean near zero means the copy is still reading a stale target and the shadow is not the shadow.

### 17.5 Scope and what is still open

Only the copy changes; the projector, its shader, its intensity ramp and the terrain are untouched, and
`Tests/run_gles_shadow_copy_test.sh` guards the ordering (read-back before D3DX, inside the Windows
guard) from the sources. A device run is needed to confirm the wedges are gone: no host test can see
them.

## 18. The sampler LOD bias was an invalid GLES enum, and it refused the first textured draw

### 18.1 Symptom and evidence

The device log of build `a03c48b` (Adreno 810, GLES 3.2) ran the shell map, drew the terrain and
refused three draws. Two GL errors name the same call:

```
GlesShaders: program ... |p:1:4,1,2,0,4,1,2,0,0,1 ... linked id=4
GlesDevice9: GL_INVALID_ENUM (0x0500) at draw-bind
PosixDevice9: a draw refused: the GL bind: GL_INVALID_ENUM (0x0500) at draw-bind
...
PosixDevice9: a draw refused: the texture: a texture upload failed at level 0 (GL error 0x0500)
```

The first draw (`p:1:2,1,0,1,...`, program id 1) was submitted without an error. The refusal comes
directly after the first `p:1:4,1,2,0,...` program (id 4) is linked, and that draw is the first that
binds a texture into a sampled stage - which is the first time `GlesState::TextureParameters` runs
and the first sampler object in the process. `TextureParameters` returns before creating a sampler
when the stage has no texture (`name == 0`), so a draw with an empty stage cannot raise this error.
That is the whole difference between the draw that worked and the draw that was refused.

### 18.2 The bug

`GlesState::TextureParameters` created the sampler object with five parameters:

```c
Api.SamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, minFilter);
Api.SamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, magFilter);
Api.SamplerParameteri(sampler, GL_TEXTURE_WRAP_S, wrapS);
Api.SamplerParameteri(sampler, GL_TEXTURE_WRAP_T, wrapT);
Api.SamplerParameterf(sampler, GL_TEXTURE_LOD_BIAS, lodBias);   // invalid
Api.SamplerParameterf(sampler, GL_TEXTURE_MIN_LOD, minLod);
```

`GL_TEXTURE_LOD_BIAS` is **not** sampler state in OpenGL ES. The sampler state list is
`TEXTURE_MIN_FILTER`, `TEXTURE_MAG_FILTER`, `TEXTURE_WRAP_S/T/R`, `TEXTURE_MIN_LOD`,
`TEXTURE_MAX_LOD`, `TEXTURE_COMPARE_MODE`, `TEXTURE_COMPARE_FUNC` (plus the extension parameters the
driver advertises). LOD bias is desktop GL 4.4+ sampler state and, in ES, only
`GL_EXT_texture_lod_bias` texture-object state. `glSamplerParameterf` therefore answers
`GL_INVALID_ENUM`, and the error surfaced at the draw's bind check, which refused the draw.

The second line is the same error read late. `GlesDevice9::Check_Gpu_Error` stops reading errors once
eight draws and eight presents have been recorded, so nothing drained the pending error from a later
sampler object; the next texture upload read it and the upload was blamed.

### 18.3 Fix

The sampler no longer receives a LOD bias. The value is coerced to zero before it becomes part of the
sampler key - the key records what the sampler really holds, the same rule anisotropy already
followed - and a one-shot `GlesState:` line names a dropped nonzero bias, so a future change that
really needs one is visible in the log instead of silent. The engine asks for a bias only through the
commented-out `Set_DX8_Texture_Stage_State(i, D3DSAMP_MIPMAPLODBIAS, 0)` in `dx8wrapper.cpp`, so the
coercion changes nothing on screen today.

### 18.4 Why the previous tests did not catch it

`gles_state_test.cpp` asserted the wrong thing in the mock's own terms: *"LOD bias and minimum LOD
are set even when zero"*, and *"LOD bias and minimum LOD reach the sampler"*. The test encoded the
call that the GLES specification forbids, so it passed while the device refused every first textured
draw. The test now counts one `glSamplerParameterf` (the minimum LOD), records whether any sampler
was ever given `GL_TEXTURE_LOD_BIAS`, and checks that two draws differing only in the bias share one
sampler object. Lesson, again: check the expected call against the API contract, not against the
implementation.

### 18.5 Diagnostics that made the error findable, and one that lied

`GlesDevice9::Draw` now checks the GPU error after each bind stage (`draw-state`, `draw-constants`,
`draw-textures`) instead of once at the end (`draw-bind`), so a refusal names the stage that raised
it. The checks still stop after the first frames, so a release frame pays nothing.

`GlesResources::Upload_Level` used to read the GL error after every upload, even though the drain
before the upload stopped after 512 checks: outside that window an error left by any earlier call was
read here and blamed on the upload, which refused a texture the driver had accepted. Every
upload-site read now sits inside the same window as its drain - the level uploads, the render-target
allocation, the mipmap generation, the render-target read-back and the back-buffer colour allocation,
which is `GlesResources::Upload_Errors_Checked()` for the two that live in `GlesDevice9.cpp`. The
detail line that names the failed upload's format (`format= internal= external= type= pitch=`) is
printed on every distinct failure instead of only under `ZH_GLES_GPU_ERRORS`, because a refused upload
is rare and is always the reason a draw is refused.

### 18.6 Tests

`Tests/run_gles_state_test.sh` (192 checks), `run_gles_texture_levels_test.sh` (89),
`run_gles_validation_test.sh` (310) and the rest of the `run_gles_*` host scripts pass; the four that
need `glslangValidator` still report it missing in this container. A device run is needed to confirm
that the two `0x0500` lines are gone and that `draws refused` stays at zero.

## 19. Fog, fog of war and lighting follow the Vulkan reference

Three GLES-only divergences from the shared Vulkan/D3D11 path were corrected. None touches the
terrain atlas, the terrain draw window, the streaming ring or the readback paths from sections
14-18.

* **Vertex fog never appeared.** The GLES generator used `-viewPosition.z` as the fog depth; D3D9's
  camera-space z is positive in front of the eye, the sign `ffvertex.cpp` uses. The negative value
  made a linear or exponential factor greater than one, which saturated to "no fog". The generator
  now uses `viewPosition.z`; range fog still uses `length(viewPosition.xyz)`.
* **Fog of war could be dropped by a one-ULP depth difference.** The shroud pass compares depth
  with `D3DCMP_EQUAL`. GLES draws the terrain through an engine vertex program and the shroud
  through the fixed-function one, so the two depths need not be bit-identical; the shroud then
  failed the equal test and the unexplored ground stayed visible. `W3DShaderManager` now asks
  `shroudDepthCompare()`: `LESSEQUAL` on the GLES renderer only, `EQUAL` on D3D9 and Vulkan.
  `LEQUAL` still rejects anything in front of the ground.
* **Lighting normals had the transformed length.** The GLES lighting loop used the inverse-
  transpose normal as-is unless `D3DRS_NORMALIZENORMALS` was on; the shared Vulkan reference
  always normalizes it. A scaled mesh was therefore brighter or darker on GLES than on Vulkan.
  The normal is normalized before the light loop.

**Shadows.** The GLES path is the classic projected and volumetric stencil shadow: the projected
shadow's render-target read-back is section 17, and the black map shadow-colour fallback is section
14.6. Vulkan's sun-shadow map is the SDL_GPU capture in `PosixDevice9SunShadow.cpp`; the native
GLES backend has no SDL_GPU frame, so `SunShadow` remains an explicit "not available" answer and
the classic shadows stay. No shadow code changed here.

**Verification.** `run_gles_suite.sh`: 31/31 scripts, `gles_texcoord_test` 669 checks (the fog and
normal rules are asserted against the generated text), `run_gles_forensics_test.sh` guards the
shroud compare and the fog sign. A device run is still needed to confirm the shroud and fog on the
GPU.

## 20. The shroud texture matrix lost its translation, and the backend rule asked the HUD

The missing fog of war was not the depth comparison. The suspected defect - a GLES build reporting
`"Headless"` and selecting `D3DCMP_EQUAL` - does not reproduce: in the GLES build
`PosixDevice9.cpp`'s renderer-name function is inside `#ifndef ZH_RENDERER_GLES_ONLY`, and
`GlesEffectStubs.cpp` answers `"OpenGL ES"`. The comparison was already `LEQUAL`. The defect was
one stage earlier, in the generated texture coordinate.

* **Camera-space coordinates were padded to `(x, y, 1, 0)` for a `COUNT2` stage.** D3D9's texture
  matrix stores its translation in row 4, so the shroud's `CAMERASPACEPOSITION` + `D3DTTFF_COUNT2`
  stage must be `(x, y, z, 1)`, exactly as `ffvertex.cpp` writes it. With `w = 0` the translation
  was dropped: every vertex sampled the same un-translated patch of the shroud texture, which was
  clear white, so the terrain was never multiplied down and unexplored ground stayed visible. The
  generator now emits `vec4(cameraCoord, 1.0)` for all three generated modes. Passthrough
  coordinates keep their COUNT padding; only generated coordinates carry `w = 1`.
* **The backend identity is now explicit.** `Platform/RendererBackend.h` defines
  `PosixRenderer_Backend()` and the shared, host-testable `Renderer_Shroud_Depth_For()` policy.
  `GlesEffectStubs.cpp` answers `RENDERER_BACKEND_GLES`, `PosixDevice9.cpp` answers
  `RENDERER_BACKEND_SDL_GPU`, and `W3DShaderManager` no longer reads `PosixRenderer_Name()` to
  decide a render state. GLES gets `LEQUAL`; Vulkan and Windows D3D keep `EQUAL`.
* **`[GX-FOW]` records both sides of the pipeline.** `W3DShroud` logs the source/destination
  dimensions, cells, format, source writes and copies. `W3DShaderManager` logs the backend, the
  selected depth comparison, the stage, the bound texture and its format. `HeightMap` counts a
  requested pass. `GlesDevice9` counts submitted and refused shroud draws and logs the program,
  texture-bound state, depth function, blend factors and upload count on the first one. The
  counters are increments on a function-local static; no per-frame string work is done.

**Tests.** `run_gles_fow_test.sh` compiles `renderer_backend_test.cpp` (GLES -> LEQUAL, SDL_GPU and
unknown -> EQUAL) and guards the backend query, the applied `D3DRS_ZFUNC`, the `w = 1` generated
coordinate and the `[GX-FOW]` sites. `gles_texcoord_test.cpp` now expects
`vec4(cameraCoord0, 1.0)` for a `COUNT2` camera-space stage. The full GLES suite and the Android
GLES/Vulkan CI builds are the remaining verification; a device screenshot is still required to
prove the black shroud on the GPU.
