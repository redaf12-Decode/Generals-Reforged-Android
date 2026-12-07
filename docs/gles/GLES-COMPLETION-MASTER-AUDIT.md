# Native GLES Completion Master Audit

**Task:** RAW 00 — Master GLES completion audit
**Repository:** `redaf12-Decode/Generals-Reforged-Android`
**Branch:** `Kilo/dist-code-link-fix`
**Original audit HEAD:** `443f678` (`gles: complete framebuffer and presentation pipeline`), with the
original baseline at `d4ddcc9` and the RAW 00/03/04/05/06/07/08/09 refreshes in §§12–18.
**RAW 00-B audit HEAD:** `b252809e7` (`docs(ci): clarify full cleanup scope and safety`); the
terrain forensic re-audit and device performance baseline are in §20.
**Current re-baseline HEAD:** `91ddcb708` (`fix(android): resolve both Robolectric SDK jars
separately`). The full host GLES suite was re-run at this HEAD; see §22.
**Date:** 2026-12-04
**Reference:** `supertuxkart/stk-code`
- `src/graphics/shader_files_manager.cpp`
- `src/graphics/sp/sp_shader_manager.cpp`
- `src/graphics/sp/sp_mesh_buffer.cpp`
- `src/graphics/shader_based_renderer.cpp`

The reference is used only for architecture: program cache, shader manager, mesh/resource
lifetime and renderer state organisation. No SuperTuxKart renderer code is copied, and no second
renderer is introduced.

---

## 0. Verdict in one page

The native GLES backend is **not a stub**. It is a working D3D9-compatible renderer built on
GLES 3.1 with:

- a real device/context layer (`GlesContext`, `GlesApi`, `GlesDevice9`, `GlesDirect3D9`);
- a real fixed-function vertex/pixel generator (`FFVertex`, `FFShader`, `GlesProgramText`);
- engine-shader transcription (`EngineShader`) from the engine's `ps_1_1`/`vs_1_1` programs into
  HLSL, then SDL3 HLSL→SPIR-V→GLSL ES;
- texture, buffer, depth, framebuffer, readback and surface-rotation management;
- a presentation path with backbuffer blit, letterboxing, default-framebuffer alpha handling and
  swap;
- host-testable program keys/cache, state translation, resource lifetimes and orientation rules.

It is **not feature-complete against the D3D11/SDL_GPU renderer**. The modern effect families are
deliberately answered by `GlesEffectStubs.cpp` and `GlesWaterFactories.cpp` with “not available”,
and the engine falls back to its classic/CPU paths. That is a valid architecture, but it means a
filename such as `GlesEffectStubs.cpp` proves only that the fallback exists, not that the feature
exists.

This audit found **one high-severity correctness defect** that is reachable in normal play:

1. **Engine pixel programs read the fixed-function pixel constant block, but the GLES device
   uploads the raw `ps_1_1` constant bank instead.** `GlesProgramText.cpp` and
   `engineshader.cpp` both declare `CombinerConstants` with `TextureFactor`, `FogColour` and
   `AlphaReference` first. `GlesDevice9::Bind_Constants` uploaded `PixelShaderConstants` (the raw
   `c0..cN` bank) for `engine_pixel`. The engine sets `c0` to the monochrome luminance weights and
   `c1/c2` to tint/fade, then separately writes `D3DRS_TEXTUREFACTOR`. The GLES shader therefore
   read the luminance weights as the tint and `1.0` as the fade. Consequences included a dark
   green/sepia black-and-white filter that never faded, and wrong fog/alpha-test constants for
   engine-pixel terrain and water programs.
   **RAW 05 status: fixed.** `GlesDevice9::Bind_Constants` now uploads the 48-byte
   `SdlPixelConstants` prefix, and the GLES engine-pixel transcription declares only that prefix.

It also found:

2. **Gamma/brightness is a no-op on Android.** The caps honestly say no full-screen gamma
   (`Caps2 = 0`), but `W3DDisplay::setGamma` and the options menu still call it. On a non-Windows
   windowed device `DX8Wrapper::Set_Gamma` reaches neither `SetGammaRamp` nor a desktop ramp, and
   `PosixDevice9::SetGammaRamp` only stores the ramp anyway. The brightness option therefore does
   nothing.
3. **The D3D9 caps now describe the GLES draw path** for the remaining fixed-function limits:
   four texture stages, four samplers, four active lights, one vertex stream, no user clip planes,
   and `MaxPointSize = 1` so `Support_PointSprites()` stays off. Cubemap, volume,
   maximum-texture-size, anisotropy, texture and render-target formats are derived from the
   device where the capability query is valid. The only remaining under-advertisement is
   `TextureAddressCaps`; the only remaining cap/refusal mismatch is the invalid-capability-query
   path (GLES-AUD-011).
4. **Render-target and texture format support is now implemented for the full storage table.**
   `A1R5G5B5`, `A4R4G4B4`, `A8B8G8R8` and `X8B8G8R8` targets are advertised and stored;
   `A8B8G8R8`, `X8B8G8R8`, `R8G8B8`, `X1R5G5B5` and `X4R4G4B4` textures are advertised and
   stored (`R8G8B8` expands on upload, X formats swizzle alpha to 1). `R5G6B5` remains supported.
5. **Modern effects are absent by design**: sun shadows, soft particles, draw effects, team glow,
   water foam, post environment/distortion, GPU particles, reach overlay, hazard clouds, modern
   water and screen-space water reflection. The engine's classic/CPU fallbacks are present, but
   they are not equivalent.
6. **Terrain per-pixel lighting is absent**: `PosixDevice9::Commit_Terrain_Lighting` returns
   `false`, so `HeightMap` keeps the CPU/classic lightmap and per-vertex dynamic lighting.
7. **Gamma/brightness remains a no-op** on Android, as described in point 2.

The original high-severity defect (engine pixel programs reading the wrong constant block) is
closed. RAW 01 also closed GLES-AUD-008 (latent oversized fixed-function pixel block) and
GLES-AUD-011 (invalid-capability-query caps mismatch). The concrete defects that remain at the
current HEAD are GLES-AUD-002 (gamma), GLES-AUD-003 (`TextureAddressCaps` under-advertisement),
GLES-AUD-005 (terrain per-pixel lighting), GLES-AUD-006 (modern effect families), GLES-AUD-007
(probe coverage) and GLES-AUD-010 (GLES 3.1 requirement). §22 records them with exact source,
repair and regression risk; §23 records the RAW 01 closure.

No device, emulator or GPU was available in this audit. Device-only claims are therefore marked
**F** and must not be read as “tested on hardware”.

---

## 1. Classification vocabulary

| Class | Meaning in this document |
| --- | --- |
| **A** | Implemented and tested. The host-testable contract has a real test that passed, or CI/device evidence exists. |
| **B** | Implemented but not fully tested. Code exists and is wired; only partial host coverage or no device coverage. |
| **C** | Partially implemented. A real subset works; important sub-cases, formats, states or quality paths are missing. |
| **D** | Stub / not implemented. The entry point exists but returns false, does nothing, or the path is disabled. |
| **E** | Unsupported by design. The platform or the agreed backend boundary excludes it, and a documented fallback exists. |
| **F** | Blocked by missing hardware validation. Code exists, but correctness can only be confirmed on a real GLES device. |

`A` is used for host-testable logic only when the test actually exercises the rule, not merely a
source pin. `F` is not a defect class; it is an evidence class.

---

## 2. Evidence collected in this audit

### 2.1 Host tests actually run

All commands below were run at the audit HEAD, in this workspace. They compile and execute the
pure host-side GLES logic; they do not create a GL context.

| Suite | Result |
| --- | --- |
| `run_gles_program_cache_test.sh` | **94 checks passed**; 41 key fields; cache/context/refusal checks |
| `run_gles_validation_test.sh` | **310 checks passed** across 12 scenes; 24 scene programs compiled as GLSL ES 3.10; depth keys; flat/dither/engine-vertex integration |
| `run_gles_state_test.sh` | **151 checks passed**; border-clamp sampler and colour conversion added |
| `run_gles_capabilities_test.sh` | **34 checks passed**; border-clamp derivation and report added |
| `run_gles_texture_test.sh` | **170 checks passed**; packed and X-format target storage added |
| `run_gles_stage_bindings_test.sh` | **27 checks passed** |
| `run_gles_surface_test.sh` | **91 checks passed**; four orientations, present guards, source/destination rectangles, target formats and limits |
| `run_gles_orientation_test.sh` | **117 checks passed** |
| `run_gles_texcoord_test.sh` | **652 checks passed**; complete FVF/colour/coordinate matrix, lighting modes, combiner operations, refusals; **56 generated programs compiled as GLSL ES 3.10** |
| `run_gles_engine_shader_test.sh` | **17 engine programs** compiled as HLSL, translated to SPIR-V/GLSL ES and compiled again |
| `run_gles_probe2d_test.sh` | **76 checks passed** |
| `run_gles_texture_levels_test.sh` | **89 checks passed**; 565 targets, limits, allocation failure, no reallocation |
| `run_gles_buffer_test.sh` | **116 checks passed**; `D3DLOCK_NOOVERWRITE` in-place update |
| `run_gles_surface_cache_test.sh` | **34 checks passed** |
| `run_gles_resource_lifetime_test.sh` | **27 checks passed**; shared depth renderbuffer lifetime |
| `run_gles_profiler_test.sh` | **44 checks passed** |
| `run_gles_milestones_test.sh` | **41 checks passed** |
| `run_gles_draw_path_cost_test.sh` | **78 checks passed**; program key 97 ns vs 1042 ns text key; stage text 287→0.58 ns/draw; lookup 59→0.29 ns/draw; attribute disables 7.29→3.86 ns/draw |
| `run_gles_architecture_test.sh` | all architecture assertions passed |
| `run_graphics_backend_test.sh` | capability test passed |

`glslangValidator` and `spirv-cross` are available in this workspace, so the validation,
texcoord and engine-shader suites did not skip their host compilation. They compiled the generated
programs as GLSL ES 3.10. Runtime compilation on a device still goes through SDL3 and the GLES
driver and remains **F**.

### 2.2 What was not run

- No Gradle/CMake native build.
- No APK install.
- No emulator.
- No real GLES device.
- No screenshot or frame capture.
- No gameplay session.

Consequently, every claim about driver behaviour, rotation on a real panel, letterbox pixels,
swap-chain alpha, program compilation on a specific GPU and frame cost is **F**, not **A**.

### 2.3 Existing RAW series treated as baseline

This document does not reopen the completed RAW 00–08 repair series. Their status is recorded in
`docs/gles/repair/REPAIR-STATUS.md`. This audit only records a defect again where a concrete
defect remains at HEAD.

### 2.4 Current re-baseline run at `91ddcb708`

The complete host suite, `GeneralsMD/Code/Tests/run_gles_suite.sh`, was executed at the current
HEAD with `glslang` 16.7.0 and `spirv-cross` (2021-01-15 build) on `PATH`. All 23 scripts passed.
The suite is the CI entry point and refuses to run when either shader tool is missing.

| Script | Result at current HEAD |
| --- | --- |
| `run_gles_architecture_test.sh` | all architecture assertions passed |
| `run_gles_buffer_test.sh` | **125 checks passed** |
| `run_gles_capabilities_test.sh` | **34 checks, 0 failures** |
| `run_gles_constant_cache_test.sh` | **18 checks passed** |
| `run_gles_draw_path_cost_test.sh` | **80 checks passed** |
| `run_gles_effect_fallbacks_test.sh` | every GLES effect is unavailable and every classic fallback is present |
| `run_gles_engine_shader_test.sh` | **2 engine vertex + 14 engine pixel** programs compiled, translated and re-compiled; **17 engine programs**; invalid program refused |
| `run_gles_integration_test.sh` | dependency graph, target selection, verifier and workflow separation |
| `run_gles_milestones_test.sh` | **41 checks passed** |
| `run_gles_orientation_test.sh` | **117 checks passed** |
| `run_gles_probe2d_test.sh` | **76 checks passed** |
| `run_gles_profiler_test.sh` | **44 checks passed** |
| `run_gles_program_cache_test.sh` | **94 checks passed** |
| `run_gles_resource_lifetime_test.sh` | **27 checks passed** |
| `run_gles_stage_bindings_test.sh` | **29 checks passed** |
| `run_gles_state_test.sh` | **163 checks passed** |
| `run_gles_surface_cache_test.sh` | **34 checks passed** |
| `run_gles_surface_test.sh` | **91 checks passed** |
| `run_gles_terrain_render_test.sh` | **922 checks passed** |
| `run_gles_texcoord_test.sh` | **668 checks passed**; **56 programs compiled** |
| `run_gles_texture_levels_test.sh` | **89 checks passed** |
| `run_gles_texture_test.sh` | **249 checks passed** |
| `run_gles_validation_test.sh` | **310 checks passed** across 12 scenes; **24 programs compiled** |
| `run_graphics_backend_test.sh` | capability test passed |

This run is the strongest local gate available. It still does not create a GL context and does not
replace the device class **F** evidence.

---

## 3. Architecture map

### 3.1 Backend selection

`GraphicsBackend.cpp` / `GraphicsBackend.h` select the renderer at compile time. The GLES build is
`ZH_RENDERER_GLES_ONLY`; the architecture test confirms:

- `gles_backend` has no SDL_GPU/Vulkan source and does not link `posixd3d9`;
- the shared front end compiles its SDL_GPU bodies out;
- no `Gles*` file names SDL_GPU objects;
- `GlesContext` requests an OpenGL ES context;
- renderer capability is checked before the window and packaged as identity.

This satisfies the “do not create a second renderer” constraint: GLES is a backend of the existing
D3D9 compatibility layer, not a parallel engine.

### 3.2 Draw path

```
engine / WW3D
  -> DX8Wrapper
  -> IDirect3DDevice9 (PosixDevice9)
  -> GlesDevice9::Gpu_Draw
       -> GlesDevice9::Validate_State
       -> GlesDevice9::Bind_Target
       -> GlesDevice9::Bind_Textures
       -> GlesProgramCache / GlesShaders::Program
       -> GlesDevice9::Bind_Constants
       -> GlesDevice9::Bind_Vertex_Layout
       -> GlesDevice9::Bind_State
       -> glDrawArrays / glDrawElements
```

The fixed-function path is generated in `GlesProgramText.cpp` from `VertexPipelineDescription`
and `PixelPipelineDescription`. The engine path is transcribed by `EngineShader` into HLSL, then
compiled by `sdl3shadercompile` and `SPIRV-Cross` into GLSL ES.

### 3.3 Present path

```
GlesDevice9::Present
  -> FrameReady check
  -> GlesContext current check
  -> Make_Default_Opaque (default framebuffer alpha)
  -> BindFramebuffer(0)
  -> blit or rotated/scaled blit of the backbuffer
  -> Clear_Default_Bars for letterboxing
  -> GlesContext::Swap
```

The rotation and letterbox rules are pinned by `gles_surface_test`, `gles_orientation_test` and
`gles_surface_cache_test`; actual pixels remain **F**.

### 3.4 Resource path

```
D3D9 texture / surface / buffer
  -> PosixTexture9 / PosixSurface9 / PosixVertexBuffer9
  -> GlesResources (lazy upload, chain, FBO, depth renderbuffer)
  -> GlesState (cached GL objects and sampler state)
```

`GlesResources::Chain` handles format storage, mip planning, compressed textures, render-target
ownership, context size limits and readback. A target uses `Gles_Target_Storage_Of`, which keeps
the D3D9 target's channel widths (`RGB565`, `RGB5_A1`, `RGBA4`, `RGBA8`) without applying an
upload swizzle. `GlesResources::Depth_Renderbuffer` keys depth by target size and format.

---

## 4. Component classification

### 4.1 GLES device

| Component | Class | Basis |
| --- | --- | --- |
| `GlesApi` function table | **B** | Required/optional split and `DrawElementsBaseVertex` fallback exist; no host test exercises every pointer; device **F**. |
| `GlesContext` creation | **B/F** | GLES 3.1 request, attribute ordering, actual version check, EGL drawable query and config readback exist; device **F**. |
| `GlesContext` lifecycle | **B/F** | Pause/resume/context loss paths exist; no device test. |
| `GlesDevice9` state/draw | **B** | State and draw logic is host-tested; actual GL behaviour **F**. |
| `GlesDevice9` presentation | **B/F** | Blit, rotation, letterbox and alpha logic exist; pixels **F**. |
| `GlesDirect3D9` adapter/device | **B** | Adapter identity, caps and device creation exist; device **F**. |
| `GraphicsBackend` | **A** | `run_graphics_backend_test.sh` passes; architecture test pins compile-time selection. |
| `GraphicsProbe` | **B** | Probe covers fixed-function, texture, RTT and 2D; does not cover engine pixel programs, B&W, gamma or caps-vs-refusal. |

### 4.2 Shader pipeline

| Component | Class | Basis |
| --- | --- | --- |
| `GlesShaders` compile/introspect | **B** | Real HLSL→SPIR-V→GLSL ES path and block/sampler introspection; the engine-shader suite compiles every transcription through the real tools, but `GlesShaders` itself is runtime/device **F**. |
| `GlesProgramText` fixed vertex | **A/B** | 668 texcoord/lighting checks; XYZ/XYZRHW, colour and 0–4 coordinate-set matrix; hemi ambient, spot cone, normal transform and refusals; 56 programs compiled; device **F**. |
| `GlesProgramText` fixed pixel | **A/B** | 668 texcoord/combiner checks; every advertised colour op and every alpha op the generator carries; fog-before-alpha and exact alpha-level comparisons; 56 programs compiled; device **F**. |
| `GlesProgramText` engine pixel | **A/B** | Text generation exists; the GLES-AUD-001 constant-binding defect was fixed in RAW 05; 14 engine pixel programs are host-tested and `terrainnoise2` is device-used. |
| `GlesProgramKey` | **A** | 94 checks; 41 fields; every field the generators read is keyed, including refused D3D11-only flags. |
| `GlesProgramCache` | **A** | 94 checks; hash lookup 133 ns vs 1,019 ns text key; context invalidation and refusal caching tested. |
| `EngineShader` | **A/B** | 17 engine programs transcribed (14 pixel, 2 vertex, 1 refusal); text tests exist; engine-pixel binding fixed in RAW 05; `terrainnoise2` device-used. |
| `FFShader` | **A/B** | Fixed pixel description/generation exists; 668-check combiner suite passes. |
| `FFVertex` | **A/B** | Fixed vertex description/generation exists; 668-check texcoord suite passes. |
| `sdl3shadercompile` | **B** | HLSL→SPIR-V wrapper; runtime only. |
| `glslang` | **B** | SPIR-V compilation; runtime only. |
| `SPIRV-Cross` | **B** | SPIR-V→GLSL ES; runtime only. |

### 4.3 Resources

| Component | Class | Basis |
| --- | --- | --- |
| `GlesResources` | **A/B** | 249 + 89 + 27 host checks; packed target storage, limits, depth/FBO/readback lifetime; device **F**. |
| `GlesTexture` | **A** | 249 checks; upload and target storage, swizzle, cube/volume container/lock, caps/storage predicate agreement. |
| `GlesState` | **A** | 163 checks; blend, depth, stencil, sampler, border clamp, cull, scissor. |
| `GlesSurfaceCache` | **A** | 34 checks; per-frame surface query and invalidation. |
| `GlesStageBindings` | **A** | 29 checks; resolve-then-bind contract and empty-stage white substitution. |
| `PosixResources9` | **A/B** | Host resource tests; device **F**. |
| `PosixImage` | **A** | Layout/conversion host tests. |
| `PosixPixelCodec` | **A** | DXT decode host tests. |

### 4.4 Rendering

| Component | Class | Basis |
| --- | --- | --- |
| `PosixDevice9` | **A/B** | Base device, defaults, surfaces, shader creation; host tests; device **F**. |
| `PosixDevice9Draw` | **A/B** | Draw description/combiner/vertex description; host tests; device **F**. |
| `PosixDevice9Lighting` | **A/B** | Lighting description; host tests; device **F**. |
| `PosixDevice9Resources` | **A/B** | Surface/texture/readback; host tests; device **F**. |
| `GlesWaterFactories` | **D/E** | Hazard clouds and shared water are explicit “unsupported” stubs. |
| `GlesEffectStubs` | **D/E** | Modern post/sun-shadow/particle/effect entry points are explicit “not available” answers. |

### 4.5 Presentation

| Component | Class | Basis |
| --- | --- | --- |
| Framebuffer creation | **B/F** | FBO/renderbuffer creation and completeness checks; device **F**. |
| Render-target transitions | **B/F** | Bind/clear/restore logic; depth key; device **F**. |
| Viewport and scissor | **A/B** | Host orientation/surface tests; device **F**. |
| Backbuffer | **B/F** | Default FBO, alpha handling, blit; device **F**. |
| Surface rotation | **B/F** | Four-orientation host tests; real panel **F**. |
| Letterboxing | **B/F** | Placement and bar-clear logic; pixels **F**. |
| Alpha and colour format | **B/F** | EGLConfig readback and `Make_Default_Opaque`; device **F**. |
| Present and swap | **B/F** | Guarded present and swap; device **F**. |
| Gamma ramp | **D** | Stored, never applied; non-Windows windowed path is a no-op (GLES-AUD-002). |

### 4.6 Engine graphics integration

| Component | Class | Basis |
| --- | --- | --- |
| `W3DShaderManager` | **B** | Chipset/RTT/filter management; bloom/crossfade/motion blur use fixed pixel; B&W uses the fixed RAW 05 engine-pixel path; modern effect families fall back. |
| `W3DDisplay` | **B/C** | Init, present, screenshot and gamma; gamma no-op (GLES-AUD-002). |
| `W3DScene` | **B** | Fixed-function scene, lights, render state; device **F**. |
| `W3DView` | **B** | Camera/viewport; device **F**. |
| Terrain | **C/F** | Single-pass engine-pixel terrain (`terrainnoise2` observed), tile culling and classic CPU lightmap; no per-pixel sun/subdivision; LOD flag transition and device visual remain unverified. |
| Models | **C** | Fixed-function lighting; per-pixel/normal-map path disabled. |
| Particles | **C** | CPU/classic particles; soft/GPU enhancements absent. |
| Water | **C** | Classic fixed/engine-pixel water; modern water, reflection and foam absent. |
| Shadows | **C** | Volumetric/projected classic shadows; sun-shadow map absent. |
| GUI | **B** | Fixed-function 2D; device **F**. |
| Fonts and textures | **B** | Fixed-function texture paths; format/caps inconsistencies. |

---

## 5. Findings

### GLES-AUD-001 — Engine pixel programs receive the wrong constant block

**Severity:** High (visible in normal play; affects mission transitions and engine-pixel terrain/water).
**Class:** C — implemented text path, wrong binding contract.

**Exact source**

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`,
  `GlesDevice9::Bind_Constants` (around line 1753).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesProgramText.cpp`,
  fixed pixel preamble (around line 527).
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/engineshader.cpp`,
  `write_pixel_preamble` (around line 252).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/SdlConstants.h`,
  `SdlPixelConstants` (line 60).
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DShaderManager.cpp`,
  `ScreenBWFilter::set` (around line 1096).

**Current implementation**

`GlesProgramText.cpp` declares, for both fixed-function and engine pixel programs:

```glsl
layout(std140) uniform CombinerConstants {
    vec4 TextureFactor;
    vec4 FogColour;
    vec4 AlphaReference;
    ...
};
```

`engineshader.cpp` declares the same first three fields in the same order, then the normal-map,
sun and shadow fields. `SdlPixelConstants` is exactly those first three `vec4`s (48 bytes).

`GlesDevice9::Bind_Constants` does this:

```cpp
if (program.PixelBlock >= 0 && program.PixelBlockBytes > 0) {
    const void *data = engine_pixel
        ? (const void *)&PixelShaderConstants[0][0]
        : (const void *)&pixel;
    const size_t available = engine_pixel
        ? sizeof(PixelShaderConstants)
        : sizeof(SdlPixelConstants);
    ...
}
```

So an engine pixel program receives the raw `ps_1_1` bank `c0..cN`, not the `SdlPixelConstants`
block. The first three fields therefore alias:

- `TextureFactor` = `c0`
- `FogColour` = `c1`
- `AlphaReference` = `c2`

That is not what the engine means. `ScreenBWFilter::set` sets `c0` to
`(0.3, 0.59, 0.11, 1.0)` (the luminance weights), `c1` to the tint colour and `c2` to the fade
value, then separately sets `D3DRS_TEXTUREFACTOR` to the tint/fade. The engine's own comment at
`W3DShaderManager.cpp:1124` says the D3D11 transcription never sees `c1`/`c2` and reads the tint
from the texture factor and the fade from its alpha. The GLES transcription is the same HLSL, so
the same contract applies — but the GLES device does not honour it.

`write_monochrome` in `engineshader.cpp` reads:

```hlsl
float luminance = saturate(dot(texel0.rgb, float3(0.3, 0.59, 0.11)));
float4 tinted = saturate(luminance * float4(TextureFactor.rgb, 1.0));
float4 current = lerp(texel0, tinted, float4(TextureFactor.aaa, 1.0));
```

With the raw bank, `TextureFactor.rgb` is the luminance weights and `TextureFactor.a` is `1.0`.
The black-and-white filter therefore becomes a dark green/sepia overlay that never fades.

The same wrong mapping feeds:

- `FogColour` for engine-pixel terrain, road and classic water programs; `c1` is usually zero, so
  fog becomes black instead of `D3DRS_FOGCOLOR`.
- `AlphaReference` for engine-pixel alpha test; `c2` is usually zero or the B&W fade value, so the
  alpha test threshold is wrong.

**Expected behaviour**

For an engine pixel program, the first 48 bytes of `CombinerConstants` must be a
`SdlPixelConstants` built from `D3DRS_TEXTUREFACTOR`, `D3DRS_FOGCOLOR` and `D3DRS_ALPHAREF`.
Bytes beyond 48 are the engine block's normal/sun/shadow fields and may be zero on GLES because
the GLES engine-pixel programs do not read them. For a fixed-function pixel program the block is
exactly 48 bytes.

**Missing functionality**

- Conversion from render states to the engine pixel block.
- Zero-fill of the engine block's tail.
- A test that asserts the first three offsets and the block size.
- A device case that exercises monochrome fade, terrain fog and water fog.

**Dependencies**

`GlesDevice9::Build_Constants` already produces the correct `SdlPixelConstants pixel`; only the
selection in `Bind_Constants` is wrong. `GlesProgram::PixelBlockBytes` gives the engine block size.

**Related existing tests**

- `run_gles_program_cache_test.sh` checks keys and cache, not constants.
- `run_gles_validation_test.sh` renders fixed-function scenes, not engine pixel programs.
- `GraphicsProbe` exercises fixed-function, texture and RTT cases.
- `test_sdl_classic_foam` compiles an engine pixel shader but does not bind constants.
- No test would fail if this defect were reintroduced.

**Required repair**

In `GlesDevice9::Bind_Constants`, for `engine_pixel`:

1. Allocate a zeroed buffer of `program.PixelBlockBytes`.
2. Copy `min(sizeof(pixel), buffer.size())` bytes from `pixel` to the front.
3. Upload that buffer.
4. Keep the raw `PixelShaderConstants` path only for programs that explicitly declare a raw
   `c[]` bank (none of the GLES engine pixel programs do).

Add a pure helper so the rule can be host-tested without a GL context, for example
`Gles_Engine_Pixel_Constants(const SdlPixelConstants &, size_t block_bytes, std::vector<unsigned char> &)`.
Add `static_assert(sizeof(SdlPixelConstants) == 48)`.

**Regression risk**

Low. Only engine-pixel draws change. Fixed-function pixel programs already receive
`SdlPixelConstants` and are unaffected. B&W, terrain fog, water fog and engine-pixel alpha test
change to their intended values. The only risk is a hidden engine-pixel program that relied on
reading raw `c0..c2`; the transcriptions in `engineshader.cpp` read the block fields, not a raw
bank, so this is unlikely.

---

### GLES-AUD-002 — Gamma and brightness are a no-op on Android

**Severity:** Medium (user-visible option does nothing).
**Class:** D — entry points exist, no GLES application.

**Exact source**

- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DDisplay.cpp`,
  `W3DDisplay::setGamma` (line 716), `init` (line 1344).
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/dx8wrapper.cpp`,
  `DX8Wrapper::Set_Gamma` (line 4745).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixDevice9.cpp`,
  `PosixDevice9::SetGammaRamp` (line 779).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixD3D9Caps.cpp`,
  `GetDeviceCaps` (`Caps2 = 0`).

**Current implementation**

`W3DDisplay::setGamma` returns immediately when `m_windowed` is true; otherwise it calls
`DX8Wrapper::Set_Gamma`. `DX8Wrapper::Set_Gamma` applies the ramp only when
`Support_Gamma() && !_PresentParameters.Windowed`. `Caps2 = 0`, so `Support_Gamma()` is false.
The next branch is `!IsWindowed || Direct3D11_Present_Is_Enabled()`; on Android the SDL context is
windowed and D3D11 is not enabled, so that branch is false. The final branch is `_WIN32`-only.
On Android, nothing happens.

Even if `SetGammaRamp` were reached, `PosixDevice9::SetGammaRamp` only stores `GammaRamp`; it does
not apply it to the GLES swap chain or to a post-process pass.

**Expected behaviour**

Changing the brightness/gamma option should alter the presented image, or the option should be
disabled with an explicit “not supported on this renderer” message.

**Missing functionality**

- A GLES gamma application (full-screen LUT/post-process at present, or a platform display API
  that actually works on Android).
- A capability gate in the options menu and `W3DDisplay`.
- A test that the ramp reaches presentation.

**Dependencies**

`GlesDevice9::Present` already owns the final blit; a gamma pass can be inserted there. It would
need a small shader, a LUT texture and a full-screen quad, or a CPU LUT applied during readback
(the latter is too slow for normal play).

**Related existing tests**

None. `gles_surface_test` and `gles_orientation_test` cover geometry, not gamma.

**Required repair**

Short term: make the option honest — check `Support_Gamma()`/a GLES capability and disable or
annotate the brightness control.

Completion: add a present-time gamma LUT pass in `GlesDevice9::Present`, driven by the stored
`D3DGAMMARAMP`, with a fast path when the ramp is identity. Keep the pass off when the ramp is
identity so normal frame cost is unchanged.

**Regression risk**

Medium if a new pass is added: one extra full-screen draw and a LUT upload per ramp change. Low if
the option is only disabled.

---

### GLES-AUD-003 — D3D9 caps overstate the GLES pipeline

**Severity:** Medium (engine can select a path that is then refused).
**Class:** A (closed for the fixed-function limits in RAW 04) — caps are now matched to the draw
path; the device-side caps-versus-refusal walk remains **F**.

**Exact source**

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixD3D9Caps.cpp`,
  `GetDeviceCaps` (line 195) and `posixFormatSupported` (line 99).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`,
  `GlesDevice9::Validate_State` (line 1842), `GlesDevice9::Bind_Textures` (line 2031),
  `GlesDevice9::Gpu_Draw` (line 2272).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesProgramText.cpp`,
  `MAXIMUM_COMBINER_STAGES`, `MAXIMUM_VERTEX_STAGES`, `MAXIMUM_VERTEX_LIGHTS`.

**Current implementation at `91ddcb708`**

The fixed-function limits now match the draw path. The queried limits were corrected in the RAW
00 refresh; the remaining fixed-function limits were corrected in RAW 04. Format advertising was
unified with the storage tables in RAW 01 (§21).

| Cap | Advertised | Actual GLES path |
| --- | --- | --- |
| `MaxTextureBlendStages` | 4 | 4 (`MAXIMUM_COMBINER_STAGES`) — *fixed* |
| `MaxSimultaneousTextures` | 4 | 4 (`MAXIMUM_COMBINER_STAGES`) — *fixed* |
| `MaxActiveLights` | 4 | 4 (`MAXIMUM_VERTEX_LIGHTS`) — *fixed* |
| `MaxStreams` | 1 | 1 (`Gpu_Draw` reads `Streams[0]`) — *fixed* |
| `MaxUserClipPlanes` | 0 | 0 (`Validate_State` refuses `D3DRS_CLIPPLANEENABLE`) — *fixed* |
| `MaxPointSize` | 1 | `gl_PointSize` exists, but `Support_PointSprites()` is false and `Validate_State` refuses point sprites — *fixed* |
| `TextureCaps & CUBEMAP` | 0 | cube/volume refused at creation — *fixed* |
| `MaxVolumeExtent` | 0 | volume textures refused at creation — *fixed* |
| `MaxTextureWidth/Height` | `GL_MAX_TEXTURE_SIZE` | queried and enforced before allocation — *fixed* |
| `MaxAnisotropy` | queried | extension, entry point and maximum checked; requested value clamped — *fixed* |
| `TextureAddressCaps` | 0 (not set) | `GlesState` supports wrap/clamp/border; still under-advertised — **open (C)** |

The engine uses `MaxTexturesPerPass`, `MaxActiveLights`, `Support_PointSprites`,
`SupportCubemaps`, `MaxUserClipPlanes` and the format checks to choose paths. If a path is chosen
and then refused by `Validate_State` or `Bind_Textures`, the draw is skipped; the engine is not
told to fall back.

**Expected behaviour**

Caps must describe exactly what the draw path accepts. Either lower the caps or implement the
missing path. A refusal must have a fallback, not a silent missing draw.

**Missing functionality**

- Exact caps.
- A caps-versus-refusal test.
- A fallback contract for refused states.

**Dependencies**

`GlesProgramText` constants, `GlesDevice9::Validate_State`, `GlesDevice9::Bind_Textures`,
`GlesResources::Chain`, `GlesContext` capability queries.

**Related existing tests**

`run_gles_validation_test.sh` checks refusals for 12 scenes, but not that every advertised cap is
accepted. `run_gles_architecture_test.sh` checks architecture, not cap values.
`run_gles_capabilities_test.sh` (34 checks) covers the queried limits, anisotropy and border
clamp; it does not walk the draw-path caps.

**Required repair**

1. Set the remaining caps to the accepted values: 4 stages, 4 samplers, 4 lights, 1 stream,
   0 clip planes, point size 1.0 (or implement point sprites). The cubemap, volume, texture-size
   and anisotropy caps are already fixed at `d4ddcc9`.
2. Or implement the missing paths: point-sprite texture coordinates, cubemap sampling, multiple
   streams, clip planes, anisotropic fallback.
3. Add a host test that walks the advertised caps and asserts `Validate_State` accepts the states
   the engine can produce from them.
4. Add a refusal counter assertion to a device probe: a normal skirmish session should have zero
   refusals, or each refusal must be mapped to a documented fallback.

**Regression risk**

Medium. Lowering `MaxTexturesPerPass`/`MaxActiveLights` can change engine shader selection and LOD.
That is desirable if the current values are false, but it needs a before/after screenshot and a
skirmish run.


---

### GLES-AUD-004 — Render-target and texture format support is inconsistent

**Severity:** Medium (a format can be advertised and then refused, or supported and not advertised).
**Class:** **A** — closed by the RAW 01 format-table unification (§21) and the current 249-check
texture suite.

**Exact source**

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixD3D9Caps.cpp`,
  `isTextureFormat`, `isRenderTargetFormat`, `posixFormatSupported`.
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.cpp`,
  `GlesResources::Chain`.
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesTexture.cpp`,
  `Gles_Texture_Storage_Of`, `Gles_Target_Storage_Of`.

**Current implementation at `91ddcb708`**

- `GlesResources::Chain(target=true)` calls `Gles_Target_Storage_Of`, so the target's channel
  widths are preserved instead of forcing every target to `GL_RGBA8`:
  `A8R8G8B8`/`X8R8G8B8`/`A8B8G8R8`/`X8B8G8R8` → `GL_RGBA8`, `R5G6B5` → `GL_RGB565`,
  `A1R5G5B5`/`X1R5G5B5` → `GL_RGB5_A1`, `A4R4G4B4`/`X4R4G4B4` → `GL_RGBA4`.
- A target texture is allocated with a null `TexImage2D`, not uploaded from its CPU image. A later
  CPU write through `LockRect` does not reallocate the target.
- `isRenderTargetFormat` calls `Gles_Target_Format_Supported`, which walks the same table as
  `Gles_Target_Storage_Of`. All packed and BGR targets are advertised.
- `isTextureFormat` calls `Gles_Texture_Format_Supported`, which walks the same table as
  `Gles_Texture_Storage_Of`. `A8B8G8R8`, `X8B8G8R8`, `R8G8B8`, `X1R5G5B5` and `X4R4G4B4` are
  advertised and stored; `R8G8B8` expands on upload and the X formats swizzle alpha to 1.
- `CheckDeviceFormat` returns those answers to the engine.

**Expected behaviour**

The format matrix is one contract: every format the engine can ask for is either accepted by
`Chain`/`Bind_Textures` or refused consistently at `CheckDeviceFormat`. That is now true for the
storage table.

**Remaining work**

- A host test that iterates every table entry and asserts caps, upload and target answers agree is
  the only useful addition. `run_gles_texture_test.sh` already checks the shared predicate from both
  sides, but it does not enumerate a generated table.

**Dependencies**

`PosixD3D9Caps`, `GlesResources::Chain`, `GlesTexture`, `WW3DFormat_To_D3DFormat`.

**Related existing tests**

`run_gles_texture_test.sh` (**249 checks**) covers packed/X-format target storage, the no-swizzle
contract and the caps predicate. `run_gles_texture_levels_test.sh` (**89 checks**) covers a 565
target allocation and the target-size refusal.

**Regression risk**

Low: the storage table already accepts every newly advertised format; the device run must confirm
the selected paths (§21.4).

### GLES-AUD-005 — Terrain per-pixel lighting is absent

**Severity:** Medium (quality gap, not a crash).
**Class:** C — terrain renders with the CPU lightmap fallback.

**Exact source**

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesEffectStubs.cpp`,
  `PosixDevice9::Commit_Terrain_Lighting`.
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/engineshader.cpp`,
  `TERRAIN_RELIGHT_SAMPLING` / `TERRAIN_RELIGHT_APPLY` and `write_multiply_chain`.
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/TerrainTex.cpp`.

**Current implementation**

`Commit_Terrain_Lighting` returns false. The GLES terrain uses the classic CPU lightmap and the
engine-pixel terrain programs (`terrain.pso`, `fterrain.pso`, noise variants). The
`TERRAIN_RELIGHT_*` path is gated by `volumetric`/`relight` and is not enabled for GLES.

**Expected behaviour**

The modern renderer can light terrain per pixel with a sun direction, normal map and shadow
sampling. The GLES fallback is the pre-modern lightmap.

**Missing functionality**

- A terrain lighting constant block and shader path.
- Sun direction and shadow-map sampling.
- Normal-map sampling and per-pixel specular.
- A `Commit_Terrain_Lighting` implementation that commits the constants once per frame.

**Dependencies**

`RenderPost`, `SunShadow`, `TerrainParameters`, normal-map textures, `GlesProgramText` engine
pixel blocks.

**Related existing tests**

No host test. `GraphicsProbe` does not draw terrain. Device captures do not compare lighting.

**Required repair**

Either implement the per-pixel terrain path or document the classic fallback as the supported GLES
quality level and remove the dead modern hooks from the GLES build. Do not advertise a modern
terrain path that returns false.

**Regression risk**

Medium-high if implemented (new constants, shader variants, shadow-map dependencies). Low if only
documented/disabled.

---

### GLES-AUD-006 — Modern effect families are stubs with classic fallbacks

**Severity:** Medium (feature completeness).
**Class:** D/E — explicit stubs, deliberate fallback.

**Exact source**

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesEffectStubs.cpp`
  (all functions; see §6).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesWaterFactories.cpp`
  (`HazardCloud`, `HazardCloudShared`).
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/Water/W3DWater.cpp`
  (`ModernWater::Supported`, `WaterScreenReflection::Supported`).
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DSnow.cpp`
  (point-sprite fallback on `__linux__`).
- `GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/Drawable/Draw/W3DModelDraw.cpp`
  (per-pixel lighting gate).

**Current implementation**

The backend-neutral entry points answer “not available” or do nothing. The engine keeps its
classic/CPU path:

- Sun shadow: projected/volumetric shadows, no sun-shadow map.
- Particles: CPU particles, no soft particles / fire-look enhancement / scene-depth capture.
- Draw effects: no draw-effect selection.
- Team glow: no glow pass.
- Water foam: classic water, no foam.
- Post: legacy bloom, no environment map, distortion, heat splats, sky pass or glow draw.
- GPU particles: none.
- Reach overlay: none.
- Hazard clouds: none.
- Modern water and screen-space reflection: classic water only.

**Expected behaviour**

Either the feature exists, or the fallback is explicit and the UI/LOD does not promise the modern
feature. The current code follows the second model.

**Missing functionality**

The feature list above. Implementing it requires a post-chain, depth capture, additional render
targets, and new shaders. It is not a one-file change.

**Dependencies**

`RenderPost`, `SunShadow`, `RenderParticles`, `RenderEffects`, `RenderTeamGlow`,
`RenderWaterFoam`, `HazardCloud`, `HazardCloudShared`, `W3DWater`, `W3DSnow`.

**Related existing tests**

`run_gles_architecture_test.sh` confirms the stubs are linked and that GLES does not pull SDL_GPU
objects. There is no visual test for any fallback.

**Required repair**

Treat this as a roadmap, not a single repair:

1. Keep the stubs and fallbacks for the current release; document them in the renderer capability
   report.
2. Add a device probe that draws one frame of each classic fallback (water, snow, bloom, terrain)
   and asserts non-black output.
3. Implement effect families in order of player impact: water reflection/foam, sun shadows, soft
   particles, post bloom/environment, team glow, GPU particles, reach overlay, hazard clouds.
4. Do not enable a modern path until its fallback and its device test both exist.

**Regression risk**

High if attempted wholesale. Incremental implementation with per-feature toggles and screenshots
is required.

---

### GLES-AUD-007 — The probe and host tests do not exercise engine pixel programs

**Severity:** Medium (process/test gap; it is why GLES-AUD-001 survives).
**Class:** C — test coverage is partial.

**Exact source**

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GraphicsProbe.cpp`
  (`ProbeVertex`, `Report`, `GlesProbe2D.h`).
- `GeneralsMD/Code/Tests/gles_validation_test.cpp`
- `GeneralsMD/Code/Tests/gles_program_cache_test.cpp`
- `GeneralsMD/Code/Tests/test_sdl_classic_foam.cpp`

**Current implementation**

The probe covers fixed-function vertex/pixel, textures, RTT, readback and 2D shapes. The host
validation scenes render fixed-function state combinations. The program-cache test checks keys and
cache behaviour. The classic-foam test compiles an engine pixel shader but does not bind constants
or draw it through `GlesDevice9`.

No test asserts that an engine pixel program receives `SdlPixelConstants`, that the B&W fade
changes the output, that terrain/water fog uses `D3DRS_FOGCOLOR`, or that `D3DRS_ALPHAREF` reaches
the engine pixel shader.

**Expected behaviour**

A probe that claims to validate the renderer should cover each distinct program family and each
constant contract, not only the fixed-function family.

**Missing functionality**

- An engine-pixel probe case.
- A monochrome fade case.
- A fog case.
- An alpha-test case.
- A caps-versus-refusal case.
- A gamma case (or an explicit “unsupported” assertion).

**Dependencies**

`GraphicsProbe`, `GlesProgramText`, `EngineShader`, `GlesDevice9::Bind_Constants`.

**Related existing tests**

Listed above. None covers the defect.

**Required repair**

Add host tests for the pure rules and device probe cases for the rendered result:

- Host: `Gles_Engine_Pixel_Constants` first 48 bytes and zero tail.
- Device: draw a full-screen quad with `monochrome.pso` at fade 0.0, 0.5 and 1.0; assert the
  average luminance changes monotonically.
- Device: draw terrain/water with a non-black fog colour; assert the fogged pixel tends to that
  colour.
- Device: draw an engine-pixel alpha-test case with two reference values; assert the discard
  boundary moves.

**Regression risk**

Low; tests only. The device probe adds a few startup frames.

---

### GLES-AUD-008 — `Bind_Constants` silently truncates an oversized block

**Severity:** Low (not currently hit, but a future engine shader would read past the uploaded data).
**Class:** A — closed by RAW 01 (`2d4a2561a`); the text below is the RAW 00 finding.

**Closure (RAW 01, `2d4a2561a`)**

`GlesShaders::Make` now refuses a fixed-function program whose `CombinerConstants` block exceeds
`sizeof(SdlPixelConstants)`, stores the named refusal in the program cache, and
`GlesDevice9::Bind_Constants` applies the same rule before upload. Zero/48/smaller/oversized/repeated
host checks pass. See §23.2; the text below is retained as the original finding.

**Exact source**

- `GlesDevice9::Bind_Constants` (around line 1753).
- `Upload_Constants`.

**Current implementation**

`bytes = min(program.PixelBlockBytes, sizeof(PixelShaderConstants))` for engine pixel and
`min(program.PixelBlockBytes, sizeof(SdlPixelConstants))` for fixed pixel. If a future engine
program declares a larger block, the shader reads beyond the uploaded bytes. The uniform buffer is
created with the truncated size, so the GL draw may read zeros or undefined data.

**Expected behaviour**

Either upload the full block (with zero fill) or refuse the program with a named error. Silent
truncation is the worst option.

**Missing functionality**

- A block-size check.
- A named refusal.
- A test for an oversized block.

**Dependencies**

`GlesProgram::PixelBlockBytes`, `Upload_Constants`, `GlesProgramCache` refusal storage.

**Related existing tests**

`gles_validation_test` checks program/refusal integration points, not oversized blocks.

**Required repair**

In `Bind_Constants`, if `program.PixelBlockBytes > available`, refuse with
`"a pixel constant block larger than the device bank"` and let the cache store the refusal. Add a
host test with a synthetic oversized block.

**Regression risk**

Low.

---

### GLES-AUD-009 — Presentation source/destination rectangles

**Severity:** Low (engine passes NULL today).
**Class:** A/B for the offscreen path; E for the direct path.

**Status:** fixed in the RAW 07 pass (`GLES-RAW07-FRAMEBUFFER-PRESENTATION.md`).

**Exact source**

- `GlesDevice9::Present`, `GlesDevice9::Present_Rotated`.
- `GlesViewport.h`: `Gles_Clamp_Rect`, `Gles_Rotation_Uv_Rect`, `Gles_Present_Destination`.

**Current implementation**

The unrotated offscreen path honours `source`/`dest`; the rotated shader path now composes the
source crop with the quarter turn and fits or honours the destination.  A direct default-framebuffer
present with non-null rectangles is refused by name (`D3DERR_NOTAVAILABLE`) because the default
framebuffer cannot be sampled or used as both blit endpoints; it is not silently replaced by a
full-frame present.

**Expected behaviour**

A compatibility layer either honours the D3D9 source/destination rectangles or returns a named
error.  Both are now true: offscreen honours, direct refuses.

**Tests**

`gles_surface_test.cpp` covers clipping, full-source equivalence, crop UVs, null and explicit
destinations, and agreement with `Gles_Map_Rect_To_Target`; the surface and orientation scripts pin
the call sites.

**Regression risk**

Low.  The engine's null/null present is unchanged.

### GLES-AUD-010 — GLES 3.1 is a hard gate; 3.0 devices are unsupported

**Severity:** Low (documented hardware requirement).
**Class:** E — unsupported by design.

**Exact source**

- `GlesContext::Create` (around line 120).
- `GlesContext::Set_Window_Attributes` (around line 90).
- `GlesApi_Load`.

**Current implementation**

`GlesContext::Create` requests a GLES 3.1 context and refuses `major < 3 || (major == 3 && minor < 1)`
with a clear error. `GlesApi_Load` requires the 3.1 entry points, including
`glBlitFramebuffer`, `glGenSamplers`, `glDrawBuffers` and `glInvalidateFramebuffer`.

**Expected behaviour**

The backend's minimum is GLES 3.1. A 3.0-only device is not supported; the launcher/probe should
report that clearly.

**Missing functionality**

None for the chosen minimum. A future 3.0 fallback would need to replace FBO blit, sampler
objects and some texture formats.

**Dependencies**

`GlesApi`, `GlesContext`, `GraphicsProbe`, Android manifest.

**Related existing tests**

`run_gles_architecture_test.sh` checks that the context requests OpenGL ES; it does not run on a
3.0 device.

**Required repair**

Keep the gate. Ensure the manifest and the compatibility screen agree with it. Do not raise the
minimum to 3.2 without a fallback proof.

**Regression risk**

None; it is the current contract.

---

## 6. `GlesEffectStubs.cpp` — function by function

The file is compiled into the GLES backend and answers backend-neutral entry points. A false
answer or a no-op is the intended fallback signal. The table records exactly what each function
does at HEAD; none of these is a hidden implementation.

| # | Function | Current body | Engine fallback / effect | Class |
| --- | --- | --- | --- | --- |
| 1 | `PosixDevice9::Commit_Terrain_Lighting` | `return false` | CPU lightmap / classic terrain lighting | **C** |
| 2 | `SunShadow::Begin` | `return false` | Projected/volumetric shadows only | **D** |
| 3 | `SunShadow::End` | `return false` | Same | **D** |
| 4 | `SunShadow::Clear` | empty | Same | **D** |
| 5 | `SunShadow::FillSmoke` | `return false` | No sun-shadow smoke | **D** |
| 6 | `SunShadow::CasterEffects` | `return false` | No sun-shadow caster effects | **D** |
| 7 | `SunShadow::SetCasterEffect` | empty | Same | **D** |
| 8 | `SunShadow::GetCasterEffect` | default `CasterEffect()` | Same | **D** |
| 9 | `SunShadow::SetSmokeGlow` | empty | Same | **D** |
| 10 | `SunShadow::Parameters` | `return false` | Same | **D** |
| 11 | `SunShadow::ReceivesView` | `return false` | Same | **D** |
| 12 | `SunShadow::OwnsSceneShadows` | `return false` | Same | **D** |
| 13 | `SunShadow::EnterScene` | `return false` | Same | **D** |
| 14 | `SunShadow::LeaveScene` | empty | Same | **D** |
| 15 | `SunShadow::ExcludeReceivers` | empty | Same | **D** |
| 16 | `SunShadow::ReceiversExcluded` | `return false` | Same | **D** |
| 17 | `SunShadow::Report` | `return "sun shadow unavailable (native OpenGL ES)"` | Diagnostic string | **E** |
| 18 | `RenderParticles::AllowEnhancements` | empty | CPU/classic particles | **D** |
| 19 | `RenderParticles::SetSoftParticles` | empty | No soft particles | **D** |
| 20 | `RenderParticles::SetFireLook` | empty | No fire-look enhancement | **D** |
| 21 | `RenderParticles::TakeSceneDepth` | empty | No scene-depth capture for particles | **D** |
| 22 | `RenderEffects::AllowDrawEffects` | empty | No draw-effect selection | **D** |
| 23 | `RenderEffects::DrawEffectsAvailable` | `return false` | Same | **D** |
| 24 | `RenderEffects::TakesDrawEffect` | `return false` | Same | **D** |
| 25 | `RenderEffects::SetDrawEffect` | empty | Same | **D** |
| 26 | `RenderEffects::RequestedDrawEffect` | zeroes `parameters[4]`, returns 0 | No requested effect | **D** |
| 27 | `RenderEffects::WorldEffectsAvailable` | `return false` | Same | **D** |
| 28 | `RenderTeamGlow::SetDraw` | empty | No team glow | **D** |
| 29 | `RenderTeamGlow::Available` | `return false` | Same | **D** |
| 30 | `RenderWaterFoam::Available` | `return false` | Classic water only | **D** |
| 31 | `RenderWaterFoam::Ready` | `return false` | Same | **D** |
| 32 | `RenderPost::EnvironmentAvailable` | `return false` | No environment map | **D** |
| 33 | `RenderPost::SetEnvironment` | empty | Same | **D** |
| 34 | `RenderPost::DistortionAvailable` | `return false` | No distortion/heat splats | **D** |
| 35 | `RenderPost::SetWarps` | empty | Same | **D** |
| 36 | `RenderPost::SetHeatSplats` | empty | Same | **D** |
| 37 | `RenderPost::BeginMain` | empty | Legacy frame path | **D** |
| 38 | `RenderPost::BeginView` | `return 0` | No post view id | **D** |
| 39 | `RenderPost::EndView` | empty | Same | **D** |
| 40 | `RenderPost::OpaqueScene` | empty | Same | **D** |
| 41 | `RenderPost::BeforeTransparent` | empty | Same | **D** |
| 42 | `RenderPost::FinishScene` | empty | Same | **D** |
| 43 | `RenderPost::ReplacesLegacyBloom` | `return false` | Legacy bloom remains active | **E** |
| 44 | `RenderPost::SetSceneStandIn` | empty | No scene stand-in | **D** |
| 45 | `RenderPost::SetGlowDraw` | empty | No glow draw | **D** |
| 46 | `RenderPost::Sky` | empty | Legacy sky | **D** |
| 47 | `PosixRenderer_Main_View` | `return false` | No main-view snapshot | **D** |
| 48 | `PosixRenderer_Capture_Main_View` | `return false` | No capture | **D** |
| 49 | `PosixGpuParticles_Context` | `return false` | No GPU particle context | **D** |
| 50 | `SdlReachOverlay_Draw` | `return FALSE` | No reach overlay | **D** |
| 51 | `SdlReachOverlay_Release` | `return FALSE` | Same | **D** |
| 52 | `PosixRenderer_Name` | `return u"OpenGL ES"` | Renderer identity | **A** |

Notes:

- `SunShadow::Report` and `PosixRenderer_Name` are the only functions that return a positive
  answer. `Report` is a diagnostic, not a capability.
- `RenderPost::ReplacesLegacyBloom` is deliberately false so `W3DDisplay` keeps the legacy bloom.
  That is a correct fallback, not a missing return value.
- `PosixDevice9::Commit_Terrain_Lighting` is the only function in this file that changes a
  rendering quality decision rather than an optional effect. It is classified **C** because the
  classic terrain path still renders.

### 6.1 `GlesWaterFactories.cpp`

| Function | Current body | Effect | Class |
| --- | --- | --- | --- |
| `HazardCloud::Supported` | `return false` | No hazard clouds | **D/E** |
| `HazardCloud::CreateLayer` | `return nullptr` | Same | **D** |
| `HazardCloud::ReleaseDevice` | empty | Same | **D** |
| `HazardCloudShared::Supported` | `return false` | No shared-volume clouds | **D/E** |
| `HazardCloudShared::CreateRenderer` | `return nullptr` | Same | **D** |

`W3DWater.cpp` separately answers `ModernWater::Supported()` and
`WaterScreenReflection::Supported()` from `PosixWaterGpuAvailable`; on GLES that is false, so the
classic water path is chosen. `RenderWaterFoam` is false, so classic foam is not drawn.

---

## 7. `GlesProgramText.cpp` against the actual engine pipeline requests

The engine requests 19 programs from `EngineShader` (`engineshader.cpp`, `ENGINE_SHADERS[]`). The
GLES text generator must produce a program for each, and the device must bind the correct vertex
and pixel constant blocks.

| Engine program | Entry file | Family | GLES text | Device binding | Class |
| --- | --- | --- | --- | --- | --- |
| `ENGINE_SHADER_TREES` | `trees.vso` | engine vertex | `write_trees` | engine vertex + fixed pixel; `EngineConstants` | **B** |
| `ENGINE_SHADER_GRASS` | `grass.vso` | engine vertex | `write_grass` | engine vertex + fixed pixel; `EngineConstants` | **B** |
| `ENGINE_SHADER_WATER_TRAPEZOID` | `trapezoid water ps.1.1` | engine pixel | `write_trapezoid_water` | engine pixel + fixed vertex; `CombinerConstants` (`SdlPixelConstants` prefix) | **B** |
| `ENGINE_SHADER_WATER_RIVER` | `river water ps.1.1` | engine pixel | `write_river_water` | same | **B** |
| `ENGINE_SHADER_WATER_CLASSIC_TRAPEZOID` | `classic trapezoid water ps.1.1` | engine pixel | `write_classic_trapezoid_water` | same | **B** |
| `ENGINE_SHADER_WATER_CLASSIC_RIVER` | `classic river water ps.1.1` | engine pixel | `write_classic_river_water` | same | **B** |
| `ENGINE_SHADER_WATER_REFLECTION` | `water reflection ps.1.1` | engine pixel | `write_water_reflection` | path disabled by `WaterScreenReflection::Supported` (`PosixWaterGpuAvailable` is false on GLES) | **D/E** |
| `ENGINE_SHADER_WATER_TRAPEZOID_FOAM` | `trapezoid water foam ps.1.1` | engine pixel | `write_water_foam` | path disabled by `RenderWaterFoam::Available` | **D/E** |
| `ENGINE_SHADER_WATER_RIVER_FOAM` | `river water foam ps.1.1` | engine pixel | `write_water_foam` | same | **D/E** |
| `ENGINE_SHADER_TERRAIN` | `terrain.pso` | engine pixel | `write_multiply_chain` | engine pixel + fixed vertex; `SdlPixelConstants` prefix | **B** |
| `ENGINE_SHADER_TERRAIN_NOISE` | `terrainnoise.pso` | engine pixel | `write_multiply_chain` | same | **B** |
| `ENGINE_SHADER_TERRAIN_NOISE_2` | `terrainnoise2.pso` | engine pixel | `write_multiply_chain` | same; device-used | **B** |
| `ENGINE_SHADER_FLAT_TERRAIN` | `fterrain.pso` | engine pixel | `write_multiply_chain` | same | **B** |
| `ENGINE_SHADER_FLAT_TERRAIN_BASE` | `fterrain0.pso` | engine pixel | `write_multiply_chain` | same | **B** |
| `ENGINE_SHADER_FLAT_TERRAIN_NOISE` | `fterrainnoise.pso` | engine pixel | `write_multiply_chain` | same | **B** |
| `ENGINE_SHADER_FLAT_TERRAIN_NOISE_2` | `fterrainnoise2.pso` | engine pixel | `write_multiply_chain` | same | **B** |
| `ENGINE_SHADER_ROAD_NOISE_2` | `roadnoise2.pso` | engine pixel | `write_multiply_chain` | same; device-used | **B** |
| `ENGINE_SHADER_MONOCHROME` | `monochrome.pso` | engine pixel | `write_monochrome` | engine pixel + fixed vertex; `SdlPixelConstants` prefix | **B** |

The former GLES-AUD-001 wrong-bank defect is **closed**. `GlesDevice9::Bind_Constants` copies the
first `sizeof(SdlPixelConstants)` bytes into `EnginePixelBlock`, zero-fills the remainder, and never
uploads the raw `c0..c95` bank for an engine pixel program. Every engine-pixel row above therefore
uses the fixed 48-byte prefix, not the raw pixel-constant bank. `GlesShaders::Introspect` looks up
`CombinerConstants` for engine pixel programs, and the engine-shader suite pins that lookup.

The empty-stage parity fallback is also in place: `GlesDevice9::Bind_Textures` binds a 1x1 white
texture to every sampled stage with no texture for an engine pixel program, matching D3D9's opaque
white sample. The fixed-function generator already emits `vec4(1.0)` for an unbound stage, so the
white texture is not bound there.

Fixed-function programs are generated by `Gles_Fixed_Function_Vertex_GLSL` and
`Gles_Fixed_Function_Pixel_GLSL` and cover the engine's fixed-function state machine. The
`gles_validation_test` 12-scene suite and the `gles_texcoord_test` 56-program matrix exercise
those generators.

### 7.1 What “text exists” does and does not prove

- It proves the HLSL text is produced for the engine program.
- It does **not** prove the GLSL ES compilation succeeds on a driver.
- It does **not** prove the uniform block offsets match the device upload.
- It does **not** prove the engine's render-state values reach the shader.

The third point is GLES-AUD-001. The second point remains **F** until a device compiles every
engine program.

---

## 8. Advertised D3D9 capabilities versus the GLES implementation

Source of the advertised values: `PosixD3D9Caps.cpp`, `GetDeviceCaps` and
`posixFormatSupported`. Source of the actual behaviour: `GlesDevice9`, `GlesProgramText`,
`GlesResources`, `GlesTexture`, `GlesState`, `GlesApi`.

| D3D9 cap / answer | Advertised | Actual GLES path | Verdict |
| --- | --- | --- | --- |
| `DeviceType` | `D3DDEVTYPE_HAL` | Shader T&L on GLES | Honest |
| `PresentationIntervals` | `ONE or IMMEDIATE` | `SDL_GL_SetSwapInterval` | Honest |
| `DevCaps` | `HWTRANSFORMANDLIGHT` | Fixed vertex and engine vertex shaders | Honest |
| `PrimitiveMiscCaps` | `COLORWRITEENABLE` | `GlesState` colour mask | Honest |
| `RasterCaps` | `DEPTHBIAS or FOGRANGE` | `glPolygonOffset`, range fog | Honest |
| `Caps2` | 0 | No gamma, no sRGB, no autogen-managed caps | Honest, but engine still calls gamma |
| `TextureCaps` | 0 | 2D-only stage binder; cube/volume refused at creation | Honest |
| `TextureFilterCaps` | min/mag linear, mip linear, anisotropic | Linear/mip always; anisotropic only with extension, and `GetDeviceCaps` clears the anisotropic bits when the extension is absent | Honest |
| `CubeTextureFilterCaps` | 0 | Cube sampling unavailable | Honest |
| `StretchRectFilterCaps` | min/mag linear | CPU stretch path; linear only where implemented | Partial |
| `MaxTextureWidth/Height` | `GL_MAX_TEXTURE_SIZE` | Queried and enforced before allocation | Honest |
| `MaxVolumeExtent` | 0 | Volume textures refused at creation | Honest |
| `MaxTextureRepeat` | `GL_MAX_TEXTURE_SIZE` | No explicit clamp in the generator | **F / unverified** |
| `MaxTextureAspectRatio` | 0 (none) | No restriction | Honest |
| `MaxAnisotropy` | queried | Extension, entry point and queried maximum; requested value clamped | Honest |
| `TextureAddressCaps` | 0 (not set) | `GlesState` supports wrap/clamp/border when the driver does | **Under-advertised** |
| `TextureOpCaps` | all generated stage ops | `GlesProgramText` covers the listed ops | Honest |
| `MaxTextureBlendStages` | 4 | 4 (`MAXIMUM_COMBINER_STAGES`) | Honest |
| `MaxSimultaneousTextures` | 4 | 4 (`MAXIMUM_COMBINER_STAGES`) | Honest |
| `MaxActiveLights` | 4 | 4 (`MAXIMUM_VERTEX_LIGHTS`) | Honest |
| `MaxUserClipPlanes` | 0 | 0 (`Validate_State` refuses) | Honest |
| `MaxPointSize` | 1 | `gl_PointSize` exists; point sprites refused | Honest |
| `MaxPrimitiveCount` | 0xffffff | Indexed draw uses 32-bit indices | Honest |
| `MaxVertexIndex` | 0xffffff | 32-bit indices | Honest |
| `MaxStreams` | 1 | 1 (`Streams[0]`) | Honest |
| `MaxStreamStride` | 255 | Layout stride accepted | Honest |
| `VertexShaderVersion` | 1.1 | Engine `vs_1_1` transcription | Honest |
| `PixelShaderVersion` | 1.1 | Engine `ps_1_1` transcription | Honest |
| `MaxVertexShaderConst` | 96 | `EngineConstants c[96]` | Honest |
| `PixelShader1xMaxValue` | 1.0 | GLSL clamp semantics match | Honest |
| `NumSimultaneousRTs` | 1 | One colour attachment | Honest |
| `CheckDeviceFormat(TEXTURE, A8R8G8B8/X8R8G8B8/R5G6B5/A1R5G5B5/A4R4G4B4/L8/A8/A8L8/DXT1-5)` | true | `Gles_Texture_Storage_Of` supports these | Honest |
| `CheckDeviceFormat(TEXTURE, A8B8G8R8/X8B8G8R8/R8G8B8/X1R5G5B5/X4R4G4B4)` | true | `Gles_Texture_Storage_Of` supports these (X formats swizzle alpha to 1; R8G8B8 expands on upload) | Honest |
| `CheckDeviceFormat(RENDERTARGET, A8R8G8B8/X8R8G8B8)` | true | `Gles_Target_Storage_Of` supports | Honest |
| `CheckDeviceFormat(RENDERTARGET, R5G6B5)` | true | `Gles_Target_Storage_Of` stores `GL_RGB565` | Honest |
| `CheckDeviceFormat(RENDERTARGET, A8B8G8R8/X8B8G8R8)` | true | `Gles_Target_Storage_Of` supports | Honest |
| `CheckDeviceFormat(RENDERTARGET, A1R5G5B5/A4R4G4B4)` | true | `Gles_Target_Storage_Of` supports | Honest |
| `CheckDeviceFormat(DEPTHSTENCIL, D16/D24S8/D24X8)` | true | `GlesResources::Depth_Renderbuffer` supports | Honest |
| `CheckDeviceFormat(DEPTHSTENCIL, TEXTURE)` | false | No depth textures | Honest |
| `CheckDeviceFormat(AUTOGENMIPMAP, compressed)` | false | `Chain` refuses compressed autogen | Honest |
| `CheckDeviceMultiSampleType` | false for non-NONE | No MSAA | Honest |
| `GetAdapterDisplayMode` | fixed 1920x1080, 60 Hz | Windowed SDL; not used for gameplay | Partial |
| `GetAdapterIdentifier` | Vendor/Device 0, “OpenGL ES 3.1” | Generic chipset classification | Honest |

### 8.1 The cap/refusal contract

`GlesDevice9::Validate_State` returns a refusal string; `GlesDevice9::Gpu_Draw` records it and
does not issue the draw. The engine is not given a fallback signal. Therefore any cap that causes
the engine to set a refused state turns into a missing draw, not a degraded draw.

The safe rule for the completion work is:

1. A cap may only be set if `Validate_State` accepts every state the engine can derive from it.
2. A format may only be advertised if `Chain`/`Bind_Textures` accepts it.
3. A refusal must either be impossible from the engine's cap-derived paths, or mapped to a
   documented fallback before the draw.

### 8.2 Recommended cap corrections

| Cap | Current | Recommended | Why |
| --- | --- | --- | --- |
| `MaxTextureBlendStages` | 4 | 4 | `MAXIMUM_COMBINER_STAGES`; applied in RAW 04 |
| `MaxSimultaneousTextures` | 4 | 4 | `MAXIMUM_COMBINER_STAGES`; applied in RAW 04 |
| `MaxActiveLights` | 4 | 4 | `MAXIMUM_VERTEX_LIGHTS`; applied in RAW 04 |
| `MaxStreams` | 1 | 1 | `Gpu_Draw` reads stream 0; applied in RAW 04 |
| `MaxUserClipPlanes` | 0 | 0 | No clip-plane implementation; applied in RAW 04 |
| `MaxPointSize` | 1.0 | 1.0 | Point sprites refused; `Support_PointSprites()` stays false; applied in RAW 04 |
| `TextureCaps & CUBEMAP` | 0 | 0 | Applied at `d4ddcc9` |
| `CubeTextureFilterCaps` | 0 | 0 | Applied at `d4ddcc9` |
| `MaxVolumeExtent` | 0 | 0 | Applied at `d4ddcc9` |
| `MaxTextureWidth/Height` | queried | queried | Applied at `d4ddcc9` |
| `MaxAnisotropy` | queried | queried | Applied at `d4ddcc9` |
| `isRenderTargetFormat(R5G6B5)` | true | true | Implemented in `Gles_Target_Storage_Of` |
| `isRenderTargetFormat(A1R5G5B5/A4R4G4B4)` | false | true (if intended) | `Gles_Target_Storage_Of` supports |
| `isRenderTargetFormat(A8B8G8R8/X8B8G8R8)` | false | true (if intended) | `Chain` accepts |

These changes can alter engine shader/LOD selection. They need a before/after screenshot and a
skirmish run, not just a compile.

---

## 9. Test coverage matrix and gaps

| Area | Host test | Device test | Gap |
| --- | --- | --- | --- |
| Program key/cache | `gles_program_cache_test` (94) | none | Engine program key variants not compiled |
| Fixed vertex/pixel generation | `gles_texcoord_test` (668), validation (310) | none | Driver compilation **F** |
| Engine pixel generation | `gles_engine_shader_test` (17); text tests | `terrainnoise2` device-used | Constant binding closed; other engine programs not device-compiled |
| Blend/depth/stencil/sampler | `gles_state_test` (163) | none | Driver-specific blend limits **F** |
| Texture/target formats and swizzle | `gles_texture_test` (249), capabilities (34) | none | Table contract closed (§21); address caps still under-advertised (GLES-AUD-003) |
| Depth/FBO/limits | `gles_texture_levels_test` (89), validation (310) | none | Driver completeness **F** |
| Buffers | `gles_buffer_test` (125) | none | Driver upload paths **F** |
| Surface/rotation/letterbox | `gles_surface_test` (91), orientation (117), cache (34) | none | Real panel **F** |
| Resource lifetime | `gles_resource_lifetime_test` (27) | none | Context loss **F** |
| Profiler | `gles_profiler_test` (44) | partial device evidence in RAW 07/08 | Frame distribution **F** |
| Probe | `gles_probe2d_test` (76), `GraphicsProbe` | probe runs on device | No engine pixel/B&W/fog/gamma/caps case |
| Backend identity | `gles_architecture_test`, `graphics_backend_test` | launcher | Manifest/compatibility screen agreement |
| Gamma | none | none | GLES-AUD-002 |
| Modern effects | none | none | Fallback visuals unverified |

### 9.1 Required new tests

1. **Engine pixel constants**: a pure helper test plus a device case for monochrome fade.
2. **Fog and alpha test**: engine-pixel terrain/water with non-zero `D3DRS_FOGCOLOR` and
   `D3DRS_ALPHAREF`.
3. **Caps/refusal**: walk the cap table and assert the derived state is accepted.
4. **Format matrix**: iterate `isTextureFormat`/`isRenderTargetFormat` and assert `Chain`/
   `Gles_Texture_Storage_Of` agreement.
5. **Gamma**: either assert the LUT changes the presented colour or assert the option is disabled.
6. **Fallback visuals**: one frame each of classic water, snow, bloom and terrain; assert
   non-black output and no refusal.
7. **Context loss**: destroy/recreate the GL context and assert caches/resources are invalidated.

---

## 10. Completion roadmap

### P0 — Correctness before features

1. Fix GLES-AUD-001 (engine pixel constants).
2. Add the engine-pixel host test and the device B&W/fog/alpha cases.
3. Fix GLES-AUD-002 honestly: disable brightness or implement the present-time LUT.
4. Align caps and format answers with the draw path (GLES-AUD-003/004).
5. Add a normal-session refusal budget: zero refusals, or a documented fallback per category.

### P1 — Capability truth and lifecycle

6. Query and record `GL_VERSION`, `GL_VENDOR`, `GL_RENDERER`, `GLSL_VERSION`,
   `GL_MAX_TEXTURE_SIZE`, `GL_MAX_VERTEX_ATTRIBS`, `GL_MAX_UNIFORM_BLOCK_SIZE`,
   `GL_MAX_UNIFORM_BUFFER_BINDINGS`, `GL_MAX_TEXTURE_IMAGE_UNITS`, `GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS`,
   `GL_MAX_DRAW_BUFFERS`, `GL_MAX_SAMPLES`, compressed-format support and relevant extensions.
7. Print one capability report at startup and include it in the probe.
8. Verify each extension claim with a real operation (for example, create and use an anisotropic
   sampler, not just check the string).
9. Harden context loss: invalidate `GlesProgramCache`, `GlesResources`, `GlesState`, `GlesSurfaceCache`
   and the default framebuffer state.
10. Keep GLES 3.1 as the minimum; do not raise to 3.2.

### P2 — Rendering completeness

11. Terrain per-pixel lighting (GLES-AUD-005) or an explicit classic-quality statement.
12. Water reflection/foam (classic path first, then modern).
13. Sun shadows and soft particles.
14. Post bloom/environment/distortion.
15. Team glow, GPU particles, reach overlay, hazard clouds.

### P3 — Device evidence

16. Run the probe on at least two GPUs (Adreno and Mali/PowerVR).
17. Capture 0/90/180/270 rotations and letterbox on a notched device.
18. Capture B&W fade, terrain fog, water fog, alpha test, bloom, snow, classic water.
19. Measure CPU frame time and swap time with `ZH_GLES_PROFILE`; confirm no per-draw EGL query and
   no per-draw program text.
20. Record a skirmish session with zero unexplained refusals.

### Acceptance criteria

- All A/B items have a host test and a device case.
- GLES-AUD-001 has a regression test that fails before the fix and passes after.
- No advertised cap causes a refused draw on a normal skirmish.
- The B&W filter fades to transparent and the tint matches the selected mode.
- Terrain and water fog use `D3DRS_FOGCOLOR`.
- Gamma either works or the option is disabled.
- The renderer capability report matches the actual context.
- The Vulkan renderer is untouched.

---

## 11. What not to do

- Do not add a second renderer. Extend `GlesDevice9`, `GlesResources`, `GlesState`,
  `GlesProgramText` and `GlesShaders`.
- Do not replace the D3D9 compatibility layer. The engine still calls D3D9; GLES is the backend.
- Do not copy the SuperTuxKart renderer. Use its separation of program manager, mesh buffer and
  renderer state as a design reference only.
- Do not enable a modern effect path before its fallback and device test exist.
- Do not claim a cap because an extension string exists; prove the operation.
- Do not treat a host test that only pins source text as a rendering test.

---

## 12. RAW 00 completion refresh

This section records the changes made after the first audit pass. They are deliberately small,
source-level repairs to defects the audit found; they do not add a second renderer and do not
replace the D3D9 compatibility layer.

### 12.1 Verified changes at `d4ddcc9`

| Finding | Before | After | Evidence |
| --- | --- | --- | --- |
| GLES-AUD-004, packed render targets | `Chain(target)` forced every target to `GL_RGBA8` and refused `R5G6B5`. | `Gles_Target_Storage_Of` gives `R5G6B5` `GL_RGB565`, `A1R5G5B5` `GL_RGB5_A1` and `A4R4G4B4` `GL_RGBA4`, with no upload swizzle/repack. Target textures are allocated with a null upload; a later CPU write does not reallocate them. | `gles_texture_test` 162 checks; `gles_texture_levels_test` 89 checks. |
| GLES-AUD-004, allocation failure | A failed target `TexImage2D` left a half-created texture. | The allocation error is read directly, the texture is dropped and the next frame rebuilds it. The back-buffer colour allocation has the same check. | `gles_texture_levels_test` allocation-failure case. |
| GLES-AUD-003, texture limits | Caps were fixed at 8192 and targets were not checked. | `MaxTextureWidth/Height` and `MaxTextureBlendStages`/`MaxSimultaneousTextures` are clamped from the context; `GlesResources` refuses a texture/target over `GL_MAX_TEXTURE_SIZE` or `GL_MAX_RENDERBUFFER_SIZE` before allocating. `CreateTexture`, `CreateRenderTarget` and `CreateDepthStencilSurface` return `D3DERR_INVALIDCALL` early. | `gles_texture_levels_test` limit case; `run_gles_surface_test.sh` source pins. |
| GLES-AUD-003, cube/volume/anisotropy | Caps advertised cubemaps, volume extent 2048 and anisotropy 16. | Under `ZH_RENDERER_GLES_ONLY`, `posixFormatSupported` refuses cube/volume creation, `TextureCaps` is 0, `MaxVolumeExtent` is 0, and `MaxAnisotropy` is the queried value. Requested anisotropy is clamped to it. | `run_gles_capabilities_test.sh` 34 checks; `run_gles_state_test.sh` 135 checks. |
| GLES-AUD-003, border clamp | Border address was always refused. | When `GL_EXT_texture_border_clamp` and `glSamplerParameterfv` are present, a per-sampler `GL_TEXTURE_BORDER_COLOR` is sent and `D3DTADDRESS_BORDER` maps to `GL_CLAMP_TO_BORDER_EXT`; otherwise the refusal and clamp-to-edge fallback remain. | `gles_state_test` border sampler checks; `gles_capabilities_test` border derivation. |
| Buffer lifetime | `D3DLOCK_NOOVERWRITE` was treated like a plain lock, so a referenced buffer was re-specified whole. | A no-overwrite lock permits an in-place `glBufferSubData` after a draw has referenced the buffer, as its contract promises. Plain and discard locks keep the safe whole-buffer path. | `gles_buffer_test` 116 checks. |
| Shared depth lifetime | No host test proved a shared depth renderbuffer survives one target release. | `gles_resource_lifetime_test` creates two targets on one depth surface and checks the renderbuffer is deleted once, after the last target. | 27 checks. |

### 12.2 What remains open

The refresh does not change these findings:

- **GLES-AUD-001 (P0, partly repaired in RAW 03)** — engine pixel programs used to receive the
  raw `PixelShaderConstants` bank. `GlesShaders::Introspect` now finds `CombinerConstants`, and
  `GlesDevice9::Bind_Constants` uploads a zero-padded block whose first three fields are
  `TextureFactor`, `FogColour` and `AlphaReference`. The D3D11-only lighting, shadow and water
  fields behind that prefix are still zero, so terrain relight, sun shadows and the Modern water
  remain unsupported on GLES. This is no longer a wrong-layout upload, but it is not a complete
  implementation of the extended block.
- **GLES-AUD-002** — gamma/brightness remains a stored no-op on Android.
- **GLES-AUD-003** — closed for the fixed-function limits in RAW 04: the GLES caps now advertise
  4 stages, 4 samplers, 4 lights, 1 stream, 0 clip planes and `MaxPointSize = 1`, matching
  `Validate_State` and `Gpu_Draw`. A device-side caps-versus-refusal walk remains **F**.
- **GLES-AUD-004** — historical note: now closed by the RAW 01 format-table unification (§21);
  the current source advertises A1R5G5B5/A4R4G4B4 and A8B8G8R8/X8B8G8R8 targets. The current
  status is in §22.
- **GLES-AUD-005 to GLES-AUD-010** — unchanged.
- **Device evidence** — still absent. All `F` claims remain `F`.

### 12.3 Revised next steps

1. Finish GLES-AUD-001: the block is now found and its fixed-function prefix is uploaded, but the
   extended lighting/shadow/water fields still need a device-side source and a layout test.
2. ~~Lower or implement the remaining over-advertised caps.~~ Applied in RAW 04: stages,
   samplers, lights, streams, clip planes and point sprites now match the draw path.
3. Make the format matrix one table used by `CheckDeviceFormat`, `Gles_Target_Storage_Of` and
   `Gles_Texture_Storage_Of`, then walk it in a host test.
4. Run the full host suite and then a device probe; record the refusal count and the first
   frame's caps line.

## 13. RAW 03 shader-pipeline completion

RAW 03 audited the generated-program path against the actual GLES device rather than against
filenames. The path was not backend-neutral: `GlesShaders` asked the generators for
`VERTEX_SHADER_TARGET_SDL3_GPU` / `COMBINER_SHADER_TARGET_SDL3_GPU`. That target applies SDL3 GPU
register spaces (`space0`..`space3`), SDL3 sampler-slot pairing and a `// SDL3 slot N` plan, none of
which the GLES device consumes. It also applied semantic varying locations and the BGRA vertex
colour swap, which GLES does need.

### 13.1 Verified changes

| Finding | Before | After | Evidence |
| --- | --- | --- | --- |
| GLES shader programs used the SDL3 GPU target | `GlesShaders` compiled engine programs through `*_SDL3_GPU`, so SDL3-only register spaces and sampler plans reached the GLES text. | Added `VERTEX_SHADER_TARGET_GLES` / `COMBINER_SHADER_TARGET_GLES` and `Shader_Retarget_GLES`. The GLES target keeps semantic attribute/varying locations and the BGRA swap, and omits SDL3 register spaces and sampler-slot pairing. | `gles_engine_shader_test` 18 text checks; generated GLSL has locations 0/1/2/4/10 and no `, space` or `// SDL3 slot`. |
| Engine pixel uniform block was never found | `Introspect` looked for `EngineConstants` on an engine pixel program, but both pixel generators declare `CombinerConstants`. | The pixel block is always looked up as `CombinerConstants`. | `gles_engine_shader_test` source pin; `GlesShaders.cpp` check. |
| Engine pixel constants had the wrong layout | The raw `PixelShaderConstants` bank was uploaded into `CombinerConstants`. | The device uploads a zero-padded block whose prefix is `SdlPixelConstants` (`TextureFactor`, `FogColour`, `AlphaReference`). | `GlesDevice9.cpp` `EnginePixelBlock`; source pin in the new test. |
| SPIRV-Cross emitted `mediump` as the default float precision | Fragment programs could use 10-bit intermediates on mobile. | `SPVC_COMPILER_OPTION_GLSL_ES_DEFAULT_FLOAT_PRECISION_HIGHP` and the integer equivalent are set. | Source pin in the new test. |
| Modern water could be silently compiled as classic water | The GLES branch would have generated the classic trapezoid/river arithmetic under the Modern water names. | The GLES target refuses the two Modern water programs; the classic names remain the only GLES water. | `gles_engine_shader_test` expects 14 pixel programs, not 16. |
| Shader validation could skip | `run_gles_texcoord_test.sh` and `run_gles_validation_test.sh` printed `SKIP` and exited 0 when `glslangValidator` was missing. | Both fail; the new engine-shader test requires both `glslangValidator` and `spirv-cross`. | Test scripts; CI installs `glslang-tools` and `spirv-cross`. |

### 13.2 Test evidence

`run_gles_engine_shader_test.sh` generates every transcribed engine program for the GLES target,
compiles it as HLSL to SPIR-V with glslang, translates it to GLSL ES 3.10 with SPIRV-Cross, and
compiles the result again with `glslangValidator`. It also checks that an invalid HLSL program is
refused with a diagnostic. The run covers 2 engine vertex programs and 14 engine pixel programs.

### 13.3 What remains open after RAW 03

- **Extended engine pixel block** — terrain relight, sun shadows, soft particles and the Modern
  water fields are declared in `CombinerConstants` but still have no GLES-side source. The zeroed
  tail is safe, not correct.
- **Modern water** — refused by design on GLES; `WaterVisualBlock0..3`, scene colour/depth and the
  FFT constants have no GLES upload path.
- **Device validation** — the HLSL -> SPIR-V -> GLSL ES -> driver path is host-tested; no Adreno or
  Mali capture is attached, so every device-dependent claim remains **F**.
- **Fixed-function `ffvertex`/`ffshader` GLES targets** — added for completeness and compile-time
  checking, but `GlesShaders` still builds fixed-function programs directly as GLSL ES text.

## 14. RAW 04 — fixed-function completion

This section records the fixed-function repairs made after the RAW 00 audit. It does not replace
the device-only evidence classes above.

### 14.1 Defects found by comparing the generated GLSL with the D3D9 reference profile

| Defect | Exact source | Repair | Class after repair |
| --- | --- | --- | --- |
| The normal was transformed with the transpose of `NormalTransform` (`dot(row, n)` instead of `n * M`). | `GlesProgramText.cpp`, `Gles_Fixed_Function_Vertex_GLSL`, normal and camera-normal blocks. | Use `mul_rows(NormalTransform, vec4(aNormal, 0.0)).xyz`, the same row-vector product the vertex position uses. | **A** (host text + 56-program compile) |
| The spot cone subtracted the inner cosine and divided by the outer minus inner, the inverse of D3D9's `(cos - cos(phi/2)) / (cos(theta/2) - cos(phi/2))`. | `GlesProgramText.cpp`, spot-light block. | Match `ffvertex.cpp`: outer cosine first, inner minus outer denominator, `0.0001` guard. | **A** |
| Hemispheric ambient was ignored even though `Build_Vertex_Description` sets `HemiAmbient`. | `GlesProgramText.cpp`, `Gles_Fixed_Function_Vertex_GLSL` ambient block. | Generate `GlobalAmbient.rgb * (1 + vec3(0.25,0.30,0.40) * dot(normalize(normal), MaterialPower.yzw))`, as `ffvertex.cpp`. | **A** |
| Unlit draws fell back to `MaterialDiffuse` / `MaterialSpecular` when the FVF had no vertex colour. | `GlesProgramText.cpp`, unlit branch. | Use white diffuse and zero specular, as D3D9 and `ffvertex.cpp`. | **A** |
| Lit diffuse/specular and the specular add were not saturated. | `GlesProgramText.cpp`, lit output and pixel `SpecularAdd`. | Clamp the lit colours and the add to `[0,1]`; the specular alpha is zero. | **A** |
| Alpha test compared a float alpha with a tolerance; D3D9 compares the rounded eight-bit level. | `GlesProgramText.cpp`, `compare_operator` and pixel alpha test. | `floor(clamp(a,0,1) * 255 + 0.5)` and exact level comparisons; `EQUAL`/`NOTEQUAL` use a half-level tolerance. | **A** |
| Fog was applied after the alpha test. | `GlesProgramText.cpp`, pixel pipeline. | Fog first, then the alpha test, the D3D9 order. | **A** |
| `D3DTOP_LERP` was missing as an alpha operation although the caps advertise LERP. | `GlesProgramText.cpp`, `alpha_operation`. | Generate `mix(a2, a1, a0)`. | **A** |
| `D3DTOP_DOTPRODUCT3` as an alpha operation silently produced a different result. | `GlesProgramText.cpp`, `alpha_operation`. | Refuse by name; DOTPRODUCT3 is a colour operation. | **A** (refusal) |
| `D3DFVF_XYZW` and the blend-weighted `XYZB1..5` formats shared one generic “blend-weighted” refusal. | `GlesTexCoord.h`, `Position_Refusal`; `GlesShaders.cpp`, `Vertex_Layout`. | One shared rule names each unsupported position format; `XYZ` and `XYZRHW` are the only accepted positions. | **A** |
| More than four vertex stages, lights, coordinate sets, or combiner stages were silently truncated. | `GlesProgramText.cpp`, both generators. | Refuse with the limit named. | **A** (refusal) |
| Unknown light types, fog modes, transform counts and alpha comparisons silently fell back. | `GlesProgramText.cpp`, both generators; `GlesTexCoord.h`, `Transform_Refusal`. | Refuse with the invalid field named. | **A** (refusal) |
| D3D11-only sprite/pixel effects (`SmokeGlow`, `SoftParticle`, `FireLook`, `DrawEffect`, `TeamGlow`, `ShadowReceiving`, alpha-to-coverage, terrain relight) were silently ignored by the GLES fixed-function generator. | `GlesProgramText.cpp`, both generators. | Refuse by name; the GLES draw path never sets them, and the program key carries them so a refusal cannot be shared. | **A** (refusal) |
| D3D9 caps still advertised eight stages/lights/streams, six clip planes and point sprites. | `PosixD3D9Caps.cpp`, `Adapter::GetDeviceCaps`. | GLES branch advertises 4/4/4/1/0 and `MaxPointSize = 1`, matching `Validate_State` and `Gpu_Draw`. | **A** (source assertion) |

### 14.2 What remains

- Device compilation of the 56 fixed-function programs and the 16 engine programs is still **F**.
- The engine-pixel constant-block defect GLES-AUD-001 remains open; it is independent of the
  fixed-function generator.
- Gamma remains a no-op (GLES-AUD-002).
- Point sprites, clip planes, multiple streams and vertex blending are now **E** by caps and
  refusal rather than silent mismatches. If the game later needs them, they need real paths, not
  a higher cap.
- The host matrix covers `XYZ`/`XYZRHW`, every colour flag, 0–4 coordinate sets, all widths,
  directional/point/spot lights, hemi ambient, all advertised colour operations, the alpha
  operations the generator carries, fog/alpha/specular ordering and the refusal paths. It does not
  prove a specific Adreno/Mali driver compiles or draws them.

### 14.3 Host evidence

- `run_gles_texcoord_test.sh`: 652 checks, 56 generated programs compiled as GLSL ES 3.10.
- `run_gles_program_cache_test.sh`: 93 checks, 41 keyed fields.
- `run_gles_validation_test.sh`: 303 checks, 24 scene programs compiled as GLSL ES 3.10.
- `run_gles_engine_shader_test.sh`: 17 engine programs compiled, translated and compiled again,
  including the flat-interpolation variant; 2 vertex and 14 pixel programs checked for the
  device-fillable three-field `CombinerConstants` prefix.

## 15. RAW 05 — engine shader integration

The engine-program path now matches the GLES device's actual uploads instead of the D3D11
transcription's larger block.

- **Pixel constants.** `engineshader.cpp`'s GLES target emits only the fixed
  `TextureFactor`/`FogColour`/`AlphaReference` prefix. The D3D11-only shadow, normal-light,
  sky, smoke, scene-depth, headlight and blast-light fields are omitted, so no GLES program
  samples a texture or reads a matrix the device never uploads.
- **Foam.** The foam programs keep their D3D11/SDL3 scene-depth implementation, but on GLES
  they take the classic water transcription. `EngineShader_Pixel_Program` refuses
  `TerrainRelight` for the same reason: no terrain-height texture or `WorldFromClip` upload.
- **Flat interpolation.** A fixed vertex half with `D3DSHADE_FLAT` writes `flat` colour
  varyings. `EngineShader_Pixel_Program` marks the engine pixel `Diffuse`/`Specular` inputs
  `nointerpolation`; `GlesProgramKey` and the string key carry the variant. The test translates
  the variant through SPIRV-Cross and confirms the GLSL keeps `flat`.
- **Uniform layout.** `SdlConstants.h` asserts every offset the GLES generators rely on:
  `SdlVertexConstants` (1040 bytes), `SdlPixelConstants` (48 bytes) and the shared
  `SdlEnginePixelConstants` extended block.
- **Reflection.** `GlesShaders::Introspect` records active attribute count and
  `aPosition`/`aNormal`/`aDiffuse`/`aSpecular`/`aTexCoord0..3`/`aPointSize` locations.
- **Reports.** Each linked or refused program reports the engine vertex/pixel names, key,
  GL program id when linked, generate/translate/compile/link times, uniform-block sizes,
  active attribute count and refusal reason.
- **Tests.** `run_gles_engine_shader_test.sh` now checks 2 vertex and 14 pixel programs, the
  three-field prefix, terrain-relight refusal and the flat variant (17 programs compiled,
  translated and compiled again). `run_gles_program_cache_test.sh` pins the engine-pixel flat
  key. `run_gles_stage_bindings_test.sh` adds sparse sampler locations.

Device validation remains **F**. The map of engine programs and their call sites is
`docs/gles/GLES-ENGINE-SHADER-MAP.md`.

## 16. RAW 06/07 — state, draw, framebuffer and presentation

The master audit is refreshed at `443f678`.  The detailed RAW 07 report is
`docs/gles/GLES-RAW07-FRAMEBUFFER-PRESENTATION.md`; this section records what changed in the
classification above.

### 16.1 RAW 06 — state and draw submission

- `DrawPrimitiveUP` now uploads `reads * stride` using the topology's vertex count, not
  `PrimitiveCount * 3 * stride`; points/lines/strips/fans no longer over-read.
- `GlesPrimitiveOrder::GL_Mode` validates every topology and `Gpu_Draw` refuses an unknown
  primitive instead of defaulting to triangles.
- Unsupported sampler filters, address modes and anisotropy are named refusals, not silent
  clamp/linear.
- `Gles_Translate_Cull` owns D3D's CW front face and the flat-reversal CCW front face; all four
  cull combinations are host-tested.
- `Check_Gpu_Error` returns a bool plus a stage-prefixed refusal; `Validate_State` refuses
  `COLORWRITEENABLE` high bits and `LASTPIXEL == 0`.
- `Reset` clears the index-scan cache.

### 16.2 RAW 07 — framebuffer and presentation

- `Back_Target` sizes from `Parameters.BackBufferWidth/Height`, not the last render target's
  `FrameWidth/Height`; readback and `StretchRect` cannot build a back target at a custom target's
  size.
- The back target uses the logical format through `Gles_Target_Storage_Of` (565/4444/5551 are no
  longer silently RGBA8).  The direct default path requires an 8888 logical back buffer and an
  actual `DefaultFramebufferRGBA8`.
- Direct-path depth must equal the D3D depth precision; a `D16` surface no longer rides on a
  24-bit default.
- A missing EGL drawable is a named refusal, not a silent fallback to an undefined default.
- Rotated `Present_Rotated` takes a top-left source crop and a fitted or explicit physical
  destination.  `Gles_Rotation_Uv_Rect` and `Gles_Present_Destination` are pure rules with host
  tests; a direct present with rectangles returns `D3DERR_NOTAVAILABLE`.
- `StretchRect` to `BackBuffer` writes the target `Present` swaps, not a third texture, and a
  failed back-buffer GPU blit is refused instead of falling back to an invisible CPU copy.
- GPU `UpdateSurface` downloads the target, copies the region, then `GlesResources::Upload_Target`
  decodes it to RGBA8 and calls `glTexSubImage2D`; the back buffer is a named refusal.
- `X8R8G8B8`, `X8B8G8R8`, `X1R5G5B5` and `X4R4G4B4` targets force sampler alpha 1; A variants
  keep alpha.
- `Make_Default_Opaque` reads the actual `GL_ALPHA_BITS` and clears the default framebuffer's
  alpha to 1 after composition; the actual EGLConfig is read with `SDL_GL_GetAttribute`.

### 16.3 Classification changes

| Item | Before | After |
| --- | --- | --- |
| Back-target size/format | C | A/B |
| Direct-path 565 | C | A/B |
| Exact direct depth | C | A/B |
| Missing drawable | C | E (named) |
| Rotated present source/dest | C | A/B |
| Direct present rectangles | C | E (named) |
| StretchRect to back buffer | C | A/B |
| GPU UpdateSurface | C | A/B (back buffer E) |
| X-format alpha | C | A/B |
| MSAA | D | D/F |
| Gamma | D | D (unchanged) |

### 16.4 Tests

All 19 `run_gles_*_test.sh` scripts pass at `443f678`: surface 91, orientation 117, probe2d 76,
validation 310, texture 170, resource lifetime 27, texture levels 89, state 151, stage bindings 27,
program cache 94, engine shader 17 programs, texcoord 56 programs, buffer 116, surface cache 34,
profiler 44, milestones 41, draw-path cost 78, capabilities 34, architecture assertions.
`GlesDevice9.cpp` and `PosixDevice9Draw.cpp` also pass a host `-fsyntax-only` with the SDL stub and
`ZH_RENDERER_GLES_ONLY`.

### 16.5 What remains open

- MSAA is still not implemented (F-12 in the RAW 07 report).  A non-`D3DMULTISAMPLE_NONE` target
  must be refused or given a real multisample/resolve path.
- Gamma remains a no-op (GLES-AUD-002).
- The actual EGLConfig, 565 banding, packed FBO completeness, panel rotation, compositor alpha,
  custom depth/stencil, back-target readback/blit, UpdateSurface and 2D probe pixels remain **F**.
- The format matrix still does not advertise `A1R5G5B5`, `A4R4G4B4`, `A8B8G8R8` or `X8B8G8R8`
  render targets even though storage exists; either advertise them or keep them internal by design.

## 17. RAW 08 — graphics feature compatibility

The detailed report is `docs/gles/GLES-RAW08-FEATURE-COMPATIBILITY.md`.

### 17.1 Two-sided stencil

`GlesDevice9::Apply_State` now applies D3D9's ordinary stencil registers to the clockwise/front face
and its `CCW_STENCIL*` registers to the counter-clockwise/back face, using
`glStencilFuncSeparate`, `glStencilOpSeparate` and `glStencilMaskSeparate`.  `GlesState` caches the
two faces independently, so a later one-sided draw restores both.  `Validate_State` accepts and
validates the CCW function/operations instead of refusing the mode.

`PosixD3D9Caps.cpp` now advertises `D3DSTENCILCAPS_*` including `TWOSIDED`, plus the state bits the
device executes: `D3DPMISCCAPS_MASKZ`, all three cull modes, `BLENDOP`, `SEPARATEALPHABLEND`, vertex
fog and slope-scaled depth bias.

### 17.2 Capability truth

Cube textures remain unadvertised and refused: the GLES stage binder samples `GL_TEXTURE_2D` only.
Anisotropy is advertised only when the queried context supports it.  Four stages, four simultaneous
textures and four lights remain the generator's real limits.  MSAA, gamma, user clip planes, point
sprites/scaling, non-solid fill and sRGB write remain explicit refusals, not silent substitutions.

### 17.3 Effect stubs

Every function in `GlesEffectStubs.cpp` remains an explicit "not available" answer.  The engine uses
the return value to select the classic/CPU path:

- sun shadow -> classic stencil/decals and CPU smoke;
- GPU/soft/fire particles -> CPU particle system;
- draw/world effects, team glow, water foam -> classic effect paths;
- post environment/distortion -> classic fog/bloom/sky, with options disabled;
- main-view/capture/reach overlay -> CPU `drawFixedFunction`;
- terrain lighting commit -> `RenderLighting::UseTerrainCpuLighting`;
- hazard clouds -> CPU hazard-cloud layer.

`run_gles_effect_fallbacks_test.sh` verifies that the stubs return false/null/zero and that those
fallbacks are still present.

### 17.4 Tests

`gles_state_test` now covers front/back stencil functions, operations and masks (160 checks).
`run_gles_texcoord_test.sh` checks the advertised caps and the two-sided application, and the full
GLES host suite passes.

## 18. RAW 09 — shader and rendering performance

The detailed report is `docs/gles/GLES-RAW09-PERFORMANCE-AUDIT.md`.

### 18.1 Measured reductions

- `GlesState::TextureParameters` caches the sampler key per unit.  A repeated state now costs a key
  comparison instead of a `std::map` walk per active stage (host: 8.55 -> 2.66 ns/stage).
- `GlesDevice9::Gpu_Draw` looks up the linked program before building constants and builds only the
  blocks the program declares.  An engine vertex program no longer builds `SdlVertexConstants`, and
  a program with no pixel block no longer builds `SdlPixelConstants`.
- The engine pixel constant block is zero-filled only when its size changes; its tail is never
  written, so re-zeroing it per draw was wasted work.
- `GlesFrameStats` reports `UniformBuilds`/`UniformBuildSkips`, so the device can measure how often
  constant construction was skipped.

### 18.2 What was already in place

The hash-keyed program cache, hit/miss counters, refused-program memoization, byte-compared uniform
uploads, per-level texture versions, cached render targets, state suppression and the profiler's
cold-start/first-frame/running phases were already present and remain the load-bearing work.

### 18.3 Persistent binary cache

Not enabled: `GlesApi` exposes no program-binary entry points, and there is no driver-identity or
hardware-validation matrix.  The gate for enabling one is recorded in the RAW 09 report: runtime
support query, vendor/renderer/driver/GLES/variant key, validation after restore, source-compilation
fallback, corruption-is-a-miss policy, and target-driver validation.

### 18.4 Tests

`gles_state_test` now covers sampler key hits/map lookups (163 checks); `run_gles_draw_path_cost_test`
measures the sampler key and checks constant-block selection (80 checks); profiler and program-cache
tests pass.  The full GLES host suite passes.

## 19. RAW 10 — integration and regression validation

The detailed report is `docs/gles/GLES-RAW10-INTEGRATION-VALIDATION.md`; evidence is under
`docs/gles/validation/RAW10/`.

RAW 10 changed no renderer source.  It added the complete host-suite runner, a source-level
integration contract, complete-suite CI wiring, APK byte/identity checks and an archive-level
Vulkan/SDL_GPU scan.

### 19.1 Build and package result

- GLES configure: `ANDROID_RENDERER_BACKEND=GLES`, `SDL_GPU=OFF`, `SDL_VULKAN=OFF`,
  `SDL_OPENGLES=ON`, ABI arm64-v8a, API 34, NDK 27.2.12479018.
- Native build: 1,633/1,633 steps, 0 errors; `libgenerals.so` is AArch64.
- APK: `com.ports.zerohourreforged`, version 1.0 (1), native code `arm64-v8a`.
- Packaged payload: only `libgenerals.so` and `libc++_shared.so`; no Vulkan loader, DXVK,
  ANGLE, `libgpuinfo.so`, `libmain.so` or `dxvk.conf`.
- Identity asset and packaged ELF build ID/hash match the build tree.

### 19.2 Tests

- 21/21 `run_gles_*_test.sh` scripts passed.
- 310 scene validation checks; 24 scene programs compiled as GLSL ES 3.10.
- 17 engine programs compiled to SPIR-V, translated to GLSL ES and compiled again.
- The suite fails, rather than skips, when `glslangValidator` or `spirv-cross` is missing.
- Vulkan control: `posixd3d9` 325/325 and the full `generals` target built with 0 errors.

### 19.3 Class F remains

No Android device was attached.  Runtime driver shader compilation, first-frame appearance,
orientation/present behaviour, visual artifacts and frame time remain class F.  The packaged APK
and its logs are the handoff for that device run.

## 20. RAW 00-B — Terrain forensic re-audit and performance baseline

**Date:** 2026-12-04
**Audit HEAD:** `b252809e7` (`docs(ci): clarify full cleanup scope and safety`, target branch)
**Target branch:** `Kilo/dist-code-link-fix`
**Device capture:** Android, Qualcomm Adreno 810, OpenGL ES 3.2, 2640x1200 logical back buffer
**Scope:** the terrain path, the GLES draw path that feeds it, and the device evidence for both.
This pass adds evidence and findings only. It changes no rendering code, creates no second renderer,
and does not replace the D3D9 compatibility layer.

### 20.1 What this pass adds

The earlier sections answer “is the GLES backend real?” and classify every component at the source
level. This pass answers the narrower question that the terrain report needs:

1. Which terrain path actually runs on the device, and how many draws it contributes.
2. Whether the observed 892 draws/frame and 115 ms/frame can be attributed to terrain.
3. Which terrain features are absent, which are fallbacks, and which are only unverified.
4. Which diagnostics are missing before a performance change can be justified.

The short answer is: **the terrain path is not the proven cause of the slow frame.** The capture
proves a CPU/submission-bound session, a warm program cache, and a stable presentation path. It
does **not** contain a draw-category breakdown, a GPU timer, or a profile window, so the 892 draws
cannot yet be split between terrain, models, effects, shadows and the interface. The audit therefore
classifies the terrain path precisely and makes the missing measurement the first repair item.

### 20.2 Evidence used

#### 20.2.1 Device session

The capture is a normal game session on the Adreno 810 device, not a synthetic test. The useful
numbers are from the device’s own shutdown summary and from the program-build lines:

| Measurement | Value | Source |
| --- | --- | --- |
| GLES version / renderer | OpenGL ES 3.2, Adreno 810 | `GlesDevice9: OpenGL ES ...` |
| Logical back buffer | 2640x1200 | `GlesDevice9: backend=...` |
| Physical drawable (stable frames) | 2640x1200 | same |
| Depth / stencil | 24 / 8 bits | `GlesDevice9: GLES 3.2 ... depth=24 stencil=8` |
| S3TC | yes | same |
| Anisotropy | yes | same |
| Texture units / vertex units | 16 / 16 | same |
| Draw requests / submissions / refusals | 1,842,091 / 1,842,091 / 0 | `GLES session draws=...` |
| Presents / swaps | 2,065 / 2,065 | same |
| CPU time before swap | 237,246.5 ms | `GLES session cpu=...` |
| Swap time | 1,881.6 ms | same |
| Programs built / refused | 98 / 0 | `GLES session programs ...` |
| Program-cache lookups answered | 1,841,993 of 1,842,091 | same |
| Cache probes / rehashes / distinct | 627,715 / 2 / 98 | same |
| Surface refreshes / EGL queries | 18 / 18 | `GLES session surface ...` |
| Framebuffer binds | 2,939 | same |
| Back targets rebuilt | 0 | same |
| Depth renderbuffers live / created / reused | 1 / 2 / 0 | same |
| Last-256-frame median / p95 / worst | 274.4 / 968.6 / 1,692.8 ms | `GLES session frame times: ...` |
| Frames over 50 ms in that window | 219 of 256 | same |

The session includes cold start and map loading, so the total CPU time is not a frame rate. The
last-256-frame window is the only part that resembles play, and it is still slow: 219 of 256
samples are over 50 ms, and the median is 274 ms. That is a device fact, not a terrain attribution.

#### 20.2.2 Program-build lines

The capture contains 98 complete `GlesShaders: program ... linked id=...` lines. Summing the
generator’s own timings gives:

| Phase | Total | Worst single program |
| --- | --- | --- |
| generate | 4.057 ms | 0.074 ms |
| translate | 47.427 ms | 29.687 ms (`terrainnoise2`) |
| compile | 423.282 ms | 17.401 ms |
| link | 933.285 ms | 14.729 ms |
| **total** | **1,408.051 ms** | **45.756 ms (`terrainnoise2`)** |

`terrainnoise2` is the only terrain pixel program observed in the capture:

```
GlesShaders: program gles-3.10:v:578:001:1,0,0,0:T0,0:T1,0:T131072,2:T131072,2:F0,0
|p:engine:engine:terrainnoise2:A0,0,F0 linked id=22
engine=fixed-function|engine:terrainnoise2
generate=0.049 translate=29.687 compile=7.736 link=8.284
vertex_block=1(1040) pixel_block=0(48) attributes=4
```

This is direct evidence that the terrain’s engine pixel program is transcribed, linked, and used.
It is also direct evidence that the 29.7 ms translation is a **cold-start** cost, not a per-frame
cost: the program is built once, and the cache answers the other 1,841,993 lookups.

#### 20.2.3 Host tests run in this pass

| Suite | Result | What it proves |
| --- | --- | --- |
| `run_gles_draw_path_cost_test.sh` | **80 checks passed** | constant blocks follow the linked program; sampler key avoids a map walk; stage text 288 → 0.58 ns/draw; lookup 59 → 0.29 ns/draw; attribute disables 7.09 → 3.89 ns/draw; sampler state 8.54 → 2.64 ns/stage |
| `run_gles_program_cache_test.sh` | **94 checks passed** | 41 key fields; `VertexShader_Key` 503 ns, `CombinerShader_Key` 439 ns, text key + map 1,019 ns, key + hash 133 ns |
| `run_gles_texture_test.sh` | **249 checks passed** | format table, packed decode, DXT decode, target storage, caps/storage predicate agreement |
| `run_gles_texcoord_test.sh` | **652 checks passed** | complete FVF/colour/coordinate matrix; 56 generated programs written |
| `run_gles_effect_fallbacks_test.sh` | **OK** | every effect stub is false/no-op and the classic fallbacks are present |

Two limits on this evidence:

- `glslangValidator` is not installed in this workspace, so the texcoord suite printed
  `FAIL glslangValidator is not installed; GLES shader validation may not be skipped`. The 652
  text-level checks passed; the final compiler pass was skipped locally. The device capture did
  compile 98 programs through the shipped glslang/SPIRV-Cross path, so this is a host-environment
  gap, not evidence that the shaders fail.
- No terrain-specific host test exists. The texcoord suite covers the FVF and coordinate rules,
  and the engine-shader suite covers the transcribed programs, but neither builds a terrain
  pipeline request, a terrain tile cull, or a terrain draw.

### 20.3 The terrain path, exactly

#### 20.3.1 Entry and pass selection

`HeightMapRenderObjClass::Render` is at
`GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/HeightMap.cpp:2182`.
It selects the terrain shader from the global settings:

- `ST_TERRAIN_BASE` when there is no cloud/light map;
- `ST_TERRAIN_BASE_NOISE1` for cloud only;
- `ST_TERRAIN_BASE_NOISE2` for light map only;
- `ST_TERRAIN_BASE_NOISE12` for both.

`TerrainShaderPixelShader::init` (`W3DShaderManager.cpp:2630`) installs the engine pixel shader and
sets all four terrain shader types to **one pass** when `getChipset() >= DC_GENERIC_PIXEL_SHADER_1_1`.
The GLES device advertises `PixelShaderVersion = D3DPS_VERSION(1, 1)` in
`PosixD3D9Caps.cpp:GetDeviceCaps`, so the generic pixel-shader path is selected. The device log
confirms it: the active terrain program is `engine:terrainnoise2`, not a two-stage fixed-function
program.

**Consequence:** the terrain base pass is **one draw per visible tile**, not two or three. The old
two-stage/8-stage terrain shaders are fallbacks for older chipsets; they are not the GLES path.
The extra draws around terrain come from separate work: `renderExtraBlendTiles`, roads, skirt,
shorelines, props and trees.

#### 20.3.2 Tile culling and geometry

`HeightMapRenderObjClass::tileInView` (`HeightMap.cpp:1180`) builds an AABB from the tile’s map
position and its cached min/max height, and tests it with `CollisionMath::Overlap_Test`. The bounds
are filled by `takeTileBounds` (`HeightMap.cpp:1144`) from the raw height bytes. The cull is applied
in both the main pass and `renderTerrainPass` (`HeightMap.cpp:2547`).

The tile geometry is fixed:

- `VERTEX_BUFFER_TILE_LENGTH = 32` cells per side;
- four vertices per cell and six indices per cell when not subdivided;
- 4,096 vertices and 24,576 indices per full tile;
- `DX8_FVF_XYZDUV2` (position, diffuse, two coordinate sets), 32 bytes per vertex.

There is no per-tile distance LOD in this path. Every visible tile draws the same 4,096 vertices.
`subdivideWanted()` (`HeightMap.cpp:1053`) requires `Direct3D11_Present_Is_Enabled()` and is false
on GLES, so the nine-vertex subdivided cell is not used. This is a deliberate classic-path
fallback, not a broken test.

#### 20.3.3 Vertex-buffer updates

`updateVB` (`HeightMap.cpp:288`) locks the whole tile with `DX8VertexBufferClass::WriteLockClass`.
That class calls `IDirect3DVertexBuffer9::Lock(0, 0, ...)`, which is a whole-buffer lock with no
`DISCARD`/`NOOVERWRITE` flag. `PosixBufferStorage::lock` (`PosixResources9.cpp:661`) therefore marks
the whole store dirty, and `GlesResources::Buffer` (`GlesResources.cpp:842`) uploads the whole tile.

This is not automatically a per-frame cost. `updateVB` is called by `UpdateBlock` when the terrain
geometry or its static lighting changes; `updateVBForLight` (`HeightMap.cpp:564`) is the separate
dynamic-light path and already locks only the changed vertex range. The capture contains no
terrain-upload counter, so this audit does not claim a per-frame full-tile upload. It records the
path and makes it a measurement item.

#### 20.3.4 Terrain lighting

`sunPerPixelWanted` (`HeightMap.cpp:1018`) requires `Direct3D11_Present_Is_Enabled()`. On GLES it is
false. `PosixDevice9::Commit_Terrain_Lighting` in `GlesEffectStubs.cpp:44` returns false. The terrain
therefore uses the CPU-baked vertex light/light map path; the engine’s `terrain relight` program is
refused by design and the engine-shader test asserts that refusal.

This is the correct classic fallback, but it is not equivalent to the modern per-pixel sun. The
class is **C** for the terrain lighting feature and **E** for the D3D11-only relight program.

#### 20.3.5 Terrain LOD transition

`HeightMapRenderObjClass::adjustTerrainLOD` is at `HeightMap.cpp:1356`. In this tree its body is:

```
BaseHeightMapRenderObjClass::adjustTerrainLOD(adj);
return;
#if 0
...
m_map->setDrawOrg(m_map->getDrawOrgX(), m_map->getDrawOrgX());
...
#endif
```

The `setDrawOrg(getDrawOrgX(), getDrawOrgX())` typo is real, but it is inside `#if 0` and is not
reachable in the Zero Hour Android build. The active path is
`BaseHeightMapRenderObjClass::adjustTerrainLOD` (`BaseHeightMap.cpp:431`), which swaps the render
object between `HeightMapRenderObjClass` and `FlatHeightMapRenderObjClass` and calls
`initHeightData`. It does **not** apply the old body’s `m_useCloudMap`, `m_useLightMap`,
`m_stretchTerrain` or `m_useHalfHeightMap` updates.

So the reference’s `setDrawOrg` fix is not a live fix for this branch, but the LOD flag update is a
live behavioral gap: changing terrain detail can leave the flat terrain using the previous
cloud/light/stretch/half-height settings. This needs a device test before it is called a visual
defect. Class **C/F**.

### 20.4 What the baseline actually says

#### 20.4.1 Arithmetic

- Draws per present: `1,842,091 / 2,065 = 892.05`.
- CPU per present: `237,246.5 ms / 2,065 = 114.89 ms`.
- CPU per requested draw: `114.89 ms / 892.05 = 128.8 µs`.
- Swap per present: `1,881.6 ms / 2,065 = 0.911 ms`.
- Cache hit rate: `1,841,993 / 1,842,091 = 99.9947%`.

The CPU/draw figure is a **span**, not a profiler sample. The device measures the time from the
first draw work to the swap; it includes engine scene traversal, state changes, buffer lookups,
constant construction, driver submission and any driver back-pressure. It is not “the cost of one
`glDrawElements`”. It is still useful because it is the only per-draw number the session recorded.

#### 20.4.2 Conclusions that are supported

1. **The swap is not the bottleneck.** 0.91 ms/present is small against 114.9 ms/present.
2. **Shader compilation is not the steady-state bottleneck.** 98 programs were built once; the
   cache answered 99.995% of lookups. The 1.4 s of build time is cold start, not per-frame.
3. **The session is CPU/submission bound.** The CPU span dominates the swap by two orders of
   magnitude, and 219 of the last 256 frames exceed 50 ms.
4. **The terrain path is single-pass and culled.** The active engine pixel shader has one pass and
   `tileInView` skips tiles outside the frustum. There is no evidence that terrain is drawing every
   tile twice.
5. **The 892 draws are not attributed.** The backend has no draw-category counters and the capture
   did not enable the profiler. Terrain, models, effects, shadows and UI are indistinguishable in
   the summary.

#### 20.4.3 Conclusions that are not supported

- “Terrain is the bottleneck.” The capture does not say that. The terrain path is a plausible
  contributor, but 892 draws could be dominated by models or UI.
- “The driver is the bottleneck.” The CPU span includes driver time, but there is no GPU timer and
  no per-call breakdown.
- “The terrain LOD typo is causing the slow frame.” The typo is dead code in this build.
- “The program cache is missing programs.” It built 98 and refused 0.

### 20.5 Per-draw cost map

This is the code path that the 128.8 µs/draw span covers. The table names what is cached and what
is rebuilt on every draw.

| Step | Source | Current behavior | Measured / inferred | Audit note |
| --- | --- | --- | --- | --- |
| Program lookup | `GlesDevice9::Gpu_Draw` (`GlesDevice9.cpp:2220`), `GlesShaders::Program` | hash key + cache; 41-field key | 133 ns/key host; 99.995% device hit | not a steady-state cost |
| Vertex layout | `GlesShaders::Vertex_Layout` | computed per draw from FVF | 3.89 ns/draw attribute disables host | small |
| Target bind | `GlesDevice9::Bind_Target` (`1331`), `Back_Target` (`1118`), `Ensure_Surface_Dimensions` (`391`) | atomic surface check; cached back target; 0 rebuilds | 2,939 binds / 2,065 presents | stable |
| State apply | `GlesDevice9::Apply_State` (`1696`) | state cache suppresses unchanged GL calls | no profile | unmeasured |
| Constant build | `PosixDevice9::Build_Constants` (`PosixDevice9Draw.cpp:458`), call at `GlesDevice9.cpp:2365` | rebuilds matrices, lights, fog and pixel prefix **every draw**; `Bind_Constants` then byte-compares and may skip the upload | no profile | strongest per-draw CPU candidate; not proven |
| Texture bind | `GlesDevice9::Bind_Textures` (`1997`) | map lookup + state cache per stage | no profile | unmeasured |
| Index scan | `GlesDevice9::Scan_Indexed_Draw` (`894`) | single-entry cache keyed by storage/version/start/count/base | terrain tiles share one key and hit; model draws often miss | unmeasured |
| Buffer lookup | `GlesResources::Buffer` (`842`) | map lookup; static buffers stable; dynamic range uploads | buffer tests 116 | unmeasured |
| Draw submission | `glDrawElements` / `glDrawArrays` | one GL draw per engine draw | no GPU timer | driver cost unknown |

The important structural observation is the constant-build row. Terrain tiles in one pass share
the same world/view/projection, material, lights and fog, but `Build_Constants` is called for every
tile. `Bind_Constants` avoids the **upload** when the bytes are equal; it does not avoid the
**construction**. A run of 100 terrain tiles therefore rebuilds the same matrices and light block
100 times. That is a real per-draw CPU opportunity, but this audit does not claim it is the
dominant cost without a profile.

### 20.6 Findings

The table uses the audit classes from §1. “Class” is the current evidence level, not a promise.

#### 20.6.1 Terrain and feature findings

| ID | Class | Source / function | Current implementation | Expected behavior | Missing functionality | Dependencies | Existing tests | Required repair | Regression risk |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| T1 | **C** | `HeightMapRenderObjClass::adjustTerrainLOD`, `HeightMap.cpp:1356` | Calls base, then returns; old body is `#if 0`; old body contains `setDrawOrg(getDrawOrgX(), getDrawOrgX())` | If the old body is ever enabled, set the Y origin from `getDrawOrgY()`; the active base path should apply the LOD flags | Live `setDrawOrg` fix is not reachable in this build; live LOD flag update is missing in the base path | `WorldHeightMap::setDrawOrg`, `GlobalData` LOD flags | none | Do not change dead code for this build. If re-enabled, fix the Y argument and add a terrain-LOD test. | Low for current build; medium if the old body is restored |
| T2 | **C/F** | `BaseHeightMapRenderObjClass::adjustTerrainLOD`, `BaseHeightMap.cpp:431` | Swaps `HeightMapRenderObjClass` / `FlatHeightMapRenderObjClass`; calls `initHeightData`; does not set `m_useCloudMap`, `m_useLightMap`, `m_stretchTerrain`, `m_useHalfHeightMap` | The selected terrain LOD should also select the matching cloud/light/stretch/half-height flags | The old `HeightMap` body’s flag switch has no active equivalent | `GlobalData`, `FlatHeightMap`, `WorldHeightMap` | none | Add a device test that changes terrain detail at runtime and compares terrain, cloud and light-map behavior; add the missing flag switch if the test fails | Medium: visual and performance behavior can change |
| T3 | **C/E** | `PosixDevice9::Commit_Terrain_Lighting`, `GlesEffectStubs.cpp:44`; `sunPerPixelWanted`, `HeightMap.cpp:1018` | Returns false; `sunPerPixelWanted` requires D3D11; terrain uses CPU-baked light/light map | Per-pixel sun and terrain relight on the modern path | Height texture, `WorldFromClip`, relight program constants | `ENGINE_SHADER_TERRAIN` relight, D3D11-only constants | `run_gles_engine_shader_test.sh` asserts relight refusal | Keep the classic path; implement only as a separate feature with a height-texture upload and a device comparison | Medium: lighting and performance change |
| T4 | **E** | `HeightMapRenderObjClass::subdivideWanted`, `HeightMap.cpp:1053` | Requires `Direct3D11_Present_Is_Enabled()`; false on GLES | Nine-vertex subdivided cells on the modern path | Subdivision and its drawn-half table | D3D11 presentation, `TerrainSubdivide` | none | Not required for the classic GLES path; document as unsupported by design | Low |
| T5 | **C/E** | `HeightMapRenderObjClass::Render`, `HeightMap.cpp:2343`; `renderTerrainPass`, `HeightMap.cpp:2547` | Every visible tile draws 4,096 vertices; no per-tile distance LOD | Distance/quality LOD inside the terrain | Per-tile index/vertex LOD selection | tile buffers, camera distance | none | Only after a category capture shows terrain vertex load matters; add an LOD index variant, not a new renderer | Medium: geometry and seams |
| T6 | **B/F** | `HeightMapRenderObjClass::updateVB`, `HeightMap.cpp:288`; `PosixBufferStorage::lock`, `PosixResources9.cpp:661` | Whole-tile `WriteLockClass` with no range flags; whole store dirty and uploaded | Upload only the changed rows/cells for a partial terrain update | Range lock in the static terrain path | `PosixVertexBuffer9`, `GlesResources::Buffer` | `run_gles_buffer_test.sh` 116 checks; no terrain upload test | If a profile shows terrain uploads, switch `updateVB` to a ranged lock or an append lock; keep the full lock for a whole-tile rebuild | Medium: partial-upload correctness |
| T7 | **D** | `GlesFrameStats` (`GlesProfiler.h:43`), `GlesDevice9::Gpu_Draw` | Counts total draws, indexed draws, uploads, uniforms, programs; no category or FVF histogram | Per-category draw counts (terrain, models, effects, shadows, UI) and a bounded FVF/program histogram | Category tags and a bounded histogram | engine draw sites, `GlesDevice9` | none | Add a diagnostic-only category/FVF histogram; do not change rendering | Low |
| T8 | **D** | `GlesDevice9::Check_Gpu_Error`, `GlesDevice9.cpp:2148` | After `Draws >= 8 && PresentCount >= 8`, returns without calling `glGetError` unless `ZH_GLES_GPU_ERRORS` is set | A bounded error sample at present for the whole session | Post-warmup GPU error sampling on Android | Android intent plumbing, `GlesApi::GetError` | none | Wire a `gles_gpu_errors` intent or sample once per present; print `GpuErrors` in the shutdown summary | Low |
| T9 | **D/F** | tests | No terrain-specific host test; `GraphicsProbe` covers 2D cases only | A terrain FVF/program/cull test and a device terrain probe | Terrain test fixture and probe scene | `run_gles_texcoord_test`, `run_gles_engine_shader_test`, `GraphicsProbe` | none | Add a host terrain pipeline test and a small device probe that draws a textured terrain tile | Low |
| T10 | **F** | `EngineShader` table, `engineshader.cpp` | All terrain variants are transcribed in the table; only `terrainnoise2` is observed on this device | Every terrain variant exercised on a device | Device evidence for `terrain.pso`, `terrainnoise.pso`, `fterrain*` | map settings, terrain LOD | engine-shader host test writes the variants | Capture a map with no cloud/light map and a flat-terrain LOD, then check the program names | Low |
| T11 | **C** | `PosixD3D9Caps.cpp:isTextureFormat/isRenderTargetFormat`; `GlesTexture.cpp:Gles_Texture_Storage_Of/Gles_Target_Storage_Of` | Caps advertise a subset; storage supports additional `A8B8G8R8`, `X8B8G8R8`, `X1R5G5B5`, `X4R4G4B4`, `R8G8B8` and extra target formats | Every storage-supported format the engine may create is either advertised or explicitly refused with a fallback | A single format table shared by caps and storage | `CheckDeviceFormat`, `Chain` | `run_gles_texture_test.sh` 170 checks | Decide which formats the engine actually requests; derive both predicates from one table; add a caps-matrix test | Medium: engine format/LOD selection |
| T12 | **C** | `PosixD3D9Caps.cpp:GetDeviceCaps` | `D3DCAPS9.TextureAddressCaps` is left zero while the device reports `border_clamp=yes` and `GlesState` supports border clamp | Advertise wrap/clamp/border when the sampler path supports them | `TextureAddressCaps` bits | `GlesState::TextureParameters`, `GlesCapabilities` | `run_gles_capabilities_test.sh` 34 checks; `run_gles_state_test.sh` 151 checks | Set the address caps from the actual border-clamp/address support; only if an engine path gates on it | Low/medium: sampler selection |
| T13 | **D/E** | `GlesEffectStubs.cpp:SunShadow`; `RenderPost` | All sun-shadow and post entries return false/empty; classic projected/volumetric shadows and legacy bloom remain | Modern sun shadows, soft shadows, heat/distortion/bloom | The effect families | D3D11 scene depth/shadow textures | `run_gles_effect_fallbacks_test.sh` OK | Keep the fallback; do not claim equivalence. Implement only as separate features. | Visual only |
| T14 | **C/F** | `GlesTexture.cpp:Gles_Texture_Decode_DXT`, `Gles_Texture_Storage_Of` | DXT2/4 use the same explicit/interpolated alpha decode as DXT3/5; no premultiply step | DXT2/4’s premultiplied-alpha semantics where the engine relies on them | Premultiply or a documented pass-through decision | DDS assets, blend state | texture suite 170 checks; no DXT2/4 blend test | Add a DXT2/4 asset/blend test; if any terrain alpha atlas uses them, either premultiply or set the blend accordingly | Medium if such assets exist |

#### 20.6.2 Why T1 is not a live `setDrawOrg` fix

The reference repository’s fix changes `setDrawOrg(getDrawOrgX(), getDrawOrgX())` to
`setDrawOrg(getDrawOrgX(), getDrawOrgY())`. In this branch the line is inside `#if 0` in
`HeightMapRenderObjClass::adjustTerrainLOD`; the function returns before it. Repeating that edit
would not change a single frame. The live issue is T2: the active base function does not perform
the old body’s LOD flag switch. This distinction matters because a “fixed” dead line would create a
false green result.

### 20.7 `GlesEffectStubs.cpp` — terrain-relevant function audit

The complete 52-function table is §6 and is still current at `b252809e7`. Every entry was checked
against the file in this pass. The count is unchanged: 52 functions, 2 positive answers
(`SunShadow::Report` diagnostic, `PosixRenderer_Name` identity), 49 false/no-op entries, and one
terrain-quality decision (`Commit_Terrain_Lighting`, class C).

Terrain-relevant subset:

| Function(s) | Current body | Terrain consequence | Class |
| --- | --- | --- | --- |
| `PosixDevice9::Commit_Terrain_Lighting` | `return false` | CPU light map / classic vertex lighting; no per-pixel sun | **C** |
| `SunShadow::Begin/End/Clear/FillSmoke/CasterEffects/SetCasterEffect/GetCasterEffect/SetSmokeGlow/Parameters/ReceivesView/OwnsSceneShadows/EnterScene/LeaveScene/ExcludeReceivers/ReceiversExcluded` | false/empty | No modern sun shadow on terrain; classic projected/volumetric shadows remain | **D/E** |
| `RenderParticles::AllowEnhancements/SetSoftParticles/SetFireLook/TakeSceneDepth` | empty | Classic particles only; no soft particles or fire-look enhancement on terrain effects | **D** |
| `RenderEffects::*` | false/empty/0 | No draw effects on terrain or units | **D** |
| `RenderWaterFoam::Available/Ready` | false | Classic water, no foam | **D** |
| `RenderPost::EnvironmentAvailable/DistortionAvailable/ReplacesLegacyBloom` and the rest of `RenderPost` | false/empty | Legacy bloom remains; no heat distortion or environment pass over terrain | **D/E** |
| `PosixRenderer_Name` | `u"OpenGL ES"` | identity only | **A** |

`GlesWaterFactories.cpp` (`HazardCloud::Supported/CreateLayer/ReleaseDevice`,
`HazardCloudShared::Supported/CreateRenderer`) is the same boundary: all false/null, classic
fallbacks. Class **D/E**.

The important audit conclusion is not “the stub file is large”. It is that **no stub advertises a
terrain capability it does not have**. The terrain’s modern lighting and shadow features are absent,
but the classic path still renders, and the engine’s fallback checks are present in
`W3DScene.cpp`, `W3DParticleSys.cpp`, `W3DWater.cpp`, `W3DDisplay.cpp` and `W3DSnow.cpp` (the
effect-fallback test pins those source checks).

### 20.8 `GlesProgramText.cpp` against the actual terrain requests

#### 20.8.1 Requested programs

| Engine request | Generator entry | Status | Evidence |
| --- | --- | --- | --- |
| `terrain.pso` | `ENGINE_SHADER_TERRAIN`, opening `lerp(texel0, texel1, diffuse.a)`, chain `diffuse` | implemented; host-tested; not observed on this device | engine-shader test writes it; device used noise2 |
| `terrainnoise.pso` | `ENGINE_SHADER_TERRAIN_NOISE` | implemented; host-tested; not observed | same |
| `terrainnoise2.pso` | `ENGINE_SHADER_TERRAIN_NOISE_2` | **implemented and device-used** | program id 22, 45.756 ms build |
| `fterrain.pso` | `ENGINE_SHADER_FLAT_TERRAIN` | implemented; host-tested; not observed | flat-terrain LOD not captured |
| `fterrain0.pso` | `ENGINE_SHADER_FLAT_TERRAIN_BASE` | implemented; host-tested; not observed | same |
| `fterrainnoise.pso` | `ENGINE_SHADER_FLAT_TERRAIN_NOISE` | implemented; host-tested; not observed | same |
| `fterrainnoise2.pso` | `ENGINE_SHADER_FLAT_TERRAIN_NOISE_2` | implemented; host-tested; not observed | same |
| `roadnoise2.pso` | `ENGINE_SHADER_ROAD_NOISE_2` | implemented and device-used | program id 172 |
| `trees.vso` | `ENGINE_SHADER_TREES` | implemented and device-used | program id 274 |
| `grass.vso` | `ENGINE_SHADER_GRASS` | implemented; host-tested | no device line observed |
| `waterreflection` | `ENGINE_SHADER_WATER_REFLECTION` | transcription exists; feature gate false on GLES | `WaterScreenReflection::Supported` is false, so the program is not selected even though the text is available |
| `classicriverwater` | `ENGINE_SHADER_WATER_CLASSIC_RIVER` | implemented and device-used | program id 154 |
| terrain relight | `TerrainRelight` flag | **refused by design** | engine-shader test asserts refusal |

The generator’s terrain chain is the shipped ps_1_1 arithmetic:

```
terrain.pso        lerp(t0, t1, v0.a); mul by v0
terrainnoise.pso   the same, then multiply by t2
terrainnoise2.pso  the same, then multiply by t3
```

The device’s `terrainnoise2` key shows `v:578` (XYZ|DIFFUSE|TEX2), four attributes, a 48-byte
pixel block and no refusal. That is the correct terrain layout, not a generic model layout. The
packed vertex is 32 bytes (position 12, diffuse 4, two UV sets 16); HeightMap’s stream stride is 36,
so the device attributes use offsets 16 and 24 against a 36-byte stride.

#### 20.8.2 Fixed-function terrain requests

The fixed-function generator still matters for the base terrain when the engine chooses a
fixed-function combiner, and for the skirt/roads/2D paths. The host texcoord suite covers:

- FVF/colour/coordinate combinations, including two texture sets;
- `D3DTSS_TEXCOORDINDEX` and texture transforms;
- lighting modes and the four-light limit;
- combiner operations and refusal strings;
- 56 generated programs.

The device capture shows 98 fixed-function/engine variants, including `v:274`, `v:322`, `v:338`,
`v:578` and `v:594` layouts. No program was refused. The remaining gap is terrain-specific
end-to-end coverage, not a generator hole.

#### 20.8.3 An empty sampled stage was black, not white

**Class:** D before this pass, B after it. The engine pixel programs name every stage their text
reads, and `GlesDevice9::Bind_Textures` used to leave an empty stage unbound. GLES samples an
unbound unit as black; D3D9 samples a stage with no texture as opaque white, which `ffshader`
already implements for the fixed-function generator. A terrain or water program whose cloud,
lightmap or noise texture resolved to a null `IDirect3DTexture9` therefore darkened its whole
output by that stage instead of leaving it unchanged.

The fix creates one 1x1 `GL_RGBA8` white texture on first engine-pixel use, binds it to every
sampled stage with no texture, and leaves the fixed-function path alone because its generator
already emits white. `Gles_Sampled_Texture` in `GlesStageBindings.h` names the rule and
`gles_stage_bindings_test.cpp` pins both branches. The device still reports the condition once as
an unsupported D3D9 state, so a capture shows whether an empty stage was actually reached.

This does not replace the engine program’s texture: a bound stage keeps its own texture. It is a
D3D9 parity fallback, not a new renderer. The terrain layout test also now covers the normal-free
FVF 0x242 (packed 32, stream 36) alongside FVF 0x252 (packed 44), because the device log’s terrain
key is 0x242 and the old test only asserted the normal-bearing layout.

### 20.9 Advertised D3D9 capabilities versus the device

The complete table is §8. This pass adds the device values and checks the terrain-relevant rows.

| Cap / answer | Advertised | Device / actual | Verdict |
| --- | --- | --- | --- |
| `MaxTextureWidth/Height` | 8192 in `PosixD3D9Caps`, overridden from `GL_MAX_TEXTURE_SIZE` | 16384 | Honest, conservative if the override is not applied |
| `MaxTextureRepeat` | 8192, overridden | 16384 | Honest; generator has no explicit clamp (**F**) |
| `MaxTextureBlendStages` | 4 | 16 texture units; caps keep 4 | Honest; generator is 4 |
| `MaxSimultaneousTextures` | 4 | 16 units; caps keep 4 | Honest; generator is 4 |
| `MaxActiveLights` | 4 | generator 4 | Honest |
| `MaxStreams` | 1 | draw reads stream 0 | Honest |
| `MaxPointSize` | 1 | point sprites refused | Honest |
| `MaxAnisotropy` | 16, overridden from extension | anisotropy yes | Honest |
| `TextureCaps` | 0 (2D only) | 2D stage binder; cube/volume refused | Honest |
| `CubeTextureFilterCaps` | 0 | no cube sampling | Honest |
| `MaxVolumeExtent` | 0 | no volume | Honest |
| `StencilCaps` | KEEP/ZERO/REPLACE/INCRSAT/DECRSAT/INVERT/INCR/DECR/TWOSIDED | depth=24 stencil=8; `GlesState` implements | Honest |
| `CheckDeviceMultiSampleType` | false for non-NONE | samples=0 | Honest |
| `TextureAddressCaps` | 0 (not set) | `border_clamp=yes`; `GlesState` supports border/wrap/clamp | **Under-advertised** |
| `CheckDeviceFormat(TEXTURE, A8B8G8R8/X8B8G8R8/R8G8B8/X1R5G5B5/X4R4G4B4)` | true | `Gles_Texture_Storage_Of` supports each of them | Honest |
| `CheckDeviceFormat(RENDERTARGET, A8B8G8R8/X8B8G8R8/A1R5G5B5/A4R4G4B4)` | true | `Gles_Target_Storage_Of` supports each of them | Honest |
| `CheckDeviceFormat(TEXTURE, DXT1-5)` | true | S3TC yes; decode fallback exists | Honest |
| `CheckDeviceFormat(DEPTHSTENCIL, D24S8/D24X8/D16)` | true | depth=24 stencil=8; renderbuffer path | Honest |
| `PixelShaderVersion` | 1.1 | terrainnoise2 ps_1_1 transcription | Honest |
| `MaxVertexShaderConst` | 96 | terrainnoise2 vertex block 1,040 bytes (65 vec4), inside the 96-vec4 bank | Honest |
| `NumSimultaneousRTs` | 1 | one colour target | Honest |
| `PresentationIntervals` | ONE/IMMEDIATE | SDL swap interval | Honest |

No false advertised cap was found at this HEAD. The one remaining under-advertisement is
`TextureAddressCaps`: the state path can use wrap, clamp and border address modes when the driver
supports them, but the caps field is left at zero. That does not break the current engine, which
does not ask for a mode the caps do not advertise; it is a maintenance trap for a future asset or
render target. Derive the address caps and the state table from one source when the format table is
next touched.

### 20.10 Performance interpretation and the next capture

#### 20.10.1 What to measure before changing terrain

The current capture cannot answer “is terrain 20% of the frame or 2%?”. The next capture should run
a normal skirmish for 60 seconds after loading, not during loading, with:

```sh
adb shell am start -n com.ports.zerohourreforged/.NativeActivity \
  --ez gles_profile true \
  --ez gles_diagnostics true \
  --ei gles_diagnostics_frames 60
```

`gles_profile` is wired in `NativeActivity.java:340-350` and prints the profiler’s per-window
`draws`, `texupload`, `buf`, `ubuild`, `state`, `shader` and `cpu/swap` fields from
`GlesProfiler::Print` (`GlesProfiler.h:340`). `gles_diagnostics` prints the one-frame snapshot from
`GlesDevice9::Report_Diagnostics` (`GlesDevice9.cpp:1615`), including `GpuErrorKinds` and counts.

What the current capture lacks, and what must be added for the terrain question:

1. **Draw categories.** No `terrain`, `model`, `effect`, `shadow`, `ui` counters. A bounded
   FVF/program histogram in `Gpu_Draw` would at least separate terrain’s `0x242` layout from the
   model layouts; a category tag at the engine draw sites would be better.
2. **Post-warmup GPU errors.** `Check_Gpu_Error` stops sampling after eight draws/presents unless
   `ZH_GLES_GPU_ERRORS` is set. Android has no way to set that variable from the launcher.
3. **GPU time.** The capture measures CPU and swap only. It cannot distinguish driver submission
   cost from GPU execution. A timer query or a vendor GPU trace is required for that claim.
4. **Terrain upload bytes.** `GlesProfiler` has `TextureUploads/Bytes` and `BufferUploads/Bytes`,
   but the session summary does not print them. The profile window does.

#### 20.10.2 Decision rules

Do not change terrain based on the 892-draw total alone. Use these rules after the next capture:

| Observation | Action |
| --- | --- |
| Terrain draws are a large share of the frame and terrain tiles are state-identical | Batch adjacent terrain tiles into a larger static vertex buffer, or a row/region buffer, before touching shaders. This is the only terrain change that directly reduces draw calls. |
| `UniformBuilds` is high and `UniformUploads` is much lower | Add a constant-block build cache keyed by the render-state/transform/light versions, so a run of terrain tiles builds once. Measure before/after. |
| `BufferUploads`/`TextureUploads` are high during play | Investigate the terrain relight or light-map update path; `updateVBForLight` is already range-limited, `updateVB` is not. |
| `ShaderCompiles` continues after the first seconds | The cache is missing a variant; inspect the new program key. The current capture has 98 builds and no refusals. |
| `GpuErrorKinds` is non-zero | Fix the GL error before any performance work; an error path can serialize the driver. |
| CPU/draw remains ~129 µs after terrain is excluded | The cost is in models/UI/state/driver, not terrain; do not optimize terrain. |

#### 20.10.3 Terrain-specific optimization candidates (not implemented)

These are candidates for later RAWs, in order of expected value and risk:

1. **Batch terrain tiles.** The terrain already shares one index buffer and one shader per pass.
   Merging adjacent tiles into a larger vertex buffer (for example, a row of four tiles) reduces
   the number of draws without changing the vertex format or the shader. It costs memory and a
   rebuild when a tile changes.
2. **Cache the constant block.** Terrain tiles share the same world/view/projection, material,
   lights and fog. Building the block once per run and uploading it once is safe if the cache key
   includes every source state and the target/viewport. This is a per-draw CPU reduction, not a
   draw-count reduction.
3. **Per-tile LOD.** A lower-detail index/vertex variant for distant tiles reduces vertex load, not
   draw count. It needs seam handling and a device comparison.
4. **Per-pixel sun.** A real implementation needs a height texture, `WorldFromClip`, and the
   relight program; that is a feature, not a performance fix, and should not be mixed into RAW 01.

None of these is justified by the current capture. The audit records them so the next RAW does not
re-derive them.

### 20.11 Test coverage and gaps

| Area | Existing coverage | Gap | Class |
| --- | --- | --- | --- |
| Program key/cache | 94 checks; 41 fields; device 98 builds, 0 refused | no terrain-specific key case | A/B |
| Fixed-function generator | 652 checks; 56 programs | `glslangValidator` missing in this workspace; no terrain FVF end-to-end | B |
| Engine shader | 17 programs; relight refusal asserted | only `terrainnoise2` observed on device; flat variants not exercised | B/F |
| Texture formats | 249 checks; DXT decode; target storage; caps/storage predicate agreement | no terrain asset format audit; DXT2/4 blend semantics | B/C |
| Buffers | 116 checks; NOOVERWRITE; range upload | no terrain whole-tile upload test | B |
| Surface cache | 34 checks; device 18 refreshes | no rotation/resize during terrain play | B/F |
| Orientation/present | 117/91 checks; device letterbox 10 px | no 90/270 device capture (`surface_rotation=0`) | F |
| Terrain culling | source only | no host/device test | D/F |
| Terrain LOD | source only | no runtime detail-change test | C/F |
| Draw categories | none | no histogram/category tags | D |
| GPU errors | first 8 draws/presents only | no post-warmup sampling on Android | D |
| Device visual | one session, no screenshots | no terrain/water/shadow comparison frames | F |

### 20.12 Status statement for this pass

- **Code changed:** none. This is an audit and roadmap commit.
- **Host tests run:** draw-path cost (80), program cache (94), texture (170), texcoord (652),
  effect fallbacks (OK). The texcoord suite’s final `glslangValidator` step was skipped because the
  tool is absent in this workspace.
- **Device evidence:** one Adreno 810 session, 2,065 presents, 1,842,091 draws, 98 programs,
  0 refusals, 0 back-target rebuilds. No GPU timer, no category breakdown, no screenshots.
- **Live terrain defect proven:** none. The `setDrawOrg(X, X)` typo is dead code in this build.
  The live gaps are the LOD flag transition, the absent modern terrain lighting/shadow features,
  the missing terrain test/probe, and the missing diagnostics.
- **Performance claim:** the session is CPU/submission bound and the program cache is warm. Terrain
  is single-pass and culled. Terrain is **not** proven to be the dominant cost.
- **Next:** RAW 01 should add the diagnostic category/FVF histogram and the post-warmup GPU error
  sample, then capture a 60-second skirmish profile before any terrain rendering change.


## 21. RAW 01 — format-table unification

**Date:** 2026-12-04
**Scope:** the T11 finding from §20.6.1. This is the first repair after the audit, not a new
renderer and not a cap increase by guesswork.

### 21.1 Change

`GlesTexture.h`/`GlesTexture.cpp` now expose the two predicates the caps need:

- `Gles_Texture_Format_Supported(format)` — true when `Gles_Texture_Storage_Of` has a storage
  decision, with S3TC enabled because a driver without S3TC uses the CPU decode rather than a
  refusal.
- `Gles_Target_Format_Supported(format)` — true when `Gles_Target_Storage_Of` has a colour-target
  storage decision.

`PosixD3D9Caps.cpp` now answers `isTextureFormat` and `isRenderTargetFormat` from those predicates.
The old second switch in the caps file is gone. The caps and the uploader therefore cannot disagree
about a format again.

The advertised set grows only where the storage table already had a real path:

- textures: `A8B8G8R8`, `X8B8G8R8`, `R8G8B8`, `X1R5G5B5`, `X4R4G4B4` are now advertised in
  addition to the previous set;
- colour targets: `A8B8G8R8`, `X8B8G8R8`, `A1R5G5B5`, `X1R5G5B5`, `A4R4G4B4`, `X4R4G4B4` are
  now advertised in addition to the previous three.

Compressed formats remain excluded from `AUTOGENMIPMAP` and from colour targets, and depth formats
remain outside the colour-target predicate.

### 21.2 Terrain origin typo

`HeightMapRenderObjClass::adjustTerrainLOD`’s `setDrawOrg(getDrawOrgX(), getDrawOrgX())` was corrected
to `getDrawOrgY()` in both the Zero Hour and Generals trees. In the Zero Hour Android build the line is
inside `#if 0`, so this is a future-proofing fix with no live frame change. The active base LOD path
and its missing cloud/light/stretch/half-height flag switch remain the T2 finding; they were not
changed without a device test.

### 21.3 Verification

| Check | Result |
| --- | --- |
| `run_gles_texture_test.sh` | **249 checks passed** (170 existing + 79 new predicate/storage checks) |
| `run_gles_capabilities_test.sh` | **34 checks passed** |
| Host syntax check of `PosixD3D9Caps.cpp` with the GLES include set | **exit 0** |
| Source guard in `run_gles_texture_test.sh` | fails if either caps predicate stops calling the shared storage table |
| Native Android build | not run in this workspace: `cmake` and the Android NDK are absent; CI must build the APK |

### 21.4 Risk

This is a capability-selection change, not a pixel-path change. The engine may now choose a format
it previously avoided, so the required evidence is a device build plus a terrain/model/UI frame
comparison, not just the host predicates. The storage table already accepted every newly advertised
format; the risk is in engine format selection, which is why the change is class **B** until the
device run confirms the selected paths.

## 22. RAW 00-C — current-HEAD completion re-baseline

This section is the audit at `91ddcb708`. It does not replace the RAW 00/03/04/05/06/07/08/09/10
repair record; it corrects statements that were true at an earlier HEAD, records the current test
evidence and states which concrete defects remain.

### 22.1 Method

1. Read the current GLES device, shader, resource, presentation and engine-integration files
   (§4, §5 and Appendix A) rather than trusting the presence of a filename.
2. Re-ran every GLES host script through `run_gles_suite.sh` with `glslang` 16.7.0 and
   `spirv-cross`; all 23 scripts passed (§2.4).
3. Compared every advertised D3D9 cap and `CheckDeviceFormat` answer against the current
   `posixFormatSupported`, `Gles_Texture_Storage_Of`, `Gles_Target_Storage_Of`, `GlesState`,
   `GlesProgramText` and `Validate_State` (§8 and §20.9, corrected below).
4. Re-read every function in `GlesEffectStubs.cpp` and `GlesWaterFactories.cpp`; the function
   count and bodies still match §6 and §6.1.
5. Re-read `GlesProgramText.cpp`, `EngineShader` and `engineshader.cpp` for the engine programs
   the renderer actually requests (§7 and §20.8, corrected below).

No device, emulator, APK install or gameplay session was available. Every driver, rotation,
letterbox-pixel, swap-chain-alpha and frame-cost claim remains **F**.

### 22.2 Corrections to earlier sections

These are not new defects; they are stale statements that the current source disproves.

| Earlier statement | Current source | Correct status |
| --- | --- | --- |
| §7 said engine pixel programs bind the “wrong bank” and B&W is broken. | `GlesDevice9::Bind_Constants` copies `SdlPixelConstants` into `EnginePixelBlock`, zero-fills the tail and never uploads the raw `c0..c95` bank; `GlesShaders::Introspect` looks up `CombinerConstants`. | **Closed**; every engine-pixel row is **B**, not **C**. |
| §8 and §20.9 said A8B8G8R8, X8B8G8R8, R8G8B8, X1R5G5B5 and X4R4G4B4 texture formats were refused. | `Gles_Texture_Storage_Of` implements each; `R8G8B8` uses `ExpandRGB888`, the X formats use a sampler swizzle. | **Advertised and honest**. |
| §8 and §20.9 said A8B8G8R8/X8B8G8R8/A1R5G5B5/A4R4G4B4 render targets were refused. | `Gles_Target_Storage_Of` implements all four; `PosixD3D9Caps::isRenderTargetFormat` calls `Gles_Target_Format_Supported`. | **Advertised and honest**. |
| §4.2 said `GlesShaders` had no host compile because `glslangValidator` was absent. | `run_gles_engine_shader_test.sh` compiled 2 engine vertex and 14 engine pixel programs through HLSL→SPIR-V→GLSL ES and recompiled them. | **B**; runtime `GlesShaders` compilation remains **F**. |
| §4.2 said `FFShader`/`FFVertex` host tests existed but were not run. | The 668-check texcoord suite and the validation suite ran through the complete suite. | **A/B** host tests. |
| §20.8 said `waterreflection` was device-used. | `WaterScreenReflection::Supported()` is `PosixWaterGpuAvailable()`, which is false because `Get_Gpu()` is null on GLES. | **D/E**: transcription exists, feature gate stays off. |
| §2.1 counts were from an earlier run. | Current counts are in §2.4; state 163, texture 249, texcoord 668, buffer 125, stage bindings 29, terrain 922, validation 310. | Current run recorded. |

### 22.3 Remaining concrete defects

| ID | Class | Exact source | Current behaviour | Why it is still a defect | Required repair | Regression risk |
| --- | --- | --- | --- | --- | --- | --- |
| GLES-AUD-002 | **C** | `W3DDisplay::setGamma` (`W3DDisplay.cpp:716`), `DX8Wrapper::Set_Gamma` (`dx8wrapper.cpp:4745`), `PosixDevice9::SetGammaRamp` (`PosixDevice9.cpp:779`) | Caps `Caps2 = 0`; `Set_Gamma` takes the non-Windows windowed branch and does nothing; `SetGammaRamp` only stores the ramp. | The options menu still offers brightness/gamma, but the GLES swap chain never applies a ramp. The user-visible control is a no-op. | Either implement a presentation-side ramp (shader or swap-chain post step) or remove/disable the option when `Support_Gamma()` is false. Keep the current stored ramp only as input to that implementation. | Medium: a presentation shader touches every frame; disabling the option is lower risk. |
| GLES-AUD-003 | **C** | `PosixD3D9Caps::GetDeviceCaps` (`PosixD3D9Caps.cpp:195`), `GlesDevice9::GetDeviceCaps` (`GlesDevice9.cpp:645`), `GlesState` address modes | Advertised values now match the draw path except `TextureAddressCaps`, which stays 0 while `GlesState` can use wrap, clamp and border. | No current engine path is broken, but a future asset or render target that asks for border/clamp is refused by the caps even though the state path supports it. | Set `TextureAddressCaps` from the same capability table that drives `GlesState`; add a host assertion that every advertised address bit has a state translation. | Low. |
| GLES-AUD-005 | **C** | `PosixDevice9::Commit_Terrain_Lighting` (`GlesEffectStubs.cpp:44`), `RenderLighting::PrepareTerrainLighting` (`PosixDevice9Lighting.cpp:92`), `HeightMap::render` (`HeightMap.cpp:1600`) | Returns `false`; terrain keeps the CPU/classic lightmap and per-vertex dynamic lighting; `m_dynamicLightingPerPixel` is cleared. | Per-pixel terrain sun and blast lights are not present; terrain looks flatter than the D3D11 path and dynamic lights are coarser. | Implement the terrain engine-pixel lighting path and a real `Commit_Terrain_Lighting` that uploads the terrain light constants; keep the CPU path as fallback. | High: changes terrain pixels and performance. Gate it behind the existing option and compare frames. |
| GLES-AUD-006 | **D/E** | `GlesEffectStubs.cpp` (52 functions), `GlesWaterFactories.cpp` (5 functions) | All modern post/sun-shadow/particle/effect/water entry points return false, no-op or zero; the classic paths remain. | Sun shadows, soft particles, draw effects, team glow, foam, environment/distortion, GPU particles, reach overlay, hazard clouds and modern water are absent. | Add effect families in player-impact order: water reflection/foam, sun shadows, soft particles, post environment/distortion, team glow, GPU particles, hazard clouds. Keep every new entry point behind its existing `Available()`/`Supported()` gate. | Medium-high per effect; each is a new render path and needs a device frame comparison. |
| GLES-AUD-007 | **B/F** | `GraphicsProbe`, `gles_probe2d_test.cpp` | Probe covers fixed-function, texture, RTT and 2D, but not engine pixel programs, B&W, gamma or the caps-versus-refusal walk. | A working fixed-function probe does not prove the engine pixel path is reachable on a device. | Extend the probe/device report to build and draw one engine pixel program (`terrainnoise2` and `monochrome`), report the block bytes and any refusal, and capture the result. | Low: diagnostic only. |
| GLES-AUD-008 | **A** | `GlesShaders::Make` (`GlesShaders.cpp:293`), `GlesDevice9::Bind_Constants` (`GlesDevice9.cpp:1969`) | **Closed in RAW 01 (`2d4a2561a`).** A fixed-function program whose `CombinerConstants` block exceeds `sizeof(SdlPixelConstants)` is refused after link with a stable diagnostic and is stored in the program cache as a refusal. `Bind_Constants` applies the same rule before upload, so no truncated block can reach `Upload_Constants`. The engine-pixel zero-fill path is unchanged. | No known defect remains. The only residual is device confirmation that the refusal is printed once for a synthetic oversized program; the host rule and cache/source contracts are tested. | Keep the rule in `GlesPixelBlockPolicy.h`; if a future fixed-function generator needs a larger block, grow `SdlPixelConstants` and the GLSL block together, then update the 48-byte assertion. | Low: generator and translator for current programs still declare 48 bytes. Device evidence is **F**. |
| GLES-AUD-010 | **E** | `GlesContext::Create`, `GlesContext::Set_Window_Attributes`, `GlesApi_Load` | Requests GLES 3.1; a 3.0 context is refused. | Devices limited to GLES 3.0 cannot run the backend. This is a documented hardware requirement, not an implementation accident. | Keep as a named requirement; if a lower tier is wanted, a separate compatibility audit must remove the 3.1-only calls (`glDrawElementsBaseVertex`, UBO/sampler assumptions). | High if the gate is relaxed; none while it stays. |
| GLES-AUD-011 | **A** | `GlesDevice9::Gles_Create_Frame` (`GlesDevice9.cpp:602`), `GlesDevice9::GetDeviceCaps` (`GlesDevice9.cpp:655`), `GlesDevice9::Apply_Context_Capabilities` (`GlesDevice9.cpp:639`), `GlesDevicePolicy.h` | **Closed in RAW 01 (`72ac274f7`).** `Gles_Create_Frame` refuses and destroys the context when the policy rejects the capability query; `GetDeviceCaps` returns `D3DERR_NOTAVAILABLE` with zeroed caps; texture/target/depth creation refuses when limits are unknown; anisotropy is advertised only from the validated policy. | No known defect remains in the query-failure path. The invalid-capabilities host rule and source contract are tested. A real driver that fails the query after context creation is still device-only evidence. | Keep the policy as the single source for caps, resource limits and init refusal. Add device log confirmation when a released driver can be made to fail the query. | Low: valid devices take the same limits; the rejection path now prevents device availability. Device evidence is **F**. |

### 22.4 Function-by-function and request-by-request status

- **`GlesEffectStubs.cpp`:** 52 functions, re-read at this HEAD. The callable bodies still match
  §6 exactly: 49 false/empty/zero answers, one diagnostic (`SunShadow::Report`), one identity
  (`PosixRenderer_Name`), and `Commit_Terrain_Lighting` is the only quality decision. No function
  advertises a feature it does not have. `GlesWaterFactories.cpp` still has five false/null
  entries. The `run_gles_effect_fallbacks_test.sh` source pins every entry point and the classic
  fallbacks in `W3DScene.cpp`, `W3DParticleSys.cpp`, `W3DWater.cpp`, `W3DDisplay.cpp` and
  `W3DSnow.cpp`.
- **`GlesProgramText.cpp`:** the fixed-function vertex and pixel generators pass 668 checks and
  compile 56 programs. The engine pixel path is not text generated by `GlesProgramText`; it is
  transcribed by `EngineShader` and translated by `GlesShaders`. The current request table is §7:
  water trapezoid/river/classic and all terrain/road/monochrome programs are **B**, water
  reflection/foam are **D/E** because `WaterScreenReflection::Supported()` and
  `RenderWaterFoam::Available()` are false, and trees/grass are **B**. The empty-stage white
  substitution is implemented and pinned by `gles_stage_bindings_test`.
- **Advertised caps:** the corrected table is §8. Every texture and render-target format in the
  GLES storage tables is now advertised by the GLES build. `isTextureFormat` and
  `isRenderTargetFormat` call `Gles_Texture_Format_Supported`/`Gles_Target_Format_Supported` only
  inside `#ifdef ZH_RENDERER_GLES_ONLY`; the Vulkan build keeps its older format switch because the
  GLES storage helpers are not linked there (a previous unguarded call was a link failure). The only
  remaining under-advertisement is `TextureAddressCaps`. `MaxTextureWidth/Height`,
  `MaxTextureRepeat`, `MaxAnisotropy`, `MaxTextureBlendStages` and `MaxSimultaneousTextures` are
  device-derived from the validated policy where the capability query is valid. The invalid-query
  path is closed by RAW 01: the device refuses initialization and `GetDeviceCaps` returns no caps.

### 22.5 Completion roadmap at this HEAD

| Priority | Work | Acceptance |
| --- | --- | --- |
| P0 | **Done in RAW 01 (`72ac274f7`)**: close GLES-AUD-011 — refuse a device whose capability query failed. | Host test for invalid `GlesCapabilities` (53 capability checks pass); `Gles_Create_Frame` destroys the context and returns `D3DERR_NOTAVAILABLE`; `GetDeviceCaps` zeroes the caps. Device-side query-failure injection remains **F**. |
| P0 | **Done in RAW 01 (`2d4a2561a`)**: close GLES-AUD-008 — refuse an oversized fixed-function pixel block. | Synthetic zero/48/smaller/oversized/repeated checks pass; `GlesShaders::Make` refuses at build and `Bind_Constants` refuses before upload; no `program.PixelBlockBytes < bytes` truncation remains. Device-side check remains **F**. |
| P1 | Close GLES-AUD-002: apply or remove gamma/brightness. | A frame comparison with the option at both extremes, or the option disabled when `Support_Gamma()` is false. |
| P1 | Close GLES-AUD-003: advertise `TextureAddressCaps` from the state table. | Cap/state assertion plus a device draw using clamp and border. |
| P2 | Implement terrain per-pixel lighting (`Commit_Terrain_Lighting`). | Terrain frame comparison with and without a dynamic light; no change when the option is off. |
| P2 | Implement water reflection/foam, then sun shadows, then soft particles. | Each effect has an `Available()`/`Supported()` gate, a classic fallback and a captured frame. |
| P3 | Device evidence: build, install, run the probe, capture one frame for every class **F** row. | Device report with GLES version, caps line, every program build/refusal and a screenshot. |

### 22.6 Status statement

At the RAW 01 HEAD the native GLES backend is a working D3D9-compatibility renderer, not a stub.
Its host-testable fixed-function, program-cache, state, resource, format and presentation logic
passes all 23 GLES scripts. RAW 01 added 19 capability-policy checks (53 total in that script) and
the fixed-block boundary checks in the engine-shader suite. It is not feature-complete against the
D3D11/SDL_GPU renderer: terrain per-pixel lighting, gamma, modern water, sun shadows, post effects,
soft particles and the other modern effect families remain absent or deliberately stubbed. No
device was available, so no claim in this document should be read as “tested on hardware” unless it
names a host test.

## 23. RAW 01 — P0 capability integrity and constant-block safety

RAW 01 re-baselined at `91ddcb708 + c41cdc410 + 089256102` and changed only the two P0 defects.
No Vulkan path, SDL_GPU path, renderer architecture or unrelated engine decision was touched.

### 23.1 GLES-AUD-011 — capability integrity (`72ac274f7`)

**Files modified**

- `GlesDevice9.cpp`
- `GlesDevicePolicy.h` (new, pure host-testable policy)
- `Tests/gles_capabilities_test.cpp`
- `Tests/run_gles_capabilities_test.sh`
- `Tests/run_gles_surface_test.sh` (assertion renamed to the validated limit field)

**Previous behaviour**

`GetDeviceCaps` returned early when `Gl.CapabilitiesValid()` was false, leaving the base block:
`MaxTextureWidth = 8192`, `MaxAnisotropy = 16` and the anisotropic filter bits. `CreateTexture`,
`CreateRenderTarget` and `CreateDepthStencilSurface` skipped their limit checks when the query was
invalid. `Apply_Context_Capabilities` did not propagate the real limits.

**New behaviour**

- `Gles_Create_Frame` calls `Gles_Device_Capabilities_Usable` immediately after context creation.
  If the query failed, or a mandatory limit (`MaxTextureSize`, `MaxRenderbufferSize`,
  `MaxTextureImageUnits`) is unknown, it logs
  `GLES device initialization refused: capability query failed or returned unusable limits`,
  destroys the context and returns `D3DERR_NOTAVAILABLE` before `FrameReady` or any resource exists.
- `GetDeviceCaps` applies the same policy. On an unusable query it zeroes the `D3DCAPS9` and returns
  `D3DERR_NOTAVAILABLE`, so the base 8192/16 block cannot escape.
- Valid caps copy the queried texture/renderbuffer limits; anisotropy is advertised only when both
  `Anisotropy` and `MaxAnisotropy > 1` are true, otherwise `MaxAnisotropy = 1` and both anisotropic
  filter bits are cleared. Stage limits are clamped to four and to the queried texture units.
- Texture, render-target and depth-stencil creation refuse with `D3DERR_NOTAVAILABLE` if the policy
  is unusable and `D3DERR_INVALIDCALL` if a dimension exceeds the validated limit.
- `Apply_Context_Capabilities` passes the policy's anisotropic flag/maximum and verified sizes to
  `GlesResources`; no longer passes raw possibly-zero limits.

**Tests added**

`gles_capabilities_test.cpp` now covers: invalid query refusing the device; no fabricated texture,
anisotropy or stage values; valid limits copied; anisotropy 16 without the flag not advertised;
anisotropy maximum 8 advertised; anisotropy maximum 1 not advertised; stage clamp to 2 units;
unknown texture size, unknown renderbuffer size and unknown texture-unit count each refusing.
`run_gles_capabilities_test.sh` adds source guards for the policy call, the named refusal, context
destruction, zeroed caps and policy-driven anisotropy/texture limits.

**Results**

`run_gles_capabilities_test.sh`: `OK: 53 checks, 0 failures` (was 34). Full suite: all 23 scripts.
Device query-failure injection was not possible here; that remains **F**.

**Regression risk**

Low. Valid contexts take the same limits as before; the only changed runtime path is the previously
dishonest invalid-query path, which now refuses the device. Texture/target/depth creation now
refuses before allocation when the query is unusable instead of proceeding with unknown limits.

### 23.2 GLES-AUD-008 — fixed-function pixel constant block (`2d4a2561a`, engine coverage `d4ece9827`)

**Files modified**

- `GlesDevice9.cpp`
- `GlesShaders.cpp`
- `GlesPixelBlockPolicy.h` (new, pure host-testable rule)
- `Tests/gles_engine_shader_test.cpp`
- `Tests/run_gles_engine_shader_test.sh`
- `Tests/run_gles_draw_path_cost_test.sh`

**Previous behaviour**

In `Bind_Constants`, the fixed-function path did:
`bytes = min(program.PixelBlockBytes, sizeof(SdlPixelConstants))` through
`else if (program.PixelBlockBytes < bytes)`. A program declaring more than 48 bytes uploaded only
48 bytes and the shader could read past the declaration. No diagnostic existed.

**New behaviour**

- `GlesShaders::Make` validates a fixed-function program's `CombinerConstants` block immediately
  after introspection. More than `sizeof(SdlPixelConstants)` bytes deletes the linked program, stores
  the named refusal in the cache (`Program == 0`) and returns it; repeated requests hit the stored
  refusal rather than rebuilding.
- `GlesDevice9::Bind_Constants` applies `Gles_Fixed_Pixel_Block_Upload` before every fixed-function
  upload. It refuses with
  `a fixed-function pixel constant block larger than the device bank (N > 48 bytes)` and never calls
  `Upload_Constants` with a truncated size.
- Zero declares no block (no upload); 1..48 uploads exactly the declared bytes. The 48-byte valid
  prefix is unchanged.
- The engine-pixel path keeps its previous layout: it copies `SdlPixelConstants` into
  `EnginePixelBlock`, zero-fills the tail to the declared GLES block size and uploads that complete
  block. The shared `Gles_Engine_Pixel_Block_Fill` rule reallocates only when the declared size
  changes and always refreshes the prefix, so a same-size repeat cannot retain stale bytes.

**Tests added**

`gles_engine_shader_test.cpp` covers zero bytes, exact 48 bytes, a smaller 32-byte block, an
oversized 64-byte block, and a repeated oversized request. It asserts zero upload for zero/oversized,
exact declared bytes for valid blocks, a stable named refusal and no upload on refusal. The 48-byte
`sizeof(SdlPixelConstants)` assertion remains. The engine-pixel regression now exercises the shared
fill rule directly: 48-byte prefix, 64-byte declared block with a zeroed tail, same-size repeat with
a refreshed prefix and still-zero tail, and a smaller 32-byte block. `run_gles_engine_shader_test.sh`
guards both the build-time and bind-time policy calls and fails if the old
`program.PixelBlockBytes < bytes` truncation returns; `run_gles_draw_path_cost_test.sh` guards the
size-change-only allocation rule.

**Results**

`run_gles_engine_shader_test.sh`: all checks pass, including 2 engine vertex and 14 engine pixel
programs and 17 HLSL→SPIR-V→GLSL ES compilations. Full suite: all 23 scripts. A real oversized
program on a device remains **F**.

**Regression risk**

Low. Current fixed-function generators declare 48 bytes and continue to upload 48. Engine-pixel
zero-fill and layout are unchanged. The only rejected inputs are declarations that previously would
have been truncated.

### 23.3 Hardware-only validation still open

- Force or emulate a capability query failure on a GLES device and confirm the named initialization
  refusal, context destruction and zeroed caps in logcat.
- Confirm on a device that a GLES context with anisotropy unavailable reports `MaxAnisotropy = 1`
  and never receives an anisotropic sampler request.
- Build/run a synthetic fixed-function program declaring a 64-byte `CombinerConstants` block and
  confirm the one-time build refusal in the program report.
- Re-run the probe on a valid device to confirm none of the new refusal paths fire in normal play.

## Appendix A — Primary files audited

Device/context:

- `GlesApi.h`, `GlesApi.cpp`
- `GlesContext.h`, `GlesContext.cpp`
- `GlesDevice9.h`, `GlesDevice9.cpp`
- `GlesDirect3D9.h`, `GlesDirect3D9.cpp`
- `PosixD3D9Caps.cpp`
- `GraphicsBackend.cpp`, `GraphicsProbe.cpp`

Shaders:

- `GlesShaders.h`, `GlesShaders.cpp`
- `GlesProgramText.cpp`
- `GlesProgramKey.h`, `GlesProgramCache.h`
- `EngineShader` (`engineshader.cpp`)
- `FFShader`, `FFVertex`
- `sdl3shadercompile`, `glslang`, `SPIRV-Cross` integration

Resources/rendering:

- `GlesResources.h`, `GlesResources.cpp`
- `GlesTexture.h`, `GlesTexture.cpp`
- `GlesState.h`, `GlesState.cpp`
- `GlesSurfaceCache.h`
- `GlesStageBindings.h`
- `PosixResources9`, `PosixImage`, `PosixPixelCodec`
- `PosixDevice9.cpp`, `PosixDevice9Draw.cpp`, `PosixDevice9Lighting.cpp`,
  `PosixDevice9Resources.cpp`
- `GlesWaterFactories.cpp`
- `GlesEffectStubs.cpp`

Presentation:

- `GlesDevice9::Present`, `GlesDevice9::Reset`, `GlesContext::Swap`
- `GlesViewport.h`, `GlesRect.h`, `GlesOrientation.h`

Engine:

- `W3DShaderManager.cpp`
- `W3DDisplay.cpp`
- `W3DScene.cpp`
- `W3DView.cpp`
- `TerrainTex.cpp`, `BaseHeightMap.cpp`
- `W3DModelDraw.cpp`
- `W3DParticleSys.cpp`
- `W3DWater.cpp`
- `W3DVolumetricShadow.cpp`, `W3DProjectedShadow.cpp`
- `W3DGameWindow.cpp` / GUI paths
- `W3DFont.cpp` / texture paths

## Appendix B — Commands used for evidence

```sh
bash GeneralsMD/Code/Tests/run_gles_program_cache_test.sh
bash GeneralsMD/Code/Tests/run_gles_validation_test.sh
bash GeneralsMD/Code/Tests/run_gles_state_test.sh
bash GeneralsMD/Code/Tests/run_gles_texture_test.sh
bash GeneralsMD/Code/Tests/run_gles_stage_bindings_test.sh
bash GeneralsMD/Code/Tests/run_gles_surface_test.sh
bash GeneralsMD/Code/Tests/run_gles_orientation_test.sh
bash GeneralsMD/Code/Tests/run_gles_texcoord_test.sh
bash GeneralsMD/Code/Tests/run_gles_engine_shader_test.sh
bash GeneralsMD/Code/Tests/run_gles_probe2d_test.sh
bash GeneralsMD/Code/Tests/run_gles_texture_levels_test.sh
bash GeneralsMD/Code/Tests/run_gles_buffer_test.sh
bash GeneralsMD/Code/Tests/run_gles_surface_cache_test.sh
bash GeneralsMD/Code/Tests/run_gles_resource_lifetime_test.sh
bash GeneralsMD/Code/Tests/run_gles_profiler_test.sh
bash GeneralsMD/Code/Tests/run_gles_milestones_test.sh
bash GeneralsMD/Code/Tests/run_gles_draw_path_cost_test.sh
bash GeneralsMD/Code/Tests/run_gles_architecture_test.sh
bash GeneralsMD/Code/Tests/run_gles_integration_test.sh
ZH_GLES_LOG_DIR=docs/gles/validation/RAW10/host-suite \
  bash GeneralsMD/Code/Tests/run_gles_suite.sh
bash GeneralsMD/Code/Tests/run_graphics_backend_test.sh
```

## Appendix C — Status statement

This audit is a **source-level audit with host-test evidence**, not a device validation. The
high-severity finding is proven from source and from the engine's own comments; it has not been
observed in a captured frame. The device-only items remain **F** until a real GLES capture is
attached.

No rendering code was changed by RAW 00. RAW 01 begins the device/context foundation work.

---
