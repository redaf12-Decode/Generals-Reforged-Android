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
| `W3DVolumetricShadow.cpp` | One `[GX-SHADOW] classic stencil compositing draw` line per session: real colour (hex + RGBA), quad rect, stencil ref/mask, blend `DESTCOLOR*ZERO`, depth `ALWAYS`, colour-write mask. One `GetRenderState` per session. |
| `W3DShadow.cpp` | One `[GX-SHADOW] classic shadow pass` line, plus the A/B switch `GENERALS_DISABLE_CLASSIC_SHADOWS` (unset by default; only skips the classic shadows, never changes their colour or blend). |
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

No rendering fix is justified from the current evidence. The blend and vertex-layout paths are
correct, the stencil attachment exists, and the remaining unknown is the map's shadow colour and
the actual stencil coverage, which need the device log. The `0801d48` probe fix remains the only
confirmed rendering change in this branch.

### 14.7 Device tests still required

* `[GX-SHADOW] classic stencil compositing draw` `colour=` on the affected map.
* A/B run with `GENERALS_DISABLE_CLASSIC_SHADOWS`.
* `[GX-TERRAIN-DRAW] tiles drawn=… culled=…`.
* `GLES session readbacks=… cpu=… max=…`.
* Frame times after the probe fix.
