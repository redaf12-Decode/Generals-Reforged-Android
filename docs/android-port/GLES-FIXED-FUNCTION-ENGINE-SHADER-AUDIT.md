# GLES: fixed-function and engine-shader interaction audit

RAW GLES-AUDIT-01. Read-only engineering audit of the two shader paths in the native OpenGL ES
backend of `GeneralsMD/Code/`, and of the state, resources, cache and fallback they share.

* Branch: `Kilo/dist-code-link-fix`
* Renderer under audit: the native GLES device (`GlesDevice9`) built when `ZH_RENDERER_GLES_ONLY`
  is set (`GeneralsMD/Code/CMakeLists.txt`, target `gles_backend`).
* API under the renderer: SDL3 window + EGL + OpenGL ES 3.1/3.2.
* Translation pipeline: HLSL -> SPIR-V (glslang) -> GLSL ES 3.10 (SPIRV-Cross), `sdl3shadercompile.cpp`.
* This document is an audit only. It changes no engine file, adds no shader, and performs no fix.
  The single commit that carries it is `docs(gles): audit fixed-function and engine shader
  interaction`.

Classification used throughout:

* **Confirmed** - proved from the source, or reproduced with the real code on the host.
* **Suspected** - a concrete, source-grounded risk whose trigger was not found in the shipped
  content or could not be exercised without a device.
* **Not Reproducible** - checked and found correct, or the suspected trigger cannot occur.

Severity:

* **P0** - rendering corruption, crash, or an invalid program/state used during play.
* **P1** - a confirmed defect in the path switch, or in terrain/unit rendering, or confirmed memory
  unsafety on a shared path.
* **P2** - incomplete state, fallback or cache handling.
* **P3** - organisation and diagnostics.

---

## 0. Method and evidence

1. Every claim below is tied to a file and function, with the selection condition quoted or
   paraphrased from the source.
2. The program-key size claim (section 8) was reproduced by compiling the *real*
   `GlesProgramKey.cpp` on the host with a small temporary driver, once against the shipped
   `MAXIMUM_BYTES = 288` and once against a temporary widened copy of the header. The widened run
   reports the length the builder intends to write; the shipped run shows the out-of-bounds write.
   The temporary driver is not committed (this is an audit phase).
3. No emulator and no phone were used. Host-only checks cannot prove GPU runtime state; section 13
   lists what still needs a device.
4. Existing host tests are listed in section 11; the tests needed to pin each proposed correction
   are listed per defect and summarised in section 14.

---

## 1. Architecture overview

The native GLES backend has **no legacy fixed-function GL pipeline**. There is no `glBegin`,
`glEnableClientState`, `glMatrixMode`, `glLight*`, `glTexEnv*` or `glFog*` in the backend. Both
paths are ordinary GLSL ES 3.10 programs compiled by the driver and bound with `glUseProgram`; what
differs is who writes the text and how it is keyed:

```
                 DrawCall (FVF, streams, RenderStates, Textures[], bound D3D shaders)
                                        |
                 PosixDevice9 (shared front end: state, transforms, lights,
                 material, streams, Build_Vertex_Description, Build_Combiner_Description,
                 Build_Constants)
                                        |
                              GlesDevice9::Gpu_Draw
                                        |
        +-------------------------------+--------------------------------+
        |                                                                |
  engineVertex / enginePixel set?                                  neither set
        |                                                                |
  Engine_Program_Of -> EngineShader_From_File                     Build_*_Description
        |                                                                |
  EngineShader_Vertex/Pixel_Program (HLSL)                        Gles_Fixed_Function_Vertex/Pixel_GLSL
        |                                                                |
  SDL3_Compile_HLSL_To_SPIRV -> SDL3_Translate_SPIRV_To_GLSL_ES    (GLSL ES text, no HLSL)
        |                                                                |
        +-------------------------------+--------------------------------+
                                        |
                       GlesShaders::Program(vertexEngine, vertex, pixelEngine, combiner)
                                        |
                       GlesProgramKey (binary) -> GlesProgramCache -> std::map<string, GlesProgram>
                                        |
                       State.UseProgram / Apply_State / Bind_Constants / Bind_Textures
                                        |
                       GlesState (one cache for every GL state change and binding)
                                        |
                                    glDraw*
```

Key facts proved from the source:

* `GlesDevice9` derives from `PosixDevice9` and overrides every GPU execution path
  (`GlesDevice9.h` class comment; `GlesDevice9::Gpu_Draw`, `Clear`, `Present`, `SetRenderTarget`,
  ...). The base `PosixDevice9::Gpu_Draw` is a stub under `ZH_RENDERER_GLES_ONLY`
  (`PosixDevice9Draw.cpp:1815-1819`, returns `D3DERR_NOTAVAILABLE`), so there is no second
  submission path inside the GLES build.
* `GlesDevice9` uses no `SDL_GPU`, no `SdlGpuFrame`, no `SdlProgramCache` and no Vulkan object
  (`GlesDevice9.h` header comment; `CMakeLists.txt` `gles_backend` source list). `sdl3shadercompile.cpp`
  compiles out the SDL_shadercross/MSL and SDL_GPU shader-creation functions under
  `ZH_RENDERER_GLES_ONLY` (`sdl3shadercompile.cpp:22,38,124,153,195`).
* The two paths therefore share: the D3D9 state machine, the description builders, the constant
  builders, the `GlesState` cache, the `GlesProgram` map/cache, the `GlesResources` registry, and
  the `GlesDevice9::Gpu_Draw` skeleton. They differ only in the GLSL text and the program identity.

---

## 2. Draw call dispatch flow

`IDirect3DDevice9` calls land in `PosixDevice9` (`DrawPrimitive`, `DrawIndexedPrimitive`,
`DrawPrimitiveUP`, `PosixDevice9Draw.cpp:859-904`) and are forwarded to the virtual
`Gpu_Draw(DrawCall)`, overridden by `GlesDevice9::Gpu_Draw` (`GlesDevice9.cpp:2292-2825`).

The selection is made inside `Gpu_Draw`, in this order:

1. **Topology and count**: `GlesPrimitiveOrder::GL_Mode`, `vertex_count`, `Size_To_GLsizei`
   (`2294-2318`). Unknown topology / overflow refused.
2. **State validation**: wireframe fill, user clip planes, `Validate_State`, `FVF == 0`
   (`2353-2368`).
3. **Bound D3D shaders -> engine program ids** (`2370-2382`):

   ```cpp
   int vertexEngine = ENGINE_SHADER_NONE, pixelEngine = ENGINE_SHADER_NONE;
   if (VertexShader != NULL && !Engine_Program_Of(VertexShader, "vertex", vertexEngine)) { ... }
   if (PixelShader   != NULL && !Engine_Program_Of(PixelShader,   "pixel",  pixelEngine))   { ... }
   if (vertexEngine != ENGINE_SHADER_NONE && pixelEngine != ENGINE_SHADER_NONE) { refuse }
   ```

   `Engine_Program_Of` (`PosixDevice9Draw.cpp:847-857`) resolves the bound shader's registered file
   name with `EngineShader_From_File`; a name with no transcription is refused by name.
4. **FVF -> vertex layout**: `GlesShaders::Vertex_Layout(FVF, layout, refusal)` (`2393-2397`).
5. **Descriptions** (`2399-2417`): `Build_Combiner_Description(combiner)` always;
   `Build_Vertex_Description(vertex, ...)` only when `vertexEngine == NONE`; `combiner.ShadowReceiving`
   forced false for an engine vertex half; `combiner.FlatShading` forced false for an engine vertex
   half (D3D9 ignores `D3DRS_SHADEMODE` with a vertex shader).
6. **Program choice** (`2423-2428`):

   ```cpp
   const GlesProgram &program = Shaders->Program(
       engineVertex ? vertexEngine : -1, vertex,
       enginePixel  ? pixelEngine  : -1, combiner);
   if (program.Program == 0) { Refuse("the shader: " + program.Refusal); return D3DERR_NOTAVAILABLE; }
   ```

7. **Constants** (`2433-2459`): build the vertex block only for a fixed vertex half; build the
   pixel block for either half; memoised by `GlesConstantMemo` against `Constants_Serial()`.
8. **Target, program, state, constants, textures, attributes, draw** (`2468-2750`).

### Answers to the mandatory dispatch questions

1. **How is engine shader vs fixed function chosen?**
   By whether a non-null D3D shader is bound on each stage *and* whether its registered name has a
   transcription (`Engine_Program_Of`). `vertexEngine >= 0` selects the engine vertex half; otherwise
   the fixed-function vertex generator. `pixelEngine >= 0` selects the engine pixel half; otherwise
   the fixed-function pixel generator. The decision is per half, not per draw.
2. **Can both paths run on one draw call?** Yes, by design: `fixed vertex + engine pixel` (terrain,
   water, roads, monochrome) and `engine vertex + fixed pixel` (trees, grass). What is refused is
   `engine vertex + engine pixel` (`2379-2382`), a pairing the engine does not make
   (`docs/gles/GLES-ENGINE-SHADER-MAP.md`). Both halves are always GLSL programs; there is no
   half-fixed, half-legacy GL pipeline.
3. **Does the engine fall back to fixed function after an engine shader fails?** No. The GLES device
   refuses the draw (`2425-2428`). It does not bind a fixed-function program as a substitute.
   `SetVertexShader`/`SetPixelShader` always return `D3D_OK` (`PosixDevice9.cpp:1113-1117,1165-1170`),
   so the engine's own fallback logic never sees a shader-set failure. See **GLES-FB-01**.
4. **Can an undeclared fallback happen?** No undeclared substitution was found. A refusal is named
   once and cached; the draw is dropped. There is no "draw as something close" branch. See
   **GLES-FB-01/02** for the consequence (silent drop, no retry).
5. **Can the device keep a previous shader after a draw-type change?** The bound GL program is
   `State.UseProgram(program.Program)` (`2475`); `GlesState` tracks the current program. A program
   refusal (`program.Program == 0`) returns before `UseProgram`; a later constant/texture refusal has
   already set the program, but issues no GL draw. The next accepted draw sets its own program and
   re-applies state, so no stale draw was found.
6. **Is the program choice consistent with the actual FVF and vertex declaration?** Yes for the
   shipped pairings: the fixed-function generator and `GlesShaders::Vertex_Layout` are derived from
   the same FVF; engine vertex programs get `[[vk::location(N)]]` by semantic that matches the same
   table (section 7). A residual mismatch for engine vertex programs that write fewer texture
   coordinates than the fixed pixel half reads is **GLES-VI-01** (Suspected).

---

## 3. Fixed-function flow

Source of truth: `GlesProgramText.cpp` (text) + `PosixDevice9::Build_Vertex_Description` /
`Build_Combiner_Description` (`PosixDevice9Draw.cpp:208-352`) + `Build_Constants`
(`PosixDevice9Draw.cpp:458`).

1. `Build_Vertex_Description` reads `FVF`, `D3DRS_LIGHTING`, `SPECULARENABLE`, `SHADEMODE`,
   `NORMALIZENORMALS`, `COLORVERTEX`, the four material sources, the enabled lights (packed to
   `MAXIMUM_VERTEX_LIGHTS`), the texture-stage coordinate index/transform flags, and fog state.
   With a pixel shader bound (`every_stage = PixelShader != NULL`) it keeps all four stages even when
   a stage's `COLOROP` is disabled, because the engine's programs sample those stages
   (`PosixDevice9Draw.cpp:317-336`).
2. `Build_Combiner_Description` reads the alpha test, fog, `SPECULARENABLE`, `SHADEMODE`, the texture
   stage cascade (colour/alpha op + three args, `TEXCOORDINDEX`, `TextureBound = Textures[i] != NULL`,
   `D3DTSS_CONSTANT`, `D3DTSS_RESULTARG`). It does **not** set the D3D11-only `ShadowReceiving`,
   `SmokeGlow`, `SoftParticle`, `DrawEffect`, `TeamGlow`, `FireLook`; on GLES those stay false/zero.
3. `Gles_Fixed_Function_Vertex_GLSL` emits: `VertexPipeline` std140 block; attributes at explicit
   locations 0 (position), 1 (normal), 8 (point size), 2 (diffuse), 3 (specular), 4..7 (texcoords);
   varyings `vDiffuse` (0), `vSpecular` (1), `vTexCoord0..3` (2..5), `vFog` (10); row-vector matrix
   product via `mul_rows`; D3D depth conversion `z = 2z - w`; vertex lighting with up to four lights;
   texture-coordinate generation; fog.
4. `Gles_Fixed_Function_Pixel_GLSL` emits: `CombinerConstants` std140 block (TextureFactor, FogColour,
   AlphaReference); the same varyings; one `sampler2D Texture%u` per `TextureBound` stage; the
   texture-stage cascade with per-stage clamping; optional specular add; fog; alpha test (`discard`).
5. Refusals are explicit (table fog, unsupported texcoord mode, >4 stages/lights, blend weights,
   alpha-to-coverage, terrain relight, sprite effects, unsupported comparisons). A refusal is a keyed
   answer, not a silent approximation.

The fixed-function pixel program **does** apply `D3DRS_SPECULARENABLE` (`GlesProgramText.cpp:701-703`).
This is correct: D3D9 applies the specular add around its *fixed-function* texture stages. It is a
difference from the engine pixel path that is **not a defect** (see section 10).

---

## 4. Engine shader flow

Source of truth: `engineshader.cpp` (HLSL text) + `sdl3shadercompile.cpp` (HLSL->SPIR-V->GLSL ES) +
`GlesShaders.cpp` (cache and compile).

1. `EngineShader_Vertex_Program(program, hlsl, VERTEX_SHADER_TARGET_GLES)` generates the D3D11 HLSL and
   runs `Shader_Retarget_GLES(hlsl, true)` (`engineshader.cpp:669-672`). Only `TREES` and `GRASS`
   produce a vertex program (`engineshader.cpp:674-684`).
2. `EngineShader_Pixel_Program(program, pipeline, hlsl, COMBINER_SHADER_TARGET_GLES, false, flat)`
   generates the HLSL, appends the alpha-test/fog pipeline (`CombinerShader_Append_Pixel_Pipeline`),
   marks colour inputs `nointerpolation` for a flat fixed vertex half, and runs
   `Shader_Retarget_GLES(hlsl, false)` (`engineshader.cpp:1712-1735`).
3. `Shader_Retarget_GLES` (`sdl3target.h:334-345`) only places **semantic locations** on the HLSL
   `Input`/`Output` members and swaps vertex colour BGRA. It deliberately does **not** apply the
   SDL-only register-space rewrite or `pair_samplers`.
4. `GlesShaders::Program` translates with `SDL3_Compile_HLSL_To_SPIRV` then
   `SDL3_Translate_SPIRV_To_GLSL_ES` (`GlesShaders.cpp:32-39,175-187`). The latter sets GLSL 3.10 ES,
   highp defaults, no Vulkan semantics, and `FIXUP_DEPTH_CONVENTION` for the vertex stage
   (`sdl3shadercompile.cpp:283-302`), so engine shaders and the fixed generator share the `[0,1]`
   depth convention.
5. Engine vertex programs read `cbuffer EngineConstants { float4 c[96]; }`; `Bind_Constants` uploads
   the raw `VertexShaderConstants` bank (`GlesDevice9.cpp:1970-1978`). Engine pixel programs read only
   the `CombinerConstants` prefix (TextureFactor, FogColour, AlphaReference) because the GLES target
   generates them with `shadows = false` (`engineshader.cpp:1720-1732`); `Bind_Constants` uploads the
   48-byte `SdlPixelConstants` prefix (`GlesDevice9.cpp:1980-1990`).
6. Engine pixel samplers are found by name after SPIRV-Cross combines image+sampler
   (`GlesShaders.cpp:371-388`); see **GLES-SM-01**.

---

## 5. Shared OpenGL state analysis

All GL state changes go through `GlesState` (`GlesState.h`, `GlesState.cpp`). A grep of
`Gles*.cpp` for direct state-changing `api.*` calls finds only `api.BindFramebuffer` at four sites,
each immediately followed by `State.Invalidate_Framebuffer()` or a corrective `State.BindFramebuffer`
(`GlesDevice9.cpp:2275,3336-3337,3656-3657`). `GlesResources` binds textures, buffers and
framebuffers through `State` (`GlesResources.cpp:487,518,539,578,654,928,1063,1066,1426,1441,1586,1619,1632,1668`).

`Apply_State` (`GlesDevice9.cpp:1730-1858`) sets, for both paths identically:

| State | Handling |
| --- | --- |
| Blend enable / factors / equations / colour | `State.BlendEnabled`, `BlendFuncSeparate`, `BlendEquationSeparate`, `BlendColor`; `BOTHSRCALPHA`/`BOTHINVSRCALPHA` mirrored to both factors |
| Depth test / func / mask | `State.DepthTest/DepthFunc/DepthMask`; `D3DZB_USEW` refused |
| Stencil (one- and two-sided) | `State.StencilTest/Func/Op/WriteMask` and the `*Separate` forms |
| Cull / front face | `Gles_Translate_Cull`, with `ReversedPrimitiveOrder` for flat draws |
| Dither | `State.Dither` (GLES defaults it on; D3D9 defaults it off) |
| Colour mask | `State.ColorMask`; bits outside the four D3D9 channels refused |
| Depth bias | `State.PolygonOffset` from `SLOPESCALEDEPTHBIAS`/`DEPTHBIAS` |
| Viewport / depth range / scissor | `State.Viewport/DepthRange/Scissor` through `Map_Target_Rect`/`Target_Rect_To_GL` |
| Program | `State.UseProgram` in `Gpu_Draw`, not `Apply_State` |
| Textures / samplers | `Bind_Textures` through `GlesStageBindings` |

The cache has three states per entry (unknown / enabled / disabled) and an unknown entry always
issues the call, so a fresh or lost context is configured rather than assumed (`GlesState.h` header
comment; `GlesState::Reset` at `GlesState.cpp:86-116`). `SamplerProgram` (the last program whose
sampler uniforms were set) is reset to 0 on context loss (`GlesDevice9.cpp:1066`), after the present
program (`3154`), and on reset (`3494`). No path-dependent state residue was found.

**Conclusion:** the two paths do not contaminate each other's GL state. Both ask for exactly the
state they need on every draw, through the same cache. A draw refused at program selection changes no
GL state; a draw refused later (constant or texture binding) has already set the program, the target
and the render state, but every one of those changes went through `GlesState`, so the next draw
re-applies what it needs. No GL draw is issued by a refused draw.

---

## 6. Uniform and texture binding analysis

**Uniforms.** There are no per-draw scalar uniform updates for constants: all matrices, lights,
material, fog and texture transforms travel in two std140 blocks (`VertexPipeline`/`EngineConstants`
at binding 0, `CombinerConstants` at binding 1). `Introspect` binds the blocks once at compile
(`GlesShaders.cpp:346-361`). `Bind_Constants` uploads a block only when its bytes changed or a
pending draw references it (`GlesDevice9.cpp:869-929`). Sampler uniforms (`Texture0..15` or the
SPIRV-Cross combined name) are set once per program change to the unit index
(`GlesDevice9.cpp:2474-2485`).

**Texture units.** `Bind_Textures` is two-phase (`GlesDevice9.cpp:2051-2103`):
phase A resolves every active stage (which may create/upload a texture and bind unit 0) and records
it in `GlesStageBindings`; phase B binds every recorded unit, then applies sampler objects. This is
what prevents an upload for stage N from stealing unit 0 from stage 0 (`GlesStageBindings.h`,
`gles_stage_bindings_test.cpp`).

* Fixed-function: a sampler exists only for `TextureBound` stages, and `TextureBound` is
  `Textures[i] != NULL` in the same draw (`PosixDevice9Draw.cpp:260`), so a declared fixed sampler
  always has a texture.
* Engine pixel: every sampler the text names is recorded; an empty stage is replaced by a 1x1 white
  texture (`Gles_Sampled_Texture`, `GlesStageBindings.h:35-38`; `GlesDevice9.cpp:2063-2070`), matching
  D3D9's opaque-white sample.
* Sampler objects are shared per filter/wrap combination (`GlesState::TextureParameters`,
  `GlesState.cpp:606-692`); `Clear_Sampler` unbinds the sampler for an empty stage so the previous
  draw's sampler cannot leak.
* Stale units: a stage the current program does not sample is not touched; it is not read, so it is
  harmless. A stage the current program does sample but the draw left empty is explicitly recorded
  with name 0 and unbound.

**Residual risk.** The engine-pixel sampler-to-stage mapping is derived from the *last run of digits*
in the SPIRV-Cross combined name (`sampler_stage`, `GlesShaders.cpp:44-57`). That is the sampler
register, not the texture register. The generators currently pair `TextureN`/`SamplerN`, so the two
agree; a program that reads `Texture4` through `Sampler0` would bind `Textures[0]` while the shader
samples image 4. The SDL path rewrites exactly this case with `pair_samplers` (`sdl3target.h:190-233`);
the GLES path does not. **GLES-SM-01** (Suspected).

---

## 7. Vertex input compatibility

The attribute location table is shared by construction:

| Semantic | `GlesShaders::Vertex_Layout` (FVF) | `GlesProgramText` declaration | `SDL3_Attribute_Location` (engine HLSL) |
| --- | --- | --- | --- |
| position | 0, 3 or 4 floats | `aPosition` loc 0 | `POSITION` -> 0 |
| normal | 1, 3 floats | `aNormal` loc 1 | `NORMAL` -> 1 |
| diffuse | 2, 4 normalised bytes | `aDiffuse` loc 2 | `COLOR0` -> 2 |
| specular | 3, 4 normalised bytes | `aSpecular` loc 3 | `COLOR1` -> 3 |
| texcoord n | 4+n, width from FVF | `aTexCoordN` loc 4+n | `TEXCOORDn` -> 4+n |
| point size | 8, 1 float | `aPointSize` loc 8 | (not used) |

The varying location table is also shared:

| Semantic | `GlesProgramText` output/input | `SDL3_Varying_Location` (engine HLSL) |
| --- | --- | --- |
| diffuse | loc 0 | `COLOR0` -> 0 |
| specular | loc 1 | `COLOR1` -> 1 |
| texcoord n | loc 2+n | `TEXCOORDn` -> 2+n |
| fog | loc 10 | `FOG` -> 10 |

The draw path binds attributes from `GlesShaders::Vertex_Layout(FVF)` only
(`GlesDevice9.cpp:2611-2616`), never from `GlesProgram::AttributeLocation`. Engine vertex programs
therefore rely entirely on the `[[vk::location]]` rewrite, which uses the same table. This is why a
fixed vertex half and an engine pixel half link, and why an engine vertex half and a fixed pixel half
link.

Checks against the FVFs named in the mission:

* **FVF 0x242** (`XYZ | DIFFUSE | TEX2`, 32 bytes): pos 0, diffuse 2, texcoord0/1 at 4/5, stride 32.
* **FVF 0x252** (`XYZ | NORMAL | DIFFUSE | TEX2`, 44 bytes): adds normal at 1, stride 44. These are
  the two `HeightMap` streams (`gles_terrain_render_test.cpp:207-208`).
* **Trees / grass** (`DX8_FVF_XYZNDUV1`, 36 bytes): position 0, `Sway : NORMAL` 1, diffuse 2,
  texcoord0 4. The tree HLSL declares exactly these four (`engineshader.cpp:194-201`).
* **UI** (`XYZRHW`): position 0 as `vec4`; the fixed vertex generator takes the pretransformed
  branch and does not read a normal (`GlesProgramText.cpp:293,334-344`).
* **Animated units**: fixed vertex, FVF-dependent; the same layout rules apply.

Stride: `Gpu_Draw` refuses `stride < layout.Stride` (`GlesDevice9.cpp:2520-2527`) and otherwise uses
the stream stride with the layout's per-attribute offsets, so padded streams are read correctly.

**Residual risk.** An engine vertex program writes only the varyings it declares. `write_trees`
writes `TexCoord0`, `TexCoord1` and `Fog` only (`engineshader.cpp:225-232`), while the fixed pixel
generator always declares and may read `vTexCoord0..3` for a combiner with 3+ stages
(`GlesProgramText.cpp:315-317,622-625`). The pair still links (the extra fragment inputs are
undefined), but stages 2/3 would read undefined values. Current tree/grass materials use at most two
stages, so this is not reproduced. **GLES-VI-01** (Suspected).

---

## 8. Program cache analysis

`GlesShaders::Program` is the single entry point for both paths (`GlesShaders.cpp:97-215`). Its
identity is `GlesProgramKey`, built field by field (`GlesProgramKey.cpp:227-253`):

* a 2-bit kind (fixed/fixed, engine/fixed, fixed/engine, engine/engine);
* for a fixed vertex half, every field `Gles_Fixed_Function_Vertex_GLSL` reads;
* for an engine vertex half, the engine program id alone;
* for a fixed pixel half, every field `Gles_Fixed_Function_Pixel_GLSL` reads;
* for an engine pixel half, the engine program id, the flat flag, and the pixel-pipeline fields
  written into the text.

The key is a **superset** of what the generators read (for example, the vertex material sources are
written whenever `COLORVERTEX` is on, and the string key writes them even when it is off). Over-
distinguishing costs a cache miss, never a wrong program. The string key in front of the `std::map`
(`Gles_Vertex_Text_Key`, `Gles_Combiner_Text_Key`, `GlesShaders.cpp:121-138`) carries the same
fields plus the GLES-only suffixes; a binary-key miss can therefore never return a program whose
text differs.

`GlesProgramCache` is open addressing over a growable table; it stores pointers to `std::map` nodes,
which are stable across insertions (`GlesProgramCache.h`). `Release_All` clears both
(`GlesShaders.cpp:85-95`). A refused program is stored as `Program == 0` with its reason and is
returned from the cache thereafter (`GlesShaders.cpp:189-208,277-292`).

### Confirmed defect: the key buffer is smaller than the key

`GlesProgramKey::MAXIMUM_BYTES` is **288** (`GlesProgramKey.h:43-48`), and the comment claims "a
maximal fixed-function pair writes well under the 288-byte limit". `put_u32` writes four bytes at
`Bytes + Length` with **no bounds check** (`GlesProgramKey.cpp:29-38`).

Reproduced with the real `GlesProgramKey.cpp`:

| Description | Intended key length |
| --- | --- |
| unlit, 1 combiner stage | 160 |
| lit, 2 combiner stages, 1 light, colour vertex, fog | 248 |
| lit, 2 combiner stages, 4 lights | 260 |
| lit, 3 combiner stages, 1 light, colour vertex, fog | **300** |
| lit, 3 combiner stages, 4 lights | **312** |
| unlit, 4 combiner stages | **316** |
| lit, 4 combiner stages | **352** |
| maximal (4 lights, 4 vertex stages, 4 combiner stages, all flags) | **364** |

Against the shipped 288-byte buffer, the 3- and 4-stage descriptions write at offset 288, which is
the `Length` field itself; the builder then continues from the corrupted length and overwrites early
bytes. Observed final `Length` values: 13 (3-stage lit), 65 (4-stage lit). Because `Hash` is
accumulated from the values rather than the bytes, the cache still distinguishes descriptions by
hash in practice, but the key bytes are truncated and the write is out of bounds. For a 4-stage
description whose field at offset 288 happens to hold a value near 288, the corrupted `Length` can
march into `Hash` and past the struct. **GLES-PK-01**.

---

## 9. Fallback and error handling

| Failure | Behaviour | Classification |
| --- | --- | --- |
| Engine shader with no registered name / no transcription | `Engine_Program_Of` refuses; draw returns `D3DERR_NOTAVAILABLE`; reason logged once | Confirmed, correct (fail closed) |
| HLSL translation failure | `GlesShaders::Program` caches a refusal; draw refused | Confirmed |
| GLSL compile failure | `Compile_Stage` returns the driver log; program cached as a refusal; draw refused | Confirmed |
| Link failure | `Make` deletes the program, caches the refusal; draw refused | Confirmed |
| Unsupported fixed-function state | Generator refuses with a reason; draw refused | Confirmed |
| Unsupported texture format | `Bind_Textures` / `Resources->Texture` refuses; draw refused | Confirmed |
| Missing uniform | `Introspect` records `-1`; `Bind_Constants` uploads only declared blocks; no crash | Confirmed |
| Missing attribute | `Vertex_Layout` is FVF-driven; an FVF the generator cannot lay out is refused | Confirmed |
| Unsupported render state | `Validate_State` refuses (wireframe, clip planes, point sprites, sRGB write, clipping off, last pixel off, w-buffer) | Confirmed |

No path uses a stale program on refusal, and no path silently substitutes a different program. The
two gaps are:

* **GLES-FB-01 (P2, Confirmed behaviour / Suspected impact).** A refused engine program drops the
  draw; there is no functionally equivalent fixed-function fallback. For the shipped content this is
  mostly masked because `PosixWaterGpuAvailable()`/`Supports_Per_Pixel_Lighting()` answer false when
  `Get_Gpu() == NULL` (GLES), so the engine selects classic water and disables the D3D11-only
  effects. But `SetVertexShader`/`SetPixelShader` always return `D3D_OK`
  (`PosixDevice9.cpp:1113-1117,1165-1170`), so if a driver refuses a generated program, the engine
  has no signal and the geometry silently disappears.
* **GLES-FB-02 (P2, Confirmed).** A refusal is cached for the session. A transient failure (driver
  out of memory, a lost context that reuses the cache) is never retried. There is no distinction
  between "unsupported" (permanent) and "failed this time" (transient).

---

## 10. Terrain and scene compatibility

| Scene | Vertex half | Pixel half | Notes |
| --- | --- | --- | --- |
| Terrain (`HeightMap`, FVF 0x242/0x252) | fixed function | engine pixel (`terrain.pso`, `terrainnoise*.pso`, `fterrain*`) | 2–3 texture stages; `every_stage` keeps all stage coordinates |
| Roads | fixed function | engine pixel (`roadnoise2.pso`) | stage 2 noise |
| Water (classic) | fixed function | engine pixel (`trapezoid`/`river`/`reflection`) | 4 stages; modern water and foam are refused and fall back to classic |
| Units / static objects | fixed function | fixed function | lighting, fog, alpha test, specular add |
| Trees / grass | engine vertex (`trees.vso`/`grass.vso`) | fixed function | sway, unfogged |
| Particles | fixed function | fixed function | soft particles / fire look are D3D11-only and gated off |
| UI | fixed function (`XYZRHW`) | fixed function | pretransformed path |
| Sun shadow / post / hazard cloud | not reached on GLES | not reached | `Get_Gpu() == NULL` gates them |

Differences that are **not** defects:

* **Specular add**: the fixed pixel program applies `D3DRS_SPECULARENABLE`
  (`GlesProgramText.cpp:701-703`); the engine pixel program does not (`write_engine_pixel_program`
  never sees `CombinerDescription::SpecularAdd`). This is correct: D3D9 applies the specular add
  around its *fixed-function* stages, and a bound pixel shader replaces it. The engine pixel
  program is the transcription of the bound shader.
* **Modern water / foam / sun shadow / soft particles / hazard cloud / shore overlay**: not carried
  by the GLES device and explicitly refused, with the engine gated onto the classic path.
* **Alpha-to-coverage**: refused by the fixed pixel generator and implemented (as a `fwidth`
  coverage trick) by the engine pixel generator. `Build_Combiner_Description` never sets
  `AlphaToCoverage` on GLES, so neither path is reached with it. See **GLES-AT-01** (Not
  Reproducible).

No confirmed terrain/unit/water/UI rendering defect was found that is caused by the interaction of
the two paths. The confirmed defect in this area is the program-key buffer (**GLES-PK-01**), which is
reachable only by a fixed-function draw with three or more combiner stages; terrain and water use
engine pixel programs, so their keys are small.

---

## 11. Existing test coverage

The CI host suite is `GeneralsMD/Code/Tests/run_gles_suite.sh`, which runs 23 `run_gles_*_test.sh`
scripts. Relevant to this audit:

| Test | What it pins |
| --- | --- |
| `gles_state_test.cpp` | the state cache issues/suppresses each GL call, unknown entries issue, reset forgets |
| `gles_stage_bindings_test.cpp` | two-phase texture binding; an upload cannot steal unit 0 |
| `gles_program_cache_test.cpp` | key field coverage, no padding in the key, cache growth, refusal stays refused |
| `gles_engine_shader_test.cpp` | engine HLSL carries `[[vk::location]]` 0/1/2/4/10, no SDL register spaces, flat `nointerpolation`, terrain relight refused |
| `gles_terrain_render_test.cpp` | terrain FVF 0x242/0x252 layouts, indexed ranges, base vertex, primitive order |
| `gles_texcoord_test.cpp` | texture-coordinate set widths and offsets |
| `gles_constant_cache_test.cpp` | the constant memo invalidates on the serial |
| `gles_validation_test.cpp` | twelve scenes through the shipping decision code, with 2D reference images |
| `gles_draw_path_cost_test.cpp` | the per-draw CPU costs (stage text, clock reads, attribute mask) |
| `gles_integration_test`, `gles_texture_test`, `gles_surface_test`, `gles_buffer_test`, ... | the resource and surface rules |

Gaps found:

1. `gles_program_cache_test.cpp` checks `first.Length <= MAXIMUM_BYTES` only for its "realistic pair"
   (248 bytes); it does not construct the maximal or a 3-stage description. It therefore misses
   **GLES-PK-01**.
2. No host test pairs a `trees.vso` engine vertex half with a fixed pixel half that has more than
   two stages (**GLES-VI-01**).
3. No host test translates an engine pixel program whose texture and sampler registers differ
   (**GLES-SM-01**); the existing engine shader test stops at the HLSL text.
4. No test exercises a driver compile/link refusal followed by a retry (**GLES-FB-02**).
5. `gles_engine_shader_test.cpp` generates HLSL only; it does not run glslang/SPIRV-Cross (those are
   checked by `run_gles_*` scripts that invoke `glslangValidator`/`spirv-cross` directly).

---

## 12. Confirmed defects

### GLES-PK-01 - program key buffer is smaller than the key (P1)

* **File/function**: `GlesProgramKey.h:43-48` (`MAXIMUM_BYTES = 288`), `GlesProgramKey.cpp:29-38`
  (`put_u32`, no bounds check), `GlesShaders.cpp:108` (`GlesProgramKey identity;` on the stack).
* **Evidence**: the real builder, compiled on the host, needs **300** bytes for a lit 3-stage
  fixed-function draw and **364** for the maximal description. Against 288 it writes at offset 288
  (the `Length` field) and continues from the corrupted length; observed final `Length` 13 and 65.
  A 4-stage description whose field at offset 288 is near 288 can continue into `Hash` and past the
  struct.
* **Reproduction**: build a `VertexPipelineDescription` with `LightingEnabled`, a normal, colour
  vertex, one light and fog, and a `CombinerDescription` with `StageCount = 3` and an alpha test;
  call `Gles_Program_Key(key, -1, vertex, -1, combiner)`.
* **Expected**: the key fits `Bytes[MAXIMUM_BYTES]`, `Length` equals the number of bytes written, and
  no write is out of bounds.
* **Actual**: bytes are written past `Bytes` into `Length`/`Hash`; `Length` is truncated; the key is
  not the intended byte sequence.
* **Classification**: Confirmed (reproduced with the real code).
* **Proposed correction**: add a bounds check/assert in `put_u32` (refuse or clamp the key), raise
  `MAXIMUM_BYTES` to at least the true maximum (compute it, or use 368 with a static assertion), and
  add a host test with the maximal and 3-stage descriptions.
* **Test needed**: extend `gles_program_cache_test.cpp` with a maximal fixed/fixed description and a
  lit 3-stage description, asserting `Length <= MAXIMUM_BYTES` and that two descriptions differing in
  a late field produce different keys.

### GLES-FB-01 - a refused engine program silently drops the draw; no fallback (P2, Fixed)

* **File/function**: `PosixDevice9.cpp:1113-1117,1165-1170` (`SetVertexShader`/`SetPixelShader`
  always `D3D_OK`), `GlesDevice9.cpp:2425-2428` (refusal), `PosixDevice9Draw.cpp:847-857`
  (`Engine_Program_Of`).
* **Evidence**: the device refuses the draw and returns `D3DERR_NOTAVAILABLE`; the engine's shader
  fallback keys on the `Set*Shader` result, which never fails.
* **Reproduction**: register a vertex shader whose name has no transcription, bind it, draw. The
  draw is refused and logged; the engine sees `D3D_OK` from `SetVertexShader`.
* **Expected**: either a functionally equivalent fixed-function fallback, or a failure the engine can
  act on.
* **Actual**: silent drop (one stderr line), no engine-visible failure.
* **Classification**: Confirmed behaviour; impact Suspected (needs a driver that refuses a generated
  program, or a future shader without a transcription).
* **Repair (RAW GLES-FIX-02)**: fixed in `fix(gles): handle engine shader failures safely`.  The
  setter return is deliberately **not** changed: `DX8CALL` discards it, and `DX8_ErrorCode` asserts
  in debug, so an error there would abort the engine rather than inform it.  The device instead
  classifies every refusal, records it once, and exposes it through
  `GlesDevice9::Last_Shader_Failure()`.  The draw is still refused and is never replaced by the
  fixed-function program; see section 17 for the classification, the fallback gate and the tests.
* **Original proposal (superseded)**: surface the failure at bind time (`SetVertexShader`/`SetPixelShader`
  return `D3DERR_NOTAVAILABLE` when `EngineShader_From_File(name) == NONE` or when the GLES
  transcription does not exist), so `W3DShaderManager` can choose a classic path; keep the draw-time
  refusal as the last line of defence.  Rejected in the repair: `DX8CALL` discards the result and
  `DX8_ErrorCode` asserts in debug, so the error would not reach `W3DShaderManager`.
* **Test added**: `gles_shader_failure_test.cpp` / `run_gles_shader_failure_test.sh` (73 checks)
  pins the classification, the bounded line and the fallback gate; the runner also source-asserts
  that the device records the failure and refuses the draw without asking for a second program.

### GLES-FB-02 - a refusal is cached for the session; no retry (P2)

* **File/function**: `GlesShaders.cpp:189-208` (translation/generation refusal), `277-292`
  (compile/link refusal).
* **Evidence**: the refusal is inserted into `Programs` and `Quick` and returned for every later
  draw; there is no retry counter or transient/permanent distinction.
* **Reproduction**: force a compile failure once, then draw again; the second draw reads the cached
  refusal.
* **Expected**: an unsupported state is permanent; a transient driver failure (out of memory, context
  churn) can be retried with a bounded budget.
* **Actual**: permanent for the session.
* **Classification**: Confirmed.
* **Proposed correction**: classify the refusal (translation/generation = permanent; compile/link =
  retryable) and add a small retry budget, or clear compile/link refusals on context change.
* **Test needed**: a host test of the refusal policy (permanent stays, retryable retries).

### GLES-RP-01 - engine vertex attribute report is misleading (P3)

* **File/function**: `GlesShaders.cpp:389-400`.
* **Evidence**: `AttributeLocation[]` is filled by `GetAttribLocation` for the fixed-function names
  `aPosition`/`aNormal`/...; an engine vertex program's SPIRV-Cross names are different, so every
  entry is `-1` even though the program uses locations 0/1/2/4.
* **Reproduction**: link `trees.vso` and read the program log.
* **Expected**: the report names the locations the program actually uses.
* **Actual**: `-1` for every attribute.
* **Classification**: Confirmed (diagnostic only; `AttributeLocation` is not used for binding).
* **Proposed correction**: report the layout's locations, or query the SPIRV-Cross names.
* **Test needed**: assert the engine vertex program report lists 0/1/2/4.

### GLES-DC-01 - no structured per-draw diagnostic record (P3)

* **File/function**: `GlesMilestones.*`, `GlesDiagnostics.*`, `GlesProfiler.h`.
* **Evidence**: existing diagnostics are one-shot milestones and `ZH_GLES_DUMP_PROGRAMS`; there is no
  per-draw record with frame/draw id, path, key, FVF, program id, units, state snapshot and refusal.
* **Classification**: Confirmed (feature gap, not a rendering defect).
* **Proposed correction**: an opt-in `ZH_GLES_TRACE_DRAW` record (section 15), rate-limited and
  compiled to a cheap branch in release.
* **Test needed**: a host test of the record formatter.

---

## 13. Suspected risks requiring device validation

### GLES-SM-01 - engine pixel sampler stage derived from the combined name (P2, Suspected)

* **File/function**: `GlesShaders.cpp:44-57` (`sampler_stage`), `363-388` (`Introspect`);
  `sdl3target.h:190-233` (`pair_samplers`, SDL only), `334-345` (`Shader_Retarget_GLES`).
* **Evidence**: the GLES path combines image+sampler by binding and takes the *last* digit run of the
  combined name as the stage. If a texture `tN` is read through sampler `sM` (N != M), the device
  binds `Textures[M]` and `SamplerStates[M]`, while the shader reads image N. The SDL path rewrites
  this case; GLES relies on the generator pairing `tN`/`sN`.
* **Why suspected, not confirmed**: every current generator emits `TextureN`/`SamplerN` with the same
  N (`write_pixel_preamble`, `write_modern_water`), so no shipped program triggers it.
* **Proposed correction**: apply the same `pair_samplers`/explicit slot mapping as the SDL path, or
  read the texture binding from the SPIR-V decorations and bind `Textures[textureStage]` with
  `SamplerStates[samplerStage]`.
* **Test needed**: translate a program that reads `Texture4` through `Sampler0` and assert the bound
  units (requires glslang/spirv-cross in the host suite).
* **Device validation**: capture the program's active uniforms on an Adreno/Mali and compare the
  stage number to the texture register.

### GLES-VI-01 - engine vertex program writes fewer texcoords than the fixed pixel half reads (P2, Fixed)

* **File/function**: `engineshader.cpp:225-233` (`write_trees` writes `TexCoord0/1` and
  `write_unused_coordinates` fills `TexCoord2/3` with zero), `GlesProgramText.cpp:315-317` (fixed
  vertex always writes four), `GlesProgramText.cpp:622-625` (fixed pixel always declares four),
  `GlesShaders.cpp` (`GlesShaders::Program`).
* **Evidence**: an engine vertex half that writes two meaningful coordinates paired with a fixed
  pixel half that reads `vTexCoord2/3` links, but stages 2/3 sample `(0, 0)` instead of the
  material's coordinate.  The audit's earlier "undefined varyings" wording is corrected: the
  engine transcription zeroes the unused coordinates, so the link is defined, but the sample is
  still wrong.
* **Why it matters**: tree/grass materials use at most two stages today, so no shipped draw is
  affected; a future 3+ stage material would draw with a constant sample.
* **Repair**: `GlesShaders::Program` now refuses an engine vertex + fixed pixel pair when the
  combiner's stage count exceeds the number of coordinates the engine vertex program writes
  (`engine_vertex_texcoords`: trees/grass 2, anything else four).  The refusal is a
  `GENERATE`/`PIXEL` refusal, so it is classified and recorded by the same path as a failed engine
  program.  It does not change `GlesProgramText.cpp`, `engineshader.cpp`, the FVF or the vertex
  layout.
* **Test**: `gles_shader_failure_test.cpp` checks the gate at 0/1, 2/2, 2/3, 2/4 and 4/4;
  `run_gles_shader_failure_test.sh` source-asserts the `GlesShaders.cpp` guard and the trees/grass
  table.  A real `trees.vso` + 3-stage combiner needs a GL context to compile and link, so it is
  covered by the source assertion rather than a host GPU test.

### GLES-AT-01 - alpha-to-coverage differs between the paths (P3, Not Reproducible)

* **File/function**: `GlesProgramText.cpp:580-582` (fixed pixel refuses), `ffshader.cpp:204-208`
  (`alpha_to_coverage`), `engineshader.cpp` (engine pixel implements it with `fwidth`).
* **Why not reproducible**: `Build_Combiner_Description` never sets `AlphaToCoverage` on GLES, and
  the surfaces are single-sampled; the GL state `GL_SAMPLE_ALPHA_TO_COVERAGE` is never enabled.
* **Proposed correction**: if the flag is ever enabled on GLES, refuse it on both paths or enable
  MSAA + `GL_SAMPLE_ALPHA_TO_COVERAGE` for both.

### Constant-memo staleness - Not Reproducible

`GlesConstantMemo` is invalidated by `Touch_Constants()` in every setter that feeds
`Build_Constants` (`PosixDevice9.cpp:815,838,877,889,902,923`; `PosixDevice9Lighting.cpp:44`;
`PosixDevice9SunShadow.cpp:102,133`). No stale-constant path was found.

### Stale program / stale state after a refusal - Not Reproducible

A refusal returns before `UseProgram` and before any draw; no stale program or state was found
(section 2, question 5).

### Framebuffer contamination during texture upload - Not Reproducible

`GlesResources::Texture` binds unit 0 only; `Framebuffer()` restores 0 but `Bind_Target` re-binds the
target immediately afterwards (`GlesDevice9.cpp:1365-1440`; `GlesResources.cpp:1041-1075,1408-1441`).
Phase A of `Bind_Textures` does not bind framebuffers.

---

## 14. Recommended fixes ordered by priority

1. **P1 - GLES-PK-01 (fixed in `33f4d7a`)**: bound-check `put_u32`, raise `MAXIMUM_BYTES` to the
   true maximum (>= 368), add a static assertion and a host test with the maximal and 3-stage
   descriptions. This is the only confirmed memory-safety defect found and it is on the hot, shared
   program-key path.
2. **P2 - GLES-FB-01 (fixed; see section 17)**: classify and record a failed engine program at bind
   and draw time and expose the record; do not return an error from the setter (`DX8CALL` discards
   it and `DX8_ErrorCode` asserts in debug). Keep the draw-time refusal, and never replace the
   program with an unproven Fixed Function one.
3. **P2 - GLES-FB-02**: distinguish permanent from retryable program refusals and add a bounded retry
   (or clear compile/link refusals on context change).
4. **P2 - GLES-SM-01**: align the GLES sampler-stage mapping with the SDL path (`pair_samplers` or
   SPIR-V texture/sampler decorations), and add the mismatched-register host test.
5. **P2 - GLES-VI-01**: fixed - `GlesShaders::Program` refuses a fixed pixel cascade with more
   stages than the engine vertex program writes (trees/grass: two).
6. **P3 - GLES-RP-01**: report the engine vertex program's real attribute locations.
7. **P3 - GLES-DC-01**: add the opt-in structured draw record (section 15).
8. **P3 - GLES-AT-01**: document or unify the alpha-to-coverage rule before it becomes reachable.

GLES-PK-01, GLES-FB-01 and GLES-VI-01 were fixed in the follow-up phases; the rest remain open.

---

## 15. Proposed diagnostic record (opt-in, no release cost)

A single opt-in record per draw, emitted only while `ZH_GLES_TRACE_DRAW` is set (or a bounded
ring-buffer snapshot on a milestone), compiled to one predictable branch in release:

```
GLES_DRAW frame=<n> draw=<n> path=<FIXED_FUNCTION|ENGINE_VERTEX|ENGINE_PIXEL|ENGINE_VERTEX+FIXED_PIXEL>
  key=<program key> program=<gl id> fvf=0x<fvf> layout=<attribute locations/strides/offsets>
  units=[0:t<name> s<sampler>, ...] state=<blend,depth,stencil,cull,scissor,viewport,colourmask>
  status=<OK|REFUSED|FALLBACK> reason=<refusal>
```

Suggested fields, matching the mission:

* `frame` - frame id (`Current_Frame()`).
* `draw` - draw index within the frame (`FrameWork.Draws`).
* `path` - `FIXED_FUNCTION` / `ENGINE_SHADER` (and which half).
* `key` - `GlesProgram::Key`.
* `fvf` / `layout` - FVF and the `GlesShaders::Layout` attributes (location, components, type,
  normalised, offset, stride).
* `program` - `GlesProgram::Program` (the GL name).
* `units` - each `GlesStageBindings` stage: unit, texture name, sampler object.
* `state` - a compact snapshot of the `GlesState` values that affect the draw.
* `status` / `reason` - `OK`, `REFUSED` (with `Refuse()`'s reason), or a documented fallback.

The existing `GlesMilestones` one-shot lines and `ZH_GLES_DUMP_PROGRAMS` remain the low-noise
default; the record is for a single capture, not a release log.

---

## 16. Verification and CI

This section records the verification of the audit itself. The audit changes no engine file, so the
host suite and both native builds are expected to be unchanged.

* Branch: `Kilo/dist-code-link-fix`.
* Commit SHA tested: `25c42e3` (`docs(gles): audit fixed-function and engine shader interaction`).
* GitHub Actions run: **47825137811**, workflow **Build Android APK**
  (`.github/workflows/build-android.yml`), `push` event, overall `success`.
* Job results:

  | Job | Result |
  | --- | --- |
  | Validate configuration | success |
  | Host tests (backend-independent) | success |
  | Configure, Build and Package VULKAN (arm64-v8a) | success |
  | Configure, Build and Package GLES (arm64-v8a) | success |
  | Build Summary | success |
  | Publish GitHub Release | skipped (no release requested) |

* Tests actually executed by the `host-tests` job:
  `run_gles_suite.sh` (all 23 `run_gles_*_test.sh` scripts, including `run_gles_state_test.sh`,
  `run_gles_stage_bindings_test.sh`, `run_gles_program_cache_test.sh`,
  `run_gles_engine_shader_test.sh`, `run_gles_terrain_render_test.sh`,
  `run_gles_constant_cache_test.sh`, `run_gles_validation_test.sh`),
  `run_android_storage_tests.sh`, `run_android_vulkan_probe_tests.sh`, `test_build_jobs.sh`,
  `test_validate_android_apk.sh`, `test_ci_invariants.sh`.
* Native work actually executed: configure + compile + ELF verification + APK packaging for both
  `VULKAN` and `GLES`, `arm64-v8a`, API 34.
* Not executed: any on-device GPU runtime (no phone, no emulator), a dedicated test for
  **GLES-PK-01** (the audit adds no test; it is proposed in section 14), a driver compile/link of a
  deliberately bad program, and the mismatched-register sampler case (**GLES-SM-01**).
* The key-size measurement in section 8 was made on the host by compiling the real
  `GlesProgramKey.cpp` twice (shipped 288-byte buffer and a temporary widened copy); it is not part
  of the committed suite.
* This verification addendum is a docs-only change on top of `25c42e3`; the tree the CI built is the
  audit report, and the addendum records its results.

---

## 17. GLES-FB-01 repair: safe engine-shader failure handling

This section records the RAW GLES-FIX-02 repair.  It changes only the GLES failure-handling path;
shader selection, the Fixed Function generator, the Engine Shader translator, the FVF/vertex
layouts and the Vulkan backend are untouched.

### 17.1 What was wrong, restated from the source

The audit's GLES-FB-01 was two facts:

1. `PosixDevice9::SetVertexShader`/`SetPixelShader` always return `D3D_OK`.  That is not a bug on
   its own - the engine's `DX8CALL` macro discards the result, and in a debug build
   `DX8_ErrorCode` reaches `Log_DX8_ErrorCode`, which does `WWASSERT(0)`.  Returning an error from
   the setter would therefore **assert in debug and be ignored in release**, not inform the engine.
2. The device already refuses the draw (`D3DERR_NOTAVAILABLE`) when an engine program has no
   transcription, fails to translate, or is refused by the driver, but the refusal was a free-text
   `Refuse_Draw` line and the draw result is discarded by `DX8CALL`.  Nothing classified the
   failure, and a test or a future engine integration had no place to read it.

The correct repair is therefore not a setter error.  It is a classified, deduplicated, queryable
record at the two points the device actually knows the answer: binding (the shader name) and the
draw (the program build).

### 17.2 Files and functions changed

| File | Change |
| --- | --- |
| `GlesShaderFailure.h` / `.cpp` (new) | The pure classification: `GlesProgramRefusalPhase`, `GlesShaderStatus`, `GlesShaderStage`, `GlesShaderFailure`, the bounded `Gles_Shader_Failure_Line`, the program id, the fallback gate and the deduplicating `GlesShaderFailureLog`. |
| `GlesShaders.h` | `GlesProgram` carries `RefusalPhase` and `RefusalStage`; includes the new header. |
| `GlesShaders.cpp` | `Program`/`Make` set the phase and stage where the refusal happens (`KEY`, `GENERATE`, `TRANSLATE`, `COMPILE`, `LINK`, `POLICY`).  No build behaviour changes. |
| `GlesDevice9.h` | `SetVertexShader`/`SetPixelShader` overrides; `Last_Shader_Failure()`, `Has_Shader_Failure()`, `Shader_Failure_Count()`, `Shader_Failure_Kinds()`; `Record_Shader_Failure`, `Record_Bound_Shader`; the `GlesShaderFailureLog`. |
| `GlesDevice9.cpp` | Binding records an untranscribed shader; `Gpu_Draw` classifies the program refusal, records it once, and refuses the draw through the fallback gate.  The setter still returns the base result (`D3D_OK`). |
| `CMakeLists.txt`, `run_gles_integration_test.sh` | The new source joins `GLSE_BACKEND_SOURCES` and the integration contract. |
| `Tests/gles_shader_failure_test.cpp`, `Tests/run_gles_shader_failure_test.sh` (new) | 73 host checks plus source assertions. |

### 17.3 Failure classification

`Gles_Shader_Status(phase, engineVertex, enginePixel)` derives the draw-visible status from where the
build was refused, not from the reason text:

| Phase | No engine half | Engine half |
| --- | --- | --- |
| `NONE` | `UNBOUND_FIXED_FUNCTION` | `ENGINE_SHADER_READY` |
| `KEY` | `PROGRAM_KEY_INVALID` | `PROGRAM_KEY_INVALID` |
| `GENERATE` | `FIXED_FUNCTION_UNSUPPORTED` | `FIXED_FUNCTION_UNSUPPORTED` (the fixed half failed) |
| `TRANSLATE` | `FIXED_FUNCTION_UNSUPPORTED` | `ENGINE_SHADER_TRANSLATION_FAILED` |
| `COMPILE` | `FIXED_FUNCTION_UNSUPPORTED` | `ENGINE_SHADER_COMPILE_FAILED` |
| `LINK` | `FIXED_FUNCTION_UNSUPPORTED` | `ENGINE_SHADER_LINK_FAILED` |
| `POLICY` | `FIXED_FUNCTION_UNSUPPORTED` | `ENGINE_SHADER_UNSUPPORTED` |

`DRAW_REJECTED_SHADER_FAILURE` is the guard for a program with no GL id whose phase somehow says
`NONE`; the device never lets such a program read as the normal Fixed Function path.  A failed
engine program is never reported as `UNBOUND_FIXED_FUNCTION`.

The stage is recorded at the same place (`VERTEX`, `PIXEL`, `BOTH`).  The record is:

```
GLES_SHADER_FAILURE status=ENGINE_SHADER_COMPILE_FAILED stage=PIXEL program=trees.vso|fixed-function#a1b2c3d4 reason="pixel: ERROR: ..."
```

The program identity is the two engine names plus an eight-hex FNV-1a of the text key.  The reason and
log are flattened (newlines and quotes) and truncated (384 bytes each, 1024-byte line), so a driver
log cannot flood a logcat line and the shader source is never printed.

### 17.4 Propagation behaviour

* **Bind time** (`SetVertexShader`/`SetPixelShader`): the device looks the registered name up with
  `EngineShader_From_File`.  A name with no transcription is recorded as
  `ENGINE_SHADER_UNSUPPORTED` before any draw.  The setter still returns `D3D_OK`, because an error
  would assert in debug and be discarded in release (section 17.1).
* **Draw time** (`Gpu_Draw`): an `Engine_Program_Of` failure, the engine-vertex-plus-engine-pixel
  case, and a `GlesShaders::Program` refusal are each classified and recorded.  The draw is refused
  with `D3DERR_NOTAVAILABLE`; the `Refuse` reason now names the status (for example
  `the shader: ENGINE_SHADER_COMPILE_FAILED`).
* **The engine's signal**: the engine's `DX8CALL` discards the draw result, so the safe signal is
  the device record.  `GlesDevice9::Last_Shader_Failure()` returns the classified failure, and
  `Draw_Refusals()` already carries the status-named reason.  A future engine integration can read
  the record; this phase does not change the engine's shader selection or `W3DShaderManager`.
* **Deduplication**: `GlesShaderFailureLog` keys on `(status, stage, program)`.  A draw that fails
  every frame prints one line, not one a frame.  The existing `Refuse_Draw` map is also first-only.

### 17.5 Fixed Function fallback eligibility

The gate is `Gles_Shader_Fallback_Decision(engine_shader_bound, equivalence_proven)`:

* `NOT_NEEDED` when no engine shader is bound - the normal Fixed Function path, not an error.
* `REFUSED` when an engine shader is bound and equivalence is not proven.
* `ALLOWED` only when the caller passes `equivalence_proven = true`.

The device passes `false`: no engine program has a proof that the Fixed Function generator reproduces
it for the current draw (custom vertex transforms, lighting, texture operations, fog, clipping).  The
draw is therefore refused, never replaced by an unrelated Fixed Function program.  A future phase
that proves equivalence for a specific program must also implement the fall-through, not just flip
the flag.

**Intentionally rejected** (no rendering, a recorded failure):

* an engine vertex or pixel shader with no transcription;
* an engine vertex program combined with an engine pixel program;
* an engine program the translator, glslang/SPIRV-Cross, the driver or a GLES policy refuses;
* a program whose binary key does not fit (the 33f4d7a guard);
* a Fixed Function program the generator or the driver refuses.

Normal Fixed Function draws (`UNBOUND_FIXED_FUNCTION`), successful engine programs
(`ENGINE_SHADER_READY`) and the mixed halves (Fixed vertex + Engine pixel, Engine vertex + Fixed
pixel) are unchanged.

### 17.6 Tests added and results

`gles_shader_failure_test.cpp` (compiled and run by `run_gles_shader_failure_test.sh`, picked up by
`run_gles_suite.sh`):

1. No engine half is `UNBOUND_FIXED_FUNCTION`, and is not a failure.
2. A ready engine vertex, pixel or mixed half is `ENGINE_SHADER_READY`.
3. Unsupported and translation are distinct; a fixed half's refusal stays fixed-function.
4. Compile and link are distinct; a fixed program's driver refusal is not an engine-shader failure.
5. An invalid key is `PROGRAM_KEY_INVALID`.
6. A failed engine shader is never the unbound status and always reads as a failure.
7. The status/stage names are the exact log contract.
8. The program identity is stable, bounded and changes with the text key.
9. The line names the status, stage, program and reason, has no newline, flattens quotes and
   truncates a long reason.
10. The fallback gate: not needed when unbound, refused when unproven, allowed only with a proof.
11. The record is one line per distinct `(status, stage, program)`; a repeat is counted, not printed.

The runner also asserts from the sources that:

* `GlesShaders.cpp` sets every refusal phase and copies the phase/stage into the refused program;
* `Gpu_Draw` classifies the refusal, identifies the program, names the status and consults the
  fallback gate;
* the `program.Program == 0` block returns `D3DERR_NOTAVAILABLE`, does not call `Shaders->Program`
  a second time, and does not clear the cache;
* the setters keep the base result;
* `GlesDevice9.h` exposes `Last_Shader_Failure`.

Local result: **79 checks, 0 failures**, also clean under ASan+UBSan.  `run_gles_program_cache_test.sh`,
`run_gles_integration_test.sh`, `run_gles_architecture_test.sh` and
`run_gles_effect_fallbacks_test.sh` were re-run locally and pass.

CI verification (commit `1a47e3a`, workflow **Build Android APK**, run **47844840571**, `push`):

| Job | Result |
| --- | --- |
| Validate configuration | success |
| Host tests (backend-independent) | success |
| Configure, Build and Package GLES (arm64-v8a) | success |
| Configure, Build and Package VULKAN (arm64-v8a) | success |
| Build Summary | success |
| Publish GitHub Release | skipped (no release requested) |

The host-tests job ran `run_gles_suite.sh` (24 scripts, including the new one) and the
storage/Vulkan-probe/build-jobs/APK-validator/CI-invariant tests.  No on-device or emulator GPU
runtime was run; the GLES and Vulkan jobs compile and package the APKs only.

The GLES-VI-01 guard (`c3036ba`) was verified by run **47850429939** on the same workflow:
validate, host tests (79 checks), GLES and VULKAN arm64-v8a all success.

### 17.7 Remaining GLES-FB-02 limitation

A refusal is still cached for the session: `GlesShaders` stores it in `Programs` and `Quick` and
returns it for every later draw, with no retry budget and no transient/permanent distinction.  This
phase deliberately does not change that (the task forbids a broad retry redesign).  What it does
guarantee is that a refused program is never mistaken for a successful one: it is stored with
`Program == 0` and `Refusal`/`RefusalPhase` set, and `Gpu_Draw` checks `program.Program == 0` before
using it.  A bounded retry policy for transient driver failures remains a separate phase.

### 17.8 What was not tested

No physical-device or emulator GPU runtime test was performed.  The classification, line and gate
are host-tested; the device path is source-asserted and compiled by the GLES arm64 build.  The
compiler/linker diagnostics in a real refusal are exercised only by the driver on a device, not by
this host test.
