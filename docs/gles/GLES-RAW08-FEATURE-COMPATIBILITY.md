# RAW 08 — Native GLES Graphics Feature Compatibility

**Task:** RAW 08 — complete GLES graphics feature compatibility  
**Repository:** `redaf12-Decode/Generals-Reforged-Android`  
**Branch:** `Kilo/dist-code-link-fix`  
**Reference:** `supertuxkart/stk-code` (`renderer.cpp`, `material_manager.cpp`,
`sp_shader_manager.cpp`) — architecture only; no renderer code was copied.

## Verdict

The GLES backend is a D3D9-compatible renderer, not a second renderer.  RAW 08 removes one real
capability limitation and makes the remaining limitations explicit:

- **Two-sided stencil is now implemented** with `glStencilFuncSeparate`, `glStencilOpSeparate` and
  `glStencilMaskSeparate`.  D3D9's ordinary stencil registers drive the clockwise/front face and
  its `CCW_STENCIL*` registers drive the counter-clockwise/back face.  The state cache keeps the
  two faces separately, so returning to a one-sided draw restores both.
- **Stencil and state capabilities are advertised accurately.**  `StencilCaps` now lists every
  operation the translator and GLES execute, including `TWOSIDED`.  `PrimitiveMiscCaps` now lists
  `MASKZ`, all three cull modes, blend equations and separate alpha blending.  `RasterCaps` lists
  vertex fog and slope-scaled depth bias.
- **No false feature availability was introduced.**  Every modern effect that still has no GLES
  implementation keeps returning false so the engine selects its classic/CPU path.  No stub was
  changed to return true merely because the source compiles.

## Phase A — capabilities

| Capability | Advertised | Executed | Class | Evidence / limitation |
| --- | --- | --- | --- | --- |
| Cube textures | No | No stage binder | E | `posixFormatSupported` refuses `D3DRTYPE_CUBETEXTURE` under `ZH_RENDERER_GLES_ONLY`; `GlesDevice9::GetDeviceCaps` clears `D3DPTEXTURECAPS_CUBEMAP` and `CubeTextureFilterCaps`.  Generals does not require cube textures for its normal terrain/model/water paths. |
| Anisotropic filtering | Yes, if the context reports it | Yes | A/B | `GlesCapabilities` requires the extension and a sampler entry point; `GlesState::TextureParameters` clamps to the queried maximum.  The cap is removed when the context reports 1. |
| Max texture stages | 4 | 4 | A | `MAXIMUM_VERTEX_STAGES == 4`; the generator and constant block carry four. |
| Max simultaneous textures | 4 | 4 | A | Clamped again to `GL_MAX_TEXTURE_IMAGE_UNITS` in `GlesDevice9::GetDeviceCaps`. |
| Max active lights | 4 | 4 | A | `MAXIMUM_VERTEX_LIGHTS == 4`; `Build_Vertex_Description` refuses more. |
| Stencil operations | All eight + two-sided | All eight + two-sided | A/B | `StencilCaps` is set in `PosixD3D9Caps.cpp`; `Validate_State` accepts two-sided and validates the CCW operations; host tests cover the separate cache. |
| Texture formats | A8R8G8B8, X8R8G8B8, R5G6B5, A1R5G5B5, A4R4G4B4, L8, A8, A8L8, DXT1–5 | Same | A/B | `isTextureFormat` and `Gles_Texture_Storage_Of` agree; compressed targets are refused for auto-mipmap. |
| Render-target formats | A8R8G8B8, X8R8G8B8, R5G6B5 | Same | A/B | `isRenderTargetFormat` is deliberately narrower than the storage helper; the wider X/A1/A4 storage is not advertised until FBO completeness is device-verified. |
| Vertex formats | FVF position/normal/diffuse/specular/PSIZE and up to four texture-coordinate sets | Same | A/B | `GlesTexCoord` and `GlesProgramText` generate the declared attributes; unsupported positions/coordinates are refused by name. |
| Primitive support | Point, line, triangle list/strip/fan | Same | A | `GlesPrimitiveOrder::GL_Mode` validates each topology; `Gpu_Draw` refuses an unknown one instead of defaulting to triangles. |
| Shader versions | VS 1.1 / PS 1.1 | Engine transcriptions | A/B | `GlesProgramText`/`EngineShader` compile the engine's 1.1 programs; unsupported engine programs are refused, not silently replaced. |
| MSAA | None | None | D/F | `CheckDeviceMultiSampleType` returns `D3DERR_NOTAVAILABLE` for every non-`NONE` request. |
| Gamma ramp | None | None | D | `Caps2` has no full-screen gamma; the options path still calls the no-op. |
| User clip planes | 0 | Refused | E | GLES 3.1 has no user clip planes; `MaxUserClipPlanes = 0` and `Validate_State` refuses `D3DRS_CLIPPLANEENABLE`. |
| Point sprites | Not advertised (`MaxPointSize = 1`) | Refused | E | `D3DRS_POINTSPRITEENABLE` is refused because the fixed-function fragment generator does not substitute `gl_PointCoord`; the snow system already has `renderAsQuads`.  Point size itself is generated, but advertising a size >1 would make `DX8Caps::SupportPointSprites` turn on the refused path. |
| Point scaling | Not advertised | Refused | E | GLES has no D3D point-scale formula in the fixed-function generator; `D3DRS_POINTSCALEENABLE` is refused. |
| Non-solid fill | Not advertised | Refused | E | GLES has no polygon mode; `D3DFILL_POINT/WIREFRAME` is refused in `Validate_State`/`Gpu_Draw`. |
| sRGB write | Not advertised | Refused | E | The GLES swap chain is not configured for sRGB; `D3DRS_SRGBWRITEENABLE` is refused. |
| Unsupported texture ops | Not advertised | Refused | E | `TEXTURE_OP_CAPS` contains exactly the operations the combiner generator writes; bump environment map and premultiply are absent. |

## Phase B — unsupported states

| State | Resolution |
| --- | --- |
| Two-sided stencil | **Implemented.**  Front and back functions/operations are applied separately; the shared D3D9 reference, value mask and write mask are used for both faces, as D3D9 specifies. |
| User clip planes | Explicit refusal and `MaxUserClipPlanes = 0`; no silent substitute. |
| Point sprites | Explicit refusal; `MaxPointSize = 1` keeps `SupportPointSprites` off.  Classic quad snow remains. |
| Point scaling | Explicit refusal; classic quad path. |
| Non-solid fill | Explicit refusal for point/wireframe; solid fill is the only advertised mode. |
| sRGB write | Explicit refusal; no sRGB swap-chain claim. |
| Unsupported texture operations | Not advertised; the combiner refuses an operation it cannot generate. |

## Phase C — `GlesEffectStubs.cpp`, function by function

All of these return false/do nothing **by design** under `ZH_RENDERER_GLES_ONLY`.  The return value is
the engine's path selector; false selects the documented classic/CPU path rather than a half-built
GPU object.

| Feature | Stub entry points | Gameplay need | Existing fallback | D3D9 interface possible? | Dedicated shader / FBO? | Engine uses return value? | Class |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Sun shadow | `SunShadow::Begin/End/Parameters/ReceivesView/OwnsSceneShadows/EnterScene`, `FillSmoke`, `CasterEffects`, `SetCasterEffect`, `GetCasterEffect`, `SetSmokeGlow`, `ExcludeReceivers`, `ReceiversExcluded` | Visual; not required for simulation | Classic stencil/decals and CPU smoke; `W3DVolumetricShadow` returns without a sun map | No practical D3D9-only implementation without a depth FBO and sun pass | Yes | Yes | D/E |
| GPU particles | `PosixGpuParticles_Context` | Visual | CPU particle system (`W3DParticleSys`) | No | Yes | Yes | D/E |
| Soft particles | `RenderParticles::SetSoftParticles` | Visual | CPU sorted billboards | No | Yes | Indirect (enhancement flag) | D/E |
| Fire look | `RenderParticles::SetFireLook` | Visual | Classic particle animation | No | Yes | Indirect | D/E |
| Draw/world effects | `RenderEffects::DrawEffectsAvailable`, `WorldEffectsAvailable`, `TakesDrawEffect`, `SetDrawEffect`, `RequestedDrawEffect` | Visual | Classic draw/world effects in `W3DScene`/`W3DGameClient` | No | Yes | Yes | D/E |
| Team glow | `RenderTeamGlow::Available`, `SetDraw` | Visual | Classic team colour; option disabled | No | Yes | Yes | D/E |
| Water foam | `RenderWaterFoam::Available`, `Ready` | Visual | Classic water foam/water style | No | Yes | Yes | D/E |
| Post environment/distortion | `RenderPost::EnvironmentAvailable`, `DistortionAvailable`, `SetEnvironment`, `SetWarps`, `SetHeatSplats`, `BeginMain`, `BeginView`, `EndView`, `OpaqueScene`, `BeforeTransparent`, `FinishScene`, `ReplacesLegacyBloom`, `SetSceneStandIn`, `GlowDraw`, `Sky` | Visual | Classic fog/bloom/sky; atmosphere/weather options disabled | No | Yes | Yes | D/E |
| Main-view snapshot | `PosixRenderer_Main_View` | Required only by native post/overlay | `SdlReachOverlay_Draw` falls back to `drawFixedFunction`; post is off | No | Yes | Yes | D/E |
| Scene capture | `PosixRenderer_Capture_Main_View` | Required only by native reach overlay/post | CPU reach overlay | No | Yes | Yes | D/E |
| Reach overlay | `SdlReachOverlay_Draw`, `SdlReachOverlay_Release` | Visual | `W3DReachOverlay::drawFixedFunction` | No | Yes | Yes | D/E |
| Terrain lighting commit | `PosixDevice9::Commit_Terrain_Lighting` | Visual quality | `RenderLighting::UseTerrainCpuLighting`; CPU ground lighting is the existing correct path | No sun ownership in GLES | Yes | Yes | D/E |

`GlesWaterFactories.cpp` follows the same rule for `HazardCloud::Supported/CreateLayer/ReleaseDevice`
and `HazardCloudShared::Supported/CreateRenderer`: false/null selects the CPU hazard-cloud path.
No SDL_GPU implementation is copied into `gles_backend`.

## Phase D — implementation

This pass implements the one state limitation that had a direct GLES equivalent: two-sided stencil.
It does not fake sun shadows, post-processing, GPU particles or screen-space water.  Those require a
dedicated FBO/shader pipeline and device validation; returning true would select an empty or black
path, which the task explicitly forbids.

## Phase E — tests

- `gles_state_test.cpp` now covers front/back stencil functions, operations and write masks, cache
  suppression, and the return to the one-sided form.
- `run_gles_texcoord_test.sh` verifies the advertised stencil/state caps and that `GlesDevice9`
  applies both faces and no longer refuses two-sided stencil.
- `run_gles_effect_fallbacks_test.sh` verifies that every effect availability entry point in
  `GlesEffectStubs.cpp` returns false (or null/zero) and that the fallback call sites are present.
- The full `run_gles_*_test.sh` suite remains the regression gate.

## Remaining device-only work

The actual `glStencilFuncSeparate`/`glStencilOpSeparate` behavior on a driver, MSAA, gamma, EGLConfig
selection, packed FBO completeness and panel rotation remain **F** until a real GLES device runs the
probe.
