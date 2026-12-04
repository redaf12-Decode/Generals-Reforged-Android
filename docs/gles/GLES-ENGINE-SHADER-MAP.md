# Native GLES engine-shader map

**Scope:** the engine's D3D8/D3D9 shader programs as they reach the GLES backend.
**Status:** RAW 05 implementation map. This is a source-level map, not a device capture.
**Classification:** A implemented and host-tested; B implemented but not device-tested;
C partial; D stub; E unsupported by design; F blocked on hardware validation.

The engine programs are not a second renderer. They are transcribed to HLSL by
`engineshader.cpp`, compiled to SPIR-V by glslang, translated to GLSL ES 3.10 by
SPIRV-Cross, and linked by the existing `GlesDevice9`/`GlesShaders` path. The
fixed-function GLSL generator remains the fallback for draws that do not name an
engine program.

## Program table

| Engine program | Kind | HLSL source | Actual call site | GLES status |
|---|---|---|---|---|
| `Trees.vso` | vertex | `write_tree_vertex` | `W3DTreeBuffer::render`; `W3DGrassBuffer` registers the same bytecode as `grass.vso` | B |
| `grass.vso` | vertex | `write_tree_vertex` | `W3DGrassBuffer::render` | B |
| `terrain.pso` | pixel | `write_multiply_chain` | `W3DShaderManager` terrain base pass | B |
| `terrainnoise.pso` | pixel | `write_multiply_chain` | `W3DShaderManager` terrain one-noise pass | B |
| `terrainnoise2.pso` | pixel | `write_multiply_chain` | `W3DShaderManager` terrain two-noise pass | B |
| `fterrain.pso` | pixel | `write_multiply_chain` | `W3DShaderManager` flat terrain base pass | B |
| `fterrain0.pso` | pixel | `write_multiply_chain` | `W3DShaderManager` flat terrain base-only pass | B |
| `fterrainnoise.pso` | pixel | `write_multiply_chain` | `W3DShaderManager` flat terrain one-noise pass | B |
| `fterrainnoise2.pso` | pixel | `write_multiply_chain` | `W3DShaderManager` flat terrain two-noise pass | B |
| `roadnoise2.pso` | pixel | `write_multiply_chain` | `W3DShaderManager` road double-noise pass | B |
| `monochrome.pso` | pixel | `write_monochrome` | `W3DShaderManager` black-and-white view | B |
| `trapezoid water ps.1.1` | pixel | `write_trapezoid_water` | `W3DWater` trapezoid draw | B |
| `river water ps.1.1` | pixel | `write_river_water` | `W3DWater` river draw | B |
| `water reflection ps.1.1` | pixel | `write_water_reflection` | `W3DWater` reflection pass | B |
| `trapezoid water foam ps.1.1` | pixel | `write_trapezoid_water_foam` (D3D11/SDL3), `write_trapezoid_water` on GLES | `W3DWater` trapezoid foam draw | C: GLES falls back to classic water; no scene-depth upload |
| `river water foam ps.1.1` | pixel | `write_river_water_foam` (D3D11/SDL3), `write_river_water` on GLES | `W3DWater` river foam draw | C: GLES falls back to classic water; no scene-depth upload |
| Modern trapezoid water | pixel | `write_modern_water` | `W3DWater` modern-water path | E: GLES refuses; modern water has no GLES upload |
| Modern river water | pixel | `write_modern_water` | `W3DWater` modern-water path | E: GLES refuses; modern water has no GLES upload |

`Trees` and `Grass` are the only engine vertex programs. A draw that names both an
engine vertex program and an engine pixel program is refused by `GlesDevice9`; the
engine does not use that pairing.

## GLES contract

- **Vertex block:** engine vertex programs read `EngineConstants`, a plain
  `float4 c[96]` bank. `GlesDevice9::Bind_Constants` uploads
  `VertexShaderConstants` unchanged at uniform block binding 0.
- **Pixel block:** engine pixel programs read only the fixed `CombinerConstants`
  prefix: `TextureFactor`, `FogColour`, `AlphaReference`. The GLES device uploads
  `SdlPixelConstants` (48 bytes) at binding 1. The D3D11-only normal-light,
  shadow, sky, smoke, headlight, blast-light and scene-depth fields are not
  declared on this target, so they are not left as zero-valued uniforms.
- **Textures:** the first four texture units are the engine program's `t0..t3`.
  `GlesShaders::Introspect` resolves `Texture0..3`; `GlesStageBindings` binds
  them in two phases. Sparse sampler locations are supported.
- **Flat shading:** a fixed vertex half with `D3DSHADE_FLAT` writes `flat` colour
  varyings. `EngineShader_Pixel_Program` marks its `Diffuse` and `Specular`
  inputs `nointerpolation` for that variant; the program key carries the flag.
- **Unsupported engine pixel inputs:** `TerrainRelight` is refused on GLES because
  it reads a terrain-height texture and `WorldFromClip`, neither of which the
  device uploads. Modern water is refused for the same class of reason. Foam
  programs fall back to their classic water transcription rather than sampling a
  missing scene depth.
- **Failure:** a refused program is cached as a refusal with its reason and never
  becomes a successful draw. `GlesDevice9` refuses the draw when
  `program.Program == 0`.
- **Reports:** each linked or refused program reports its engine vertex/pixel
  names, key, GL program id when linked, generate/translate/compile/link times,
  uniform-block sizes, active attribute count and refusal reason.

## Tests

- `run_gles_engine_shader_test.sh`: generates every GLES vertex/pixel program,
  checks the three-field pixel prefix, refuses terrain relight, writes a flat
  variant, and compiles all of them through glslang, SPIRV-Cross and
  glslangValidator. The flat variant is checked for a surviving `flat` qualifier.
- `run_gles_program_cache_test.sh`: verifies that the engine pixel key carries
  its pipeline and flat variant, and that the engine vertex key ignores the
  unused description.
- `run_gles_stage_bindings_test.sh`: verifies two-phase binding and sparse
  sampler locations.
- `SdlConstants.h`: compile-time offsets for `SdlVertexConstants`,
  `SdlPixelConstants` and `SdlEnginePixelConstants`.

Device validation remains **F** until an Adreno/Mali capture confirms the same
programs link and draw.
