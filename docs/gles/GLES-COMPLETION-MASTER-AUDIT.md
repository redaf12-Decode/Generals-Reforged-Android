# Native GLES Completion Master Audit

**Task:** RAW 00 — Master GLES completion audit
**Repository:** `redaf12-Decode/Generals-Reforged-Android`
**Branch:** `Kilo/dist-code-link-fix`
**Audit HEAD:** `443f678` (`gles: complete framebuffer and presentation pipeline`), with the
original baseline at `d4ddcc9` and the RAW 00/03/04/05/06/07/08/09 refreshes in §§12–18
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
   and `MaxPointSize = 1` so `Support_PointSprites()` stays off. The cubemap, volume,
   maximum-texture-size and anisotropy claims were already derived from the device (§12). This
   closes GLES-AUD-003 except for a device-side caps-versus-refusal walk, which remains **F**.
4. **Render-target format support is now implemented for packed 16-bit targets**, but the format
   matrix is still incomplete: `A1R5G5B5`/`A4R4G4B4` targets work in `Gles_Target_Storage_Of` yet
   are not advertised, and `A8B8G8R8`/`X8B8G8R8` targets are accepted by `Chain` but not
   advertised. `R5G6B5` is no longer refused.
5. **Modern effects are absent by design**: sun shadows, soft particles, draw effects, team glow,
   water foam, post environment/distortion, GPU particles, reach overlay, hazard clouds, modern
   water and screen-space water reflection. The engine's classic/CPU fallbacks are present, but
   they are not equivalent.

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
| `GlesShaders` compile/introspect | **B** | Real HLSL→SPIR-V→GLSL ES path and block/sampler introspection; no host compile because `glslangValidator` absent; device **F**. |
| `GlesProgramText` fixed vertex | **A/B** | 652 texcoord/lighting checks; XYZ/XYZRHW, colour and 0–4 coordinate-set matrix; hemi ambient, spot cone, normal transform and refusals; 56 programs compiled; device **F**. |
| `GlesProgramText` fixed pixel | **A/B** | 652 texcoord/combiner checks; every advertised colour op and every alpha op the generator carries; fog-before-alpha and exact alpha-level comparisons; 56 programs compiled; device **F**. |
| `GlesProgramText` engine pixel | **C** | Text generation exists, but constant binding contract is wrong (GLES-AUD-001). |
| `GlesProgramKey` | **A** | 94 checks; 41 fields; every field the generators read is keyed, including refused D3D11-only flags. |
| `GlesProgramCache` | **A** | 94 checks; hash lookup 97 ns vs 1042 ns text key; context invalidation and refusal caching tested. |
| `EngineShader` | **B** | 19 engine programs transcribed; text tests exist; engine-pixel binding defect. |
| `FFShader` | **B** | Fixed pixel description/generation exists; host tests exist but not executed in this audit. |
| `FFVertex` | **B** | Fixed vertex description/generation exists; host tests exist but not executed in this audit. |
| `sdl3shadercompile` | **B** | HLSL→SPIR-V wrapper; runtime only. |
| `glslang` | **B** | SPIR-V compilation; runtime only. |
| `SPIRV-Cross` | **B** | SPIR-V→GLSL ES; runtime only. |

### 4.3 Resources

| Component | Class | Basis |
| --- | --- | --- |
| `GlesResources` | **A/B** | 303 + 89 + 27 host checks; packed target storage, limits, depth/FBO/readback lifetime; device **F**. |
| `GlesTexture` | **A** | 170 checks; upload and target storage, swizzle, cube/volume container/lock. |
| `GlesState` | **A** | 151 checks; blend, depth, stencil, sampler, border clamp, cull, scissor. |
| `GlesSurfaceCache` | **A** | 34 checks; per-frame surface query and invalidation. |
| `GlesStageBindings` | **A** | 27 checks; resolve-then-bind contract. |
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
| `W3DShaderManager` | **B/C** | Chipset/RTT/filter management; bloom/crossfade/motion blur use fixed pixel; B&W uses engine pixel and is broken by GLES-AUD-001. |
| `W3DDisplay` | **B/C** | Init, present, screenshot and gamma; gamma no-op (GLES-AUD-002). |
| `W3DScene` | **B** | Fixed-function scene, lights, render state; device **F**. |
| `W3DView` | **B** | Camera/viewport; device **F**. |
| Terrain | **C** | Fixed-function and engine-pixel terrain work; CPU lightmap instead of per-pixel lighting; fog constant defect. |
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
  `GetDeviceCaps` (around line 180) and `posixFormatSupported` (line 88).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`,
  `GlesDevice9::Validate_State` (around line 1670), `GlesDevice9::Bind_Textures` (line 1808),
  `GlesDevice9::Gpu_Draw` (around line 2040).
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesProgramText.cpp`,
  `MAXIMUM_COMBINER_STAGES`, `MAXIMUM_VERTEX_STAGES`, `MAXIMUM_VERTEX_LIGHTS`.

**Current implementation at the RAW 04 HEAD**

The fixed-function limits now match the draw path. The queried limits were corrected in the RAW
00 refresh; the remaining fixed-function limits were corrected in RAW 04.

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
**Class:** B/C — the packed-target defect is repaired, the format matrix is still not one contract.

**Exact source**

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixD3D9Caps.cpp`,
  `isTextureFormat`, `isRenderTargetFormat`, `posixFormatSupported`.
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.cpp`,
  `GlesResources::Chain`.
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesTexture.cpp`,
  `Gles_Texture_Storage_Of`, `Gles_Target_Storage_Of`.

**Current implementation at `d4ddcc9`**

- `GlesResources::Chain(target=true)` now calls `Gles_Target_Storage_Of`, so the target's channel
  widths are preserved instead of forcing every target to `GL_RGBA8`:
  `A8R8G8B8`/`X8R8G8B8`/`A8B8G8R8`/`X8B8G8R8` → `GL_RGBA8`, `R5G6B5` → `GL_RGB565`,
  `A1R5G5B5`/`X1R5G5B5` → `GL_RGB5_A1`, `A4R4G4B4`/`X4R4G4B4` → `GL_RGBA4`.
- A target texture is allocated with a null `TexImage2D`, not uploaded from its CPU image. A later
  CPU write through `LockRect` does not reallocate the target.
- `isRenderTargetFormat` still lists only `A8R8G8B8`, `X8R8G8B8` and `R5G6B5`. The packed
  `A1R5G5B5`/`A4R4G4B4` targets that `Gles_Target_Storage_Of` accepts are not advertised, and
  `A8B8G8R8`/`X8B8G8R8` are accepted by `Chain` but not advertised.
- `isTextureFormat` still excludes `A8B8G8R8`, `X8B8G8R8`, `R8G8B8`, `X1R5G5B5` and `X4R4G4B4`,
  although `Gles_Texture_Storage_Of` has storage for them.
- `CheckDeviceFormat` returns these answers to the engine.

**Expected behaviour**

The format matrix is one contract: every format the engine can ask for is either accepted by
`Chain`/`Bind_Textures` or refused consistently at `CheckDeviceFormat`.

**Missing functionality**

- A single table shared by `isTextureFormat`/`isRenderTargetFormat`,
  `Gles_Texture_Storage_Of` and `Gles_Target_Storage_Of`.
- A decision whether `A1R5G5B5`, `A4R4G4B4`, `A8B8G8R8` and `X8B8G8R8` targets are advertised.
- A test that walks the table instead of checking formats one by one.

**Dependencies**

`PosixD3D9Caps`, `GlesResources::Chain`, `GlesTexture`, `WW3DFormat_To_D3DFormat`.

**Related existing tests**

`run_gles_texture_test.sh` (170 checks) now covers packed/X-format target storage and the no-swizzle
contract. `run_gles_texture_levels_test.sh` (89 checks) covers a 565 target allocation and the
target-size refusal. Neither walks the caps matrix.

**Required repair**

1. Make `isTextureFormat`/`isRenderTargetFormat` derive from the same format table as
   `Gles_Texture_Storage_Of`/`Gles_Target_Storage_Of`.
2. Decide whether the extra target formats are advertised; if not, keep `Chain` refusing them at
   `CheckDeviceFormat` time rather than accepting a manually created surface.
3. Add a host test that iterates every table entry and asserts the caps, upload and target answers
   agree.

**Regression risk**

Low for table alignment; medium if new 16-bit FBO formats are advertised to the engine (driver
completeness and blit compatibility must be checked on device).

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
**Class:** B — implemented, defensive gap.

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
| `ENGINE_SHADER_WATER_TRAPEZOID` | `trapezoid water ps.1.1` | engine pixel | `write_trapezoid_water` | engine pixel + fixed vertex; `CombinerConstants` (wrong bank) | **C** |
| `ENGINE_SHADER_WATER_RIVER` | `river water ps.1.1` | engine pixel | `write_river_water` | same | **C** |
| `ENGINE_SHADER_WATER_CLASSIC_TRAPEZOID` | `classic trapezoid water ps.1.1` | engine pixel | `write_classic_trapezoid_water` | same | **C** |
| `ENGINE_SHADER_WATER_CLASSIC_RIVER` | `classic river water ps.1.1` | engine pixel | `write_classic_river_water` | same | **C** |
| `ENGINE_SHADER_WATER_REFLECTION` | `water reflection ps.1.1` | engine pixel | `write_water_reflection` | path disabled by `WaterScreenReflection::Supported` | **D** |
| `ENGINE_SHADER_WATER_TRAPEZOID_FOAM` | `trapezoid water foam ps.1.1` | engine pixel | `write_water_foam` | path disabled by `RenderWaterFoam::Available` | **D** |
| `ENGINE_SHADER_WATER_RIVER_FOAM` | `river water foam ps.1.1` | engine pixel | `write_water_foam` | same | **D** |
| `ENGINE_SHADER_TERRAIN` | `terrain.pso` | engine pixel | `write_multiply_chain` | engine pixel + fixed vertex; wrong bank | **C** |
| `ENGINE_SHADER_TERRAIN_NOISE` | `terrainnoise.pso` | engine pixel | `write_multiply_chain` | same | **C** |
| `ENGINE_SHADER_TERRAIN_NOISE_2` | `terrainnoise2.pso` | engine pixel | `write_multiply_chain` | same | **C** |
| `ENGINE_SHADER_FLAT_TERRAIN` | `fterrain.pso` | engine pixel | `write_multiply_chain` | same | **C** |
| `ENGINE_SHADER_FLAT_TERRAIN_BASE` | `fterrain0.pso` | engine pixel | `write_multiply_chain` | same | **C** |
| `ENGINE_SHADER_FLAT_TERRAIN_NOISE` | `fterrainnoise.pso` | engine pixel | `write_multiply_chain` | same | **C** |
| `ENGINE_SHADER_FLAT_TERRAIN_NOISE_2` | `fterrainnoise2.pso` | engine pixel | `write_multiply_chain` | same | **C** |
| `ENGINE_SHADER_ROAD_NOISE_2` | `roadnoise2.pso` | engine pixel | `write_multiply_chain` | same | **C** |
| `ENGINE_SHADER_MONOCHROME` | `monochrome.pso` | engine pixel | `write_monochrome` | engine pixel + fixed vertex; wrong bank; B&W broken | **C** |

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
| `TextureFilterCaps` | min/mag linear, mip linear, anisotropic | Linear/mip always; anisotropic only with extension | **Conditional mismatch** |
| `CubeTextureFilterCaps` | 0 | Cube sampling unavailable | Honest |
| `StretchRectFilterCaps` | min/mag linear | CPU stretch path; linear only where implemented | Partial |
| `MaxTextureWidth/Height` | `GL_MAX_TEXTURE_SIZE` | Queried and enforced before allocation | Honest |
| `MaxVolumeExtent` | 0 | Volume textures refused at creation | Honest |
| `MaxTextureRepeat` | 8192 | No explicit clamp in the generator | Unverified |
| `MaxTextureAspectRatio` | 0 (none) | No restriction | Honest |
| `MaxAnisotropy` | queried | Extension, entry point and queried maximum; requested value clamped | Honest |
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
| `CheckDeviceFormat(TEXTURE, A8B8G8R8/X8B8G8R8/R8G8B8/X1R5G5B5/X4R4G4B4)` | false | Storage exists for several of these | **Under-advertised** |
| `CheckDeviceFormat(RENDERTARGET, A8R8G8B8/X8R8G8B8)` | true | `Chain(target)` supports | Honest |
| `CheckDeviceFormat(RENDERTARGET, R5G6B5)` | true | `Gles_Target_Storage_Of` stores `GL_RGB565` | Honest |
| `CheckDeviceFormat(RENDERTARGET, A8B8G8R8/X8B8G8R8)` | false | `Chain(target)` supports | **Under-advertised** |
| `CheckDeviceFormat(RENDERTARGET, A1R5G5B5/A4R4G4B4)` | false | `Gles_Target_Storage_Of` supports | **Under-advertised** |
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
| Program key/cache | `gles_program_cache_test` (93) | none | Engine program key variants not compiled |
| Fixed vertex/pixel generation | `gles_texcoord_test` (126), validation (303) | none | Driver compilation **F** |
| Engine pixel generation | text tests | none | Constant binding (GLES-AUD-001) |
| Blend/depth/stencil/sampler | `gles_state_test` (135) | none | Driver-specific blend limits **F** |
| Texture/target formats and swizzle | `gles_texture_test` (162), capabilities (34) | none | A1/A4/BGR target caps still under-advertised (GLES-AUD-004) |
| Depth/FBO/limits | `gles_texture_levels_test` (89), validation (303) | none | Driver completeness **F** |
| Buffers | `gles_buffer_test` (116) | none | Driver upload paths **F** |
| Surface/rotation/letterbox | `gles_surface_test` (71), orientation (117), cache (34) | none | Real panel **F** |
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
- **GLES-AUD-004** — `A1R5G5B5`/`A4R4G4B4` targets and `A8B8G8R8`/`X8B8G8R8` targets are still
  under-advertised; the caps/format table should become one table-driven contract.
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
