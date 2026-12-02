# MYSOREZ Native GLES Reference Audit — RAW 8.1

Target repository: `redaf12-Decode/Generals-Reforged-Android`
Target branch: `Kilo/dist-code-link-fix`
Target commit audited: `5c8dbed` (RAW 7.6). Initial inspection started at `e296dfb`; the
audit was rebased onto RAW 7.1-7.6, and findings already fixed by those commits are marked
resolved rather than reported as open.
Reference repository: `https://github.com/MYSOREZ/GeneralsZH-Android-Port`
Reference commit inspected: `aeaaf33727eef5e4ba4ab11ccc9a3f7a75867a7e` (`main`, v1.4.3 release, 2026-11-26)
Audit date: 2026-12-01
Mode: static, read-only. No rendering code was changed in this phase.

This document compares the reference native GLES backend (`d3d8gles`) with the existing
Reforged native GLES backend (`GlesDevice9` and its dependencies). It is deliberately not a
porting plan. The reference is a D3D8 fixed-function implementation; the target is a D3D9
implementation that also compiles engine shader programs. Only algorithms that preserve
D3D9 semantics and the target's single-context architecture are marked safe.

The existing defect record is `docs/android-port/GLES-RENDERING-AUDIT.md` (referred to below
as "the main audit"). This document adds reference-specific evidence and does not replace,
reopen, or silently close the main audit's findings. In particular, the RGB565 half of A-07
is still open in the main audit; RAW 7.2 addressed its aspect/presentation half (centred
letterbox/pillarbox and rotation bypass) on the current branch. This audit does not declare
the renderer fixed.

---

## 1. Verdict

The reference implementation is **not a drop-in replacement** and must not be transplanted:

- It implements **D3D8**, not D3D9. Its interfaces, FVF handling, caps, state block defaults,
  texture-stage limit, and surface rules are D3D8-shaped.
- It implements **fixed-function only**. `CreateVertexShader` and `CreatePixelShader` return
  `D3DERR_NOTAVAILABLE`; the caps report no programmable shaders
  (`Core/Libraries/Source/d3d8gles/src/d3d8gles.cpp:1658`, `:1725`). It therefore cannot fix
  the target's `D3DXCompileShader` absence or prove the target's engine-shader path.
- It uses a **render thread with a command ring** (`gles_thread.cpp`), while the target owns
  the SDL GL context on the engine thread and calls GLES directly.
- Its Android build is an **alternate backend next to DXVK**, and it can optionally load a
  prebuilt **ANGLE** `libGLESv2_angle.so`. The target's RAW 6 contract is a GLES-only binary
  that links system `libGLESv3.so` and `libEGL.so` and no Vulkan loader.
- It contains a **virtual backbuffer / SGSR present path** and Qualcomm BSD-3-Clause shader
  code, plus direct D3D8 engine hooks that do not exist in the D3D9 target.

What the reference does provide is a small set of **implementation patterns that can be
reimplemented safely in the target**:

1. Request 8-bit red, green, blue and alpha in the SDL GL attributes before window creation,
   and log the actual default-framebuffer bit depths. The target currently requests only
   ES 3.1, depth 24, stencil 8 and double buffering (`GlesContext::Set_Window_Attributes`),
   which is consistent with SDL choosing RGB565 for the reported window.
2. Force destination alpha to 1 for a D3D9 screen clear. The reference does this for the
   default framebuffer and its virtual backbuffer
   (`gles_pipeline.cpp:3874`). The target only forces alpha opaque in `Present`; a frame that
   clears with an engine-chosen alpha and then uses `D3DBLEND_DESTALPHA` can blend against
   the wrong destination alpha.
3. Disable GL dithering at context creation, or translate `D3DRS_DITHERENABLE`. The reference
   disables it once (`gles_pipeline.cpp:551`); the target never does.
4. Support two-sided stencil through `glStencilOpSeparate` rather than refusing the state.
   The reference implements this (`gles_pipeline.cpp:2185`). The target loads the GL entry
   point but `GlesDevice9::Validate_State` refuses `D3DRS_TWOSIDEDSTENCILMODE`. No current
   engine caller was found, so this is parity work, not a demonstrated cause of the observed
   frame.

The strongest target defects found through this comparison are not "reference features":
they are places where the target's behavior is worse than both D3D9 and the reference:
RGB565 selection, screen-clear alpha, refusing point sprites, ignoring anisotropy while
advertising it, overstating caps, and a 16-bit depth fallback for the logical back target.
Flat shading was a real target refusal until RAW 7.3 (`27c4303`); the current branch now
implements it and it is recorded in §7.4 as resolved, not open.

---

## 2. Reference repository map

All paths are relative to the reference repository root.

| Path | Lines | Role |
| --- | ---: | --- |
| `Core/Libraries/Source/d3d8gles/include/d3d8gles.h` | 108 | Public C entry points: `Direct3DCreate8_GLES`, `d3d8gles_resize`, backend selection, virtual backbuffer, draw categories, UI timing, present cap. |
| `Core/Libraries/Source/d3d8gles/src/d3d8gles.cpp` | 2207 | D3D8 device/resource interfaces, state storage, surface upload, present, caps. Fixed-function only. |
| `Core/Libraries/Source/d3d8gles/src/gles_pipeline.cpp` | 4454 | The D3D8-to-GL translator: FVF parsing, program generation/cache, uniforms, render state, texture upload, samplers, FBOs, clear, present, virtual backbuffer. |
| `Core/Libraries/Source/d3d8gles/src/gles_pipeline.h` | 701 | `WebGLPipeline`, `WebGLDevice`, `WebGLTexture`, `WebGLSurface`, caches, thread-visible state. |
| `Core/Libraries/Source/d3d8gles/src/gles_dispatch.cpp` | 1006 | GL entry-point dispatch, optional ANGLE loading, driver upload timing/perf counters. |
| `Core/Libraries/Source/d3d8gles/src/gles_thread.cpp` | 643 | Render thread, command ring, fence proxies, context backup/restore around Android pause/resume. |
| `Core/Libraries/Source/d3d8gles/CMakeLists.txt` | 52 | Builds the static `d3d8gles` target and links SDL3; Android also has an ANGLE prebuilt directory. |
| `cmake/dx8.cmake` | 790 | Builds DXVK on Android (the default reference backend) and integrates the optional GLES/ANGLE path. |
| `Core/Main/SDL3Main.cpp` | — | Android GL attributes and window creation; reference sets 8/8/8/8, depth 24, stencil 8 at lines 1210-1232. |
| `Core/Libraries/Source/d3d8gles/angle-prebuilt/arm64-v8a/libGLESv2_angle.so` | binary | Optional ANGLE GLES implementation. Not used by the target. |

Reference dependencies:

- D3D8 headers and D3D8 device interfaces.
- SDL3 (`SDL_GL_CreateContext`, `SDL_GL_SwapWindow`, SDL window/EGL ownership).
- System EGL/GLES3, or optional ANGLE via `dlopen`.
- DXVK/Vulkan for the default reference Android backend (`cmake/dx8.cmake`).
- Engine-side D3D8 hooks in `Core/Libraries/Source/WWVegas/WW3D2/dx8wrapper.cpp`,
  `Core/GameEngineDevice/Source/.../render2d.cpp`, `W3DVolumetricShadow.cpp`, etc.

---

## 3. Reference rendering pipeline

```
D3D8 IDirect3DDevice8 / IDirect3DTexture8 calls
        |
        v
WebGLDevice (Core/Libraries/Source/d3d8gles/src/d3d8gles.cpp)
        |
        v
WebGLPipeline::get() (gles_pipeline.cpp)
  - parseFVF / getProgram / computeProgramKey
  - generate GLSL ES 3.00 fixed-function shaders
  - applyFixedState / applyUniforms / bindTextures
  - uploadTexture / applySamplerState
  - setRenderTarget / clear / present
        |
        +--> command ring / fence proxies (gles_thread.cpp)
        +--> GL dispatch and optional ANGLE (gles_dispatch.cpp)
        |
        v
SDL3 GL context -> EGL -> vendor GLES driver -> Android surface
```

Key reference behaviors observed:

- **Context creation** is in `WebGLPipeline::initContext`. SDL attributes are set earlier
  in `Core/Main/SDL3Main.cpp` before `SDL_CreateWindow`; `initContext` only creates and makes
  the context current.
- **Render thread**: `gles_thread.cpp` moves GL work to a dedicated thread and keeps the
  engine thread on proxies. It contains context backup/restore for Android lifecycle.
- **Dispatch**: `gles_dispatch.cpp` resolves GL entry points, optionally loads ANGLE, and
  times uploads.
- **Shader path**: the reference generates GLSL ES 3.00 from D3D8 fixed-function state. It
  has no programmable shader path. Its `parseFVF` handles D3D8 FVF and at most two texture
  stages (`bindTextures` loops `s < 2`).
- **Texture path**: `uploadTexture` uploads D3D8 surface formats, decodes DXT in software when
  S3TC is absent, and uses `glGenerateMipmap` for uncompressed multi-level textures.
- **Present path**: `present()` owns the final draw to the drawable, and the optional virtual
  backbuffer is implemented inside the pipeline, not as a D3D device feature.

The reference's own comments mark several Android changes as low-confidence experiments. The
most important is `ANativeWindow_setBuffersGeometry(RGBX_8888)` in `initContext`, explicitly
labelled "EXPERIMENT (low confidence)". That is evidence of what the reference tried, not
evidence that it is a portable fix.

---

## 4. Reforged target pipeline

Target paths are relative to `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/`.

| Path | Lines | Role |
| --- | ---: | --- |
| `GlesApi.h` / `GlesApi.cpp` | 384 / 156 | GLES entry points and constants loaded through SDL. |
| `GlesContext.h` / `GlesContext.cpp` | 77 / 152 | SDL-owned GL context, ES 3.1 floor, current/swap lifecycle. |
| `GlesDirect3D9.h` / `GlesDirect3D9.cpp` | 22 / 57 | `IDirect3D9` factory for the GLES device. |
| `GlesDevice9.cpp` | 1817 | D3D9 device: draw, state translation, targets, clear, present, context recovery. |
| `GlesResources.cpp` | 821 | Texture/buffer/FBO storage, upload, blit, readback, lifetime. |
| `GlesState.cpp` | 839 | GL state cache, capability toggles, samplers, texture-unit bindings. |
| `GlesShaders.cpp` | 421 | Program build, compile, link, introspect, in-memory cache, refusal accounting. |
| `GlesProgramText.cpp` | 606 | Fixed-function GLSL ES 3.10 generator; engine-program GLSL assembly. |
| `GlesProgramKey.cpp` | — | Exact cache key for the generated program. |
| `GlesTexture.cpp` | 305 | D3D9 format storage mapping, mip plan, DXT decode. |
| `GraphicsBackend.cpp` | — | Selects GLES versus Vulkan; GLES-only build forces GLES. |

```
IDirect3DDevice9 calls
        |
        v
PosixDevice9 (shared D3D9 front end: state, descriptions, constants)
        |
        v
GlesDevice9
  - Gpu_Draw / Bind_Target / Apply_State / Bind_Constants / Bind_Textures
  - GlesProgramKey -> GlesProgramText -> GlesShaders
  - GlesResources (textures, buffers, FBOs, readback)
  - GlesState (state cache, sampler objects, texture units)
        |
        v
GlesApi -> SDL_GL_CreateContext / SDL_GL_SwapWindow -> EGL -> Adreno GLES
```

The target has no render thread, no command ring, no DXVK, no ANGLE and no SDL_GPU in the
GLES-only build. Given the target's engine integration, that is the right architecture: D3D9
calls are made synchronously from the engine thread, and `GetRenderTargetData`, `LockRect`,
`UpdateSurface` and `StretchRect` expect that thread to own the context.

---

## 5. Architecture comparison

| Subsystem | Reference (`d3d8gles`) | Target (`GlesDevice9`) | Assessment |
| --- | --- | --- | --- |
| Graphics API | D3D8 | D3D9 | No interface transplant. |
| Shader model | Fixed function only; caps report vs=0/ps=0 | Fixed function plus engine shader programs; caps report vs/ps 1.1 | Reference cannot fix the target's `D3DXCompileShader` path. |
| GLSL version | `#version 300 es` | `#version 310 es`, explicit locations, UBOs | Target requirement is correct for its shader generator. |
| Texture stages | 2 | Up to `GlesProgram::MAXIMUM_SAMPLERS` (16) | Reference's stage code must not be copied. |
| Context ownership | SDL context moved to a render thread | SDL context owned by the engine thread | Keep target model. |
| Submission | Command ring, fences, proxies | Direct GL calls | Keep target model unless a measured stall proves otherwise. |
| State cache | One fixed-state key plus group re-issue | Per-call `GlesState` cache | Target is already finer-grained. |
| Uniforms | Individual uniforms, sub-block caches | `std140` UBOs with whole-block memcmp and dirty ranges | Target is at least as good; do not replace. |
| Vertex layout | Per-draw FVF parse, VAO cache | Per-draw layout plus state-cached attribute pointers | Target's cache already suppresses redundant calls; no VAO needed. |
| Textures | CPU BGRA-to-RGBA conversion, DXT decode, 2 stages | GPU swizzle, DXT decode, mip plan, sampler objects, 16 stages | Target is more complete. |
| Render targets | Virtual backbuffer, shared depth renderbuffer | `Back_Target` for logical/drawable mismatch, per-target FBO cache, shared/private depth | Target architecture is different; do not transplant. |
| Readback | `readbackRenderTarget` assumes top-row-at-attachment-row-0 and does not flip | `Read_Framebuffer_Into_Image` flips GL bottom-up rows to D3D top-down | Target's flip is consistent with its viewport convention; do not copy the reference's no-flip. |
| Presentation | Virtual backbuffer, optional SGSR, split UI | `Back_Target` + `glBlitFramebuffer`; RAW 7.2 added centred letterbox/pillarbox and rotation bypass | Target now handles aspect; a high-resolution UI split/upscaler is still absent. Do not transplant the reference's D3D8 hooks. |
| Android build | DXVK default, GLES alternate, optional ANGLE | GLES-only, system GLESv3/EGL, no Vulkan | Keep target contract. |
| License | GPLv3 + EA additional terms; Qualcomm BSD-3 shader | GPLv3 + identical EA additional terms | Compatible, but preserve notices and mark modifications. |

---

## 6. Reference findings and integration classification

### 6.1 Safe to reimplement in the target

These are behavior-level patterns only. They do not require D3D8 types, the render thread,
ANGLE, DXVK, or engine-side hooks.

#### R-01 — Request 8-bit colour and alpha in the SDL GL attributes

| Field | Value |
| --- | --- |
| Source | Reference: `Core/Main/SDL3Main.cpp:1210-1232` (`SDL_GL_SetAttribute` before `SDL_CreateWindow`). Target: `GlesContext.cpp:45-53` (`GlesContext::Set_Window_Attributes`). |
| Actual reference behavior | Requests `SDL_GL_RED_SIZE=8`, `GREEN=8`, `BLUE=8`, `ALPHA=8`, `DEPTH=24`, `STENCIL=8`, `DOUBLEBUFFER=1`; ES 3.0 context. |
| Actual target behavior | Requests ES 3.1, double buffering, depth 24, stencil 8. It does **not** request red/green/blue/alpha sizes. SDL is therefore free to choose RGB565. |
| Expected D3D9 behavior | The D3D9 back buffer has the format in `D3DPRESENT_PARAMETERS`; the engine reports `D3DFMT_X8R8G8B8`/RGBA8888. The window surface should offer at least 8 bits per colour channel when the device can. |
| Why it can cause the observed defect | RGB565 produces colour banding, green/magenta edge fringes on UI glyphs and icons, and reduced alpha precision in the final present. It does not alone explain a fully black first frame, but it directly matches the reported "RGB565 2390x1077" versus "RGBA8888 2640x1200" mismatch. |
| Evidence and confidence | Reference attributes and target attributes are explicit in source. The device log reports RGB565. High confidence for the configuration gap; medium confidence for how much of the menu corruption it explains. |
| Proposed correction | Add `SDL_GL_SetAttribute` calls for red, green, blue and alpha size 8 in `GlesContext::Set_Window_Attributes`, before window creation. Keep the ES 3.1, depth 24 and stencil 8 requests. After context creation, log `GL_RED_BITS`, `GL_GREEN_BITS`, `GL_BLUE_BITS`, `GL_ALPHA_BITS` through `Report_Frame_Target` (already present) and fail over to the current attributes if context creation fails. Do not use `ANativeWindow_setBuffersGeometry`; it changes the native buffer behind SDL/EGL and is marked low-confidence in the reference itself. |
| Regression risk | Medium. An RGBA8888 EGL config can be slower or unavailable on some surfaces. The fallback must be tested on the Adreno 810 and at least one 565-only surface. Requesting alpha 8 makes destination-alpha behavior visible; R-02 becomes necessary, not optional. |

#### R-02 — Force opaque destination alpha for D3D9 screen clears

| Field | Value |
| --- | --- |
| Source | Reference: `gles_pipeline.cpp:3874` (`if (m_curFBO == 0 || ... ) c[3] = 1.0f`). Target: `GlesDevice9.cpp:1470` (`GlesDevice9::Clear`), `:679` (`Make_Default_Opaque`). |
| Actual reference behavior | The reference replaces the caller's clear alpha with 1.0 for the default framebuffer and the virtual backbuffer; offscreen render targets keep the caller's alpha. |
| Actual target behavior | `Clear` writes the caller's colour alpha into whatever target is bound, including the default framebuffer or `Back_Target`. `Make_Default_Opaque` only forces the default framebuffer's alpha to 1 later, during `Present`. |
| Expected D3D9 behavior | On Windows a D3D9 back buffer has no compositor-visible alpha; the engine is free to pass arbitrary alpha to `Clear`. On Android the default framebuffer can be RGBA8888. A screen-equivalent target should therefore present an opaque destination alpha. |
| Why it can cause the observed defect | `Back_Target` is created as `GL_RGBA8` regardless of `Parameters.BackBufferFormat` (`GlesDevice9.cpp:546`), so it has a real alpha channel even when the D3D9 format is `X8R8G8B8`. The engine's water-edge path sets `D3DBLEND_DESTALPHA`/`D3DBLEND_INVDESTALPHA` (`W3DWater.cpp:5983`, `PosixDevice9Draw.cpp:1225`). If the frame clear wrote an engine alpha such as `m_minWaterOpacity`, those blends read the wrong destination alpha. Menus that use destination alpha or alpha-to-coverage-like blends can become transparent or dark. `Make_Default_Opaque` runs too late to help draws earlier in the frame. |
| Evidence and confidence | Reference code and target code both explicit; engine blend use is explicit. Confidence high for the semantic difference; medium for its exact contribution to the reported menu corruption. |
| Proposed correction | In `GlesDevice9::Clear`, if the bound target is `BackBuffer` (or the logical `Back_Target` that stands in for the screen), replace the alpha component with 1.0 before `glClearColor`. Keep the caller's alpha for true offscreen render targets (water reflections, shadow maps). Restore no state beyond what `Clear` already restores. |
| Regression risk | Low-Medium. Water reflection targets must keep their real alpha. Restrict the rule to `RenderTargets[0] == BackBuffer` or `FrameBackTargetKnown && FrameBackTarget == present target`, not every FBO. |

#### R-03 — Disable GL dithering, or translate `D3DRS_DITHERENABLE`

| Field | Value |
| --- | --- |
| Source | Reference: `gles_pipeline.cpp:551` (`glDisable(GL_DITHER)`). Target: `GlesContext.cpp` (`Create`), `GlesDevice9.cpp:808` (`Apply_State`). |
| Actual reference behavior | Dither is disabled once at pipeline initialization. |
| Actual target behavior | No `glDisable(GL_DITHER)` at context creation; `Apply_State` never reads `D3DRS_DITHERENABLE`. GL's default `GL_DITHER` is enabled. |
| Expected D3D9 behavior | `D3DRS_DITHERENABLE` defaults to false in D3D9 and the engine can set it. D3D9 dithering is a specific ordered-dither behaviour, not GL's implementation-defined dither. |
| Why it can cause the observed defect | On an RGB565 surface, GL dithering adds a visible ordered/noisy pattern to gradients and UI panels. That is "corrupted graphics" in the sense of noise/banding, not geometry corruption. |
| Evidence and confidence | Source inspection; no target `GL_DITHER` call and no `D3DRS_DITHERENABLE` handling. High confidence for the omission; medium for visual impact. |
| Proposed correction | Call `glDisable(GL_DITHER)` once in `GlesContext::Create` after entry-point load. If exact D3D9 semantics are wanted later, translate `D3DRS_DITHERENABLE` through `GlesState`; leaving it off matches the engine's normal state. |
| Regression risk | Low. Disabling dither changes only quantization noise; it cannot affect geometry, depth or alpha. Test one 565 surface and one 8888 surface. |

#### R-04 — Two-sided stencil, if the engine ever sets it

| Field | Value |
| --- | --- |
| Source | Reference: `gles_pipeline.cpp:2185` (`glStencilOpSeparate(GL_FRONT, ...)` / `(GL_BACK, ...)`), `gles_pipeline.cpp:2095` (cull disabled). Target: `GlesDevice9.cpp:915` (`Validate_State` refuses `D3DRS_TWOSIDEDSTENCILMODE`); `GlesApi.h:274` already declares `StencilOpSeparate`; `GlesState.cpp:259` only sets `GL_FRONT_AND_BACK`. |
| Actual target behavior | Any draw with `D3DRS_TWOSIDEDSTENCILMODE != 0` is refused before submission. |
| Expected D3D9 behavior | D3D9 supports separate front/back stencil operations (`D3DRS_CCW_STENCILFAIL/ZFAIL/PASS/FUNC`). |
| Why it can cause the observed defect | If the engine sets two-sided stencil, the entire draw is refused, not degraded. No current engine caller was found in the searched engine sources; the main audit's table marks it engine-unused. It is therefore not a demonstrated cause of the reported menus. |
| Evidence and confidence | Reference implements it; target explicitly refuses it; target already loads `glStencilOpSeparate`. High confidence for the API gap; low confidence for current engine impact. |
| Proposed correction | If implemented later: add `GlesState::StencilOpSeparate` (front/back) and `StencilFuncSeparate`, map `D3DRS_STENCIL*` to front and `D3DRS_CCW_STENCIL*` to back when `TWOSIDEDSTENCILMODE` is on, disable cull for that draw (D3D9 does not require it, but avoids a face disappearing), and remove the refusal. Do not copy the reference's cull mapping; see §6.2. |
| Regression risk | Medium. The state cache must key two-sided mode and both operation sets, or a stale one-sided state will leak across draws. Add a host state test before enabling. |

#### R-05 — X1R5G5B5 storage is a reference parity item, not a demonstrated defect

| Field | Value |
| --- | --- |
| Source | Reference: `gles_pipeline.cpp:1729` handles `D3DFMT_X1R5G5B5` and `D3DFMT_A1R5G5B5`. Target: `GlesTexture.cpp:130` handles A1R5G5B5 but not X1R5G5B5; `PosixD3D9Caps.cpp:51` does not advertise X1R5G5B5. |
| Actual target behavior | `CheckDeviceFormat` returns unsupported, so the engine should not create an X1R5G5B5 texture. If a texture is created anyway, `Gles_Texture_Storage_Of` refuses it. |
| Expected D3D9 behavior | D3D9 supports X1R5G5B5. The target is a D3D9 device and may eventually need it. |
| Why it can cause the observed defect | It cannot, while the caps do not advertise it. The engine selects formats from caps, and the main audit records that X1/X4 are not advertised. |
| Evidence and confidence | High for the table gap; low for observed impact. |
| Proposed correction | If API parity is wanted, add X1R5G5B5 as `GL_RGB5_A1` with a forced opaque alpha (the reference repacks it) and X4R4G4B4 as `GL_RGBA4` with alpha 1, then add them to `isTextureFormat` and the host texture test. Do not do this to "fix" the menus; there is no evidence the engine selects them. |
| Regression risk | Low. New format paths only; add host tests. |

#### R-06 items deliberately deferred

- **Program binary disk cache** (`gles_pipeline.cpp:1111`/`:1147`). The target has a correct
  in-memory cache. A disk cache would reduce cold-start shader compilation, but it must be
  keyed by driver/vendor/renderer/version, must handle `glGetProgramBinary` failure, must
  re-run `Introspect` after loading, and must store under an app-private directory. This is a
  performance change, not a fix for the reported visual defects.
- **Dynamic streaming ring** (`streamToRing`/`streamIndices`). The target's
  `GlesResources::Buffer` already orphans with `glBufferData` and sub-updates dirty ranges.
  A ring may reduce stalls for `DrawPrimitiveUP`, but it needs a measured profile and exact
  byte counts, not the target's current upper-bound `primCount * 3 * stride` allocation.
- **Virtual backbuffer/SGSR split present**. This is a large presentation feature with
  reference-specific D3D8 engine hooks. It should be designed against the target's
  `IDirect3DDevice9::Present`/`Reset`, not copied.

### 6.2 Unsafe, incompatible, or do not transplant

| Reference item | Why it must not be copied | What the target should do instead |
| --- | --- | --- |
| `gles_thread.cpp` render thread, command ring, fence proxies, context backup/restore | The target's `GlesContext` and `GlesState` are engine-thread-local; moving the context breaks synchronous readback, locking, `StretchRect`, and SDL Android lifecycle assumptions. | Keep the single-thread direct path. If a stall is measured, add a scoped command buffer or ring inside the existing thread, not a second context owner. |
| `gles_dispatch.cpp` optional ANGLE `dlopen` and `libGLESv2_angle.so` | ANGLE is a second GL implementation; loading it changes EGL/context ownership, adds large binaries and license notices, and defeats RAW 6's GLES-only/system-link contract. | Use SDL's GLES context and `SDL_GL_GetProcAddress` only. Keep the ELF gate that requires `libGLESv3.so`/`libEGL.so` and no `libvulkan.so`. |
| `cmake/dx8.cmake` DXVK Android build | DXVK is Vulkan; the target branch deliberately excludes SDL_GPU/Vulkan and validates no `libvulkan.so`. | Keep `gles_backend` linking `GLESv3 EGL android log`; do not add DXVK, Mesa, or ANGLE. |
| D3D8 interfaces, FVF parsing, caps, state defaults, 2-stage texture path | D3D8 differs from D3D9 in shader handles, FVF rules, stage limits and resource semantics. The target has a D3D9 front end and 16-stage programs. | Use `GlesProgramKey`/`GlesProgramText` and the D3D9 state translator already present. |
| Engine hooks `d3d8gles_SetVirtualBackbuffer`, `d3d8gles_UpscaleSceneNow`, `d3d8gles_SetTwoSidedStencil`, draw categories | These are calls from the reference's D3D8 `dx8wrapper.cpp`/shadow code; the target's engine code does not contain them and must not be edited to speak a backend-specific API. | Express behavior through D3D9 state or `IDirect3DDevice9` methods. Two-sided stencil, if needed, is a state translation (R-04). |
| `ANativeWindow_setBuffersGeometry(..., WINDOW_FORMAT_RGBX_8888)` | The reference itself labels it low-confidence; it changes the native buffer format behind SDL/EGL and can desynchronize the EGL config from the surface. | Request 8-bit attributes through SDL (R-01) and log the actual bits. Do not call `ANativeWindow_*` directly. |
| Reference VAO cache (`bindVertexLayout`, `enableAttribs`) | The target has no VAO cache and its `GlesState` already suppresses redundant `VertexAttribPointer` calls. A VAO cache adds object lifetime, element-buffer coupling and eviction hazards for little gain. | Keep the state-cached pointer path; measure `ptr-refresh` before considering a VAO. |
| Reference `m_yFlip`/`readbackRenderTarget` no-flip orientation | The reference's shaders have a different clip-space convention and its readback assumes row 0 is D3D's top row. The target's viewport flip and `write_readback` flip are self-consistent. | Do not copy the constant or the no-flip readback. Validate the target's orientation with a device checkerboard/screenshot. |
| Reference cull mapping (`D3DCULL_CW -> GL_BACK`, default `glFrontFace(GL_CCW)`) | The target explicitly calls `State.FrontFace(GL_CW)`, so its cull mapping is the opposite but equivalent. Copying only one half would cull the wrong face. | Keep `GL_CW` plus the target's cull mapping, or change both together and add a winding test. |
| Reference `clear()` "viewport region only" behavior | D3D9 `Clear` is affected by the scissor rectangle; the target's `Apply_Scissor_State` is deliberate and the main audit records the D3D9 scissor semantics. | Keep the target's scissor-aware clear. Do not adopt the reference's viewport-only clear. |
| Qualcomm SGSR shader in `gles_pipeline.cpp:2744` | It is BSD-3-Clause Qualcomm code, not the project's GPLv3+additional-terms code; reusing it requires its own notice and a decision about the upscaler. | If upscaling is ever added, write or vendor it as an explicitly licensed component, with notices. |
| Reference virtual backbuffer / split UI present | The feature is integrated through D3D8 engine hooks and a reference-specific framebuffer model. | Design it against the target's D3D9 Present/Reset and `Back_Target`; treat it as a separate feature, not a transplant. |

---

## 7. Target defects found through the comparison

Each finding below records the required fields. Findings that were checked and found **not**
to be defects are recorded in §7.9 so they are not "fixed" later by mistake.

### 7.1 T-01 — No 8-bit colour/alpha request; RGB565 is an allowed default

| Field | Value |
| --- | --- |
| Exact source and function | `GlesContext.cpp:45` `GlesContext::Set_Window_Attributes`; diagnostic in `GlesDevice9.cpp:699` `GlesDevice9::Report_Frame_Target`. |
| Actual code behavior | Sets ES profile/version 3.1, double buffer, depth 24, stencil 8. No red/green/blue/alpha size is requested. |
| Expected D3D9 behavior | The D3D9 back buffer is the requested `BackBufferFormat` (RGBA8888/X8R8G8B8 here); the window should provide 8-bit colour channels where available. |
| Why it can cause the observed defect | The EGL config can be RGB565, which explains banding, colour fringing and poor alpha precision on menus. It does not by itself explain a black frame. |
| Evidence and confidence | The attributes are absent in source; the device log reports RGB565. The main audit records the same as A-07. Confidence high for the gap, medium for the visual share. |
| Proposed correction | Add `SDL_GL_SetAttribute(SDL_GL_RED_SIZE/GREEN_SIZE/BLUE_SIZE/ALPHA_SIZE, 8)` before window creation; keep the current values as fallback if `SDL_GL_CreateContext` fails; log actual `GL_*_BITS`. |
| Regression risk | Medium (EGL config availability/performance). Test the Adreno 810 and a 565-only surface; retain a fallback path. |

### 7.2 T-02 — Screen clear writes the caller's alpha; `Make_Default_Opaque` runs only at present

| Field | Value |
| --- | --- |
| Exact source and function | `GlesDevice9.cpp:1470` `GlesDevice9::Clear`; `GlesDevice9.cpp:679` `GlesDevice9::Make_Default_Opaque`; engine use in `W3DWater.cpp:5983` and `PosixDevice9Draw.cpp:1225`. |
| Actual code behavior | `Clear` converts the D3DCOLOR's alpha (`color >> 24`) to `glClearColor` and writes it to the bound target. The default framebuffer's alpha is forced to 1 only in `Present`, after all draws. |
| Expected D3D9 behavior | Screen clear alpha is not compositor-visible on Windows; a D3D9 back buffer is colour-only from the engine's perspective. The screen-equivalent target should be opaque. |
| Why it can cause the observed defect | `D3DBLEND_DESTALPHA`/`INVDESTALPHA` water and foam blends read the destination alpha. If the clear wrote a low alpha, water/menu blends become transparent or dark. Making the final present opaque does not repair earlier destination-alpha reads. |
| Evidence and confidence | Reference explicitly forces `c[3] = 1.0` for its screen target; target does not. High confidence for the semantic difference; medium for exact menu impact. |
| Proposed correction | In `Clear`, force alpha 1.0 when the target is `BackBuffer` or the logical `Back_Target` that represents the screen; keep caller alpha for offscreen targets. |
| Regression risk | Low-Medium. Must not apply to water reflection or shadow render targets. Add a destination-alpha test. |

### 7.3 T-03 — GL dithering is left enabled and `D3DRS_DITHERENABLE` is ignored

| Field | Value |
| --- | --- |
| Exact source and function | `GlesContext.cpp:57` `GlesContext::Create`; `GlesDevice9.cpp:808` `GlesDevice9::Apply_State`. |
| Actual code behavior | No `glDisable(GL_DITHER)`; no read of `D3DRS_DITHERENABLE`. GL's default dither is enabled. |
| Expected D3D9 behavior | D3D9 dither defaults off and is an explicit render state. |
| Why it can cause the observed defect | Adds ordered/noisy dither to gradients and UI panels on an RGB565 surface; visible as "corrupted" banding/noise, not a black frame. |
| Evidence and confidence | High for the omission; medium for visual severity. The reference disables dither at `gles_pipeline.cpp:551`. |
| Proposed correction | `glDisable(GL_DITHER)` in `GlesContext::Create`; optionally map `D3DRS_DITHERENABLE` if exact state parity is required. |
| Regression risk | Low. No geometry/depth effect. |

### 7.4 T-04 — Flat shading was refused before RAW 7.3; now implemented (no longer a defect)

| Field | Value |
| --- | --- |
| Exact source and function | Current: `GlesDevice9.cpp:902` `GlesDevice9::Validate_State` no longer refuses `D3DRS_SHADEMODE`; `GlesProgramKey.cpp` keys `VertexPipelineDescription::FlatShading` and `CombinerDescription::FlatShading`; `GlesProgramText.cpp` emits `flat out`/`flat in` for the colour varyings. Engine callers that need it: `W3DVolumetricShadow.cpp:3834` and `:4891`. |
| Actual code behavior | RAW 7.3 (commit `27c4303`) removed the refusal and generates a flat-qualified program variant. Texture coordinates and fog remain interpolated; Gouraud remains the default. |
| Expected D3D9 behavior | `D3DSHADE_FLAT` uses one vertex's colour for the primitive; D3D9 performs that pass. |
| Why it can cause the observed defect | It no longer does. Before RAW 7.3 the entire volumetric-shadow draw was refused; that was a real missing-render path. The current code is correct at the API level; device visual verification is still required. |
| Evidence and confidence | Commit `27c4303` and the current source. High confidence that the refusal is gone; medium confidence that the flat shader path has been visually validated on Adreno. |
| Proposed correction | None for the refusal. Add a device scene with flat-shaded shadow volumes and a host check that a `FlatShading` description produces a distinct program key. |
| Regression risk | Low. The flat variant is keyed separately; Gouraud programs are unchanged. |

### 7.5 T-05 — Point sprites are refused, and the engine uses them for snow

| Field | Value |
| --- | --- |
| Exact source and function | `GlesDevice9.cpp:977` `GlesDevice9::Validate_State` refuses `D3DRS_POINTSPRITEENABLE`; `:981` refuses `D3DRS_POINTSCALEENABLE`. Engine caller: `W3DSnow.cpp:754-755` enables both. |
| Actual code behavior | The snow draw is refused entirely. |
| Expected D3D9 behavior | Point sprites texture each point with `gl_PointCoord` and apply the D3D point-size/scale formula. |
| Why it can cause the observed defect | Snow disappears; the rest of the frame can remain correct. It is a feature gap, not the reported menu corruption. |
| Evidence and confidence | Engine caller and target refusal explicit. High confidence for the feature gap; low for menu impact. |
| Proposed correction | If snow is required: implement `gl_PointCoord` sampling and point-size/scale uniforms in the fixed-function vertex/fragment generator, remove both refusals, and add a device scene with snow. A CPU quad fallback is possible but larger. |
| Regression risk | Medium. Point size and point-sprite coordinates are a new shader path; test point and non-point primitives. |

### 7.6 T-06 — `D3DSAMP_MAXANISOTROPY` is ignored while caps advertise 16

| Field | Value |
| --- | --- |
| Exact source and function | `GlesDevice9.cpp:1035` `GlesDevice9::Bind_Textures` builds `GlesStageSampler` with min/mag/wrap only; `GlesState.cpp` `TextureParameters` sets those parameters; `PosixD3D9Caps.cpp:199` sets `caps->MaxAnisotropy = 16` and `:191` advertises `D3DPTFILTERCAPS_MINFANISOTROPIC/MAGFANISOTROPIC`. |
| Actual code behavior | Anisotropic filter requests are silently treated as linear/trilinear; no `GL_TEXTURE_MAX_ANISOTROPY_EXT` is ever set. |
| Expected D3D9 behavior | `D3DSAMP_MAXANISOTROPY` controls the maximum anisotropy for anisotropic min/mag filters. |
| Why it can cause the observed defect | It does not corrupt the image; it makes grazing-angle textures blurry or aliased. It can make menus/terrain look "incorrectly rendered" at a distance. |
| Evidence and confidence | Source inspection; high confidence. The main audit lists it as a quality gap. |
| Proposed correction | Query `GL_EXT_texture_filter_anisotropic`; if present, include `GL_TEXTURE_MAX_ANISOTROPY_EXT` in the sampler key/parameters and set it to the clamped D3D value. If absent, stop advertising anisotropic filter caps. |
| Regression risk | Low. Anisotropy is a sampler-only change; keep the clamp and fall back to linear. |

### 7.7 T-07 — Device caps advertise features the GLES backend does not implement

| Field | Value |
| --- | --- |
| Exact source and function | `PosixD3D9Caps.cpp:189` (`TextureCaps = D3DPTEXTURECAPS_CUBEMAP`), `:199` (`MaxAnisotropy = 16`), `:201` (`MaxTextureBlendStages = 8`, `MaxSimultaneousTextures = 8`), `:203` (`MaxActiveLights = 8`); `GlesDevice9.cpp:1035` `Bind_Textures` only handles `D3DRTYPE_TEXTURE`; `GlesProgramText.cpp` uses `MAXIMUM_VERTEX_LIGHTS`. |
| Actual code behavior | Caps claim cube maps, anisotropic filtering and eight lights/stages; the GLES backend has no cube/volume texture sampling path and its shader generator's light limit is `MAXIMUM_VERTEX_LIGHTS` (four), not eight. |
| Expected D3D9 behavior | `GetDeviceCaps` must describe what the device can actually do; the engine selects paths from these caps. |
| Why it can cause the observed defect | A cube-map skybox/water asset can be created against the caps and then sampled as a 2D texture or treated as an empty stage, producing black or wrong content. Eight-light content can be truncated to four without a visible error. The engine appears not to use cube/volume assets in the searched code, so this is a latent cap-truth defect, not a proven cause. |
| Evidence and confidence | High for the cap-versus-implementation mismatch; low-medium for current engine impact. |
| Proposed correction | Report only implemented features: remove `D3DPTEXTURECAPS_CUBEMAP` unless a cube path is added; report anisotropy only when the GL extension and sampler mapping exist; report the actual light/stage limit. Alternatively implement the missing paths. |
| Regression risk | Low for cap changes, but the engine may take different paths when caps change. Test loading, menus and water. |

### 7.8 T-08 — The logical back target's depth fallback is 16-bit

| Field | Value |
| --- | --- |
| Exact source and function | `GlesDevice9.cpp:567` `GlesDevice9::Back_Target`, fallback after a rejected `GL_DEPTH24_STENCIL8` renderbuffer. |
| Actual code behavior | Tries packed depth/stencil; on failure, creates `GL_DEPTH_COMPONENT16` as the depth-only attachment. |
| Expected D3D9 behavior | The engine's auto depth/stencil format is typically `D3DFMT_D24S8`; the logical back target should preserve at least 24-bit depth. |
| Why it can cause the observed defect | On a driver that rejects packed depth/stencil, 16-bit depth can cause z-fighting and early depth-test failures, which look like flickering/corrupted geometry. The Adreno 810 accepts packed depth/stencil, so this is not the reported device's first failure. |
| Evidence and confidence | Source explicit; the Adreno path is not hit. Medium confidence for the fallback risk; high for the code behavior. |
| Proposed correction | Fall back to `GL_DEPTH_COMPONENT24` (or `GL_DEPTH_COMPONENT32F` where supported) before 16-bit; log which format was chosen. |
| Regression risk | Low. A larger depth buffer costs memory/bandwidth only on the rare fallback path. |

### 7.9 Checked and not defects

These were investigated because they are plausible black/corruption causes. Recording them
prevents a later phase from "fixing" correct code.

- **Clear and scissor.** D3D9 documentation states the scissor test affects
  `IDirect3DDevice9::Clear`; `GlesDevice9::Clear` calls `Apply_Scissor_State`, and the main
  audit's F-15/F-20 record the same. The target must **not** blindly disable scissor for a
  full clear; the D3D scissor rectangle is part of clear semantics. The only alpha rule that
  needs changing is T-02.
- **Readback orientation.** `GlesResources::write_readback` flips GL bottom-up rows to D3D
  top-down rows. This is consistent with `GlesDevice9::Apply_State`'s bottom-left viewport
  conversion and the target shader's clip-space convention. The reference's
  `readbackRenderTarget` does not flip because its shader/viewport convention differs.
  Do not copy the reference's no-flip.
- **A4R4G4B4 channel order.** The target uses core `GL_UNSIGNED_SHORT_4_4_4_4` with sampler
  channels `(G, B, A, R)`, matching the D3D word's `A R G B` high-to-low order and GL's
  `R G B A` high-to-low order. The existing `gles_texture_test` pins this. It is not the
  black-texture cause described in the main audit's earlier F-02.
- **Render-target sampling swizzle.** `GlesResources::Texture(..., target=true)` disables the
  upload BGRA swizzle, so a GL-written target is sampled as logical RGBA. The main audit's
  F-04 repair is present. Do not reintroduce the upload swizzle for targets.
- **VAO absence.** The target's `GlesState` caches `VertexAttribPointer` by location,
  buffer, size, type, normalized, stride and offset. A VAO is not required to make the
  current path correct.
- **Program cache key.** `GlesProgramKey.cpp` keys the fields the generators read, including
  lighting, material sources, stage modes, fog, alpha test and combiner state. The reference's
  coarser FVF/state key is not an improvement.

---

## 8. What the reference does and does not explain about the reported frame

The reported log proves `ENGINE_READY`, `MAIN_LOOP`, and
`FIRST_DRAW_SUBMITTED fvf=0x252 prim=4 count=8`. It does not prove a correct frame. The
reference comparison changes the explanation as follows:

- **Reference does not fix `D3DXCompileShader`.** The reference has no programmable shader
  path and returns `D3DERR_NOTAVAILABLE` from `CreateVertexShader`/`CreatePixelShader`. The
  target's fixed-function GLSL generator (`GlesProgramText.cpp`) is the path that must be
  proven for the first draw; the reference cannot substitute for it.
- **Reference's 2-stage texture path is not a model for the target.** The target supports 16
  samplers and D3D9 combiners. Copying the reference's two-stage `bindTextures` would break
  menus and terrain that use more stages.
- **Reference's RGB565 and alpha handling gives two concrete, low-risk corrections**
  (R-01/T-01 and R-02/T-02). Those are the strongest reference-derived candidates for the
  next RAW. RAW 7.2 already added letterbox/pillarbox presentation, so the *aspect* half of
  the main audit's A-07 is addressed on the current branch; the RGB565 format half remains.
- **Reference's render thread and ANGLE are not candidates.** They are architectural
  replacements, not fixes; they would invalidate RAW 6's no-Vulkan/no-SDL_GPU build contract
  and the target's synchronous D3D9 semantics.
- **The first-draw FVF 0x252 vertex layout is already pinned by the target's tests.** The
  main audit's A-05/§17.5 records offsets 28/36 and stride 44; the reference's D3D8 FVF
  parser does not prove or disprove that layout.

A fully black frame remains more likely to come from the main audit's fixed-function matrix,
texture-storage, clear-mask, framebuffer and program-refusal findings than from anything in
the reference. Those were addressed in RAW 2-6, but the main audit correctly says the device
frame is still unverified.

---

## 9. File-level integration plan for later RAW phases

This is a plan only; no code is changed in RAW 8.1.

### Phase A — Configuration and screen-clear semantics (lowest risk)

1. `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesContext.cpp`
   - `Set_Window_Attributes`: request red/green/blue/alpha sizes 8; keep ES 3.1, depth 24,
     stencil 8, double buffer.
   - `Create`: after context creation, log actual `GL_*_BITS`; if create fails with the new
     attributes, retry once with the current attributes and log the fallback.
2. `GlesDevice9.cpp`
   - `Clear`: force screen-target alpha to 1.0 (T-02).
   - `GlesContext`/`GlesDevice9` initialization: `glDisable(GL_DITHER)` (T-03).

### Phase B — State parity without changing the architecture

3. `GlesDevice9.cpp::Validate_State`
   - Verify the RAW 7.3 flat-shading path on device; no refusal remains (T-04).
   - Stop refusing point sprites only when the shader generator has a `gl_PointCoord` path;
     until then, keep the refusal but count it as a known feature gap (T-05).
4. `GlesState.cpp`/`GlesDevice9.cpp`
   - If needed, add two-sided stencil state (R-04), with a state-cache test.
5. `GlesDevice9.cpp::Bind_Textures`, `GlesState.cpp`, `PosixD3D9Caps.cpp`
   - Map `D3DSAMP_MAXANISOTROPY` when the extension exists; otherwise stop advertising
     anisotropic filter caps (T-06).
   - Make caps truthful about cube maps, volume textures, stage count and light count (T-07).

### Phase C — Depth fallback and optional parity

6. `GlesDevice9.cpp::Back_Target`
   - Prefer `GL_DEPTH_COMPONENT24`/`32F` before `16` in the depth-only fallback (T-08).
7. `GlesTexture.cpp`, `PosixD3D9Caps.cpp`, `gles_texture_test.cpp`
   - Add X1R5G5B5/X4R4G4B4 only if API parity is requested (R-05); do not claim it fixes
     observed menus.

### Phase D — Performance work only after measurement

8. Program binary disk cache (R-06) and UP/index ring buffers (R-06) only after a device
   profile shows shader compilation or buffer orphaning as a bottleneck. Neither is a visual
   correctness fix.

---

## 10. Verification and regression plan

Host tests available in the repository:

- `bash GeneralsMD/Code/Tests/run_gles_texture_test.sh` (100 checks, passed in this audit).
- `bash GeneralsMD/Code/Tests/run_gles_state_test.sh` (75 checks, passed in this audit).
- `bash GeneralsMD/Code/Tests/run_gles_validation_test.sh` (187 checks across 12 scenes,
  passed in this audit; `glslangValidator` not installed).
- `bash GeneralsMD/Code/Tests/run_gles_texcoord_test.sh` (115 checks, passed in this audit;
  `glslangValidator` not installed).
- `bash GeneralsMD/Code/Tests/run_gles_program_cache_test.sh` (82 checks, passed after the
  RAW 7.3 `FlatShading` field was added to the test fixture).
- `bash GeneralsMD/Code/Tests/run_gles_stage_bindings_test.sh` (23 checks, passed).
- `bash GeneralsMD/Code/Tests/run_gles_architecture_test.sh` (source-list and selector
  boundary checks).
- The CMake self-check targets added by RAW 7.6 (`gles_program_cache_selfcheck`,
  `gles_state_selfcheck`, `gles_stage_bindings_selfcheck`, `gles_texcoord_selfcheck`).

New tests to add with Phase A/B:

1. **Attribute request rule** (pure test, no SDL context): extract a small list of requested
   attributes or a testable function and assert ES 3.1, RGBA 8/8/8/8, depth 24, stencil 8.
2. **Screen clear alpha rule** (pure test): assert the rule returns 1.0 for BackBuffer and
   Back_Target and the caller's alpha for an offscreen target.
3. **Dither/state rule** (state-cache test): assert the initial GL state disables dither and
   that a later `D3DRS_DITHERENABLE` translation does not leave the cache stale.
4. **Flat/point state accounting** (validation test): a scene with `D3DSHADE_FLAT` and one
   with point sprites must either draw or increment a named refusal counter; they must not
   silently disappear.
5. **Anisotropy sampler key** (texture/state test): two draws with different
   `D3DSAMP_MAXANISOTROPY` values must produce different sampler parameters when the
   extension is present.
6. **Depth fallback** (FBO test): simulate a packed-depth failure and assert the chosen
   fallback is 24-bit before 16-bit.

Device verification (must be captured, not inferred):

- `ZH_GLES_DIAGNOSTICS=1` startup line showing `OpenGL ES 3.2`, actual `GL_RED/GREEN/BLUE/ALPHA_BITS`,
  window points, drawable pixels, logical back buffer and viewport.
- A frame with main menu, options, command bar, text and icons; check orientation, clipping,
  alpha, colour banding and both screen edges.
- A gameplay frame with water, volumetric shadows, snow (if the build reaches it), terrain and
  particles; record refusals by category.
- `GLES_DIAGNOSTICS` with zero GPU-error and texture-upload failures and a non-zero draw count.
- The GLES CI ELF gate: AArch64, `libGLESv3.so`/`libEGL.so` NEEDED, no `libvulkan.so`, no
  `SdlGpuFrame`/`SdlProgramCache` archive members.

No phase is complete merely because `FIRST_DRAW_SUBMITTED` appears. A phase is complete when
the named host test passes and the device capture shows the intended pixels.

---

## 11. Licensing and provenance

- The reference and target `LICENSE.md` files are byte-identical (GPLv3 plus the same
  Electronic Arts additional terms; verified with `diff`, exit 0).
- Reference source files carry `Copyright 2025 Electronic Arts Inc.` headers. Direct code
  reuse must preserve those notices, mark modifications, and keep the GPLv3+additional-terms
  obligations. The target files use `SPDX-License-Identifier: GPL-3.0-or-later` plus the
  additional-terms comment; any copied file must be relicensed consistently and its
  provenance recorded.
- `gles_pipeline.cpp` contains a Qualcomm Innovation Center BSD-3-Clause shader block around
  line 2744 (SGSR/upscale). It is **not** covered by the project's GPLv3 additional terms as
  project code; reuse requires the BSD notice and a deliberate decision about the upscaler.
- The reference's `angle-prebuilt/arm64-v8a/libGLESv2_angle.so` is an additional third-party
  binary with its own notices. RAW 8.1 recommends not using it at all.
- Preferred integration method: reimplement the small behavior patterns in target-owned code
  (R-01 through R-04), and do not copy reference code. That keeps the target's single-context,
  D3D9, no-Vulkan architecture and avoids carrying D3D8/ANGLE/DXVK/Qualcomm code.

---

## 12. Evidence log

Read-only commands and observations made for this audit:

- Cloned the reference at `aeaaf33` (`main`, v1.4.3 release). Reference `d3d8gles` source
  counts: `d3d8gles.cpp` 2207, `gles_dispatch.cpp` 1006, `gles_pipeline.cpp` 4454,
  `gles_pipeline.h` 701, `gles_thread.cpp` 643, `d3d8gles.h` 108, `CMakeLists.txt` 52,
  `cmake/dx8.cmake` 790.
- Reference `Core/Libraries/Source/d3d8gles/src/d3d8gles.cpp:1658` and `:1725`: programmable
  shader creation returns `D3DERR_NOTAVAILABLE`.
- Reference `Core/Main/SDL3Main.cpp:1210-1232`: requests 8/8/8/8 colour, depth 24, stencil 8.
- Reference `gles_pipeline.cpp:551`: `glDisable(GL_DITHER)`.
- Reference `gles_pipeline.cpp:3874`: screen clear alpha forced to 1.0.
- Reference `gles_pipeline.cpp:1729`: X1R5G5B5 support.
- Reference `gles_pipeline.cpp:2185`: `glStencilOpSeparate` two-sided path.
- Reference `gles_pipeline.cpp:3014`, `:3842`, `:3891`: scissor handling in the reference's
  own clear/present path; not copied.
- Target `GlesContext.cpp:45-53`: only ES 3.1/double/depth/stencil attributes.
- Target `GlesDevice9.cpp:1470` `Clear`, `:679` `Make_Default_Opaque`, `:902`
  `Validate_State`, `:1035` `Bind_Textures`, `:508` `Back_Target`.
- Target `PosixD3D9Caps.cpp:189-203`: advertised cube/anisotropy/stage/light caps.
- Target `W3DVolumetricShadow.cpp:3834`, `:4891`: flat shading use.
- Target `W3DSnow.cpp:754-755`: point-sprite/scale use.
- Target `W3DWater.cpp:5983`, `PosixDevice9Draw.cpp:1225`: destination-alpha blends.
- `bash GeneralsMD/Code/Tests/run_gles_texture_test.sh` → `OK 100 checks passed`.
- `bash GeneralsMD/Code/Tests/run_gles_state_test.sh` → `OK 75 checks passed`.
- `bash GeneralsMD/Code/Tests/run_gles_validation_test.sh` → `OK 187 checks passed across 12
  GLES validation scenes` (`glslangValidator` absent).
- `bash GeneralsMD/Code/Tests/run_gles_texcoord_test.sh` → `OK 115 checks passed`
  (`glslangValidator` absent).
- `bash GeneralsMD/Code/Tests/run_gles_stage_bindings_test.sh` → `OK 23 checks passed`.
- `bash GeneralsMD/Code/Tests/run_gles_program_cache_test.sh` initially failed 1 of 80
  checks: the RAW 7.3 `FlatShading` field was not copied into the "noisy bytes" fixture.
  The fixture now copies it and the change tables include it; the run is `OK 82 checks
  passed`. This is host test maintenance, not a rendering change.
- `diff /tmp/mysore/LICENSE.md /workspace/project/Generals-Reforged-Android/LICENSE.md` →
  exit 0, no differences.

No rendering source file was edited. The only changes are this audit and the host test
fixture/table update above.

---

## 13. Conclusion

The MYSOREZ repository is valuable as a **behavioral reference**, not as a code source. Its
D3D8 fixed-function, render-thread, ANGLE/DXVK-capable design is incompatible with the
target's D3D9, single-context, GLES-only contract. Its two strongest transferable insights are
the explicit 8-bit RGBA SDL attribute request and the rule that a screen clear must leave
destination alpha opaque. Its dither and two-sided-stencil handling are also safe to
reimplement. Everything involving the render thread, ANGLE, DXVK, D3D8 interfaces, engine
hooks, VAOs, virtual backbuffer/SGSR, or the reference's clip-space/readback constants must
stay out of this branch.

The reference comparison also exposed target behavior that is worse than D3D9 and, in
several places, worse than the reference: point sprites are refused outright, dithering is
left on, anisotropy is advertised but ignored, caps overstate cube/volume/light support, and
the logical back target falls back to 16-bit depth. Flat shading was in that list before RAW
7.3 and is now implemented; it is recorded as resolved in §7.4. These remaining items are
recorded here for later RAW phases. None of them, and none of the reference findings,
establishes that the renderer is fixed. The Adreno 810 frame remains unverified until the
device capture in §10 shows correct pixels with
zero GPU errors.
