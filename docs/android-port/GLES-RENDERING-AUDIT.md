# GLES Rendering Audit — Adreno 810, SDL3/OpenGL ES 3.2

Target: `redaf12-Decode/Generals-Reforged-Android`
Branch: `Kilo/dist-code-link-fix`
Commit at audit start: `5438941` (shallow clone)
Device under report: Qualcomm Adreno 810, OpenGL ES 3.2, SDL3, renderer `GlesDevice9`
Date: 2026-12-01

Scope: read-only inspection of the native D3D9-to-GLES backend, followed by the staged RAW
repairs. This document records defects, their evidence, and proposed corrections. It does not
declare the renderer fixed. The repair phases that followed are recorded in §13 (shader/vertex
pipeline), §14 (render state, scissor, blend, texture failure) and §15 (texture, render target,
readback and presentation). Those sections list the items changed and the findings still open.

---

## 1. Verdict

The renderer is **not proven to draw a correct frame**. The supplied log proves that the
first draw request reached `GlesDevice9::Gpu_Draw`, that the backend did not refuse the draw
on its own CPU-side checks, and that the draw was submitted to GLES. It does **not** prove:

- that the generated program compiled and linked;
- that every sampled texture has storage;
- that the render-target framebuffer is complete and contains the frame;
- that no GLES call failed with `GL_INVALID_ENUM` / `GL_INVALID_OPERATION`;
- that the present blit copied the frame that was actually rendered;
- that the sampled pixels are non-black.

Several independent defects found below can each produce a black or corrupted frame while
all of those log lines remain unchanged. The strongest three are:

1. **D3D row-vector matrices are applied as column-vector matrices** by the generated
   fixed-function GLSL (`mul_rows`). Every fixed-function 3D transform, normal, light,
   fog, and texture transform is transposed. This is enough to clip or misplace all 3D
   geometry while the transformed-vertex UI path still submits draws.
2. **A4R4G4B4 and A1R5G5B5 textures are uploaded with desktop-only `_REV` pixel types**
   that OpenGL ES does not define. `glTexImage2D` fails with `GL_INVALID_ENUM`, leaving an
   incomplete texture that samples black. Those formats are used by the font, shroud,
   water white texture, and 16-bit terrain paths.
3. **Render targets and clears do not reproduce D3D9 storage/clear semantics.** Uploaded
   textures and GL-rendered targets use opposite channel conventions; custom FBOs get a
   private, uncleared depth buffer instead of the shared D3D depth surface; `glClear`
   honours GL write masks that D3D9's `Clear` ignores; and `Present` can select or create
   a different framebuffer from the one the frame was drawn into.

The `D3DXCompileShader` failure in the log is expected and is not a rendering-path defect
(see §8). It is the optional `-ffshader` diagnostic path, not the fixed-function path used
by the shipped renderer.

---

## 2. Pipeline traced

The GLES backend does **not** use SDL3 GPU for submission. `SDL_GPU` is the alternative
`GlesDevice9`-independent backend in `SdlPipelineCache.cpp` / `SdlGpu*.cpp`. For the reported
renderer, the path is:

```
IDirect3DDevice9 calls
  Clear / DrawPrimitive / DrawIndexedPrimitive / SetRenderState / SetTexture / SetTransform
        |
        v
PosixDevice9 (shared D3D9 state, Build_*_Description, Build_Constants)
        |
        v
GlesDevice9 (Gpu_Draw, Bind_Target, Apply_State, Bind_Constants, Bind_Textures)
        |
        +--> GlesProgramKey  -> cache key
        +--> GlesProgramText -> generated GLSL ES 3.10 (fixed function or engine program)
        +--> GlesShaders     -> compile/link/introspect/cache
        +--> GlesResources   -> textures, buffers, FBOs, uploads, readbacks
        +--> GlesState       -> GL state cache, samplers, texture-unit bindings
        +--> GlesApi         -> OpenGL ES entry points
        |
        v
SDL OpenGL ES context (GlesContext: SDL_GL_CreateContext)
        |
        v
EGL / Adreno driver -> Android surface / compositor
```

Key files:

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.{h,cpp}`
- `.../GlesProgramText.cpp`, `GlesProgramKey.cpp`, `GlesShaders.cpp`, `GlesResources.cpp`,
  `GlesTexture.cpp`, `GlesState.cpp`, `GlesApi.{h,cpp}`, `GlesContext.cpp`
- `.../PosixDevice9Draw.cpp` (shared descriptions, constants, WVP construction)
- `.../SdlDevice/Common/SdlGameEngine.cpp`, `SdlDisplays.cpp` (window/display sizing)
- `.../W3DDevice/GameClient/W3DShaderManager.cpp` (render-to-texture setup)
- `W3WVegas/WW3D2/dx8wrapper.h` / `dx8wrapper.cpp` (D3D matrix convention)

---

## 3. What the supplied log actually establishes

| Log line | What it proves | What it does not prove |
| --- | --- | --- |
| `FIRST_DRAW_REQUEST: fvf=0x252, prim=4, count=8` | A fixed-function draw with `XYZ \| DIFFUSE \| TEX1` (0x252) reached `Gpu_Draw`. | That the FVF layout, WVP, texture unit, or target was correct. |
| `FIRST_DRAW_SUBMITTED: submitted=1, refused=0` | `GlesDevice9` counted one submitted draw and zero CPU-side refusals. | That GLES accepted the draw, that the program linked, that textures are complete, or that pixels were written. |
| `D3DXCompileShader` unavailable | The optional D3D9 bytecode compiler is absent off Windows. | That the fixed-function GLSL path is broken. See §8. |
| SDL window: RGB565, 2390x1077 | The drawable surface is 2390x1077 and the EGL config selected by SDL is RGB565. | That the game's logical size, viewport, FBO, or present path match it. |
| Engine: RGBA8888, 2640x1200 viewport | The game/back-buffer logical size is 2640x1200 and the FBO colour format is `GL_RGBA8`. | That the 2640x1200 frame reaches the 2390x1077 surface, or that scaling/cropping is correct. |

The log has **two different sizes** and **two different colour formats**. That is not a
cosmetic detail; §7 and F-06/F-07/F-13 below show the exact code paths where those
differences become crop, scale, stale-target, or black-frame behaviour.

---

## 4. Findings at a glance

Severity is renderer impact; confidence is evidence strength from source inspection (not
from a device capture). "High" means the code path is unambiguous or the D3D/GL contract is
definite. "Medium" means the code path is clear but the exact on-device visual depends on
content or driver behaviour. "Low" means latent or diagnostic.

| ID | Severity | Confidence | Area | One-line finding |
| --- | --- | --- | --- | --- |
| F-01 | Critical | High | Shader transforms | `mul_rows` applies D3D row-vector matrices as column-vector matrices (transposed). |
| F-02 | Critical | High | Texture formats | A4R4G4B4/A1R5G5B5 use non-GLES `_REV` types; uploads fail and sample black. |
| F-03 | High | High | Texture failure handling | A failed texture upload leaves the program sampling unit 0 instead of refusing/falling back. |
| F-04 | Critical | High | Render targets | Render targets get the upload BGRA sampler swizzle, but GL stores shader output as RGBA. |
| F-05 | Critical | High | Depth sharing | Custom FBOs allocate a private, uncleared depth renderbuffer; the engine expects the shared D3D depth. |
| F-06 | Critical | High | Back-buffer target selection | FBO failure/direct path is indistinguishable from success; `Present` can create an empty FBO. |
| F-07 | High | High | Present target | `Present` uses `FrameWidth/Height` from the last target, not the back buffer; stale after RTT. |
| F-08 | High | High | Readback | `glReadPixels` rows (GL bottom-up) are written into D3D top-down images without a flip. |
| F-09 | Medium-High | High | Readback | `GetFrontBufferData`/diagnostics use `GL_BGRA`, which ES 3.x does not guarantee. |
| F-10 | High | Medium-High | Combiner | Per-stage combiner results are not clamped to [0,1] as D3D9 does. |
| F-11 | High | High | Combiner/caps | Caps advertise `MODULATEALPHA_ADDCOLOR`, generator refuses it, engine selects it. |
| F-12 | High | High | Transformed vertices | RHW path omits viewport origin and D3D z→GL clip conversion. |
| F-13 | High | High (mismatch) | Sizing/format | Display mode 2640x1200 vs drawable 2390x1077; RGB565 surface vs RGBA8888 FBO. |
| F-14 | Medium-High | Medium | Present | Blit does not force opaque alpha, does not validate format/linear conversion, no letterbox. |
| F-15 | High | High | Clear | `glClear` honours colour/depth/stencil write masks; D3D9 `Clear` ignores them. |
| F-16 | Medium | Medium | Texture orientation | No V flip / row flip for D3D top-left UVs vs GL bottom-left storage. |
| F-17 | Low-Medium | High | Point sprites | `D3DRS_POINTSIZE`/`POINTSPRITEENABLE`/`D3DFVF_PSIZE` are not mapped; snow becomes 1px. |
| F-18 | Medium-Low | Medium | Indexed draws | `DrawElementsBaseVertex` is optional but the context requests only ES 3.1. |
| F-19 | Low-Medium | High | FBO cache | A depth-less target can reuse an FBO that still has depth. |
| F-20 | Low | High (latent) | Clear rects | Rect clears pass a top-left D3D Y to bottom-left `glScissor` without flipping. |
| F-21 | Low | High (latent) | Present | `BlitFramebuffer` is optional but called without a null check. |
| F-22 | Medium | High | Diagnostics | No `glGetError` after uploads/draws/blits; silent GL failures are invisible. |
| F-23 | Low | Medium | Texture binding | Non-2D/cube textures are silently bound as unit 0. |
| F-24 | Low | Medium | Combiner | `D3DTA_TEMP`/`D3DRESULTARG` is not written back; only default `CURRENT` is modelled. |
| F-25 | Low | High | Minor state | Point size/fill flat/shade/dither/sRGB/blend factor not mapped; mostly engine-unused. |

---

## 5. Detailed findings

### F-01 — D3D row-vector matrices are applied transposed

**Exact source / function**

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesProgramText.cpp`,
  `Gles_Fixed_Function_Vertex_GLSL`, lines 229-242, 275-276, 416.
- `.../PosixDevice9Draw.cpp`, `Build_Constants`, lines 343-357 and 451-458.
- `.../WWVegas/WW3D2/dx8wrapper.h`, `Set_Transform`, lines 1625-1660, especially
  `render_state.world=m.Transpose()` at 1629.
- `.../Tests/test_ffvertex.cpp`, lines 67 and 292-302 (the HLSL path asserts
  `mul(model_position, WorldViewProjection)`).

**Actual code behavior**

`GlesProgramText.cpp:229-230` generates:

```glsl
vec4 mul_rows(vec4 rows[4], vec4 v) {
    return vec4(dot(rows[0], v), dot(rows[1], v), dot(rows[2], v), dot(rows[3], v));
}
```

and applies it at line 235 (`viewPosition`), line 242 (`gl_Position`), line 275-276
(normals), and line 416 (texture matrices). `rows[i]` is a D3D9 row-major row. The helper
therefore computes `M * v` (column-vector semantics).

`Build_Constants` explicitly says "Row major, D3D9's order" (line 343), builds
`WorldViewProjection = world * view * projection` with D3D row-major multiplication
(lines 451-458), and `DX8Wrapper::Set_Transform` stores `m.Transpose()` into
`render_state.world` (dx8wrapper.h:1629). D3D9 consumes the result as a **row vector**:
`v' = v * M`. The HLSL path does exactly that (`mul(model_position, WorldViewProjection)`),
and `test_ffvertex.cpp` asserts it. The GLES fixed-function path does the transpose.

A one-line proof with a translation matrix:

```
M = [ 1  0  0  0
      0  1  0  0
     10 20  1  0
      0  0  0  1 ]        (D3D row-major)
v = (1, 1, 0, 1)

D3D:      v * M = (11, 21, 0, 1)       <- translation lands in x,y
mul_rows: M * v = ( 1,  1, 30, 0)      <- translation lands in z,w; xy unchanged
```

For a full WVP this transposes the view/projection translation and the perspective terms;
geometry is misplaced or clipped. For the scrolling texture matrix it is equally direct:

```
T = [ 1    0    0 0
      0    1    0 0
     0.5 0.25  1 0
      0    0    0 1 ]
g = (u, v, 1, 0)

D3D:      g * T = (u+0.5, v+0.25, 1, 0)   <- scroll
mul_rows: T * g = (u, v, 0.5u+0.25v+1, 0) <- .xy has no scroll
```

This matters because the existing `GLES-REFERENCE-MAPPING-AUDIT.md` fixed the texture
matrix padding to `(u, v, 1, 0)` (lines 75-77). That fix is necessary but not sufficient:
with `mul_rows` the scroll is still multiplied into z, not added to x/y, so animated
textures (treads, water, scrolling menus) will not scroll.

**Expected D3D9 behavior**

D3D9 fixed-function transforms are row-vector: `v' = v * WorldViewProjection`, normals are
transformed by the inverse-transpose matrix in the same row-vector sense, and texture
matrices are row-vector. The same `SdlVertexConstants` is used by the SDL/HLSL path with
`mul(row, matrix)`.

**Why it can cause the observed visual defect**

- Every fixed-function 3D draw can be clipped away or projected to the wrong place; this
  alone produces a black world with a live 2D UI.
- Normals are transformed by the transpose, so lighting is wrong even when positions
  survive.
- `viewPosition` is wrong, so fog and point/spot lighting are wrong.
- Texture matrices are transposed, so scrolling/projected UVs are wrong.
- The transformed-vertex (`XYZRHW`) UI path at lines 236-240 does **not** call `mul_rows`
  for position, so UI panels and text can still be submitted while the 3D background is
  black or corrupt. That matches "incorrectly rendered menus" better than a total GL
  failure.

**Evidence and confidence**

High. The matrix convention is stated in three independent places (`Build_Constants`
comment, `Set_Transform` transpose, HLSL/HLSL test), and the GLSL helper is unambiguous.
The existing GLES tests only check program text (`gles_texcoord_test.cpp:191`,
`gles_texcoord_test.cpp:289`), not numeric transform results. No device capture is needed
to see the mathematical transpose, although a device test is needed to quantify the visual.

**Proposed correction**

Do one of:

1. Change the helper to apply the row-vector matrix:
   ```glsl
   vec4 mul_d3d(vec4 rows[4], vec4 v) {
       return vec4(dot(vec4(rows[0].x, rows[1].x, rows[2].x, rows[3].x), v),
                   dot(vec4(rows[0].y, rows[1].y, rows[2].y, rows[3].y), v),
                   dot(vec4(rows[0].z, rows[1].z, rows[2].z, rows[3].z), v),
                   dot(vec4(rows[0].w, rows[1].w, rows[2].w, rows[3].w), v));
   }
   ```
   (or `transpose(mat4(rows[0], rows[1], rows[2], rows[3])) * v`), or
2. Transpose the four matrices in `SdlVertexConstants` for the GLES backend only before
   upload.

Option 1 is local to the fixed-function generator and does not touch engine HLSL programs.
Add a host numeric test that evaluates the generated function against a known
translation/rotation and asserts parity with `mul(row, matrix)`.

**Regression risk**

Medium-high in scope but low in ambiguity: every fixed-function 3D draw changes. Verify
world/view/projection, normals/lighting, fog, and scrolling/projected texture matrices.
Engine programs that go through HLSL/SPIRV-Cross are not affected and must not be
transposed twice.

---

### F-02 — A4R4G4B4 and A1R5G5B5 uploads use non-GLES `_REV` pixel types

**Exact source / function**

- `GlesTexture.cpp`, `Gles_Texture_Storage_Of`, lines 118-137:
  - `A4R4G4B4`: `GL_RGBA4`, `GL_RGBA`, `GL_UNSIGNED_SHORT_4_4_4_4_REV`.
  - `A1R5G5B5`: `GL_RGB5_A1`, `GL_RGBA`, `GL_UNSIGNED_SHORT_1_5_5_5_REV`.
- `GlesApi.h`, lines 240-241: defines `GL_UNSIGNED_SHORT_4_4_4_4_REV = 0x8365` and
  `GL_UNSIGNED_SHORT_1_5_5_5_REV = 0x8366`.
- `GlesResources::Upload_Level`, lines 184-206: calls `glTexImage2D` and does not check
  `glGetError`.
- `PosixD3D9Caps.cpp`, `isTextureFormat`, line 51: advertises both formats as supported.
- Content: `W3DShroud.cpp:186,279` (A4R4G4B4), `font3d.cpp:115` (A4R4G4B4),
  `render2dsentence.cpp:432,786` (A4R4G4B4), `TerrainTex.cpp:76,89` (A1R5G5B5),
  `W3DWater.cpp:2788` (A4R4G4B4 white texture).

**Actual code behavior**

OpenGL ES 3.0/3.1/3.2 define `GL_UNSIGNED_SHORT_4_4_4_4` and
`GL_UNSIGNED_SHORT_5_5_5_1`; they do not define the `_REV` variants (0x8365/0x8366, desktop
BGRA-order types). Adreno is strict: `glTexImage2D` returns `GL_INVALID_ENUM`, allocates no
storage, and leaves the texture object incomplete. Sampling an incomplete texture returns
the default incomplete-texture value, normally `(0,0,0,1)` (black). The backend never calls
`glGetError`, so the log still reports the draw as submitted.

`gles_texture_test.cpp:72-79` asserts that these `_REV` values are the storage types. That
test encodes the defect: it validates the enum table, not that the enum is a legal ES
upload type.

**Expected D3D9 behavior**

D3D9 accepts `D3DFMT_A4R4G4B4` and `D3DFMT_A1R5G5B5`, stores the 16-bit packed words, and
the sampler returns the channels in D3D order. Onto GLES the same bits can be uploaded with
the core `GL_UNSIGNED_SHORT_4_4_4_4` / `GL_UNSIGNED_SHORT_5_5_5_1` types, because the
existing `GL_TEXTURE_SWIZZLE_RGBA = (B,G,R,A)` already reverses D3D's R/B order.

**Why it can cause the observed visual defect**

- Font textures are A4R4G4B4: menu text and in-game text sample black. Text may be
  invisible on dark panels or black blobs on light panels.
- Shroud textures are A4R4G4B4 and are drawn over the world. A black, alpha-1 shroud
  texture can black out the map even while the UI keeps drawing, exactly the classic
  "black world with a live UI" symptom.
- Water's 1x1 white texture is A4R4G4B4: reflection/foam terms sample black.
- 16-bit terrain textures are A1R5G5B5: terrain/roads can be black or wrong-coloured.
- Render targets in these formats also fail attachment completeness, so effects that use
  them are refused rather than drawn.

**Evidence and confidence**

High. The enum values are desktop-only and the upload call is unguarded. The prior
`GLES-RAW02-RENDER-COMPATIBILITY.md` correctly moved A8R8G8B8 off `GL_BGRA` because ES 3.0
does not have it, but missed that the same reasoning invalidates the `_REV` types.

**Proposed correction**

- Replace `GL_UNSIGNED_SHORT_4_4_4_4_REV` with `GL_UNSIGNED_SHORT_4_4_4_4` and
  `GL_UNSIGNED_SHORT_1_5_5_5_REV` with `GL_UNSIGNED_SHORT_5_5_5_1`. Keep the existing
  BGR swizzle; it is what turns D3D's R/B order into logical RGBA after the core type reads
  the same 16 bits.
- Alternatively, expand these formats to `GL_RGBA8`/`GL_UNSIGNED_BYTE` on the CPU using
  `PosixPixelCodec`, and drop the swizzle.
- Add a checked-upload helper that calls `glGetError` and refuses/logs a texture whose
  upload failed. Add a host test that asserts every `storage.Type` is in the ES 3.0 core
  pixel-type set.
- Add a device test with a known A4R4G4B4 checkerboard and a known A1R5G5B5 gradient.

**Regression risk**

Medium. Channel order and alpha precision change for the affected formats. Verify font
text, shroud, water white texture, and 16-bit terrain. The proposed core types plus the
existing swizzle preserve the D3D bit interpretation; do not add a second swizzle.

---

### F-03 — A failed texture upload is sampled as unit 0 instead of being refused

**Exact source / function**

- `GlesDevice9::Bind_Textures`, lines 642-676. On failure:
  ```cpp
  name = Resources->Texture(*posix, refusal);
  if (name == 0) { ++Refusals[refusal]; }
  ...
  StageBindings.Set((GLint)stage, name, parameters);
  ```
- `GlesProgramText.cpp`, lines 478-482: any stage whose `TextureBound` bit is set samples
  `texture(Texture%u, ...)`.
- `GlesProgramKey.cpp`, line 125: the cache key stores `TextureBound`, so a failed upload
  does not change the shader variant.

**Actual code behavior**

The combiner description was built from `Textures[stage] != NULL`, so the program was
generated with a sampler for that stage. If `Resources->Texture` fails (for example the
`_REV` `INVALID_ENUM` above), `Bind_Textures` records a refusal count but still binds
texture name 0. GLES texture object 0 is the default/incomplete texture; the shader samples
black. The draw is not refused and the log's `refused=0` refers only to draw-level refusals.

**Expected D3D9 behavior**

A texture that cannot be created/uploaded is a resource failure; D3D9 does not substitute a
different image silently. At minimum the draw should be refused with a reason, or a defined
white fallback should be used, not the sampler default.

**Why it can cause the observed visual defect**

This is the amplifier for F-02: every affected texture becomes a black layer instead of a
missing layer. A black shroud or a black font is far more damaging than a skipped draw.

**Evidence and confidence**

High from code. The exact pixel result depends on the driver's incomplete-texture value,
which is normally black.

**Proposed correction**

- After an upload failure, do not leave `TextureBound` true for that stage. Either rebuild
  the combiner description/key with the stage unbound (use `vec4(1.0)` in the generated
  program) or bind a 1x1 white fallback texture and log once.
- Check `glGetError` after every `glTexImage2D`/`glCompressedTexImage2D` and propagate a
  refusal.
- Add a host test that drives `Bind_Textures` with a deliberately failing storage and
  asserts the program key/draw result, not just the refusal counter.

**Regression risk**

Low. It changes failure behavior only; successful paths are untouched. A white fallback can
make a missing texture visible, which is preferable to an unexplained black layer, but it
must be clearly logged.

---

### F-04 — Render-target textures get the upload BGRA swizzle, but GL stores shader output as RGBA

**Exact source / function**

- `GlesResources::Chain`, lines 100-116: `Apply_Swizzle(entry.Texture, storage)` for every
  texture, including render-target images.
- `GlesResources::Framebuffer`, lines 341-349: calls `Texture(surface->image(), ...)` and
  attaches that texture to `GL_COLOR_ATTACHMENT0`.
- `GlesResources::Download`, lines 398-403: raw `glReadPixels` and the comment "The bytes
  read back are the bytes that were uploaded - a channel swizzle is a sampler state, not a
  change of storage - so a surface's CPU image keeps D3D9's own layout."
- `GlesResources::Read_Default_Framebuffer`, line 419: `GL_BGRA` readback.
- `GlesDevice9::GetFrontBufferData`, line 1410: `GL_BGRA` readback.
- `GlesDevice9::GetRenderTargetData` / `StretchRect` / `UpdateSurface` use `Download`.

**Actual code behavior**

For A8R8G8B8, `Gles_Texture_Storage_Of` sets `External=GL_RGBA`, `Type=GL_UNSIGNED_BYTE`,
and swizzle `(B,G,R,A)`. That is correct for a CPU upload whose bytes are D3D BGRA: GL reads
the bytes as RGBA (R=blue, B=red), then the sampler swizzle reverses them to logical RGBA.

A render target is different. The fragment shader writes logical RGBA to `GL_RGBA8`; GL
stores R in the R channel. Later sampling applies `(B,G,R,A)` again, swapping red and blue.
`Download` then reads those logical RGBA bytes and writes them into a D3D A8R8G8B8 CPU image
whose layout is BGRA, without a conversion. Both the sample and the readback are wrong.

Example: clear/shader writes red `(1,0,0,1)`. GL stores R=1. Sampling with `(B,G,R,A)`
returns `(0,0,1,1)` = blue. A CPU readback places `1,0,0,1` into a D3D image's B,G,R,A
bytes, which D3D interprets as blue.

**Expected D3D9 behavior**

D3D9 A8R8G8B8 render-target memory is BGRA. A shader writing `SV_Target` red stores B=0,
G=0, R=1; sampling the texture returns logical red; CPU readback is BGRA. The channel
convention is consistent between upload, sample, render, and readback.

**Why it can cause the observed visual defect**

- Water reflection/refraction, bloom, shroud, sun-shadow, and menu background passes sample
  their RTTs with red/blue swapped. Mask/threshold shaders can fail entirely (black) when
  they read the wrong channel.
- `GetRenderTargetData` into a system surface, and `StretchRect`/`UpdateSurface` CPU
  fallbacks, produce BGRA images containing RGBA bytes; a later upload with the swizzle
  swaps them again. Projected shadows and decals can be black or wrong-coloured.

**Evidence and confidence**

High. The two storage conventions are both explicit in the code. The `Download` comment is
only true for a texture uploaded from CPU BGRA, not for an FBO-rendered target.

**Proposed correction**

Separate "storage convention" from "sampler swizzle":

- Add a `RenderTarget`/`GpuWritten` flag to `Gles_Texture_Storage`/`Chain`. For FBO-attached
  textures, do **not** set the upload swizzle; keep logical RGBA storage. For CPU-uploaded
  D3D BGRA textures, keep the current swizzle.
- On `Download` of an FBO-written A8R8G8B8 surface, convert logical RGBA to BGRA (CPU or a
  BGRA read format where available) and flip rows (F-08).
- Alternatively, make RTT fragment shaders write `.bgra` and keep the swizzle, but that
  must be applied consistently to every shader that can render to A8R8G8B8 and is more
  invasive.
- Add a host/device test: clear an A8R8G8B8 RTT to a known red/green pattern, sample it with
  an identity shader, and read it back; assert both sample and CPU bytes.

**Regression risk**

Medium-high. Every RTT effect changes. The clean logical-RGBA model is simpler, but it
requires audit of every path that reads RTT CPU bytes (shadows, decals, screenshots,
`GetRenderTargetData`, `StretchRect`, `UpdateSurface`). Do not change upload textures that
already use the BGRA swizzle.

---

### F-05 — Custom FBOs use a private, uninitialised depth renderbuffer instead of the shared D3D depth

**Exact source / function**

- `GlesResources::Framebuffer`, lines 350-358: on every new custom framebuffer,
  `GenRenderbuffers`, `RenderbufferStorage(GL_DEPTH24_STENCIL8 or GL_DEPTH_COMPONENT24)`,
  and attach it. It never clears it and never attaches the D3D depth surface's storage.
- `GlesDevice9::Bind_Target`, lines 526-534: passes the current `DepthStencil` surface to
  `Framebuffer`.
- `W3DShaderManager::startRenderToTexture`, lines 3542-3567: passes
  `depthSurface = _Get_Non_MultiSampled_Depth_Buffer()` or `m_oldDepthSurface` (the
  back-buffer depth). It clears only when `depthSurface != m_oldDepthSurface`; with no MSAA,
  that is false, so it relies on the existing depth contents.

**Actual code behavior**

D3D9 has one current depth-stencil surface. When the engine binds a colour render target and
passes the back-buffer depth surface, D3D9 uses that exact depth storage. The GLES backend
instead creates a new private depth renderbuffer for every distinct `(colour, depth)` FBO.
The new renderbuffer's contents are undefined by GL; Adreno commonly returns zeroed depth
(0 = near), so every `GL_LESS` fragment fails. Even where the contents are not zero, they
are not the contents the engine thinks it passed.

The engine's own comment at `W3DShaderManager.cpp:3556-3560` describes exactly this failure
for a separate depth surface: "everything is already nearer than you, every triangle fails
the depth test and the texture comes back holding nothing: a black world under a live UI."
GLES takes that branch for the normal non-MSAA RTT case because it always makes a new depth
buffer, while the engine does not clear it.

**Expected D3D9 behavior**

The depth surface passed to `SetRenderTarget` is shared: its contents persist across target
switches, and the engine is responsible for clearing it when it needs a known state. After
`endRenderToTexture`, the same depth contents are visible to the back-buffer pass.

**Why it can cause the observed visual defect**

- Water reflection, bloom, screen filters, and any effect that renders a scene into an RTT
  can produce an empty/black texture because all fragments fail depth.
- Stencil operations in RTT passes read an uninitialised stencil buffer.
- The main scene can be black while the UI is still drawn, matching the report.

**Evidence and confidence**

High. The engine comment is a direct description of the failure mode, and the GLES code
unambiguously allocates rather than shares.

**Proposed correction**

- Maintain one GL depth/stencil renderbuffer per D3D depth-stencil surface (keyed by the
  surface identity) and attach that same renderbuffer to every FBO that uses it. For the
  back-buffer depth, attach `BackTargetDepth` or the shared depth renderbuffer rather than
  creating a new one.
- If true sharing is too invasive for this phase, at minimum initialise a new depth
  renderbuffer to 1.0 and stencil to 0 once at creation, and log the deviation. That avoids
  the all-fragments-fail case but does not preserve the engine's expected contents across
  target switches.
- Add a test with a depth-tested RTT: clear, draw a near and a far triangle, sample the
  result, and assert the near one wins; repeat after switching back to the back buffer.

**Regression risk**

Medium. Sharing one depth renderbuffer changes RTT depth semantics and can expose effects
that were accidentally working because each pass had a fresh buffer. Test all RTT effects,
especially bloom, water, and shadow projection.

---

### F-06 — FBO failure and the direct path are indistinguishable; `Present` can create an empty FBO

**Exact source / function**

- `GlesDevice9::Back_Target`, lines 435-490:
  - returns 0 when `drawableWidth <= 0` (surface not ready) or when
    `drawableWidth == FrameWidth && drawableHeight == FrameHeight` (direct path);
  - returns 0 after logging "framebuffer is incomplete" if creation fails;
  - returns the FBO otherwise.
- `GlesDevice9::Bind_Target`, lines 520-524:
  ```cpp
  if (colour == BackBuffer) {
      FrameWidth = Parameters.BackBufferWidth;
      FrameHeight = Parameters.BackBufferHeight;
      State.BindFramebuffer(Back_Target());
      return true;                    // <-- true even when Back_Target() == 0
  }
  ```
- `GlesDevice9::Present`, lines 1103-1119: calls `Back_Target()` again after the frame's
  draws and blits it if non-zero.

**Actual code behavior**

`Bind_Target` cannot tell "draw directly to the default framebuffer because the sizes match"
from "the FBO could not be made." In the failure case it still returns success and draws
with `FrameWidth/Height` = the logical back-buffer size (2640x1200) while the default
surface is the drawable size (2390x1077). `Apply_State` then sets a 2640x1200 viewport on
the 2390x1077 default framebuffer, so the right/top of the frame is clipped.

More seriously, `Present` re-evaluates `Back_Target()`. If the first draws took the direct
path because the surface was not ready or the sizes happened to match, but by present time
the drawable size is valid and differs from `FrameWidth`, `Back_Target()` creates a **new,
empty** FBO and `Present` blits that empty texture over the correctly drawn default
framebuffer. The sample in `Sample_Frame` (lines 1099-1101) runs **before** this blit, so it
can report non-black pixels while the screen goes black.

**Expected D3D9 behavior**

The back buffer is a defined surface of the device's presentation size. Drawing and
presenting use that same surface. There is no silent fallback that changes the viewport or
substitutes an empty surface.

**Why it can cause the observed visual defect**

- Persistent crop of menus/UI if `Back_Target` fails (or the surface is not ready) on the
  frames that draw.
- One-frame or persistent black if `Present` creates an empty FBO after drawing directly.
- The diagnostic sample can be misleading because it reads the default framebuffer before
  the black blit.
- Rotating/resizing the device can toggle the direct/FBO path.

**Evidence and confidence**

High. The return paths are explicit. The only uncertainty is how often the device reaches
the surface-not-ready or FBO-incomplete branches; the code still needs a correct state
machine either way.

**Proposed correction**

- Record the frame target actually used: an enum `FrameTarget { Default, BackBufferFBO }`
  set by `Bind_Target` and read by `Present`. `Present` must never create a target.
- Distinguish "direct path" from "FBO failure" in `Back_Target` (return a status/out
  parameter), and refuse the draw or log the failure instead of silently drawing at the
  wrong viewport.
- On direct path, set the viewport to the intersection of the logical size and the drawable
  size, or render at the drawable size; never use a larger viewport than the surface.
- Add a test that forces `Back_Target` to fail and verifies the fallback, and a test that
  draws direct then presents.

**Regression risk**

Medium. Every frame's target selection changes. Test startup (surface not ready), normal
present, resize/rotation, and FBO-incomplete fallback.

---

### F-07 — `Present` uses the last target's `FrameWidth/Height`, not the back buffer

**Exact source / function**

- `GlesDevice9::Present`, lines 1103-1114: uses `FrameWidth`, `FrameHeight` as the source
  rectangle and as the `Back_Target()` size.
- `GlesDevice9::Bind_Target`, lines 521-534: overwrites `FrameWidth/Height` for every
  custom target (`surface->image().width()/height()`).
- `GlesDevice9::Back_Target`, lines 436-450: caches/creates by the current
  `FrameWidth/Height`.

**Actual code behavior**

`FrameWidth/Height` describe the **most recently bound** target, not the back buffer. After
the last draw is a render-to-texture pass (bloom, water, shadow, or any effect), they are
the RT size. If no subsequent UI/back-buffer draw resets them, `Present` may:

- create a back-buffer FBO at the RT size (or reuse one only if its size matches),
- blit the wrong rectangle of the back buffer, or
- blit an empty/newly allocated FBO to the screen.

`Back_Target()` also uses `FrameWidth/Height` for its direct-path comparison, so a stale RT
size changes whether the FBO path is taken at all.

**Expected D3D9 behavior**

Presentation always uses `D3DPRESENT_PARAMETERS.BackBufferWidth/Height` and the current
back-buffer surface. The last render target does not affect present.

**Why it can cause the observed visual defect**

Post-processing/water/bloom scenes can present a black or partial frame while the
submission log still shows successful draws. The symptom is effect- and scene-dependent,
which matches "corrupted graphics" and menu backgrounds that depend on RTT effects.

**Evidence and confidence**

High. The variables are shared between target binding and presentation.

**Proposed correction**

- Use `Parameters.BackBufferWidth/Height` and the back-buffer FBO explicitly in `Present`.
- Keep separate fields for the back-buffer target and the current draw target; do not reuse
  `FrameWidth/Height` for both.
- Restore/bind the back-buffer target before the present blit, and verify the source FBO
  belongs to the current frame.

**Regression risk**

Medium. RTT and post-processing frames change; normal frames should be identical. Test
present after a full-screen RTT, after a small shadow RTT, and after UI.

---

### F-08 — Readback rows are not flipped from GL bottom-up to D3D top-down

**Exact source / function**

- `GlesResources::Download`, lines 398-403: `glReadPixels(0, 0, w, h, ...)` directly into
  `image.bytes()`.
- `GlesDevice9::GetFrontBufferData`, lines 1407-1411: direct `glReadPixels` into the D3D
  surface image.
- `GlesResources::Read_Default_Framebuffer`, lines 417-419: direct read into a vector.
- Reference `gles_pipeline.cpp:4040-4055` explicitly documents the row order and converts
  RGBA→BGRA for the shadow path.

**Actual code behavior**

`glReadPixels` returns row 0 = the bottom row of the framebuffer. The D3D surface image is
top-down (row 0 = top). The backend writes the first GL row into the first D3D row without
flipping. Any readback that is later used as a texture or copied to a D3D surface is
vertically mirrored.

**Expected D3D9 behavior**

`GetRenderTargetData`/`GetFrontBufferData` populate a D3D surface in top-down row order.
CPU code that copies the result to another surface or uploads it expects that order.

**Why it can cause the observed visual defect**

- Projected shadows (`W3DProjectedShadow::updateTexture` / `CopyRects`) are generated by
  rendering a silhouette to an RTT and reading it back. A vertical flip makes the shadow
  decal upside down; combined with a channel swap (F-04), an all-black or all-transparent
  texture can multiply the terrain to black.
- Screen-space effects and CPU blits that use readback are mirrored.
- `GetFrontBufferData` / screenshots are vertically flipped.

**Evidence and confidence**

High for the GL row order. The engine's D3D surface convention is top-down; the reference
comments confirm the intended conversion. The only uncertainty is which content actually
uses the readback path, but shadows are a known user of it.

**Proposed correction**

- Flip rows on readback (or use a temporary buffer and copy rows in reverse), and convert
  channels to D3D BGRA (F-04/F-09).
- Alternatively, make the RTT render orientation match D3D's top-down storage and document
  it consistently with F-16; do not mix half-flips.
- Add a readback test with an asymmetric pattern (e.g. a top-half red, bottom-half green
  surface) and assert CPU row 0 is the top row.

**Regression risk**

Medium. Shadow/readback content changes. Test projected shadows, decals, screenshots, and
`GetRenderTargetData` consumers.

---

### F-09 — `GL_BGRA` readback is not portable on ES 3.x

**Exact source / function**

- `GlesDevice9::GetFrontBufferData`, line 1410: `glReadPixels(..., GL_BGRA, ...)`.
- `GlesResources::Read_Default_Framebuffer`, line 419: `GL_BGRA`.
- Contrast `GlesTexture.cpp:108-116`, which deliberately uses `GL_RGBA` plus a sampler
  swizzle because ES 3.0 has no core `GL_BGRA` upload format.

**Actual code behavior**

`GL_BGRA` read format is an extension (`EXT_read_format_bgra`/`EXT_texture_format_BGRA8888`
family), not core ES 3.0/3.1. Adreno may expose it, but the backend already treats the
equivalent upload format as non-portable. If the extension/entry point is absent,
`glReadPixels` returns `GL_INVALID_ENUM` and leaves the destination unchanged.

**Expected D3D9 behavior**

`GetFrontBufferData`/readback always produces the requested D3D surface format on a
conforming device.

**Why it can cause the observed visual defect**

Screenshots, video capture, and CPU effects that depend on front-buffer readback can be
black or contain stale data. It is not the first-frame black-screen path, but it is a real
portability defect.

**Evidence and confidence**

High from the API contract; the exact Adreno extension set must be read from the device log.

**Proposed correction**

Use `GL_RGBA`/`GL_UNSIGNED_BYTE`, then convert RGBA→BGRA on the CPU (and flip rows), or
check `GL_EXT_read_format_bgra` and only then use `GL_BGRA`. Keep the readback path and the
upload path on one documented channel convention.

**Regression risk**

Low-medium. Readback-only; tests should assert bytes, not just no-crash.

---

### F-10 — Per-stage combiner results are not clamped to [0,1]

**Exact source / function**

- `GlesProgramText.cpp`, `Gles_Fixed_Function_Pixel_GLSL`, lines 475-508:
  ```glsl
  current.rgb = <colourExpr>;
  current.a   = <alphaExpr>;
  ```
  No `clamp`.

**Actual code behavior**

GLSL combiner arithmetic is evaluated in floating point and passed to the next stage
unclamped. D3D9 texture-stage operations saturate their result to [0,1] after each stage
before the next stage reads it. This changes multi-stage results: `MODULATE2X`,
`ADDSIGNED2X`, `ADDSMOOTH`, `MULTIPLYADD`, and lighting inputs can exceed 1 and stay there
in GLSL, while D3D9 clamps.

**Expected D3D9 behavior**

Each texture stage's colour and alpha result is clamped to [0,1]. The final pixel is also
clamped by the render target, but the intermediate values matter for subsequent stages and
for alpha test.

**Why it can cause the observed visual defect**

Terrain, water, and multi-pass UI combiners can be over-bright, wrong-hued, or produce
different alpha-test coverage. It is a colour-corruption class defect rather than a
total-black defect, but it compounds the other findings.

**Evidence and confidence**

Medium-high. D3D9's saturation is documented; the GLSL omission is explicit. A device test
with a two-stage `MODULATE2X` + `ADD` combiner and a known texture would confirm the
difference.

**Proposed correction**

Clamp after each stage:
```glsl
current.rgb = clamp(<colourExpr>, 0.0, 1.0);
current.a   = clamp(<alphaExpr>, 0.0, 1.0);
```
Add a host/device combiner test for a known multi-stage result. Do not clamp uniforms
(e.g. `TextureFactor`) before their use; clamp the stage result, matching D3D.

**Regression risk**

Medium. All multi-stage shaders change. Single-stage `SELECTARG1`/`MODULATE` with inputs
already in range should be unchanged.

---

### F-11 — Caps advertise `MODULATEALPHA_ADDCOLOR`, generator refuses it, engine selects it

**Exact source / function**

- `PosixD3D9Caps.cpp`, `TEXTURE_OP_CAPS`, lines 77-84: includes
  `D3DTEXOPCAPS_MODULATEALPHA_ADDCOLOR` (and `BLENDTEXTUREALPHAPM`, etc.).
- `GlesProgramText.cpp`, `colour_operation`, lines 94-115: has no case for
  `D3DTOP_MODULATEALPHA_ADDCOLOR`; falls to the refusal.
- `dx8caps.cpp`, line 654: `SupportModAlphaAddClr` is derived from that caps bit.
- `WW3D2/shader.cpp`, lines 856-864: when `Support_ModAlphaAddClr()` is true, the engine
  chooses `D3DTOP_MODULATEALPHA_ADDCOLOR` for `DETAILCOLOR_MODALPHAADDCOLOR`.
- `GlesDevice9::Gpu_Draw`, lines 842-847: if the generated program is refused, the whole
  draw is refused.

**Actual code behavior**

The backend tells the engine it supports the operation, the engine selects it for a detail
shader, and the GLES combiner generator refuses the program. The draw is dropped with a
refusal rather than falling back to `D3DTOP_ADD`. A content path that uses
`DETAILCOLOR_MODALPHAADDCOLOR` will have missing or partially missing geometry/materials.

**Expected D3D9 behavior**

A D3D9 device that advertises the cap implements the operation. If the backend cannot
implement it, it must not advertise it, so the engine's fallback (`D3DTOP_ADD`) is chosen.

**Why it can cause the observed visual defect**

Missing detail passes can make objects look untextured, transparent, or absent. This is a
content-dependent contributor, not the universal black-screen cause.

**Evidence and confidence**

High for the capability/refusal mismatch; medium for how much shipped art uses the specific
detail mode. `shader.cpp` is legacy W3D shader code that terrain/water/detail paths may
reach.

**Proposed correction**

Either implement the operation in `colour_operation`/`alpha_operation`:
```glsl
// colour
arg1.rgb + arg1.a * arg2.rgb
```
and remove the caps bit until it is implemented, or stop advertising
`D3DTEXOPCAPS_MODULATEALPHA_ADDCOLOR` (and `BLENDTEXTUREALPHAPM` if unsupported) so the
engine selects a supported fallback. Prefer implementing it and adding a combiner test.

**Regression risk**

Low-medium. Capability changes alter which shader variants the engine selects. Test detail
shaders and the fallback path.

---

### F-12 — RHW transformed-vertex path omits viewport origin and z conversion

**Exact source / function**

- `GlesProgramText.cpp`, lines 236-240:
  ```glsl
  vec2 normalised = position.xy * ViewportInverse.xy;
  gl_Position = vec4((normalised.x * 2.0 - 1.0) * w,
                     (1.0 - normalised.y * 2.0) * w,
                     position.z * w, w);
  ```
- Reference `gles_pipeline.cpp`, lines 1245-1246:
  ```cpp
  float nx = ((aPos.x - uViewportPos.x - 0.5) / uViewportPos.z) * 2.0 - 1.0;
  float ny = 1.0 - ((aPos.y - uViewportPos.y - 0.5) / uViewportPos.w) * 2.0;
  gl_Position = vec4(nx, ny * uYFlip, aPos.z * 2.0 - 1.0, 1.0);
  ```

**Actual code behavior**

The code divides by viewport width/height but does not subtract the viewport origin, and
does not convert D3D's screen-space z `[0,1]` to GL clip z `[-w,w]` via `2z-1`. The half-
pixel term is also absent.

**Expected D3D9 behavior**

D3D9 `XYZRHW` vertices are already in screen space with the viewport offset applied; x/y
are in pixels, z is in `[0,1]` (near/far). The fixed-function pipeline maps them to clip
space using the current viewport and depth range.

**Why it can cause the observed visual defect**

- If the viewport is not at (0,0) - a sub-rect UI target, split-screen, or a letterboxed
  viewport - all 2D UI is offset.
- `z` values above 0.5 are clipped or mapped to the wrong depth; RHW effects with depth
  test can disappear or occlude incorrectly.
- Half-pixel error makes text/icons blurry or misaligned.
- Full-screen UI at (0,0) with z=0 may still look mostly correct, so this can be missed by a
  "menu appears" check.

**Evidence and confidence**

High. The reference code is an explicit, tested implementation of the same conversion; the
missing terms are unambiguous.

**Proposed correction**

Pass the viewport origin/size and use:
```glsl
vec2 ndc = ((position.xy - ViewportPos.xy - 0.5) * 2.0) / ViewportSize.xy;
gl_Position = vec4(ndc.x * w, -ndc.y * w, (position.z * 2.0 - 1.0) * w, w);
```
(the existing Y negation already puts D3D top-left at GL top). Add a UI test at a non-zero
viewport and with z=0, 0.5, 1.

**Regression risk**

Medium. All `XYZRHW` draws change. Test menus, HUD, text, cursor, and any full-screen 2D
effect at normal and offset viewports.

---

### F-13 — Display mode 2640x1200 vs drawable 2390x1077, RGB565 surface vs RGBA8888 FBO

**Exact source / function**

- `SdlGameEngine.cpp`, lines 430-449: uses `SDL_GetDisplayBounds(SDL_GetPrimaryDisplay())`
  as the initial window/display size and creates a fullscreen window with that size.
- `SdlDisplays.cpp`, lines 147-162: enumerates `SDL_GetFullscreenDisplayModes` and the
  desktop mode; the game resolution is chosen from these mode entries.
- `GlesContext.cpp`, `Set_Window_Attributes`, lines 44-52: requests ES 3.1, depth 24,
  stencil 8; it does **not** request red/green/blue/alpha sizes.
- `GlesDevice9::Back_Target`, lines 436-450: compares `SDL_GetWindowSizeInPixels` with
  `FrameWidth/Height` and creates a logical-size FBO when they differ.
- `GlesDevice9::Present`, lines 1107-1114: reads the drawable size and blits/scales.

**Actual code behavior**

The log's numbers are consistent with this split:

- `SDL_GetDisplayBounds`/fullscreen mode: **2640x1200**.
- `SDL_GetWindowSizeInPixels`: **2390x1077** (system insets/cutout/DPI).
- `Parameters.BackBufferWidth/Height`: **2640x1200** (game logical size).
- `Back_Target` FBO: **GL_RGBA8 2640x1200**.
- Window surface: **RGB565 2390x1077** (SDL's chosen EGL config, no alpha request).

If the FBO path is active, every frame is rendered at 2640x1200 and linearly scaled down to
2390x1077. If it is not active, the 2640x1200 viewport is clipped by the 2390x1077 default
surface. Neither is a 1:1 presentation.

`GlesDevice9::Back_Target` logs when it takes the scaling path:
`GlesDevice9: drawing WxH into a framebuffer, scaled to the DxD surface`. The supplied log
does not include that line; if it is absent, F-06/F-07 are the more likely reason the frame
does not reach the screen.

**Expected D3D9 behavior**

The D3D9 back buffer and the window client area are the same size (or an explicit
letterboxed viewport is used). The presentation format and the back-buffer format are
consistent, and the window is opaque.

**Why it can cause the observed visual defect**

- UI is designed in 2640x1200 logical pixels; downscaling to 2390x1077 makes text/icons
  soft and may break pixel-aligned menus.
- If the FBO path is skipped, right/top parts of menus are cropped.
- RGB565 output quantizes colours (banding) and, if the surface were RGBA, alpha from the
  FBO could make the window transparent.
- The mismatch explains why the reported window size and engine viewport disagree; it is a
  real defect even if it is not the only black-screen cause.

**Evidence and confidence**

High for the mismatch (the log contains both numbers and the code paths that produce them).
Medium for the exact proportion of the visual defect that is scaling vs crop vs other
findings.

**Proposed correction**

- After `SDL_CreateWindow`, use `SDL_GetWindowSizeInPixels` as the game/back-buffer size
  (and update it on `SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED`), or implement an explicit
  virtual back buffer with aspect-preserving letterboxing.
- Request an opaque 8-bit colour surface (`SDL_GL_RED_SIZE/GREEN_SIZE/BLUE_SIZE = 8`,
  `SDL_GL_ALPHA_SIZE = 0` or an explicit RGBX config) and verify
  `SDL_GetWindowPixelFormat`. If RGBA is used, force destination alpha to 1 in the present
  pass.
- Add a startup log with display bounds, window size in points, window size in pixels,
  back-buffer size, FBO size, and selected pixel format, so the three sizes cannot diverge
  silently.

**Regression risk**

Medium. Resolution/UI layout/input scaling change. Test Android rotation, cutout/inset
devices, and desktop windowed mode.

---

### F-14 — Present blit does not force opaque alpha, validate format conversion, or letterbox

**Exact source / function**

- `GlesDevice9::Present`, lines 1103-1119: `glBlitFramebuffer(..., GL_COLOR_BUFFER_BIT,
  GL_LINEAR)` from RGBA8 to the default framebuffer.
- `GlesContext.cpp`, lines 44-52: no alpha size request.
- Reference `gles_pipeline.cpp`: present pass writes `vec4(rgb, 1.0)` (opaque), uses an
  explicit shader, and the EGL surface is configured as RGBX/opaque.

**Actual code behavior**

The blit copies the source alpha into the destination. The FBO is RGBA8 and its alpha is
whatever the engine cleared/drew (often 0 for a colour clear). If the Android surface is
RGBA8888 or the compositor honours alpha, the window can be transparent/black. The blit also
asks the driver to convert RGBA8 to RGB565 with `GL_LINEAR`; ES 3.0 allows format conversion
for normalized colour in many cases, but the combination is not validated and some drivers
reject or mis-handle linear filtering across differing formats. There is no aspect-preserving
letterbox: the image is stretched to the drawable.

**Expected D3D9 behavior**

D3D9 presentation fills the swap chain; the window is opaque unless the app explicitly uses
an alpha presentation mode. The back-buffer format and the presentation format are chosen
together.

**Why it can cause the observed visual defect**

- Transparent/black window if the compositor uses destination alpha.
- Banding from RGB565, blur from linear downscale.
- Driver-dependent present failure if the blit format/filter combination is invalid.

**Evidence and confidence**

Medium. The alpha behaviour is compositor/driver-dependent; the reference's explicit opaque
present shader is strong evidence that this path was a known problem.

**Proposed correction**

- Prefer a small present shader that samples the FBO and writes `vec4(rgb, 1.0)` to an
  opaque surface, as the reference does. This also gives control over scaling/filtering and
  letterboxing.
- If `glBlitFramebuffer` is kept, set `glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE)`,
  ensure the draw framebuffer has an alpha channel or use an RGB destination, and verify
  `glGetError` after the blit. Use `GL_NEAREST` for an exact 1:1 path or when the driver
  rejects linear format conversion.
- Add a pillarbox/letterbox path when the source and drawable aspect ratios differ.

**Regression risk**

Medium. Present-only; test opaque windows, screenshots, rotation, and aspect ratios.

---

### F-15 — `glClear` honours write masks that D3D9 `Clear` ignores

**Exact source / function**

- `GlesDevice9::Clear`, lines 991-1056: sets `glClearColor/Depthf/Stencil`, then
  `glClear(bits)`. It never changes `glColorMask`, `glDepthMask`, or `glStencilMask`.
- `GlesDevice9::Apply_State`, lines 579-580: the colour mask comes from
  `D3DRS_COLORWRITEENABLE`; depth mask from `D3DRS_ZWRITEENABLE`; stencil write mask from
  `D3DRS_STENCILWRITEMASK`.
- `W3DShaderManager.cpp`, lines 3569-3588: sets `COLORWRITEENABLE` to alpha-only/RGB-only
  around water-edge clears and does not always restore it.

**Actual code behavior**

`glClear(GL_COLOR_BUFFER_BIT)` is affected by `glColorMask`; `glClear(GL_DEPTH_BUFFER_BIT)`
is affected by `glDepthMask`; `glClear(GL_STENCIL_BUFFER_BIT)` is affected by
`glStencilMask`. D3D9 `IDirect3DDevice9::Clear` documents that the current render state
(including these write masks) does not affect the clear. The backend leaves the GL masks at
whatever the last draw set.

A concrete sequence:

1. A UI/transparent draw sets `D3DRS_ZWRITEENABLE = FALSE` (common).
2. The next frame's `Clear(D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER)` runs.
3. `glClear` writes colour but **does not clear depth** because `glDepthMask` is false.
4. The new frame's depth test runs against the previous frame's depth, so geometry can be
   occluded or fail; the result can be a black or partially missing world.

Similarly, an alpha-only colour mask from the water-edge path leaves RGB uncleared, and a
stencil write mask can leave stencil uncleared.

**Expected D3D9 behavior**

`Clear` ignores colour/depth/stencil write masks, blend, and depth/stencil test state. It
does respect the scissor rectangle. The clear is a full reset of the requested buffers
within the scissor.

**Why it can cause the observed visual defect**

This is a strong black/ghost-frame mechanism: depth not cleared, colour only partially
cleared, or stencil stale. It can begin after the first UI/transparent draw and persist,
which matches "first draw submitted, later frames black/corrupt."

**Evidence and confidence**

High for GL behaviour (clear honours masks). High for D3D9 `Clear` ignoring write masks
(documented). The only uncertainty is the last-draw state on the exact frame, but the engine
does set these masks and does not always restore them.

**Proposed correction**

At the start of `Clear`:
- save the cached/actual masks,
- force `glColorMask(TRUE,TRUE,TRUE,TRUE)`, `glDepthMask(TRUE)`, `glStencilMask(0xFF)`,
  disable scissor for a full clear (or set the D3D scissor rect for a rect clear),
- perform `glClear`,
- restore the previous masks (through `GlesState` so its cache stays coherent).
For rect clears, keep the scissor and convert the D3D top-left rectangle to GL bottom-left
(F-20).

Add tests: clear depth while `ZWRITEENABLE=FALSE`, clear colour while alpha-only, clear
stencil while a stencil write mask is partial.

**Regression risk**

Low-medium. Clear behaviour becomes D3D-correct; effects that accidentally relied on a
non-cleared buffer will change (and should). Test water edges, bloom, and frame start.

---

### F-16 — No V flip / row flip for D3D top-left UVs vs GL bottom-left texture storage

**Exact source / function**

- `GlesProgramText.cpp`, line 424: `vTexCoord%u = generated%u.xy;` - no `1.0 - v`.
- `GlesProgramText.cpp`, line 479: samples with that UV unchanged.
- `GlesResources::Upload_Level`, lines 184-206: uploads rows in CPU order, no flip.
- `GlesDevice9::Gpu_Draw` upload / texture path has no flip.
- UI RHW vertex positions are Y-flipped at line 240, but that flips screen geometry, not
  texture V.

**Actual code behavior**

D3D9 texture coordinates have (0,0) at the upper-left. OpenGL ES texture coordinates have
(0,0) at the lower-left. If `PosixImage` rows are D3D top-first (the usual `LockRect` image
order), a direct `glTexImage2D` makes texel row 0 the GL bottom, so engine UV `v=0` samples
the bottom of the image. Text glyphs, icons, panel gradients, terrain, and model textures
are vertically mirrored.

The branch contains no compensating flip anywhere: no row reverse in `Upload_Level`, no
`1.0 - v` in the generated shader, and no flipped projection for `XYZRHW` texture sampling.
The only `1.0 -` in the vertex path is the RHW screen Y.

**Expected D3D9 behavior**

D3D9 samples v=0 at the top row. GLES requires either an upload row flip, a V negation at
sample time, or a texture-coordinate convention that is flipped consistently.

**Why it can cause the observed visual defect**

- Menu text upside-down; icons upside-down; panel art mirrored. This is a direct match for
  "incorrectly rendered menus".
- 3D unit/building textures upside-down; terrain textures mirrored.
- RTT effects sampled with the same UV convention are also upside-down if their GL storage
  is bottom-up.

**Evidence and confidence**

Medium. The absence of any flip is certain; whether the CPU image rows are top-first depends
on the loaders. The reference's `prepareLevelUpload` also does not flip rows, which either
means its asset pipeline is bottom-up or it has the same latent issue. This must be settled
with a known asymmetric texture on the device, not assumed.

**Proposed correction**

Pick one convention and apply it everywhere:

- Option A (recommended if CPU rows are D3D top-first): negate V at the final sampled UV
  (`vTexCoord.y = 1.0 - vTexCoord.y`) after texgen/texture-matrix processing, or flip rows
  on upload (per-pixel for uncompressed, per-block-row for DXT), and flip RTT
  render orientation consistently.
- Option B: keep CPU rows bottom-up, and flip the image loaders that are top-first.
- Add a device test with a texture whose top half is red and bottom half green; assert the
  top of the screen is red. Test a font glyph and an icon.

**Regression risk**

Medium-high. Every textured draw changes. Do not combine with F-12's screen Y flip without
testing; screen position and texture sampling are separate axes.

---

### F-17 — Point sprites and per-vertex point size are not mapped

**Exact source / function**

- `GlesShaders::Vertex_Layout`, lines 392-394: `D3DFVF_PSIZE` advances the offset by 4 but
  adds no attribute.
- `GlesDevice9::Apply_State` / generated shader: no `gl_PointSize`, no
  `GL_PROGRAM_POINT_SIZE`.
- `W3DSnow.cpp`, lines 641, 754-776: draws `D3DPT_POINTLIST` with
  `D3DRS_POINTSPRITEENABLE`, `D3DRS_POINTSIZE`, min/max.

**Actual code behavior**

GLES renders points at the default 1-pixel size. `D3DFVF_PSIZE` bytes are skipped, and
`D3DRS_POINTSIZE` is stored but never applied. Snow and other point-sprite particles become
1-pixel dots or disappear.

**Expected D3D9 behavior**

Point sprites expand to `POINTSIZE` (clamped to min/max), and per-vertex `PSIZE` can size
each point. Texture coordinates for point sprites are generated across the sprite.

**Why it can cause the observed visual defect**

Snow/particles are nearly invisible; not a menu/black-screen defect. It is a clear
mapping gap and should be fixed or explicitly refused/logged.

**Evidence and confidence**

High from code. Snow is the known content path; other point sprites may exist.

**Proposed correction**

- Map `D3DRS_POINTSPRITEENABLE`/`D3DRS_POINTSIZE`/min/max to a shader uniform or to
  `gl_PointSize`, enable `GL_PROGRAM_POINT_SIZE`, and generate point-sprite UVs
  (`gl_PointCoord`) when the engine requests them.
- Map `D3DFVF_PSIZE` to a `float` attribute and use it when `POINTSPRITEENABLE` is on.
- If this is deferred, refuse/log point-sprite draws rather than silently drawing 1-pixel
  points.

**Regression risk**

Low. Affects point primitives only.

---

### F-18 — `DrawElementsBaseVertex` is optional but the context requests only ES 3.1

**Exact source / function**

- `GlesApi.cpp`, line 134: `GLES_OPTIONAL(DrawElementsBaseVertex, ...)`.
- `GlesApi.h`, lines 358-362: "ES 3.2 / EXT_draw_elements_base_vertex; may be NULL on a
  3.1 driver."
- `GlesContext.cpp`, lines 44-52: requests `SDL_GL_CONTEXT_MINOR_VERSION 1` (ES 3.1).
- `GlesDevice9::Gpu_Draw`, lines 935-945: uses `DrawElementsBaseVertex` when
  `call.BaseVertex != 0`, otherwise `DrawElements`.

**Actual code behavior**

The engine's dynamic vertex buffers can present non-zero `BaseVertex` values (package
offsets into a dynamic stream). On an ES 3.1 context where `glDrawElementsBaseVertex` is not
exposed, the backend refuses those draws with "base vertex on a driver without ES 3.2". On
the reported Adreno 810/ES 3.2 device the entry point is likely present, so the supplied
first draw is not necessarily affected; but the context request and the refusal are a
portability gap.

**Expected D3D9 behavior**

D3D9 `DrawIndexedPrimitive` has `BaseVertexIndex` in all cases; it is not optional.

**Why it can cause the observed visual defect**

If the entry point is NULL, many dynamic/indexed object and effect draws are dropped, which
can make units/effects disappear while static geometry and UI remain.

**Evidence and confidence**

Medium-low. The user reports ES 3.2, so the pointer is probably loaded. Verify
`GL_VERSION`/`GL_SHADING_LANGUAGE_VERSION` and the pointer in the device log. If it is
missing, this becomes a high-impact content gap.

**Proposed correction**

- Request ES 3.2 when available, and keep the 3.1 fallback.
- On a 3.1 driver without the entry point, emulate base vertex by adjusting the attribute
  base offset only when all indices can be shifted, or by rebasing the index range into a
  temporary index buffer. Refusing is acceptable only if the refusal is logged and content
  can tolerate it.
- Add a startup capability log for `glDrawElementsBaseVertex` and a test with a non-zero
  base vertex.

**Regression risk**

Low-medium. Indexed dynamic draws only.

---

### F-19 — A depth-less target can reuse an FBO that still has depth

**Exact source / function**

- `GlesResources::Framebuffer`, lines 331-335:
  ```cpp
  const bool needDepth = depth != NULL;
  const bool depthChanged = needDepth && entry.DepthSurface != depth;
  if (entry.Framebuffer != 0 && entry.Width == width && entry.Height == height && !depthChanged)
      return entry.Framebuffer;
  ```
- The FBO may already have `entry.DepthRenderbuffer` from a previous `needDepth=true` call.

**Actual code behavior**

If a colour surface is first used with a depth surface and later used with `depth == NULL`
at the same size, `depthChanged` is false, so the old FBO with depth is reused. D3D9 with no
depth-stencil surface has no depth test; the GLES FBO still has depth, so fragments can be
occluded by stale depth. `Clear` also skips depth clearing when `DepthStencil == NULL`, so
the stale depth persists.

**Expected D3D9 behavior**

Binding a colour target with no depth-stencil disables depth testing (and depth writes) for
that target; it does not silently keep a previous depth buffer.

**Why it can cause the observed visual defect**

A bloom/no-depth full-screen pass can be partially or fully occluded by old depth, making
the effect black or incomplete. This is content-dependent.

**Evidence and confidence**

High from code; the reachability depends on the engine reusing the same colour surface with
and without depth.

**Proposed correction**

Treat attachment presence as part of the cache key:
```cpp
const bool depthChanged = needDepth != (entry.DepthRenderbuffer != 0)
    || (needDepth && entry.DepthSurface != depth);
```
Rebuild the FBO when the depth attachment appears or disappears.

**Regression risk**

Low. RTT/no-depth passes only.

---

### F-20 — Rect clears use a top-left D3D Y as bottom-left `glScissor` Y

**Exact source / function**

- `GlesDevice9::Clear`, lines 1043-1053:
  ```cpp
  const int top = rect.y1 > 0 ? rect.y1 : 0;
  ...
  State.Scissor(left, top, right - left, bottom - top);
  api.Clear(bits);
  ```
- `GlesState::Scissor`, lines 348-361: passes the values straight to `glScissor`.

**Actual code behavior**

D3D `D3DRECT` coordinates are top-left origin, y down. GL `glScissor` is bottom-left origin,
y up. A D3D rect at the top of the target clears the bottom of the GL target. No engine call
site currently uses rect clears (`Clear(0, NULL, ...)` everywhere in shipped code), so this
is latent, but it is a correctness bug in the public device API.

**Expected D3D9 behavior**

Rect clears clear the specified top-left rectangle.

**Why it can cause the observed visual defect**

Only if a rect clear is added or used by a tool. Not a current cause of the device report.

**Evidence and confidence**

High from code; low current reachability.

**Proposed correction**

`glScissor(left, FrameHeight - bottom, width, height)` (and account for the current target
height, not always the back buffer). Add a rect-clear test.

**Regression risk**

Low. Rect-clear users only.

---

### F-21 — `glBlitFramebuffer` is optional but called without a null check

**Exact source / function**

- `GlesApi.cpp`, line 130: `GLES_OPTIONAL(BlitFramebuffer, ...)`.
- `GlesDevice9::Present`, line 1113: `api.BlitFramebuffer(...)`.
- `GlesResources::Blit_Target` and `GlesDevice9::Blit_To_Target` also use it.

**Actual code behavior**

If the entry point fails to load, the function pointer is NULL and the first present with a
non-zero `BackTarget` calls through NULL. On an ES 3.1 device it should be present, so this
is a defensive/portability issue.

**Expected D3D9 behavior**

Presentation does not depend on an optional GL entry point.

**Why it can cause the observed visual defect**

A crash/black frame if the pointer is missing, not the reported symptom on a 3.2 device.

**Evidence and confidence**

High from code; low likelihood on Adreno 810.

**Proposed correction**

Check the pointer before every call; fall back to a texture blit/present shader or a
`glCopyTexSubImage2D`/CPU path; log once if unavailable.

**Regression risk**

Low.

---

### F-22 — No `glGetError` after uploads, draws, clears, or blits

**Exact source / function**

- `GlesResources::Upload_Level`, lines 184-206: no error check after
  `glTexImage2D`/`glCompressedTexImage2D`.
- `GlesResources::Chain`, `Framebuffer`, `Download`: no error checks.
- `GlesDevice9::Gpu_Draw` after `glDrawArrays`/`glDrawElements`;
  `GlesDevice9::Clear`; `GlesDevice9::Present`; no checks.
- `GlesContext::Create` drains errors once at startup, which hides nothing later.

**Actual code behavior**

GL errors are sticky until queried. `INVALID_ENUM` from F-02, `INVALID_OPERATION` from a
bad FBO/blit, and `INVALID_VALUE` from an upload are never observed. The device log can say
`submitted=1, refused=0` while GL has rejected the work.

**Expected D3D9 behavior**

D3D9 debug/runtime returns an `HRESULT` or debug output for invalid calls; the backend's
`RenderResult` is supposed to propagate failure.

**Why it can cause the observed visual defect**

It does not cause the defect by itself, but it makes every other finding invisible and
prevents the log from distinguishing submission from a drawn frame. This is why the
"first draw submitted" evidence is insufficient.

**Evidence and confidence**

High.

**Proposed correction**

- Add a checked wrapper: after texture upload, program link, FBO creation, draw, clear, and
  present blit, query `glGetError`; log the first occurrence per site with the program key,
  texture format/size, target, and draw call. Rate-limit.
- Make texture upload failure propagate into `Bind_Textures` (F-03) rather than only a
  counter.
- Add the error state to the `PRESENT_RETURNED` milestone.

**Regression risk**

Low (performance only; querying every draw can stall, so once-per-site or debug-gated).

---

### F-23 — Non-2D textures are silently bound as unit 0

**Exact source / function**

- `GlesDevice9::Bind_Textures`, line 651:
  ```cpp
  if (texture != NULL && texture->GetType() == D3DRTYPE_TEXTURE) { ... }
  ```
  Cube/volume textures fall through to `name = 0`.
- `GlesResources` has no cube/volume upload path (only `GL_TEXTURE_2D`).
- The engine resource layer does implement `IDirect3DCubeTexture9`
  (`PosixResources9.cpp`), and `assetmgr.cpp:1151` can create `CubeTextureClass`.

**Actual code behavior**

If a cube/volume texture is bound, the stage is marked bound in the combiner key, the
shader samples a sampler, but the bound name is 0 (default/incomplete). The draw is not
refused. The runtime currently appears not to use cube textures in shipped Generals art, so
this is latent.

**Expected D3D9 behavior**

Cube sampling uses the cube faces; volume sampling uses the volume.

**Why it can cause the observed visual defect**

Black/undefined environment-map content if cube art is reached.

**Evidence and confidence**

Medium. Code path is clear; content reachability is not proven.

**Proposed correction**

Either implement cube/volume GL textures and bind the correct target, or refuse the draw
with a clear reason instead of binding 0. Add a capability check so the engine does not
select cube paths.

**Regression risk**

Low.

---

### F-24 — `D3DTA_TEMP` and `D3DRESULTARG` are only partially modelled

**Exact source / function**

- `GlesProgramText.cpp`, `colour_argument`, lines 69-73: `D3DTA_TEMP` maps to `zhTemp`.
- `zhTemp` is initialised at line 473 but never assigned from a stage result.
- `Build_Combiner_Description` / `GlesProgramKey` do not read `D3DTSS_RESULTARG`; the
  backend default is `D3DTA_CURRENT` (`PosixDevice9Draw.cpp:172`).
- Engine code sets `RESULTARG` only to `CURRENT` (commented-out/legacy uses in
  `dx8wrapper.cpp`).

**Actual code behavior**

If a shader writes a stage result to `D3DTA_TEMP` and reads it later, the GLSL reads the
zero-initialised `zhTemp`, not the written value. Current engine content uses `CURRENT`, so
this is latent.

**Expected D3D9 behavior**

`D3DRESULTARG` selects `CURRENT` or `TEMP`; `D3DTA_TEMP` reads the temporary register.

**Why it can cause the observed visual defect**

Wrong multi-stage effects if temp-result shaders are used. Not a current menu/black-screen
cause.

**Evidence and confidence**

High from code; low reachability.

**Proposed correction**

Track a `ResultArg` per stage in the description/key and emit `zhTemp = current;` when the
result is `TEMP`; read `zhTemp` in later stages. Or stop advertising/refuse temp-result
combiner variants.

**Regression risk**

Low.

---

### F-25 — Minor D3D9 state that is stored but not mapped

These do not individually explain the report, but they are gaps between the advertised
D3D9 device and the GLES implementation. They are listed so the next phase does not
mistake "state accepted" for "state implemented."

| State / feature | Actual GLES behavior | D3D9 expected | Impact | Proposed correction | Risk |
| --- | --- | --- | --- | --- | --- |
| `D3DRS_BLENDFACTOR` | Stored; `blend_factor(D3DBLEND_BLENDFACTOR)` returns `GL_ONE`; no `glBlendColor` | Constant colour factor from the state | Wrong glow/blend if content uses it; engine default is white | `glBlendColor` from the state; map to `GL_CONSTANT_COLOR/ALPHA` | Low |
| `D3DRS_SHADEMODE` flat | Stored; shader always interpolates | Flat shading | Shadow-volume stencil geometry is colour-independent; other flat content differs | Add a flat qualifier or per-vertex selection | Low |
| `D3DRS_MULTISAMPLEANTIALIAS` | Stored; no GLES MSAA | MSAA on/off | Aliasing; not corruption | Request MSAA config/FBO or document unsupported | Low |
| `D3DRS_DITHERENABLE` | Stored; ignored | Dithering | Slight banding | Leave off or map to shader dither | Low |
| `D3DRS_SRGBWRITEENABLE` | Stored; ignored | sRGB write | Colour-space differences if enabled | Use `GL_FRAMEBUFFER_SRGB`/sRGB formats | Low |
| `D3DRS_POINTSIZE*` | Stored; ignored | Point size | Snow 1px (F-17) | See F-17 | Low |
| `D3DFVF_PSIZE` | Offset advanced, no attribute | Per-vertex point size | Snow/particles | See F-17 | Low |
| `D3DRS_TWOSIDEDSTENCILMODE` | Not handled | Two-sided stencil | Engine does not set it | Add `glStencilFuncSeparate`/`glStencilOpSeparate` if needed | Low |
| `D3DRS_CLIPPLANEENABLE` | Draw refused | User clip planes | Engine default 0; correct to refuse | Keep refusal; log if engine ever enables | Low |
| `D3DRS_FILLMODE` wireframe | Draw refused | Wireframe | Debug-only path | Keep refusal; GLES has no polygon mode | Low |
| `D3DFVF_XYZB*` | Refused | Vertex blending | Engine no XYZB FVF | Keep refusal; add test if content changes | Low |
| Table fog | Refused | Fog table | Engine uses vertex fog | Keep refusal; add test if content changes | Low |
| Cube/volume textures | Bound as 0 | Cube/volume sampling | Latent (F-23) | See F-23 | Low |

Exact sources for the F-25 rows:

- `D3DRS_BLENDFACTOR`: `GlesDevice9::Apply_State` (`GlesDevice9.cpp:542-555`) and
  `blend_factor` (`GlesDevice9.cpp:160-180`).
- `D3DRS_SHADEMODE`, `D3DRS_MULTISAMPLEANTIALIAS`, `D3DRS_DITHERENABLE`,
  `D3DRS_SRGBWRITEENABLE`, `D3DRS_POINTSIZE*`, `D3DRS_TWOSIDEDSTENCILMODE`,
  `D3DRS_CLIPPLANEENABLE`, `D3DRS_FILLMODE`: `GlesDevice9::Gpu_Draw` policy checks and
  `GlesDevice9::Apply_State` (`GlesDevice9.cpp:785-793`, 538-590), plus the generated
  program in `GlesProgramText.cpp`.
- `D3DFVF_PSIZE` / `D3DFVF_XYZB*`: `GlesShaders::Vertex_Layout`
  (`GlesShaders.cpp:366-399`) and `GlesDevice9::Gpu_Draw` (`GlesDevice9.cpp:814-818`).
- Table fog: `GlesDevice9::Gpu_Draw` (`GlesDevice9.cpp:827-838`) and
  `GlesProgramText.cpp` fog expression (`GlesProgramText.cpp:159-166`).
- Cube/volume textures: `GlesDevice9::Bind_Textures` (`GlesDevice9.cpp:642-676`) and
  `GlesResources::Texture` (`GlesResources.cpp:209-250`).

---

## 6. Area-by-area audit

### 6.1 Shader creation, compilation, linking, caching, uniforms, failure handling

**Audited and sound**

- `GlesShaders::Compile_Stage` compiles, reads the info log, attaches, and deletes the
  shader (`GlesShaders.cpp:198-224`).
- `GlesShaders::Make` links, reads the program info log, deletes on failure, stores the
  refusal, and dumps the source (`GlesShaders.cpp:226-282`).
- The program cache is keyed by the generated text/description (`GlesProgramKey.cpp`); the
  key includes combiner operations, texture-bound flags, lighting/pipeline state, FVF, and
  engine program IDs. A failed program is stored with its refusal, so it is not retried
  every draw.
- `GlesShaders::Introspect` binds uniform blocks 0/1 and resolves sampler locations for
  fixed-function and engine programs (`GlesShaders.cpp:281-330`).
- `GlesDevice9::Bind_Constants` uploads the vertex/pixel UBOs with the size reported by the
  driver and double-buffers as needed (`GlesDevice9.cpp:592-608`, `Upload_Constants`).
- `GlesDevice9::Gpu_Draw` refuses a zero program and logs the reason
  (`GlesDevice9.cpp:842-847`).

**Defects / gaps**

- F-01: fixed-function transform/normal/fog/texture matrices are transposed.
- F-10: combiner results are not clamped per stage.
- F-11: advertised combiner op not implemented; whole draw refused.
- F-03: texture upload failure is not reflected in the program/key.
- F-22: no GL error checks after compile/link/upload/draw.
- F-24: temp/result-arg semantics not modelled.
- Engine HLSL programs are translated by `translate_hlsl` and use row-vector `mul`; they
  are not affected by F-01, but their samplers/UBO bindings still depend on the same
  texture-upload and RTT storage conventions.

**Conclusion:** shader creation/caching itself is not the black-screen cause. The generated
fixed-function math and the texture/target inputs are.

### 6.2 FVF, vertex declarations, vertex/index buffers, primitive types, transformed vertices

**Audited and sound**

- `GlesShaders::Vertex_Layout` maps `XYZ`/`XYZRHW`, normal, diffuse/specular (normalised
  bytes), and texture sets with per-set widths (`GlesShaders::Vertex_Layout`,
  `GlesTexCoord`). `D3DFVF_PSIZE` is the exception (F-17).
- `GlesDevice9::Gpu_Draw` binds stream 0, handles user vertices, uses
  `GlesTexCoord::Stride`, binds attributes with the correct normalisation, and chooses
  `DrawArrays`/`DrawElements`/`DrawElementsBaseVertex` (`GlesDevice9.cpp:876-948`).
- Indexed draws bind the index buffer with `call.StartIndex * indexSize`; `MinVertex` is
  used for CPU-side checks, and `BaseVertex` is passed to GL when available.
- Primitive conversion is a direct `GL_POINTS/LINES/LINE_STRIP/TRIANGLES/TRIANGLE_STRIP/
  TRIANGLE_FAN` mapping (`GlesDevice9.cpp:45-65`), with vertex-count conversion.
- `FVF==0` (vertex declaration) is refused; the engine uses FVF (`GlesDevice9.cpp:795-799`).
- `D3DFVF_XYZB*` is refused; no shipped FVF uses it (prior audit and `dx8fvf.h`).
- Dynamic buffer upload uses whole-buffer orphaning and dirty ranges
  (`GlesResources::Buffer`), avoiding writing into a store a submitted draw may still read.

**Defects / gaps**

- F-01: the WVP/normal/texture transforms used by these attributes are transposed.
- F-12: `XYZRHW` z/viewport mapping.
- F-17: `PSIZE` and point sprites.
- F-18: optional base vertex on ES 3.1.
- F-16: texture coordinates are not V-flipped.
- Multi-stream skinning is not implemented (`GlesDevice9` reads stream 0 only); the engine's
  CPU-skinned meshes put transformed positions in stream 0, so this is currently acceptable,
  but it is a capability limit.

**Conclusion:** the vertex-format plumbing is mostly correct; the transform convention and
2D depth mapping are not.

### 6.3 D3D9 render-state translation

**Audited and sound**

- Blend: `ALPHABLENDENABLE`, `SRCBLEND`, `DESTBLEND`, `BLENDOP`, separate alpha
  (`SEPARATEALPHABLENDENABLE`, `SRCBLENDALPHA`, `DESTBLENDALPHA`, `BLENDOPALPHA`) are
  mapped in `GlesDevice9::Apply_State` / `blend_factor` / `blend_equation`.
- Depth: `ZENABLE`, `ZFUNC`, `ZWRITEENABLE` map to depth test/func/mask.
- Stencil: `STENCILENABLE/FUNC/REF/MASK/FAIL/ZFAIL/PASS/WRITEMASK` map to GL stencil.
- Culling: D3D's clockwise front face is mapped via `glFrontFace(GL_CW)` and
  `CULLMODE` -> front/back/none (`GlesDevice9.cpp:573-576`).
- Colour mask: `D3DRS_COLORWRITEENABLE` -> `glColorMask`.
- Polygon offset: `SLOPESCALEDEPTHBIAS`/`DEPTHBIAS` -> `glPolygonOffset`.
- Alpha test and fog are generated into the shader (not fixed-function GL state), keyed by
  the combiner/pipeline description.
- Wireframe, user clip planes, table fog, and blend-weighted positions are refused with
  reasons; these are not used by shipped content.
- `GLES-RAW02` already documented the refusal matrix and the texture gaps; this audit does
  not regress those.

**Defects / gaps**

- F-15: `Clear` does not neutralise write masks (and rect scissor Y is wrong).
- F-10: combiner results not clamped.
- F-11: caps/generator mismatch for `MODULATEALPHA_ADDCOLOR`.
- F-17: point size/point sprite state ignored.
- F-25: minor state not mapped.
- `D3DRS_BLENDFACTOR` is not uploaded to `glBlendColor`; `D3DBLEND_BLENDFACTOR` is mapped
  to `GL_ONE`, which is only correct for the default white factor.

**Conclusion:** the state translation is broad and mostly complete. The most serious state
defect is `Clear` not reproducing D3D9's mask-independent clear, which can leave depth
uncleared.

### 6.4 Textures: creation, upload, formats, row pitch, alpha, mips, samplers, stages

**Audited and sound**

- `Gles_Texture_Storage_Of` maps A8R8G8B8/X8R8G8B8 to `GL_RGBA8` with a BGR sampler swizzle
  and X8 alpha=1; R5G6B5 to `GL_RGB565` with no swizzle; L8/A8/A8L8 to R8/R8/RG8 with
  channel swizzles; DXT1/2/3/4/5 to S3TC formats (or CPU decode).
- `Gles_Mip_Plan_Of` fixes the "one-level texture + mipmapped min filter = incomplete black"
  defect: it uploads every available level, sets `GL_TEXTURE_MAX_LEVEL`, and clamps the
  filter to the chain the texture has (`GlesResources.cpp`, prior `GLES-RAW02`).
- `Upload_Level` sets `GL_UNPACK_ALIGNMENT=1`, so tightly packed rows (including 16-bit and
  DXT) are not over-read.
- DXT without S3TC is decoded on the CPU to RGBA8; DXT2/4 use the DXT3/5 block formats.
- Sampler state is cached per unit and per sampler object; `GlesDevice9::Bind_Textures`
  uses a two-phase unit-resolution to stop an upload from stealing unit 0 from stage 0.
- Texture mip/filter/wrap and max level are applied; `GL_TEXTURE_MAX_LEVEL` is object state.

**Defects / gaps**

- F-02: `_REV` types are invalid on ES.
- F-03: upload failure samples black instead of refusing/falling back.
- F-04: RTT textures get the upload swizzle even though GL stores logical RGBA.
- F-08/F-09: readback row order and BGRA portability.
- F-16: V orientation.
- F-23: cube/volume textures.
- `D3DSAMP_MAXANISOTROPY` is not mapped; filtering is less sharp at grazing angles, not
  corrupt.
- `D3DSAMP_MIPMAPLODBIAS` is not mapped; texture selection can differ, not corrupt.
- `D3DSAMP_BORDERCOLOR` is not mapped; border addressing would use GL's default, if used.
- `D3DTSS_TEXTURETRANSFORMFLAGS` projected divide uses `max(z, 0.0001)`; D3D's divide is
  by w/z per the matrix, and the code comments claim the water matrix puts w in z. Keep this
  under review with F-01; after the matrix fix, test water projection.

**Conclusion:** the format/mip work from RAW 02 is valuable, but the two 16-bit formats and
the render-target storage convention are still broken. The texture path alone can produce
black text/shroud/terrain and colour-swapped RTT effects.

### 6.5 Back buffer, render targets, viewport, scissor, clear, present

**Audited and sound**

- `GlesDevice9::Reset` recreates the back-buffer surface, resets the state cache, and
  releases stale GPU objects.
- `Back_Target` creates an RGBA8 FBO with a depth/stencil renderbuffer and falls back to
  `GL_DEPTH_COMPONENT16` if packed depth/stencil is incomplete.
- `Bind_Target` binds the back-buffer FBO or a custom FBO and sets `FrameWidth/Height`.
- `Apply_State` sets the viewport and depth range from the D3D viewport for every draw.
- `Clear` sets colour/depth/stencil values and supports rect scissor clears.
- `Present` has a scaled blit path for logical != drawable and a direct path when equal.
- `Sample_Frame` exists specifically to distinguish "drew something" from "drew black",
  which is the right diagnostic instinct.

**Defects / gaps**

- F-05: private uninitialised depth; no sharing with the D3D depth surface.
- F-06: FBO failure/direct indistinguishable; present can create an empty FBO.
- F-07: present uses last target's `FrameWidth/Height`.
- F-13: logical vs drawable size; RGB565 vs RGBA8.
- F-14: present alpha/format/letterbox.
- F-15: clear masks.
- F-19: depth-less target reuses depth.
- F-20: rect scissor Y.
- F-21: optional blit pointer.
- F-22: no GL error checks.

**Conclusion:** target and present management is the second-largest source of black screens
after the shader math. The most damaging sequence is a frame drawn direct (because the
surface was not ready or the FBO failed) followed by a present that creates a fresh empty
FBO.

### 6.6 UI rendering: transformed vertices, text, icons, alpha, clipping, texture stages

**What the UI path uses**

- `Render2DClass`/`W3DText`/`Render2DSentence` emit `D3DFVF_XYZRHW | D3DFVF_DIFFUSE |
  D3DFVF_TEX1` draws with premultiplied/alpha-blended textures.
- The GLES vertex program takes the `XYZRHW` branch (`GlesProgramText.cpp:236-240`), so UI
  positions are **not** affected by F-01's `mul_rows` bug (the position matrix is bypassed).
- The pixel program is the fixed-function combiner; UI typically uses one stage
  (`MODULATE` texture x diffuse) with alpha blending.
- Clipping: the engine sets `D3DRS_SCISSORTESTENABLE = 0`; UI clipping is usually done by
  geometry/UV/alpha, not by scissor.
- Text/font textures are A4R4G4B4 (`font3d.cpp:115`, `render2dsentence.cpp:432,786`).
- Icons/panels are generally A8R8G8B8 (swizzled correctly for upload).

**UI-specific defects**

- F-02: font texture upload fails -> text black/missing. This is the strongest UI-specific
  cause.
- F-16: if CPU rows are D3D top-first, glyphs/icons/panels are vertically mirrored.
- F-12: if the UI viewport is not full-screen or z is not 0, positions/depth are wrong.
- F-10: multi-stage UI combiners can be over-bright/wrong.
- F-04: any UI that samples an RTT (bloom/water background) gets swapped colours.
- F-15: a previous UI draw can leave depth write disabled, causing the next frame's depth
  clear to fail.
- F-13: 2640->2390 scaling blurs text and shifts pixel-aligned UI; if the FBO path is
  skipped, UI is cropped.
- F-06/F-07: UI can be drawn correctly into the default framebuffer and then covered by an
  empty FBO present.

**UI conclusion:** the UI is not failing because "2D is unsupported." It is failing because
its font texture format is invalid, its texture orientation may be wrong, its scaling is
non-native, and the shared present/clear path can discard the frame. A UI-only test should
isolate these: load a known A8R8G8B8 icon (should work except V flip), then an A4R4G4B4
font (should fail), then draw at 2640x1200 vs 2390x1077 and check scaling/cropping.

---

## 7. RGB565 / RGBA8888 and logical vs drawable dimensions

The report's two size/format pairs are not contradictory; they describe different layers:

| Layer | Reported value | Source |
| --- | --- | --- |
| Display bounds / fullscreen mode | 2640x1200 | `SDL_GetDisplayBounds` / `SDL_GetFullscreenDisplayModes` |
| Window drawable | 2390x1077 | `SDL_GetWindowSizeInPixels` |
| Game logical back buffer / viewport | 2640x1200 | `Parameters.BackBufferWidth/Height`, `GlesDevice9::FrameWidth/Height` |
| Back-buffer FBO | RGBA8888 (`GL_RGBA8`) | `GlesDevice9::Back_Target` |
| Window surface | RGB565 | SDL/EGL config chosen without RGB/alpha size requests |

`GlesContext::Set_Window_Attributes` (`GlesContext.cpp:44-52`) requests ES 3.1, depth 24,
and stencil 8, but **not** `SDL_GL_RED_SIZE/GREEN_SIZE/BLUE_SIZE/ALPHA_SIZE`. SDL/EGL is
therefore free to choose RGB565. The engine's FBO is created explicitly as `GL_RGBA8`
(`GlesDevice9.cpp:457-458`), so the frame is RGBA8888 until the present blit converts it to
RGB565. RGB565 output explains colour banding; it does **not** by itself explain a black
screen.

The size split is more serious. The game starts with the display bounds/fullscreen mode
(2640x1200) and creates a fullscreen window; Android reports a smaller drawable
(2390x1077) because of system insets/cutout/DPI. `Back_Target` is designed to handle exactly
that: it renders the logical 2640x1200 frame into an FBO and scales it to 2390x1077. That
works only if the FBO path is actually taken and the present reads the right FBO. If the FBO
is not created, `Bind_Target` still returns success and the 2640 viewport is clipped by the
2390 surface; if present creates a new empty FBO, the frame is black. Both are F-06/F-07.

Input is scaled from window points to the game size (`SdlInput_toGamePixels`), so if the
frame is scaled, clicks still map. If the frame is cropped, clicks on the cropped area do
not map to what the user sees.

**Correction direction:** either make the game logical size equal the drawable size, or
implement a real virtual back buffer with aspect-preserving letterboxing. Request an opaque
8-bit colour config and verify it. Add a single startup line that prints all four values
(display, points, pixels, back buffer, FBO, pixel format) so this cannot be misread.

---

## 8. The `D3DXCompileShader` failure is not the renderer failure

`D3DXCompileShader` is the optional D3D9 HLSL bytecode compiler. Off Windows it returns
`D3DERR_NOTAVAILABLE` (`d3dx9posix.cpp`). The call is reached from
`CombinerShaderCache::Get_Pixel_Shader` / `CombinerShaderBinding` only when
`CombinerShaders_Are_Enabled()` (the `-ffshader` diagnostic), as documented in
`GLES-RAW02-RENDER-COMPATIBILITY.md` §3. The cache stores `NULL` and the binding returns
early; the shipped fixed-function path uses `GlesProgramText` for the same combiner
description. The log line is therefore expected and does not explain black geometry or
menus. Do not "fix" it by adding a D3DX compiler stub that changes the rendering path.

---

## 9. Comparison with the reference GLES port

Reference: `https://github.com/MYSOREZ/GeneralsZH-Android-Port` (D3D8, WebGL/GLES). Treat as
a technical reference only; do not transplant its D3D8 implementation into this D3D9
renderer.

Relevant reference mechanisms, and how they map to this branch:

| Reference mechanism | What it does | This branch status |
| --- | --- | --- |
| `mat4` uniforms and `uWorld * vec4(aPos,1)` in the vertex shader | Applies matrices with GLSL column-vector semantics after the reference's own upload convention | This branch uses D3D row-major data plus a hand-written `mul_rows`; that helper transposes the result (F-01). Do not copy the reference's matrix upload without checking its CPU-side transpose; fix the helper in this branch. |
| `uYFlip` (`-1` backbuffer, `+1` RTT) and explicit RHW viewport subtract/`z*2-1` (`gles_pipeline.cpp:1245-1246, 1268`) | Keeps clip Y and RHW depth consistent | This branch flips RHW screen Y but omits viewport origin and `z*2-1` (F-12). |
| `prepareLevelUpload` BGRA->RGBA conversion; `A4R4G4B4` short rotate to core `GL_UNSIGNED_SHORT_4_4_4_4`; `A1R5G5B5` to core `GL_UNSIGNED_SHORT_5_5_5_1` (`gles_pipeline.cpp:1683-1740`) | Avoids desktop-only enums; converts channels on CPU | This branch uses desktop `_REV` types and a sampler swizzle (F-02). The core-type + swizzle fix is equivalent; the CPU rotate is a different implementation. |
| `readbackRenderTarget` RGBA->BGRA and explicit row-order comment (`gles_pipeline.cpp:4017-4055`) | Makes RTT readback match D3D bytes | This branch reads back raw with no flip/channel conversion (F-04/F-08). |
| Present shader writing `vec4(rgb, 1.0)`, EGL RGBX/opaque surface, virtual backbuffer/pillarbox | Opaque, format-safe, aspect-aware present | This branch blits RGBA8->RGB565 with source alpha and no letterbox (F-13/F-14). |
| SGSR/virtual backbuffer viewport/scissor handling (`setVirtualBackbuffer`) | Keeps logical/render/viewport sizes distinct | This branch has no virtual-backbuffer abstraction; it conflates `FrameWidth/Height` with the current target (F-06/F-07/F-13). |
| Shadow `CopyRects` note: GLES `CopyRects` is CPU/readback; DXVK does a real copy | Explains projected-shadow corruption on GLES | This branch has the same class of hazard: RTT readback is raw/flipped/swapped (F-04/F-08). |

What **not** to copy: the reference's D3D8 device interface, its D3D8 shader model, and its
D3D8 state names. This branch is D3D9 (`IDirect3DDevice9`, `SdlVertexConstants`,
`GlesProgramKey`); the useful part is the GLES storage/present/orientation discipline, not
the API layer.

---

## 10. Verification plan (no rendering code changed in this phase)

The audit findings are static. The next phase must prove each fix on the device, not infer
it from a successful submit.

### 10.1 Host tests to add/strengthen

1. **Numeric matrix test (F-01).** Generate or evaluate the fixed-function vertex GLSL for a
   known translation/rotation/projection; compare `gl_Position` against a row-vector
   reference (the same values used by the HLSL `mul(row, WVP)` test). Do not assert only
   that the string contains `mul_rows`.
2. **Upload type allowlist (F-02).** Assert every `Gles_Texture_Storage::Type` is one of the
   ES 3.0 core types (`GL_UNSIGNED_BYTE`, `GL_UNSIGNED_SHORT_5_6_5`,
   `GL_UNSIGNED_SHORT_4_4_4_4`, `GL_UNSIGNED_SHORT_5_5_5_1`, etc.); fail on `_REV`.
3. **Render-target storage test (F-04).** Simulate a known clear/draw pattern into an
   A8R8G8B8 RTT, sample with an identity program, read back, and assert logical RGBA and
   BGRA bytes.
4. **Depth-sharing test (F-05).** Use one depth surface with two colour targets; assert the
   depth contents persist and that a fresh target is initialised deterministically.
5. **Present target test (F-06/F-07).** Force `Back_Target` failure/direct and verify the
   viewport and present source; draw direct then present and assert the frame is not
   replaced by an empty FBO.
6. **Readback orientation test (F-08).** Top-half red / bottom-half green RTT; assert CPU
   row order and channel order.
7. **Combiner clamp/op test (F-10/F-11).** Two-stage `MODULATE2X`/`ADD` and
   `MODULATEALPHA_ADDCOLOR`; assert generated expression and a known numeric result.
8. **RHW viewport/z test (F-12).** Non-zero viewport origin and z=0/0.5/1; assert clip
   coordinates.
9. **Clear-mask test (F-15).** Set depth write false / alpha-only colour mask, call Clear,
   assert all requested buffers are cleared.

Existing tests that should keep passing: `gles_texture_test.cpp`, `gles_texcoord_test.cpp`,
`test_ffreference.cpp`, `test_ffvertex.cpp`, `test_posix_draw_resolve.cpp`,
`test_engineshader` and the GLES state/program tests. Run them before and after any fix.

### 10.2 Device probes, in order

1. **Startup capability line:** `GL_VENDOR`, `GL_RENDERER`, `GL_VERSION`,
   `GL_SHADING_LANGUAGE_VERSION`, `GL_MAX_TEXTURE_SIZE`, `GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS`,
   and the `glDrawElementsBaseVertex`/`glBlitFramebuffer` pointers. Confirm the context is
   ES 3.2 and whether the optional entries exist.
2. **Target line:** log display bounds, window points, window pixels, `Parameters` back
   buffer, FBO size/format, drawable pixel format, and whether `Back_Target` returned 0,
   direct, or an FBO. The existing `GlesDevice9: drawing ... scaled to ...` line is a good
   start; add the failure/direct distinction.
3. **GL error probe:** after the first font/A4R4G4B4 upload, the first A1R5G5B5 terrain
   upload, the first custom-FBO bind, and the first present blit, query `glGetError` and
   print the stage/format/size. This will confirm F-02/F-05/F-14 directly.
4. **Pixel sample:** the existing `Sample_Frame` must read the **same** target that was
   presented, after the present source is chosen, not before a possible empty-FBO blit.
   Print `sample: N of M pixels non-black` and the target name.
5. **Isolation renders:**
   - Draw only an A8R8G8B8 full-screen triangle with an identity WVP; if it is black,
     F-01/F-06/F-07 dominate.
   - Draw only UI/text at 2390x1077; if text is black, F-02; if upside-down, F-16; if
     cropped, F-06/F-13.
   - Disable the shroud render; if the world returns, F-02's A4R4G4B4 shroud is confirmed.
   - Render one RTT clear to red and sample it; if blue/black, F-04/F-05 confirm.
   - Present after a full-screen RTT with no UI; if black, F-07 confirms.

### 10.3 What would count as "fixed"

Not "ENGINE_READY", not "MAIN_LOOP", not `FIRST_DRAW_SUBMITTED`, and not a linked shader.
The minimum evidence is:

- a non-black `Sample_Frame` from the target that was presented;
- `glGetError() == GL_NO_ERROR` at the checked sites;
- a known texture (top-half red / bottom-half green, and a known font glyph) showing the
  correct orientation and channels;
- a known RTT (red clear, then sample/readback) showing red, not blue/black;
- a known UI layout at the device's drawable size with no crop and no text loss;
- the same checks after rotation and after a scene with water/bloom/shadow RTTs.

---

## 11. Ranked hypotheses for the observed symptoms

This ranking is for the next phase, not a claim of certainty. The first four are
source-proven and sufficient on their own.

1. **Fixed-function 3D transform transpose (F-01).** Explains black/corrupt 3D, wrong
   lighting/fog, wrong scrolling, and a working 2D UI path.
2. **A4R4G4B4/A1R5G5B5 `_REV` upload failure (F-02) plus black sampling (F-03).** Explains
   missing/corrupt text, black shroud over a live UI, black water/terrain layers.
3. **RTT storage/depth defects (F-04/F-05).** Explains water/bloom/menu-background
   corruption and "black world with live UI" when effects render to textures.
4. **Present target selection (F-06/F-07).** Explains first-frame or effect-frame black
   screens even when draws are submitted, and the misleading sample-before-blit.
5. **Clear masks (F-15).** Explains progressive black/ghost frames after UI/transparent
   draws, especially when the depth buffer is not cleared.
6. **Logical/drawable/RGB565 (F-13/F-14).** Explains soft/cropped UI, banding, and
   compositor-dependent transparency; less likely to be the sole black-screen cause.
7. **Texture orientation (F-16), RHW depth (F-12), combiner clamp/op (F-10/F-11).**
   Explain specific corruption patterns once the frame is otherwise visible.
8. **Point sprites/base vertex/minor state (F-17/F-18/F-25).** Content-specific and not
   universal.

---

## 12. Conclusion and next-phase constraints

- The renderer is **not fixed** and is **not proven to render a correct frame**.
- Initialization, program link, `ENGINE_READY`, `MAIN_LOOP`, and a submitted first draw are
  necessary but not sufficient. The first draw can be submitted with a transposed matrix, a
  black font texture, an uninitialized depth buffer, and a present that copies an empty FBO.
- This phase changes no rendering code. It commits only this audit.
- The next phase should fix in this order, one verified step at a time:
  1. F-01 matrix convention (numeric host test + identity/translation device test);
  2. F-02/F-03 texture upload types and failure handling (font/shroud/terrain device tests);
  3. F-05/F-04 render-target depth sharing and channel convention (RTT colour/depth tests);
  4. F-06/F-07/F-15 present/clear target state (draw-direct-then-present and clear-mask
     tests);
  5. F-08/F-09 readback orientation/channels;
  6. F-10/F-11/F-12 combiner/RHW correctness;
  7. F-13/F-14/F-16 sizing/format/orientation, with a known-pattern UI test;
  8. F-17/F-18/F-19/F-20/F-21/F-22/F-23/F-24/F-25 as capacity and diagnostics.

Do not merge a "fix" that only makes initialization or the first draw succeed. The acceptance
gate is a non-black, correctly oriented, correctly coloured frame sampled from the target
that was actually presented, plus GL error cleanliness at the checked sites.


---

## 13. RAW 2 repair status (shader and vertex pipeline)

This section records the changes made after the read-only audit. It is deliberately narrow:
only defects in shader generation, shader failure handling, FVF/attribute conversion, and the
transformed-vertex path were changed. Texture upload, render-target storage, clear masks,
present target selection, readback and sizing (F-02..F-09, F-13..F-16) remain open.

### 13.1 Changed findings

| Finding | File / function | Correction | Test evidence |
|---|---|---|---|
| F-01 | `GlesProgramText.cpp`, `Gles_Fixed_Function_Vertex_GLSL`, `mul_rows` | D3D9 matrices are row-major and applied to row vectors (`v * M`). The uniform carries M's rows, so the generated helper now computes `transpose(M) * v` (`dot(vec4(rows[0].x, ...), v)`), not `M * v`. This also fixes `WorldView`, `NormalTransform` and every `TextureMatrix`. | `run_gles_texcoord_test.sh`: 105 text checks, and all generated vertex programs compile as GLSL ES 3.10 with `glslangValidator`. |
| F-10 | `GlesProgramText.cpp`, `Gles_Fixed_Function_Pixel_GLSL` | Each stage's colour and alpha result is clamped to `[0,1]` before the next stage reads `D3DTA_CURRENT`, matching D3D9 stage semantics. | Two-stage combiner text checks; 14 generated programs compile. |
| F-11 | `GlesProgramText.cpp`, `colour_operation` / `alpha_operation` | Added the five advertised operations the generator refused: `BLENDTEXTUREALPHAPM`, `MODULATEALPHA_ADDCOLOR`, `MODULATECOLOR_ADDALPHA`, `MODULATEINVALPHA_ADDCOLOR`, `MODULATEINVCOLOR_ADDALPHA`. Formulas match `ffshader.cpp` / `ffreference.cpp`. Added `D3DTOP_DISABLE` pass-through. `DOTPRODUCT3` now remaps both operands to `[-1,1]`, saturates the dot, and writes the result to alpha as D3D9 does. | Operation-specific text checks; one fragment per operation is compiled by `glslangValidator`. |
| F-12 | `GlesProgramText.cpp`; `PosixDevice9Draw.cpp`, `Build_Constants`; `SdlConstants.h`; `GlesDevice9.cpp`, `Apply_State` | RHW x/y subtract `ViewportInverse.zw` (the D3D viewport origin) and the D3D half-pixel before the divide; z becomes `2z-1` in GL clip space. `ViewportInverse.zw` is now populated from `D3DVIEWPORT9.X/Y`; the GL viewport Y is flipped from D3D's top-left origin. | RHW text checks; viewport-origin assertion in `test_posix_draw_resolve.cpp`. |
| F-17 | `GlesShaders.cpp`, `Vertex_Layout`; `GlesProgramText.cpp`; `SdlConstants.h`; `PosixDevice9Draw.cpp`, `Build_Constants`; `GlesDevice9.cpp`, `Gpu_Draw` | `D3DFVF_PSIZE` now gets attribute location 8 and writes `gl_PointSize`, clamped by `D3DRS_POINTSIZE_MIN/MAX`; without PSIZE the shader uses `D3DRS_POINTSIZE`. `PointSize` was appended to `SdlVertexConstants` and the generated `VertexPipeline` block; the unused-location disable loop covers location 8. | Point-size text checks; PSIZE vertex program compiles; `SdlConstants.h` packing `static_assert` passes. |
| D3DX path | `ffshadercache.cpp`, `CombinerShaderCache_Get` | On non-Windows the cache no longer calls the Windows-only `D3DXCompileShader`. It reports once that native backends compile their own programs and returns no D3D9 bytecode shader; the GLES fixed-function generator is the path that runs. | Source-only change; `ffshadercache.cpp` syntax-checked. The Windows branch is unchanged. |
| Failure handling | `GlesShaders.cpp`, `Make`; `GlesDevice9.cpp`, `Gpu_Draw` | Compile and link failures already returned `Program == 0` with the driver info log in `Refusal`; `Gpu_Draw` refuses that draw. A successful link now prints the program id, key and uniform-block sizes once. New GL error probes at `draw-bind`, `draw-arrays`/`draw-indexed`, `clear` and `present` print the first error at each site (opt-in after the first eight draws/presents via `ZH_GLES_GPU_ERRORS`). First-draw diagnostics now include stride, base offset, index/base-vertex and the linked program id. | No renderer success is claimed from these lines; they exist to prove the next failure or the next correct frame. |

### 13.2 What the changes do not prove

- A linked program and a submitted draw are still not a correct frame. The audit's acceptance
  gate remains a non-black, correctly oriented, correctly coloured sample from the target that
  was presented.
- F-02/F-03 (A4R4G4B4/A1R5G5B5 `_REV` uploads), F-04/F-05 (RTT storage/depth), F-06/F-07
  (present target selection), F-08/F-09 (readback), F-13/F-14/F-16 (sizing/format/orientation)
  and the remaining state gaps are not fixed by this phase.
- The PSIZE change covers the vertex size and `gl_PointSize`; `D3DRS_POINTSPRITEENABLE` and
  point-sprite texture-coordinate replacement are still not modelled.
- F-18 (`DrawElementsBaseVertex` on an ES 3.1 context) is unchanged.

### 13.3 Verification commands

```sh
bash GeneralsMD/Code/Tests/run_gles_texcoord_test.sh
bash GeneralsMD/Code/Tests/run_gles_program_cache_test.sh
bash GeneralsMD/Code/Tests/run_gles_milestones_test.sh
bash GeneralsMD/Code/Tests/run_gles_state_test.sh
bash GeneralsMD/Code/Tests/run_gles_texture_test.sh
```

`run_gles_texcoord_test.sh` reports 105 checks and compiles 14 generated GLSL ES 3.10 programs
when `glslangValidator` is installed. The other scripts above pass on the same tree. These are
host checks of the generator and cache, not a device render.

---

## 14. RAW 3 repair status — render state, scissor, blending, texture failure

Date: 2026-12-01. This section records the repair work performed after the read-only audit. It
does **not** claim device verification. The workspace has no Android NDK/SDK or device access,
so the evidence is source inspection plus the host tests named below. A green host test only
proves the host-visible rule and the generated text; it does not prove that Adreno 810 accepted
a program, completed a texture, or presented a correct frame.

### 14.1 Changes made and their D3D9 contract

| Finding | Source and function | Actual behaviour after the change | D3D9 behaviour it restores | Why the old path caused the symptom | Confidence | Regression risk |
| --- | --- | --- | --- | --- | --- | --- |
| F-02 | `GlesTexture.cpp`, `Gles_Texture_Storage_Of` | `A4R4G4B4` uses core `GL_UNSIGNED_SHORT_4_4_4_4` with sampler channels `(G, B, A, R)`; `A1R5G5B5` is repacked to `R5G5B5A1` and uploaded as core `GL_UNSIGNED_SHORT_5_5_5_1`. | D3D9 decodes the 16-bit words it stores; GLES must receive a type it defines. | The old types were desktop-only `_REV` enums. `glTexImage2D` raised `GL_INVALID_ENUM`; the texture remained incomplete and sampled as black. Font, shroud, water's 1x1 white texture and 16-bit terrain use these formats. | High for the enum error; Medium for the exact A4 channel order until a device checkerboard is captured. | Medium. The A4 word is `A R G B` high-to-low and the core GL word is `R G B A`; reading the D3D word directly puts `A` in GL's red channel. The `(G, B, A, R)` swizzle reverses that. If a driver disagrees with the ES packing order, red and blue swap; the host test pins the intended mapping, not the driver. |
| F-03 | `GlesResources::Chain` / `Upload_Level`, `GlesDevice9::Bind_Textures`, `Gpu_Draw` | `Upload_Level` returns false and names the GL error; `Chain` drops the incomplete texture and returns 0; `Bind_Textures` returns false; `Gpu_Draw` calls `Refuse` instead of submitting. | A D3D9 texture that cannot be created/updated is not silently replaced by whatever was last bound to unit 0. | Previously the resources map could hold a partial texture, or unit 0 retained the last upload; a later draw sampled the wrong image or black. | High from source; the error path is now explicit. | Medium. Sticky `GL_INVALID_*` from an unrelated earlier call can make a valid upload look failed. `Upload_Level` drains at most 16 errors and refuses one draw rather than hanging or corrupting. A device log is needed to see whether Adreno produces a benign error here. |
| F-04 | `GlesResources::Texture` / `Chain` target flag; `Framebuffer` and `Blit_Target` pass `true` | Render-target images do not get the upload BGRA sampler swizzle. Ordinary uploaded `A8R8G8B8`/`X8R8G8B8` images keep it. | A D3D9 texture stores BGRA words; a GL framebuffer stores the shader's logical RGBA. Sampling the result must not apply the upload swizzle. | Before, sampling a render target exchanged red and blue, and a target sampled twice could compound the error. | High. | Medium. A surface used both as an upload source and as a render target now rebuilds the GL texture when its role changes (the cache records `Target`). That costs one upload on the transition, not a wrong frame. |
| F-07 | `GlesDevice9::Present` | `FrameWidth`/`FrameHeight` are reset to `Parameters.BackBufferWidth/Height` before sampling and before `Back_Target()` and the present blit. | D3D9 `Present` presents the swap chain's back buffer, not the last render target's surface. | A render-to-texture draw left `FrameWidth/Height` at the target size. The present then selected or created an FBO at that size and blitted the wrong region. | High. | Low. It only renames the target the present already needs. |
| F-15 | `GlesDevice9::Clear` | The function records the current colour/depth/stencil write masks, forces all writes open for the clear, then restores the D3D state and the scissor rectangle. | D3D9 `Clear` ignores `D3DRS_COLORWRITEENABLE`, `D3DRS_ZWRITEENABLE` and `D3DRS_STENCILWRITEMASK`; the clear is not a draw. | A draw that had disabled a channel left `glClear` unable to write it; the frame or depth stayed stale/black. | High. | Low. `glClear` still honours `GL_SCISSOR_TEST`, matching D3D's rect semantics. Restoring the masks through `GlesState` keeps the cache and the driver in agreement. |
| F-20 | `GlesDevice9::Clear`, `Apply_Scissor_State`, `PosixDevice9::SetScissorRect` | Rect clears convert the D3D top-left rectangle to a GL bottom-left rectangle with `FrameHeight - bottom`; the scissor is clamped to the current target; an empty rect sets a zero-size scissor rather than clearing the whole target. | D3D9 `D3DRECT` rows are top-left; `glScissor` rows are bottom-left. | The old rect clear passed the top edge as the bottom edge, so it cleared the vertically mirrored region. | High. | Low-Medium. The conversion uses the current target's height, not the viewport height, which is correct when a sub-viewport is active. |
| Scissor state | `D3D9Posix.h` (`IDirect3DDevice9::SetScissorRect`), `PosixDevice9.{h,cpp}`, `GlesDevice9::Apply_State`/`Apply_Scissor_State` | `SetScissorRect` stores the rectangle; `Apply_Scissor_State` maps it, and both the create and `Reset` paths initialise it to the full back buffer. | D3D9 has a device scissor rectangle independent of the viewport. | Before, the state flag could be enabled but the rectangle was never set or translated, so UI clipping either did nothing or used a stale/GL-bottom rectangle. | High for the mapping; no current engine caller was found, so it is latent for the menus until the UI path calls `SetScissorRect`. | Low. The base class gained a pure virtual; the only concrete device implements it. |
| F-22 / blend | `GlesState::BlendColor`, `GlesDevice9::Apply_State`, `Validate_State` | `D3DRS_BLENDFACTOR` is uploaded with `glBlendColor`; `D3DBLEND_BOTHSRCALPHA`/`BOTHINVSRCALPHA` set both factors; every blend factor/equation is translated and validated; `D3DBLEND_SRCALPHASAT` is rejected as a destination (GLES forbids it). | D3D9 blend factor modes and the both-source-alpha shorthand. | The old translator returned `GL_ONE` for `BLENDFACTOR`, so a glow or constant-alpha blend used the wrong factor. | High. | Low. The engine's default factor is white; no change for ordinary alpha blending. |
| F-10/F-11/F-24 | `GlesProgramText.cpp` combiner generator | `D3DTOP_MULTIPLYADD` now emits `arg0 + arg1 * arg2` (colour and alpha); `D3DTA_CONSTANT` uses `D3DTSS_CONSTANT`; `D3DTSS_RESULTARG` can write and read `D3DTA_TEMP`; every stage result is clamped before the next stage reads it. | D3D9 texture-stage arithmetic, constant register and temporary register. | The old MULTIPLYADD expression used `arg2 + arg1 * arg0`; a two-stage UI or terrain combiner therefore produced the wrong colour. `D3DTA_CONSTANT` read `current`, and a TEMP result was not modelled. | High for the formula; host-generated GLSL compiles. | Medium. `MULTIPLYADD` and TEMP are now live paths; the host test pins the text and GLSL ES 3.10 compile. A device visual check is still required for a combiner that uses them. |
| F-19 | `GlesResources::Framebuffer` | A cached FBO is rebuilt when the requested depth attachment differs, including when depth is removed (`NULL`). | A D3D9 depth-less render target must not keep testing against a previous depth surface. | The old `depthChanged` test was true only when depth was present, so turning depth off silently kept the old depth buffer. | High. | Low. One extra FBO rebuild on a target that changes depth mode. |

The A4/A1 change supersedes the read-only recommendation in F-02 that said only to swap
`_REV` for the core type and keep the old channel swizzle. Keeping the old `(B, G, R, A)`
swizzle with the core `4_4_4_4` type would map D3D's alpha into sampled red and D3D's red into
sampled blue. The implemented A4 swizzle is `(G, B, A, R)`.

### 14.2 Verification performed

Host tests, all green on this workspace:

```
bash GeneralsMD/Code/Tests/run_gles_draw_path_cost_test.sh   # OK 78 checks
bash GeneralsMD/Code/Tests/run_gles_milestones_test.sh       # OK 41 checks
bash GeneralsMD/Code/Tests/run_gles_probe2d_test.sh          # OK 61 checks
bash GeneralsMD/Code/Tests/run_gles_profiler_test.sh         # OK 36 checks
bash GeneralsMD/Code/Tests/run_gles_program_cache_test.sh    # cache/check text OK
bash GeneralsMD/Code/Tests/run_gles_resource_lifetime_test.sh # OK 20 checks
bash GeneralsMD/Code/Tests/run_gles_stage_bindings_test.sh   # OK 23 checks
bash GeneralsMD/Code/Tests/run_gles_state_test.sh            # OK 75 checks
bash GeneralsMD/Code/Tests/run_gles_texcoord_test.sh         # OK 109 checks, 14 GLSL programs compile
bash GeneralsMD/Code/Tests/run_gles_texture_levels_test.sh   # OK 25 checks
bash GeneralsMD/Code/Tests/run_gles_texture_test.sh          # OK 100 checks
```

The tests prove: the A4/A1 storage description and channel mapping, upload-error propagation,
the FBO depth-change rule, the scissor Y conversion and blend constant path, and that the
generated programs (including MULTIPLYADD and TEMP) pass a GLSL ES 3.10 front end. They do not
prove an Android EGL configuration, driver texture completeness, or the presented pixels.

### 14.3 Remaining findings — do not treat as fixed

These are deliberately not closed in this phase. They can still produce black, corrupted or
wrongly placed output on the reported Adreno device. **§15 records the RAW 4 repairs that
closed or narrowed some of these rows; read §14.3 together with §15.4.**

| Finding | Remaining actual behaviour | Why it can still matter | Proposed correction |
| --- | --- | --- | --- |
| F-05 | Custom FBOs allocate a private depth renderbuffer rather than the shared D3D depth surface. | A target that expects the engine's depth is cleared/tested independently; shadows, water and menu layers can show wrong depth. | Share the D3D depth surface as a renderbuffer/texture, or document and enforce that every target owns and clears its depth. |
| F-06 | A failed back-buffer FBO falls back to the default framebuffer with a log line; `Present` then blits only when `Back_Target()` returns non-zero. | A driver that rejects the FBO silently draws at the wrong scale; the log is the only signal. | Make `Bind_Target` fail the frame or expose the fallback as an explicit refusal; add a device assertion. |
| F-08/F-09 | `Download` reads GL bottom-up RGBA into a D3D top-down image; `Read_Default_Framebuffer` still names `GL_BGRA`. | Render-target readback used by screenshots or copied textures is vertically flipped or channel-swapped. | Read with a defined RGBA format, flip rows into the D3D image and swap R/B for `A8R8G8B8`; probe `GL_BGRA` support before using it. |
| F-13 | Logical back buffer 2640x1200 and drawable 2390x1077 differ; the EGL surface is RGB565 while the FBO is RGBA8888. | The present path scales, but a mismatched aspect/letterbox and RGB565 round-trip can still soften or crop the picture. | Decide one logical size, set the viewport from the target, and validate the EGL config; test both dimensions on the device. |
| F-14 | Present blit does not force opaque alpha and does not letterbox. | An RGBA8888 default framebuffer can make the surface translucent or composite unpredictably; aspect mismatch stretches the UI. | Force alpha 1 in the blit or use an opaque EGL config; add letterboxing if the aspect must be preserved. |
| F-16 | Textures are uploaded top-down and sampled with the engine's D3D V coordinates; no explicit row flip. | Usually this is correct because GL's first uploaded row is its bottom row, but a source path that uploads GL-bottom-first or a target readback can invert only part of the scene. | Add a device checkerboard with a known top-left marker; flip rows only at the one boundary that needs it. Do not mix this with the transformed-vertex Y conversion. |
| F-18 | `DrawElementsBaseVertex` is used when present but the context requests only ES 3.1. | A device without the optional entry point refuses indexed draws that use a base vertex. | Request ES 3.2 / `EXT_draw_elements_base_vertex` explicitly, or add the index-buffer offset fallback. |
| F-21/F-22 | `glBlitFramebuffer` is called without a null check; error checks cover uploads, draw-bind and present, not every path. | An ES 3.0 context without the entry point crashes or leaves errors sticky. | Check the entry point once at context creation; add a bounded per-frame error check in debug builds. |
| F-23 | A non-2D texture is recorded as a bound stage but no sampler unit receives it. | A draw that legitimately uses a cube/volume texture samples the previous unit or black. | Refuse non-2D textures at bind time, or implement the sampler type and target. |
| F-25 | Minor D3D9 state is stored but not mapped. | Only if content uses it; none is the primary black-screen path. | Keep the refusal list explicit and test each state the engine actually sets. |

### 14.4 What would count as fixed

The renderer is not fixed by reaching `ENGINE_READY`, submitting the first draw, or passing
the host tests. A device capture must show, at minimum:

1. A known A4R4G4B4 and A1R5G5B5 checkerboard with the expected top-left marker and colours.
2. A font string and a menu panel rendered with the expected orientation, alpha and clipping.
3. A render-to-texture result sampled without a red/blue exchange and presented at the
   correct scale and orientation.
4. `FIRST_FRAME_PRESENTED` with a non-black `Sample_Frame` result and no `GL_INVALID_*` from
   the upload, draw-bind, draw or present checks.
5. No repetitive refusal of a texture or program that the engine believes it created.

Until those are captured, the findings in §14.3 remain open and the renderer remains
unverified on the reported hardware.

---

## 15. RAW 4 repair status — textures, render targets, readback and presentation

Date: 2026-12-01. Branch: `Kilo/dist-code-link-fix`.

This section records the fourth repair pass. It does **not** claim device verification. The
workspace has no Android NDK/SDK and no Adreno 810 device. The evidence is source inspection
plus the host tests named in §15.3. A green host test proves only the host-visible conversion
and the recording-API call sequence; it does not prove that Adreno accepted the texture, that
the framebuffer was complete, or that the presented pixels are correct.

The defects addressed here are the texture/readback and render-target defects listed as open
after §14. F-01, F-02/F-03, F-10/F-11/F-12, F-15, F-17, F-19, F-20 and the blend constant are
already repaired in §13/§14 and are not re-described except where RAW 4 depended on them.

### 15.1 What changed

| Finding | Source and function | Actual code behaviour after this pass | Expected D3D9 behaviour | Why the old behaviour can show the reported defect | Evidence / confidence | Proposed correction | Regression risk |
| --- | --- | --- | --- | --- | --- | --- | --- |
| F-08, F-09 | `GlesResources::Read_Framebuffer_Into_Image`, `GlesResources::Download`, `GlesResources::Read_Default_Into_Image`, `GlesResources::Read_Default_Framebuffer`; `GlesDevice9::GetRenderTargetData`, `GlesDevice9::GetFrontBufferData` | Reads a defined `GL_RGBA`/`GL_UNSIGNED_BYTE` image into a temporary buffer, flips the rows so row 0 is the top row, then encodes each pixel with `posixEncodePixel(image.format(), ...)`. `Download` reads the target FBO; `GetRenderTargetData` uses the same helper; `GetFrontBufferData` reads the top-left back-buffer region. `GL_BGRA` is no longer used. | D3D9 readback fills a top-down surface in the surface's own format. A8R8G8B8 memory is BGRA; R5G6B5 is 16-bit packed; an X format writes its unused alpha as opaque. | Old code wrote GL's bottom row into D3D's top row and, for A8R8G8B8, wrote logical RGBA bytes into memory D3D reads as BGRA. Projected shadows, decals, screenshots and video readback were vertically mirrored and/or red-blue swapped. `GL_BGRA` readback could fail with `GL_INVALID_ENUM` on an ES 3.x driver without the extension. | High for the API row order and channel order; `gles_texture_levels_test` renders a 2x2 target, reads red bottom / blue top, and asserts the D3D bytes `[B,G,R,A]` in top-down order. It does not assert device pixels. | The one readback path now reads RGBA, flips rows and encodes the D3D format. `GetFrontBufferData` keeps the destination's top-left convention for a larger destination, and rejects a destination smaller than the read region. | Medium. Shadow/readback content changes. The helper uses `posixCanEncode`; a format it cannot encode (DXT targets) is refused rather than written as something else. Test projected shadows, decals, screenshots and any `StretchRect`/`UpdateSurface` CPU fallback that consumes the result. |
| F-05 | `GlesResources::Framebuffer`, `GlesResources::Forget_Targets_With_Depth`; `GlesDevice9::Bind_Target`, `GlesDevice9::Clear_Fresh_Target_Depth`, `GlesDevice9::Back_Target`, `GlesDevice9::Release_Back_Target` | A custom FBO now borrows the back target's depth renderbuffer when the engine passes the back-buffer depth surface and the target matches the back-buffer dimensions. Otherwise it still makes a private depth renderbuffer, but marks it `depthCreated`; `Bind_Target` clears that new depth to 1.0 and stencil to 0 with the colour mask off and scissor off, then restores the D3D state. A back target that rejected a packed depth/stencil attachment falls back to depth-only and records `BackTargetHasStencil = false`; `Release_Back_Target` drops every FBO that borrowed its depth. | D3D9 has one current depth surface. `SetRenderTarget(colour, backBufferDepth)` uses that exact storage; the engine expects its contents to persist across target switches. A new target with a private depth must not contain undefined values. | A private, uncleared depth buffer reads as "everything is nearer" on Adreno, so every depth-tested RTT fragment can fail and the RTT comes back black. The engine's own comment in `W3DShaderManager.cpp` describes this as "a black world under a live UI". The old code always created a private depth buffer, even when the engine passed the back-buffer depth surface. | High that the old code never shared; Medium-High that undefined depth caused the observed RTT failure on this device. The host test proves the FBO rebuild on a depth attachment change and the depth-created rule; it cannot prove Adreno's undefined-depth value. | The shared path covers the common non-MSAA RTT case where the game renders 2640x1200 offscreen and passes the back-buffer depth. The private fallback is still used when the target size differs or no back target exists; it is cleared before its first draw and logged. A full depth-renderbuffer cache keyed by every D3D depth surface is still not implemented. | Medium-High. Sharing depth changes RTT depth/stencil visibility and can expose effects that were accidentally working with a fresh buffer. The clear path now touches `GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT`; a driver that has no stencil attachment ignores that bit. Test bloom, water, shadows and menu layers, and a target smaller than the back buffer. |
| F-06, F-07 | `GlesDevice9::Bind_Target`, `GlesDevice9::Present`, `GlesDevice9::Sample_Frame`; new fields `FrameBackTarget` / `FrameBackTargetKnown` in `GlesDevice9.h` | The back-buffer branch of `Bind_Target` records the actual target (`0` for the default framebuffer, or the back-target FBO). `Present` and the one-shot frame sample use that recorded target. `Present` never calls `Back_Target()` to create a target after the frame's draws; if no back-buffer draw was recorded it presents the default framebuffer. It also binds the default framebuffer before the present when the recorded target is `0`, covering a frame whose last draw was a render-to-texture pass. | D3D9 draws and presents the same back buffer. The last render target does not change the present source, and a present never creates an empty surface. | The old `Present` re-evaluated `Back_Target()` after the draws. If the draws took the direct path (surface size matched) but the drawable changed by present time, `Present` could create a new empty FBO and blit it over a good default framebuffer. A stale `FrameWidth/Height` also selected the wrong rectangle. The symptom is a black or empty frame while the draw log says success. | High from the source. The host tests do not instantiate the SDL window or the device; this is a code-state proof, not an Adreno capture. | The target is a recorded fact, not a query. `Bind_Target` is the only place that selects the back target; `Present` cannot select another one. `Sample_Frame` reads the same recorded target. | Medium. Every frame's target selection now follows the recorded draw target. Test startup (surface not ready), a frame that draws only an RTT, resize/rotation, and the FBO-incomplete fallback. |
| F-13, F-14 | `GlesDevice9::Present`, new `GlesDevice9::Make_Default_Opaque`, new `GlesDevice9::Report_Frame_Target`, `GlesDevice9::Gles_Create_Frame`; `GlesApi.h` adds `GL_VIEWPORT`, `GL_*_BITS` | `Present` honours the D3D source/destination rectangles when the offscreen path is used, converts top-left D3D Y to bottom-left GL Y, and leaves the default framebuffer's alpha opaque when the EGL config has alpha. `Report_Frame_Target` logs logical back-buffer, SDL window points, drawable pixels, offscreen target, viewport and default RGBA bit depths once per distinct combination. | D3D9 `Present` can scale a source rectangle into a destination rectangle on the same swap chain. D3D9 presents colour; the alpha channel of the back buffer is not used to composite the window. A logical surface and a drawable surface are allowed to differ, but the relationship must be explicit. | An RGBA default framebuffer can hand the Android compositor a frame alpha of 0, making the window translucent or composited over black. A viewport/FBO size that disagrees with the drawable crops menus and UI. The old blit ignored the supplied rectangles. | High for the alpha and rectangle code paths; Medium for the exact Adreno configuration until the new `frame target ... default_rgba=` line is captured. | The present blit uses the supplied rectangles; alpha is forced to 1 when the default framebuffer has an alpha channel; the diagnostic reports all sizing/format inputs instead of guessing. No EGL config is forced, so an RGB565 surface is still allowed and still reported. | Low-Medium. Forcing only the alpha channel leaves RGB untouched. The rectangle path is inactive when the engine passes `NULL`, which is the normal case. Device-test window resize/rotation and a non-full-window present. |
| F-19 (extended) | `GlesResources::Framebuffer`, `GlesResources::TargetEntry` | A cached FBO is also rebuilt when the colour image address, the colour owner, the depth owner or the borrowed depth renderbuffer changed. The old test compared only the depth pointer and the width/height. | A D3D9 surface created after the old one died is a different resource even if the allocator reused its address. Its FBO must attach the new texture and depth storage. | An address-reused surface could keep an FBO attached to a deleted GL texture or a stale depth renderbuffer. The frame then samples the old picture or has no valid attachments, producing corrupted menus or black RTTs. | High from the source; the host test switches depth surfaces and asserts a new FBO name. | Owner identity (`Gles_Owner::Identity` plus `Lifetime`) and image address are part of the cache key. Borrowed depth is part of it too. | Low. One extra FBO rebuild when a surface is recreated; no change for a live surface with unchanged attachments. |
| Row pitch (new) | `GlesResources::Upload_Level` | Each level checks `width > 0`, `height > 0`, a non-null CPU image, and a packed row pitch equal to `ceil(width / blockWidth) * bytesPerBlock`. A padded row is refused with the pitch values in the reason; the chain is dropped by the existing F-03 path. | D3D9 texture levels have a defined pitch and storage. Reading a padded row as a packed row shifts every row and every mip level. | The old upload passed `image.bytes()` to `glTexImage2D` with `GL_UNPACK_ALIGNMENT` 1 but did not verify `image.rowPitch()`. A future CPU path with padded rows would upload skewed rows; a zero-sized level could leave an incomplete texture. | High for the invariant; no current caller was found that creates padded rows. The new test exercises the packed path and per-level chain. | Refuse a pitch the uploader does not implement, rather than silently reading it as packed. If padded rows become necessary, add `GL_UNPACK_ROW_LENGTH` behind a state-cache method, not a raw `glPixelStorei`. | Low for current content. A future padded image now fails visibly instead of rendering skewed. |
| Diagnostics (F-13/F-22) | `GlesDevice9::Report_Frame_Target`, `GlesDevice9::Back_Target`, `GlesResources::Framebuffer`, `GlesDevice9::Clear_Fresh_Target_Depth` | Startup and every distinct present report the logical/drawable/offscreen/viewport/bit-depth tuple. `Back_Target` reports a zero drawable once and reports the back target's dimensions. A target rebuild names whether colour or depth changed. A fresh private depth is named as such. | A D3D9 device has one presentation size and one back-buffer format. A diagnostic must show whether the engine's logical size, SDL's points and pixels, the GL viewport and the FBO agree. | The supplied log has RGB565 at 2390x1077 and RGBA8888 at 2640x1200. Without the tuple, a crop or scale cannot be attributed to the EGL config, the logical size or the viewport. | High as an observation; the device has not yet produced the new line. | Log the tuple once per change, not once per frame. The line deliberately does not force an EGL format. | Low. A few `fprintf` calls on target creation/change only; no per-draw cost. |

### 15.2 What was audited but not changed in RAW 4

| Area | Files and functions inspected | Result |
| --- | --- | --- |
| Shader creation, compilation, linking, caching, uniforms, failure handling | `GlesShaders.cpp` (`Make`, `Vertex_Layout`, introspection, cache), `GlesProgramText.cpp`, `GlesProgramKey.cpp`, `GlesDevice9::Gpu_Draw` | No new confirmed defect in this pass. Compile/link failure still returns a refusal and the draw is not submitted. The native backend still does not produce D3D9 bytecode; `D3DXCompileShader` remains the optional `-ffshader` path and is not the fixed-function renderer (§8). |
| FVF, vertex declarations, vertex/index buffers, primitives, transformed vertices | `GlesDevice9::Gpu_Draw`, `GlesShaders::Vertex_Layout`, `PosixDevice9Draw.cpp`, `GlesProgramText.cpp` | No RAW 4 change. F-12 (RHW viewport origin/z) and F-17 (point size) are prior repairs. F-18 (`DrawElementsBaseVertex` on ES 3.1) remains open. |
| D3D9 render state | `GlesDevice9::Apply_State`, `GlesDevice9::Validate_State`, `GlesState.cpp` | No RAW 4 change. F-15 (clear masks), F-19 (depth presence), F-20 (scissor Y), blend factors and the combiner are prior repairs. |
| Texture formats, upload formats, alpha handling | `GlesTexture.cpp` (`Gles_Texture_Storage_Of`, `Gles_Texture_Repack_A1R5G5B5`, DXT decode), `GlesResources::Texture` / `Chain` / `Upload_Level` | Supported current formats are checked in `gles_texture_test` (100 checks). A4R4G4B4 uses core `4_4_4_4` with `(G,B,A,R)`; A1R5G5B5 is repacked; A8R8G8B8/X8R8G8B8 upload with `(B,G,R,A)`; L8/L16/A8L8 map luminance and alpha; R5G6B5 uses core `GL_RGB565`. `D3DFMT_R8G8B8`, `D3DFMT_X1R5G5B5`, `D3DFMT_X4R4G4B4` are not advertised by `PosixDirect3D9` caps and are not supported by the GLES storage table; the engine therefore does not select them. No new defect found. |
| Mipmaps and sampler states | `GlesTexture.cpp` (`Gles_Mip_Plan_Of`), `GlesResources::Chain`, `GlesState::TextureParameters` | No RAW 4 change. Per-level version tracking, autogen generation and `GL_TEXTURE_MAX_LEVEL` are covered by `gles_texture_levels_test` (32 checks). The sampler state is applied to a sampler object per texture unit. No confirmed mipmap defect was found in this pass. |
| Back buffer, viewport, scissor, clear | `GlesDevice9::Back_Target`, `Bind_Target`, `Apply_State`, `Apply_Scissor_State`, `Clear` | F-07 and F-13/F-14 are addressed in §15.1. F-20 and F-15 remain prior repairs. The viewport is still the D3D viewport inverted with `FrameHeight`, which is the current draw target's height. |
| UI rendering: transformed vertices, text, icons, alpha, clipping, texture stages | `GlesProgramText.cpp` RHW path, `GlesDevice9::Apply_Scissor_State`, `GlesStageBindings`, `GlesState::Blend*` | No RAW 4 change. F-12, F-15, F-20 and the stage-combiner repairs are prior. The RAW 4 alpha present rule prevents a UI frame with alpha 0 from making the whole window invisible; it does not claim UI text is correct. |
| RGB565 / RGBA8888 and logical vs drawable | `GlesDevice9::Back_Target`, `GlesDevice9::Present`, `GlesDevice9::Report_Frame_Target`, `GlesContext` | The backend now reports the actual tuple and does not force a format. When `BackBufferWidth/Height` differ from SDL's drawable pixels, `Back_Target` creates an RGBA8 FBO, the engine draws the logical viewport into it, and `Present` blits/scales it to the drawable default framebuffer. The default framebuffer can remain RGB565; the FBO is not assumed to match it. A mismatch in *logical* dimensions (2640x1200) versus *drawable* (2390x1077) is a scale, not a channel conversion; the displayed aspect can still be wrong if the engine and SDL disagree on the intended aspect. |

### 15.3 Verification performed

Host tests, all green on this workspace:

```
bash GeneralsMD/Code/Tests/run_gles_draw_path_cost_test.sh    # OK 78 checks
bash GeneralsMD/Code/Tests/run_gles_milestones_test.sh        # OK 41 checks
bash GeneralsMD/Code/Tests/run_gles_probe2d_test.sh           # OK 61 checks
bash GeneralsMD/Code/Tests/run_gles_profiler_test.sh          # OK 36 checks
bash GeneralsMD/Code/Tests/run_gles_program_cache_test.sh     # cache/check text OK
bash GeneralsMD/Code/Tests/run_gles_resource_lifetime_test.sh # OK 20 checks
bash GeneralsMD/Code/Tests/run_gles_stage_bindings_test.sh    # OK 23 checks
bash GeneralsMD/Code/Tests/run_gles_state_test.sh             # OK 75 checks
bash GeneralsMD/Code/Tests/run_gles_texcoord_test.sh          # OK 109 checks, 14 GLSL programs compile
bash GeneralsMD/Code/Tests/run_gles_texture_levels_test.sh    # OK 32 checks
bash GeneralsMD/Code/Tests/run_gles_texture_test.sh           # OK 100 checks
```

New or strengthened host coverage in `gles_texture_levels_test.cpp`:

- a 2x2 A8R8G8B8 render target is read back from a recorded bottom-up RGBA image and
  asserted to be BGRA in top-down D3D row order;
- changing the depth surface passed to `GlesResources::Framebuffer` returns a new framebuffer
  name, proving the owner/depth cache key rebuild;
- the resource tests now link `PosixPixelCodec.cpp` because readback uses the one D3D pixel
  encoder instead of a second channel-order table.

These tests do not prove an Android EGL configuration, texture completeness on Adreno, an
FBO complete after a driver-specific depth/stencil attachment, or the presented pixels.

### 15.4 Remaining findings — do not treat as fixed

| Finding | Remaining actual behaviour | Why it can still matter | Proposed correction |
| --- | --- | --- | --- |
| F-05 (partial) | Custom targets borrow the back target's depth only when the engine passes the back-buffer depth surface and the target dimensions equal the back-buffer dimensions. A custom target of another size, or any case where no back target exists (drawable == logical size), still gets a private depth renderbuffer. That private depth is now cleared on creation, but its contents are not shared with the D3D depth surface. | Effects that expect the exact shared depth contents across target switches (non-MSAA RTT in the direct path, a different-size shadow target) can still see different depth/stencil persistence. The initial all-fragments-fail case is removed. | Add a depth-renderbuffer cache keyed by `IDirect3DSurface9` and owner for all dimensions, or attach the default framebuffer's depth through an FBO when the drawable is the logical size. Device-test a depth-tested RTT with the back buffer and a smaller shadow RTT. |
| F-06 (fallback) | `Back_Target` still logs and returns 0 when the offscreen FBO cannot be created; `Bind_Target` still returns success and draws the logical viewport into the default framebuffer. `Present` no longer creates a new FBO, so it cannot blit an empty target over the frame, but the fallback still clips a logical viewport larger than the drawable. | A driver that rejects the back target on a device with a logical/drawable mismatch still crops the frame. The log is the only signal. | Expose the fallback as an explicit refusal or clamp the viewport to the default drawable, and add a device assertion that logs the fallback. |
| F-13 (partial) | The tuple is logged, but the EGL config is not validated or forced; logical and drawable aspect are not reconciled. | If the engine and SDL disagree on the intended aspect, the present scales 2640x1200 into 2390x1077 with a different aspect and the UI can still look stretched. | Decide one logical aspect, set the display mode and the present destination rect from it, and test both sizes on the device. |
| F-14 (partial) | Source/destination rectangles and opaque alpha are implemented, but the default present path with `NULL` rectangles still stretches to the full drawable; there is no letterbox. | A non-matching aspect still stretches rather than letterboxes. | Add a letterbox destination rect when the aspect differs, if the engine does not already choose one. |
| F-16 | Texture orientation is still the existing top-down upload plus D3D V convention; this pass did not add a row flip to texture upload or sampling. | A path that mixes GL-bottom-first uploads with D3D top-down coordinates can still invert only part of the scene. | Add a device checkerboard with a top-left marker; flip rows only at the one boundary that needs it, not in both readback and sampling. |
| F-18 | `DrawElementsBaseVertex` remains optional with an ES 3.1 context request. | A device without the optional entry point refuses indexed draws with a base vertex. | Request ES 3.2 / the extension explicitly, or add the index-buffer offset fallback. |
| F-21/F-22 (partial) | `glBlitFramebuffer` is still called without a null check; readback now checks `glGetError`, but uploads/draws/clears have only the existing bounded sites. | An ES 3.0 context without the blit entry point crashes or leaves errors sticky. | Check the entry point at context creation; add a bounded per-frame error check in debug builds. |
| F-23/F-24/F-25 | Non-2D textures, `D3DTA_TEMP`/`D3DRESULTARG` edge cases and minor state remain as in §14. | Only if content uses them; none is the primary black-screen path. | Keep the refusal list explicit and test each state the engine actually sets. |

### 15.5 What would count as fixed

A green host suite, `ENGINE_READY`, a submitted first draw, or `FIRST_DRAW_SUBMITTED` is not
evidence of a correct frame. A device capture must show at least:

1. The new `GlesDevice9: frame target logical=... window=... drawable=... offscreen=...
   viewport=... default_rgba=...` line, with the reported values, at startup and after a
   resize/rotation.
2. A known A8R8G8B8 render target read back through `GetRenderTargetData` with a top-left
   marker that is still at the top-left and red still red (not blue).
3. A render-to-texture pass that uses the back-buffer depth and samples/presents a non-black
   result, including the menu path if it uses an RTT.
4. A text/menu frame with the expected orientation, alpha, clipping and scale against the
   drawable; no translucent window and no cropped right/top edge.
5. `FIRST_FRAME_PRESENTED` with non-black frame samples and no `GL_INVALID_*` from the upload,
   draw, clear or present checks.
6. No repetitive refusal of a texture, program or FBO that the engine believes it created.

Until those are captured, the renderer remains unverified on the reported Adreno 810.

## 16. RAW 5 validation status

The renderer repairs of RAW 2-4 are now covered by a repeatable host suite and by three additional
device probe cases. The validation record is `docs/android-port/GLES-RENDERING-VALIDATION.md`; this
section only records how it relates to the findings above.

Host checks added:

- `GeneralsMD/Code/Tests/gles_validation_test.cpp` drives the shipping GLSL generators, `GlesState`,
  `GlesResources`, `GlesTexture`, `GlesProbe2D`, `GlesMilestones` and the diagnostic formatter over
  twelve named scenes.
- `run_gles_validation_test.sh` compiles the generated scene programs through `glslangValidator` when
  the CI image provides it, and checks that the diagnostic integration points in `GlesDevice9.cpp`
  are present.
- `GlesProbe2D.cpp` now has `main menu panel`, `options menu controls` and
  `command bar and build icons` cases; the device graphics probe draws and reads them back.

Runtime evidence added:

- `ZH_GLES_DIAGNOSTICS` (optionally `ZH_GLES_DIAGNOSTICS_FRAMES`) emits
  `GLES_DIAGNOSTICS where=... frame=... context=... draws=req/sub/refused ... texture_upload_failures
  framebuffer=checks/failures gpu_errors=kinds/count viewport=... scissor=...`.
- `GlesResources` now counts upload and framebuffer failures where it already refuses.
- `NativeActivity` can enable the record from a launch intent.

Relationship to the open findings:

- F-05/F-06/F-13/F-14/F-16/F-18/F-21/F-22 remain open. The diagnostic line makes their runtime
  symptoms distinguishable (`framebuffer=failures`, `texture_upload_failures`, `gpu_errors`,
  `viewport` versus drawable, `draws=refused`), but it does not close them.
- F-16 (texture orientation) and F-13/F-14 (logical/drawable) still require the device captures listed
  in §15.5; a host reference picture cannot see a row flip or a stretched portrait frame.
- A green validation run is not a fixed renderer. The Adreno 810 capture remains the gate.
- CI run 46598794763 (commit `4b34889`, `Build Android APK`, `arm64-v8a`) passed: 187 host checks,
  24 generated scene programs compiled as GLSL ES 3.10, diagnostic integration points present, native
  library, Gradle tests, APK packaging and APK/ABI/manifest validation. It did not run on a phone.

## 17. RAW 6 — GLES/Vulkan architecture separation and native GLES build

RAW 6 changes the build boundary, not the rendering decisions of RAW 2–5. The question is whether
the native GLES renderer can be built and linked without the SDL_GPU/Vulkan renderer, and whether the
runtime selection between the two is unambiguous. The reference port's `d3d8gles` is a separate
static library (`Core/Libraries/Source/d3d8gles`) that links `d3d8lib` and `sdl3lib`; this audit
uses that as evidence for the separation shape only. Its D3D8 implementation is not transplanted.

### 17.1 Finding A-01 — one archive contained both renderers

| Field | Value |
| --- | --- |
| Source | `GeneralsMD/Code/CMakeLists.txt`, `posixd3d9` target and `ww3d2` link |
| Actual before RAW 6 | `file(GLOB_RECURSE POSIXD3D9_SOURCES .../PosixDevice/Render/*.cpp)` put `Gles*.cpp`, `PosixDevice9*.cpp`, `SdlGpuFrame.cpp`, `SdlPipelineCache.cpp`, `SdlProgramCache.cpp`, `SdlResourceMirror.cpp`, the post/sun-shadow/capture/timing backends and the GLES device into one static archive. `ww3d2` linked `posixd3d9` unconditionally. |
| Expected D3D9 behaviour | The selected device is the only renderer in the process; an APK that ships a native GLES device does not need the SDL_GPU implementation at all. |
| Why it can cause the observed defect | It makes a GLES APK depend on SDL_GPU/Vulkan objects and makes “GLES is selected” a runtime claim rather than a link-time fact. A Vulkan failure at startup, a missing `libvulkan.so`, or an SDL_GPU-side global can affect a session the user believes is GLES-only. It also makes it impossible to prove from the binary which renderer is present. |
| Evidence | The old CMake glob and the old `target_link_libraries(ww3d2 PUBLIC posixd3d9 ...)`; `PosixDevice9.h` forward-declares `SdlGpuFrame`, `SdlPipelineCache`, `SdlProgramCache` and `SdlResourceMirrors`. Confidence: high (source and link graph). |
| Proposed correction | A separate `gles_backend` static target with an explicit source list containing only `Gles*.cpp`, `GraphicsBackend.cpp`, `GraphicsProbe.cpp`, `PosixDirect3D9.cpp`, `PosixDevice9.cpp`, `PosixDevice9Draw.cpp`, `PosixDevice9Lighting.cpp`, `PosixDevice9Resources.cpp`, `PosixD3D9Caps.cpp`, `PosixImage*.cpp`, `PosixPixelCodec.cpp`, `PosixResources9.cpp` and `GlesCreationLog.cpp`. `d3d9_backend` is an interface target that resolves to `gles_backend` or `posixd3d9`, never both. |
| Implemented in RAW 6 | `GeneralsMD/Code/CMakeLists.txt`: `ANDROID_RENDERER_BACKEND=VULKAN|GLES`, `gles_backend`, `d3d9_backend`; `ww3d2` and `d3dx9runtime` link `d3d9_backend`. |
| Regression risk | Medium. The default Vulkan configuration now goes through an interface target; the GLES configuration omits files the base class still declares. Both are covered by the architecture test and by compiling both configurations. |

### 17.2 Finding A-02 — the shared front end compiled SDL_GPU bodies into the GLES device

| Field | Value |
| --- | --- |
| Source | `PosixDevice9.cpp` (`Create_Gpu_Frame`, `Present_Offscreen`, `Gpu_Clear`, `Gpu_Owns`, `Gpu_Download`, `Gpu_Download_Front`, `Gpu_StretchRect`, `Reset`, `Present`, `Dump_Frame_If_Asked`, destructor) and `PosixDevice9Draw.cpp` (`Gpu_Texture_Of`, `Resolve_Target`, `Gpu_Draw`) |
| Actual before RAW 6 | These functions were compiled unconditionally. `PosixDevice9Draw.cpp` included `SdlSceneContext.h`, `SdlGpuFrame.h`, `SdlPipelineCache.h`, `SdlProgramCache.h` and `SdlResourceMirror.h`; `PosixDevice9.cpp` did the same. The GLES device inherited the class but overrode only some of the SDL_GPU entry points, so the archive still carried the SDL_GPU bodies and their undefined symbols. |
| Expected D3D9 behaviour | A device selected as GLES has no SDL_GPU frame, pipeline cache, program cache or resource mirror. Its `Reset`, `Present`, `Clear` and draw paths must not reference them. |
| Why it can cause the observed defect | The linker can pull an SDL_GPU body from the same archive when a symbol is referenced by a shared method, even though the runtime object is a `GlesDevice9`. On a GLES-only APK that is a missing or unintended Vulkan dependency; on a mixed APK it makes failures hard to attribute. |
| Evidence | The old unconditional includes and function bodies; `PosixDevice9Draw.cpp`'s `Gpu_Draw` used `Gpu->...` for every draw. Confidence: high (source). |
| Proposed correction | Compile the SDL_GPU bodies out under `ZH_RENDERER_GLES_ONLY`, leaving small stubs for the non-virtual symbols the base class still requires (`Gpu_Owns` false, `Gpu_Download*` invalid, `Gpu_Clear` invalid, `Reset`/`Present` not available, `Gpu_Draw` not available). |
| Implemented in RAW 6 | `#ifndef ZH_RENDERER_GLES_ONLY` guards in `PosixDevice9.cpp`, `PosixDevice9Draw.cpp` and `PosixDirect3D9.cpp`; the GLES target defines `ZH_RENDERER_GLES_ONLY=1`. `GlesCreationLog.cpp` supplies the creation-log contract without `PosixDevice9Timing.cpp`, and `PosixDevice9Lighting.cpp` answers the two sun-shadow queries with `false` so it does not pull `PosixDevice9SunShadow.cpp` in. |
| Regression risk | Medium. The stubs must have the exact signatures and must not be reachable from a real GLES path. `GlesDevice9` overrides `Clear`, `Present`, `Reset`, `Gpu_Draw`, `TestCooperativeLevel`, `GetRenderTargetData`, `GetFrontBufferData`, `StretchRect` and `UpdateSurface`; the remaining base methods are state and resource front-end code. The lighting stubs mean the GLES build has no sun-shadow ownership or camera-space smoke; that is a feature gap, not a silent wrong answer, and the engine's `Lights_Per_Pixel`/`Sun_Camera_Space` paths already treat “no sun” as the default. |

### 17.3 Finding A-03 — the GLES build still enabled SDL_GPU and the Vulkan loader

| Field | Value |
| --- | --- |
| Source | `GeneralsMD/Code/CMakeLists.txt`, the SDL3 configuration block (`foreach(_sdl_on SDL_STATIC SDL_VIDEO SDL_GPU SDL_DIALOG)`) |
| Actual before RAW 6 | Every POSIX build forced `SDL_GPU=ON`, and the Android SDL configuration asked for GLES/EGL in addition to the GPU API. A GLES-only APK therefore compiled SDL's GPU subsystem and could pull `libvulkan.so`. |
| Expected D3D9 behaviour | A GLES-only build needs SDL video, GLES/EGL and dialog support; it does not need SDL_GPU or Vulkan. The Vulkan build keeps both. |
| Why it can cause the observed defect | An APK that reports “GLES” can still fail on a device without a usable Vulkan loader, and `readelf` cannot prove the renderer is GLES-only. It also hides accidental SDL_GPU use. |
| Evidence | The old `SDL_GPU` `foreach` and the unconditional `SDL_OPENGLES`/`SDL_OPENGL` block; the current CMake still shows the same shape except for the new `ZH_RENDERER_GLES_ONLY` branch. Confidence: high (build configuration). |
| Proposed correction | Set `SDL_GPU=OFF` when `ANDROID_RENDERER_BACKEND=GLES`; keep `SDL_VIDEO`, `SDL_DIALOG`, `SDL_OPENGLES` and `SDL_JOYSTICK`. The Vulkan build keeps `SDL_GPU=ON`. |
| Implemented in RAW 6 | `if(ZH_RENDERER_GLES_ONLY) set(SDL_GPU OFF ...) else() set(SDL_GPU ON ...) endif()` before `add_subdirectory(SDL3)`. |
| Regression risk | Low for the Vulkan build (unchanged). Medium for GLES: SDL headers must still provide the forward-declared `SDL_GPUTexture` type used by `PosixDevice9.h`, even though no SDL_GPU implementation is linked. The GLES CI configuration is the proof. |

### 17.4 Finding A-04 — the GLES-only APK defaulted to Vulkan at runtime

| Field | Value |
| --- | --- |
| Source | `android/app/src/main/java/com/ports/zerohourreforged/GraphicsSettings.java` (`backend`), `GraphicsBackend.cpp` (`resolve`, `Graphics_Backend_From_Name`, `Graphics_Backend_Select`), `PosixDirect3D9.cpp` (`Direct3DCreate9`) |
| Actual before RAW 6 | `GraphicsSettings.backend` defaulted to `GraphicsBackendValue.VULKAN`; `Graphics_Backend_From_Name` returned Vulkan for every unrecognised name; `Direct3DCreate9` chose the adapter from `Graphics_Backend_Selected`. A GLES-only APK could still ask for Vulkan and then either link the Vulkan adapter or silently fall through to GLES depending on the build. |
| Expected D3D9 behaviour | A build contains exactly one device. A saved preference or environment variable must not select a device the binary does not contain. |
| Why it can cause the observed defect | A launcher that says “Vulkan” while the native library only has GLES produces misleading diagnostics; the inverse (native has both but the preference picks the wrong one) is the original runtime-selection ambiguity. |
| Evidence | The Java default and the C++ `From_Name` fallback. Confidence: high. |
| Proposed correction | Expose the build's backend to the launcher through `BuildConfig.DEFAULT_GRAPHICS_BACKEND`; make `Graphics_Backend_From_Name` and `Graphics_Backend_Select` force GLES under `ZH_RENDERER_GLES_ONLY`; `Direct3DCreate9` returns `Gles_Create_Direct3D9` directly in that build. |
| Implemented in RAW 6 | Gradle `ZH_RENDERER_BACKEND` → `BuildConfig.DEFAULT_GRAPHICS_BACKEND`; `GraphicsSettings.backend`; `GraphicsBackend.cpp` guards; `PosixDirect3D9.cpp` guard. |
| Regression risk | Low. The Vulkan build keeps its old default and its old `From_Name` behaviour; the GLES build deliberately ignores a Vulkan preference. A user moving from a GLES-only APK to a Vulkan APK sees the stored preference again, which is the old behaviour. |

### 17.5 Finding A-05 — FVF 0x252 and the 44-byte vertex are laid out correctly (no defect found)

| Field | Value |
| --- | --- |
| Source | `GlesShaders.cpp` (`GlesShaders::Vertex_Layout`), `GlesTexCoord.h` (`Set_Base`, `Set_Offset`, `Stride`), `GlesDevice9.cpp` (`Gpu_Draw` attribute binding) |
| Actual | FVF `0x252` is `XYZ | NORMAL | DIFFUSE | TEX2`: position 12 bytes, normal 12, diffuse 4, two two-float sets 8 each, stride 44. `Vertex_Layout` adds locations 0 (position), 1 (normal), 2 (diffuse), 4 and 5 (the two sets); `GlesTexCoord::Set_Offset` returns 28 and 36; `Stride` returns 44. `Gpu_Draw` uses `layout.Stride` for stream vertices and `call.UserStride` for `DrawPrimitiveUP`, and passes `baseOffset + attribute.Offset`. |
| Expected D3D9 behaviour | D3D9's FVF order is position, normal, point size, diffuse, specular, then texture-coordinate sets. The first set starts after 28 bytes and the second after 36; a 44-byte stride is correct. |
| Why it can cause the observed defect | If the second set were read at the diffuse colour's offset, UI vertices would get wrong UVs while positions stayed correct — menus would show wrong glyphs/icons and no crash. RAW 6 found no such defect. The test now pins the exact device FVF. |
| Evidence | The code above and the new `test_fvf_0x252_layout` in `gles_texcoord_test.cpp` (6 checks: FVF value, set count, widths, offsets 28/36, stride 44). Host run: 115 checks pass. Confidence: high for the layout; the device's actual vertex bytes are not captured. |
| Proposed correction | None for the layout. Keep the test as a regression gate. |
| Regression risk | None from the test; changing the FVF order or the stride will fail it. |

### 17.6 Finding A-06 — GLES requests ES 3.1 but the device reports ES 3.2

| Field | Value |
| --- | --- |
| Source | `GlesContext.cpp` (`Set_Window_Attributes`, `Create`), `GlesDevice9.cpp` (`DrawElementsBaseVertex` optional path) |
| Actual | `SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3)` and `MINOR_VERSION, 1`; the device rejects a context below 3.1. `DrawElementsBaseVertex` is loaded optionally and an indexed draw with `BaseVertex != 0` is refused if the entry point is absent. |
| Expected D3D9 behaviour | D3D9 has no context version; `DrawIndexedPrimitive` with a base vertex is always available. On the reported Adreno 810 (ES 3.2) the entry point exists, so this is not the current failure. |
| Why it can cause the observed defect | On an ES 3.1 driver without `glDrawElementsBaseVertex`, a base-vertex draw is refused; the engine sees `D3D_OK`/`D3DERR_NOTAVAILABLE` depending on the path and the affected geometry is missing. This is a device-dependent gap, not the black-screen cause on Adreno 810. |
| Evidence | The context request and the optional load; the audit's earlier F-18. Confidence: medium for the gap, high that it is not the Adreno 810 first-draw failure (the device reports 3.2 and the first draw is non-indexed). |
| Proposed correction | Request ES 3.2 on Android (Adreno 810 supports it) with a documented 3.1 fallback, or add the index-buffer offset fallback when `DrawElementsBaseVertex` is null. |
| Implemented in RAW 6 | Not changed; this is a rendering-path change and belongs to a later RAW if device evidence requires it. |
| Regression risk | Requesting 3.2 could fail on an ES 3.1-only device; a fallback path is required before changing the request. |

### 17.7 Finding A-07 — RGB565 window versus RGBA8888 engine, logical 2640×1200 versus drawable 2390×1077

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` (`Back_Target`, `Report_Frame_Target`, `Present`), `GlesContext.cpp` (window attributes), SDL window creation path |
| Actual | The engine reports `RGBA8888` and a `2640x1200` viewport; the SDL window reports `RGB565` and `2390x1077` pixels. `Back_Target` creates an `RGBA8` texture plus depth renderbuffer at the logical size when the drawable differs, draws the logical viewport into it, and presents it scaled to the drawable. |
| Expected D3D9 behaviour | D3D9's back buffer has the format requested by `D3DPRESENT_PARAMETERS`; the engine's viewport is the back-buffer size. A present to a window of another size is a scale, not a format conversion the engine can see. |
| Why it can cause the observed defect | A logical/drawable aspect mismatch stretches the frame; an RGB565 drawable can band gradients and lose alpha precision in the final present. Neither explains a fully black first frame by itself, but both explain “incorrectly rendered menus” and colour banding on the Adreno. The earlier F-13/F-14 remain open: the present has no letterbox and the EGL config is not validated. |
| Evidence | The device log lines quoted in the report; `Back_Target` logs `logical=... drawable=...`; the existing §7 and §15.4. Confidence: high for the discrepancy, medium for its share of the visual defect. |
| Proposed correction | Validate the SDL/EGL config (RGBA8888 where available), choose one logical aspect and letterbox the present, and log the actual EGL config. Do not change the engine's back-buffer format to RGB565 to match the window: the D3D surface is RGBA8888 and a 565 back buffer would lose the alpha the UI blends against. |
| Implemented in RAW 6 | Not changed; presentation is RAW 4's area and the device capture is still missing. |
| Regression risk | Medium: changing the present destination rect affects every aspect ratio; the probe's 2D cases and the device capture must cover both matching and non-matching drawables. |

### 17.8 Finding A-08 — shader failure handling is explicit but the engine's D3DX path is still absent off Windows

| Field | Value |
| --- | --- |
| Source | `GlesShaders.cpp` (`Program`, compile/link, `Programs_Refused`), `GlesProgramText.cpp` (HLSL → GLSL ES text), `GlesProgramKey.cpp` (cache key), `d3dx9posix.cpp` / `d3dx9portable.cpp` (`D3DXCompileShader` stub) |
| Actual | `D3DXCompileShader` is unavailable off Windows and returns failure. The GLES renderer does not call it on the draw path: fixed-function state is turned into generated GLSL ES text, the engine's own shader programs are transcribed by `engineshader`, and a program that cannot be generated, compiled or linked is counted in `Programs_Refused` and the draw is refused rather than silently drawn with the wrong program. The cache key includes the description fields the generators read. |
| Expected D3D9 behaviour | On Windows `D3DXCompileShader` compiles HLSL at runtime; off Windows the port's contract is that the engine's shader texts are transcribed or refused. A refusal must be visible, not a black draw. |
| Why it can cause the observed defect | A shader that is refused produces missing geometry or a black surface while the draw call still returns a D3D result the engine may ignore. The first draw (`fvf=0x252`, `prim=4`, `count=8`) is a fixed-function draw, so it does not prove the engine-shader path works. |
| Evidence | The absence of a Windows D3DX implementation, `GlesShaders::Program` refusal paths and `Programs_Refused`, and the milestone log. Confidence: high that D3DX is not the GLES first-draw path; medium for engine-shader content until a device log shows `drawn with the engine's ...` and no refusal. |
| Proposed correction | Keep the refusal accounting; add a device assertion that the first engine-shader draw either succeeds or names its refusal, and do not treat `FIRST_DRAW_SUBMITTED` as proof that the shader path works. |
| Implemented in RAW 6 | Not changed; RAW 2 covered shader creation and refusal semantics. |
| Regression risk | Low: no code change in RAW 6. |

### 17.9 Finding A-09 — the first GLES link had engine-facing symbols with no GLES definition

| Field | Value |
| --- | --- |
| Source | `GeneralsMD/Code/CMakeLists.txt` (`GLSE_BACKEND_SOURCES`, `gles_backend` link), `GlesEffectStubs.cpp`, `GlesShaders.cpp`, `PosixDevice9Lighting.cpp` |
| Actual | The first GLES-only link (`Build Android APK (native GLES)` run `46709475238`) failed with `undefined symbol` for `PosixDevice9::Commit_Terrain_Lighting()`, `VertexShader_Key(VertexPipelineDescription const&)`, the whole `SunShadow::` entry-point set used by `sortingrenderer.cpp`, and the `RenderPost::` entry points used by `dx8wrapper.cpp`. The GLES source list omitted `PosixDevice9SunShadow.cpp`, `PosixDevice9Post.cpp` and `ffvertex.cpp`; the first two are the SDL_GPU implementations, and `ffvertex.cpp` is the backend-neutral key generator. |
| Expected D3D9 behaviour | Every symbol WW3D2 and GameEngine reference must resolve. A backend without a feature still provides the feature's neutral “not available” answer; it does not leave the symbol undefined. |
| Why it can cause the observed defect | Before this fix the GLES APK cannot link at all, so no first draw is possible. After the fix, a wrong stub answer can make the engine take a post/sun path that has no effect, or can remove an effect while leaving the base scene intact. The stubs return false/0, so the engine keeps its CPU or classic path. |
| Evidence | The CI link log's undefined-symbol list; the local `nm -u` of `PosixDevice9.o` showed `Clear_Sun_Shadow` and `Release_Post` before the destructor guard; the local `nm -u` of `PosixDevice9Lighting.o` showed `Sun_Camera_Space`, `Sun_Owns_Scene_Shadows` and `Commit_Terrain_Lighting` before the stubs. Confidence: high (linker output). |
| Proposed correction | Link `ffvertex` for `VertexShader_Key`; add `GlesEffectStubs.cpp` with the `SunShadow`, `RenderParticles`, `RenderEffects`, `RenderTeamGlow`, `RenderWaterFoam`, `RenderPost` and `PosixRenderer_*` entry points returning “unavailable”; guard the destructor's post/sun teardown; stub `PosixDevice9::Commit_Terrain_Lighting` and the two sun queries in `PosixDevice9Lighting.cpp`. |
| Implemented in RAW 6 | `GlesEffectStubs.cpp`; `ffvertex` in `target_link_libraries(gles_backend ...)`; `#ifndef ZH_RENDERER_GLES_ONLY` around `Release_Post`/`Clear_Sun_Shadow`; sun/terrain stubs in `PosixDevice9Lighting.cpp`. The `w3ddevice` target also stopped compiling `SdlHazardCloud*`, `SdlReachOverlay*` and `SdlGpuParticlesAdapter.cpp` under GLES and takes `GlesWaterFactories.cpp` (HazardCloud/HazardCloudShared only) plus `GpuParticlesUnsupported.cpp` instead; `SdlReachOverlay_Draw`/`Release` return `FALSE` so `W3DReachOverlay.cpp` keeps its fixed-function sheet; `PosixRenderer_Name` returns `u"OpenGL ES"` because its SDL_GPU definition is compiled out. `HazardCloudUnsupported.cpp` is not used wholesale because `W3DWater.cpp` already defines `ModernWater::Supported` and `WaterScreenReflection::Supported`, and the duplicate definitions collide. |
| Regression risk | Medium. The stubs deliberately disable post-processing, sun shadows, soft particles, team glow, water foam and the SDL_GPU particle context in GLES. That is a feature-parity gap, not a silent wrong draw, but it must be stated in the device test plan. The base fixed-function and engine-shader paths are untouched. |

### 17.10 What RAW 6 proves, and what it does not

Proved by source and build checks:

- `gles_backend` has an explicit source list with no `SdlGpuFrame`, `SdlPipelineCache`,
  `SdlProgramCache`, `SdlResourceMirror`, post, sun-shadow, capture or timing implementation.
- The shared front end compiles its SDL_GPU bodies out under `ZH_RENDERER_GLES_ONLY`.
- The GLES build sets `SDL_GPU=OFF`, links `GLESv3`/`EGL` and does not link `posixd3d9`.
- The launcher and the native selector agree on the build's backend.
- FVF `0x252` is laid out at offsets 28 and 36 with a 44-byte stride, and the host test pins it.

Not proved by RAW 6:

- That the Adreno 810 presents a correct frame. `ENGINE_READY`, `MAIN_LOOP` and
  `FIRST_DRAW_SUBMITTED` remain non-evidence.
- That the RGB565/RGBA8888 and logical/drawable presentation issues are fixed. They are still
  F-13/F-14 in §15.4.
- That every engine shader transcribes and links. The refusal counters and the device diagnostic
  record are the evidence to collect.
- That GLES has parity for post-processing, sun shadows, soft particles, team glow, water foam and
  the GPU particle context. RAW 6's stubs return “unavailable” so the base renderer links and runs;
  those effects are intentionally absent until a GLES implementation exists.
- ~~That `libgenerals.so` has no Vulkan symbols on a real NDK link.~~ Now proved by
  `Build Android APK (native GLES)` run `46733786891` (commit `dd1fdaa`): the ELF's `NEEDED`
  entries are `libGLESv3.so` and `libEGL.so`, with no `libvulkan.so`, and the `gles_backend` archive
  contains `GlesDevice9`/`GlesContext` and no `SdlGpuFrame`/`SdlProgramCache`/`SdlPipelineCache`/
  `SdlResourceMirror` member.

### 17.11 Required device capture for RAW 6

Run the GLES-only APK on the Adreno 810 with `ZH_GLES_DIAGNOSTICS=1` and capture:

1. `GlesDevice9: OpenGL ES 3.2 ...` and `GlesDevice9: frame target logical=2640x1200 window=2390x1077
   drawable=...` at startup and after rotation.
2. `FIRST_DRAW_SUBMITTED` with `fvf=0x252 stride=44` and no `refused` line for the first UI draw.
3. A frame with the main menu, options and command bar, checked for orientation, alpha, clipping and
   the right/top edges.
4. `GLES_DIAGNOSTICS` with `gpu_errors=0`, `texture_upload_failures=0`,
   `framebuffer=failures=0`, and a non-zero draw count.
5. The GLES CI job's `Tools/android-verify-gles-elf.sh` output, showing AArch64, `libGLESv3.so` and
   `libEGL.so` NEEDED, no `libvulkan.so`, and no `SdlGpuFrame`/`SdlProgramCache` archive members.

Until those are captured, the renderer remains unverified on the reported device; RAW 6 only removes
the Vulkan/SDL_GPU dependency from the GLES binary and pins the architecture with tests.

### 17.12 Host evidence recorded with this phase

The following were run in the development container (Linux x86-64, no Android NDK):

- `bash GeneralsMD/Code/Tests/run_gles_texcoord_test.sh` — 115 checks, including the new FVF
  `0x252` layout check (FVF value, two sets, widths, offsets 28/36, stride 44).
- `bash GeneralsMD/Code/Tests/run_gles_validation_test.sh` — 187 checks across 12 scenes.
- `bash GeneralsMD/Code/Tests/run_gles_texture_test.sh` — 100 checks.
- `bash GeneralsMD/Code/Tests/run_gles_state_test.sh` — 75 checks.
- `bash GeneralsMD/Code/Tests/run_gles_architecture_test.sh` — source-list, link and selector
  boundary checks.
- `PosixDevice9.cpp`, `PosixDevice9Draw.cpp`, `PosixDirect3D9.cpp`, `PosixD3D9Caps.cpp` and
  `GraphicsBackend.cpp` were compiled individually with `-DZH_RENDERER_GLES_ONLY=1` and a stub
  SDL3 header, with no compile errors. This proves the guards are balanced and the excluded
  declarations are not referenced; it does not prove the Android link or the device.
- The Android NDK was not available in the development container, so `libgenerals.so` was not
  produced locally. The GLES CI job is the link proof, and `Tools/android-verify-gles-elf.sh` is the
  binary gate.
- `Build Android APK (native GLES)` run `46733786891` (commit `dd1fdaa`) passed end to end:
  configure, architecture test, native build, GLES host tests, ELF verification, APK packaging,
  APK verification and upload. The verified APK carries `libgenerals.so`, `libc++_shared.so` and
  `libgpuinfo.so`; this app's launcher is `NativeActivity`, so `libmain.so` is not expected.
- The archive gate now lists members with `llvm-ar` instead of `llvm-nm --defined-only`: the NDK's
  `llvm-nm` did not produce the expected output for the archive, which made both the SDL_GPU and
  the `GlesDevice9`/`GlesContext` checks unreliable.

### 17.13 RAW 8.2 texture upload follow-up

The texture formats, DXT decoder, mip plan, render-target sampling and sampler-filter findings of
RAW 8.2 are recorded in `GLES-TEXTURE-AUDIT.md`. That phase fixes a render-target texture being
dropped when sampled, a compressed-upload refusal with no decoded fallback, a DXT5 alpha
out-of-bounds read, truncated DXT input, mip counts past the chain, ignored mipmap-generation
failure, and mixed D3D9 min/mip filters. The device capture requirements above remain unchanged;
host tests do not prove the Adreno 810 frame.

### 17.14 RAW 8.3 dynamic vertex/index buffer follow-up

The dynamic-buffer audit, root causes, strategy and test evidence are in
`GLES-DYNAMIC-BUFFER-AUDIT.md`. The phase fixes the partial-update-after-draw path that lost every
untouched byte when it orphaned a store, uses the D3D9 `SetStreamSource` stride instead of the FVF
layout stride, validates vertex/index offsets and bounds before GLES reads them, deletes a buffer
whose upload failed instead of advancing its version, and chooses static/stream GL usage from the
D3D9 flags. No render thread, persistent mapping or fence wait was added. The existing device capture
requirements remain unchanged; a successful upload or first draw does not prove the Adreno 810
geometry.

### 17.15 RAW 8.4 framebuffer, depth/stencil and display coordinates

The full audit is in `GLES-FRAMEBUFFER-AUDIT.md`. RAW 8.4 separates the four sizes that the device
capture mixed: `1920x1080` is the logical D3D9 back buffer and its depth surface, `2640x1200` is the
SDL window in screen coordinates, `2390x1077` is the Android drawable in pixels (and was the GL
default viewport before the first draw, not the engine viewport), and `512x512` is a render-to-
texture pass with its own private depth. The phase fixes the logical-to-drawable mapping for the
viewport, scissor and per-rectangle clear when the back-buffer FBO is unavailable; clears the
letterbox bars before a scaled present; clears stale frame-target state on a surface reset; attaches
D24X8 as depth-only rather than packed depth/stencil; and reports `d3d_viewport`, `gl_viewport`,
`target_pixels`, `target_content` and `depth_surface` separately. No shader, texture, render-state,
FVF or primitive translation was changed. Host validation is 203 checks in
`run_gles_validation_test.sh` plus the other GLES suites; a captured Adreno 810 frame remains the
device gate, and the renderer is not declared fixed from initialization or a first draw.


### 17.16 RAW 8.5 fixed-function compatibility and GLES shader correctness

This phase audited the five requested files (`GlesShaders.cpp`, `GlesProgramText.cpp`,
`GlesState.cpp`, `GlesDirect3D9.cpp`, `GlesDevice9.cpp`) and the shared descriptions they
consume (`ffvertex.h`, `PosixDevice9Draw.cpp`, `GlesProgramKey.*`, `GlesPrimitiveOrder.h`).
The findings were reproduced in source and pinned with host tests. They do not establish a
correct Adreno 810 frame.

The path actually exercised is:

```
IDirect3DDevice9
  -> PosixDevice9Draw.cpp: RenderStates -> CombinerDescription / VertexPipelineDescription
  -> GlesDevice9::Gpu_Draw
       -> Gles_Program_Key -> GlesShaders::Program -> Gles_Fixed_Function_{Vertex,Pixel}_GLSL
       -> glCompileShader / glLinkProgram / glGetActiveUniformBlockiv
       -> Apply_State -> GlesState -> GLES capability/state calls
       -> Bind_Constants -> std140 UBO upload
       -> Bind_Textures -> texture and sampler-object binding
       -> DrawArrays / DrawElements / DrawElementsBaseVertex
  -> SDL_GL_SwapWindow -> EGL -> Adreno GLES -> Android surface
```

`GlesDirect3D9.cpp` is only the `IDirect3D9` factory; it has no draw, shader, state or present
translation of its own.

#### Findings

##### F-8.5-01 — Flat shading used GL's last vertex, not D3D9's first, and the string cache could reuse a Gouraud program

| Field | Value |
| --- | --- |
| Source | `GlesProgramText.cpp` `Gles_Fixed_Function_Vertex_GLSL` (flat outputs, `normal` and lighting blocks) and `Gles_Fixed_Function_Pixel_GLSL` (flat inputs); `GlesDevice9.cpp` `Gpu_Draw` and `Apply_State`; `GlesProgramKey.cpp` `Gles_Vertex_Text_Key` / `Gles_Combiner_Text_Key`. |
| Actual | The generators wrote `flat out/in vec4 vDiffuse/vSpecular`. GLES ES 3.x flat interpolation provokes the **last** vertex; D3D9 `D3DSHADE_FLAT` provokes the **first**. The program map key used `VertexShader_Key` and `CombinerShader_Key`, neither of which carries `FlatShading`, so a flat and a Gouraud description could collide in `std::map<std::string,GlesProgram>` although the binary quick key distinguished them. |
| Expected D3D9 | First vertex: triangle list `3t`, strip `t`, fan `t+1` (first non-spoke), line list `2t`, line strip `t`. A flat program must never be returned for a Gouraud draw, or vice versa. |
| Why it can cause the observed defect | A flat object takes a different corner's colour on each facet; a cache collision shades the whole object with the wrong program. Both survive a successful first draw and look like corrupted geometry. |
| Evidence | Source inspection of both generators and both key builders; the GLES key source walker and mutation tests. Confidence: high for the convention, high for the key collision. |
| Proposed correction | `GlesPrimitiveOrder::Rewrite` reverses each primitive for a flat fixed-function draw, uploads the list to a reused `GL_ELEMENT_ARRAY_BUFFER`, draws `GL_POINTS`/`GL_LINES`/`GL_TRIANGLES`, and flips the cached front face for triangles so D3D9's cull faces remain. The GLES string keys append the fields the shared keys omit. `D3DRS_SHADEMODE` is ignored while an engine vertex shader is active, matching D3D9 and avoiding a flat/smooth link failure. |
| Implemented | Yes. `GlesPrimitiveOrder.h` is new; `GlesDevice9` owns `FlatIndexBuffer` and `ReversedPrimitiveOrder`; `GlesShaders` uses the GLES text-key helpers; `Validate_State` rejects `D3DSHADE_PHONG` instead of treating it as flat. |
| Regression risk | Medium: one temporary index upload per flat draw; the front-face flip must stay paired with the winding reversal. Tests pin list, strip, fan, line, point, indexed and base-vertex cases. |

##### F-8.5-02 — The pixel string key omitted `D3DTSS_CONSTANT` and `D3DTSS_RESULTARG`

| Field | Value |
| --- | --- |
| Source | `GlesProgramKey.cpp` `Gles_Combiner_Text_Key`; `ffshader.cpp` `CombinerShader_Key`; `GlesProgramText.cpp` combiner generation. |
| Actual | `CombinerShader_Key` carries operations, arguments, coordinate register, texture-bound and pipeline flags, but not `CombinerStage::Constant` or `ResultArgument`. The binary key carried both. A `D3DTA_CONSTANT` draw could therefore find a program embedding a previous constant; a `D3DTA_TEMP`/`CURRENT` result could likewise reuse the wrong stage output. |
| Expected D3D9 | Both states change the generated instruction, so both belong in the text key. |
| Why it can cause the observed defect | Wrong tint, alpha or stage output on menus/effects that use a constant or temporary register, with no compile error. |
| Evidence | Source inspection and the new text-key mutation tests. Confidence: high. |
| Proposed correction | Append `:K%08xR%08x` for every active stage in `Gles_Combiner_Text_Key`; keep the binary fields. |
| Implemented | Yes. |
| Regression risk | Low: only extra cache entries; generated text is unchanged for equal descriptions. |

##### F-8.5-03 — `D3DRS_RANGEFOGENABLE` was ignored

| Field | Value |
| --- | --- |
| Source | `PosixDevice9Draw.cpp` `Build_Vertex_Description`; `GlesProgramText.cpp` fog block; `GlesProgramKey.cpp` vertex key. |
| Actual | Fog always used `-viewPosition.z`. `dx8wrapper.cpp` enables range fog when `D3DPRASTERCAPS_FOGRANGE` is advertised, and `PosixD3D9Caps.cpp` advertises it. |
| Expected D3D9 | With range fog, vertex fog uses camera-space distance `sqrt(dot(cam,cam))`; without it, camera z. |
| Why it can cause the observed defect | Terrain, water and large models get incorrectly curved or displaced fog boundaries and wrong edge brightness. |
| Evidence | Target source had no read of the state; `ffreference.cpp` has the range branch. Confidence: high. |
| Proposed correction | Add `VertexPipelineDescription::RangeFog`, fill it from the state, key it when fog is on, and emit `length(viewPosition.xyz)` for non-pretransformed draws. |
| Implemented | Yes; pretransformed draws keep reciprocal-w depth. |
| Regression risk | Low; the state defaults off and only enabled-fog text changes. |

##### F-8.5-04 — `D3DRS_NORMALIZENORMALS` was ignored

| Field | Value |
| --- | --- |
| Source | `PosixDevice9Draw.cpp`; `GlesProgramText.cpp` lighting block; `GlesProgramKey.cpp`. |
| Actual | Every lit normal was normalized. D3D9 leaves the inverse-transpose normal at its transformed length when the state is false; `dx8renderer.cpp` toggles the state. |
| Expected D3D9 | Normalize only when the state is true. |
| Why it can cause the observed defect | Scaled meshes are lit too bright or too dark; specular highlights move or change size. |
| Evidence | Source and `ffreference.cpp` branch; engine state writes. Confidence: high. |
| Proposed correction | Add `NormalizeNormals`, fill from state, key only for a lit draw with a normal, and emit `normalize` only when true. Camera-space texture-normal generation keeps its own normalization. |
| Implemented | Yes. |
| Regression risk | Low to medium: meshes that relied on unconditional normalization change brightness toward the intended D3D9 result. |

##### F-8.5-05 — Fixed-eye specular and reflection used `+Z` instead of D3D9's `-Z`

| Field | Value |
| --- | --- |
| Source | `GlesProgramText.cpp` vertex eye and camera-space reflection. |
| Actual | With `D3DRS_LOCALVIEWER` off, the half-vector used `(0,0,1)` and reflection used `reflect((0,0,1), normal)`. The D3D9 reference (`knownprobe_windows.cpp` N27 and `ffreference.cpp`) uses `(0,0,-1)`. |
| Expected D3D9 | Infinite viewer at `(0,0,-1)`; local viewer is `normalize(-viewPosition.xyz)`. |
| Why it can cause the observed defect | Specular highlights move to the wrong side; environment/reflection coordinates are mirrored. The engine normally leaves `LOCALVIEWER` on, so impact is unproven for the reported frame. |
| Evidence | `ffreference.cpp` N27, Windows probe N27, target source. Confidence: high for the state-off path. |
| Proposed correction | Emit `-Z` for the fixed eye and fixed-eye reflection. |
| Implemented | Yes; text tests check both. |
| Regression risk | Low: only draws that disable `LOCALVIEWER`. |

##### F-8.5-06 — `D3DSHADE_PHONG` was silently treated as flat

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` `Gpu_Draw` fixed-function state check; `PosixDevice9Draw.cpp` description builders. |
| Actual | `FlatShading = state != D3DSHADE_GOURAUD` made PHONG use the flat path, and the state check did not reject it for the fixed-function rasterizer. |
| Expected D3D9 | Fixed-function D3D9 has flat and Gouraud interpolation only; PHONG must not silently become flat. |
| Why it can cause the observed defect | A PHONG caller gets hard faceting with no refusal. |
| Evidence | Source and the `D3DSHADEMODE` enum. Confidence: high for behavior; no current engine PHONG caller found. |
| Proposed correction | Reject any value other than `D3DSHADE_FLAT`/`D3DSHADE_GOURAUD` for a fixed-function vertex draw; use equality for the description flag. An engine vertex shader keeps D3D9's rule that the shading state is ignored. |
| Implemented | Yes. |
| Regression risk | Low: a PHONG draw is a visible refusal instead of a wrong image. |

##### F-8.5-07 — `D3DRS_DITHERENABLE` was not translated

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` `Apply_State`; `GlesState.cpp/.h`. |
| Actual | D3D9 defaults dither off; GLES defaults `GL_DITHER` on. The device never issued a dither state. |
| Expected D3D9 | Dither follows `D3DRS_DITHERENABLE`, default false. |
| Why it can cause the observed defect | On an RGB565 window, always-on GL dither adds a pattern to flat UI colours and gradients; the engine's 8888 target is unaffected until present. It does not explain a black screen by itself. |
| Evidence | Source had no dither state; the reference disables GL dither at context start (`gles_pipeline.cpp:551`). Confidence: high that the state was untranslated, medium that a device shows it. |
| Proposed correction | Add `GlesState::Dither` using `GL_DITHER`; apply the D3D9 state. |
| Implemented | Yes; state tests cover enable, suppress and disable. |
| Regression risk | Low; a driver may treat `GL_DITHER` as a no-op. |

#### Areas re-audited with no additional defect in this phase

- Shader creation, compilation, linking, introspection and failure handling: `GlesShaders::Make`
  deletes the program on failure, records a refusal, caches the refused result and dumps text
  only when asked. The Windows `D3DXCompileShader` absence is not used by this GLES path and is
  not the renderer failure.
- FVF, vertex declarations, buffers and primitive types: the FVF layout and FVF `0x252` are
  pinned by tests. Flat draws now use list primitives through the rewrite; non-flat draws keep
  the existing list/strip/fan mapping and range checks.
- Depth, alpha test, blending, stencil, culling, colour masks and texture stages: re-read; the
  new findings are limited to dithering, shading mode, normal normalization and range fog.
  Two-sided stencil and `D3DRS_CLIPPING == 0` remain named refusals.
- Textures and samplers: no new upload or row-pitch defect introduced; the
  `D3DTSS_CONSTANT`/`RESULTARG` fix is a program cache fix. Other texture findings remain in
  `GLES-TEXTURE-AUDIT.md`.
- Backbuffer, render targets, viewport, scissor, clear and present: RAW 8.4's
  `GLES-FRAMEBUFFER-AUDIT.md` remains current; RAW 8.5 made no coordinate change.
- UI: normal UI draws are Gouraud and are not rewritten; the existing alpha-test, scissor and
  texture findings are the places to check menu text and icons. No separate UI-only regression
  was found in these five files.

#### Residual issues, not declared fixed

- **RGB565 versus RGBA8888 and 2390x1077 versus 2640x1200** remain open.
  `GlesContext::Set_Window_Attributes` does not request 8-bit RGB; SDL can choose RGB565 for
  the window. RAW 8.4 mapped the logical target to the drawable; a correct frame with the wrong
  window format can still look banded. This phase did not change the window format because
  that is a presentation/device-capture decision.
- **`D3DRS_LASTPIXEL` and `D3DRS_MULTISAMPLEANTIALIAS`** have no exact per-draw GLES
  equivalent and remain untranslated. The source does not pretend otherwise.
- **Point sprites, point scaling, two-sided stencil, user clip planes, non-solid fill and sRGB
  write** remain named refusals.
- **The engine `D3DXCompileShader` path** remains absent off Windows; that is a feature gap,
  not the GLES fixed-function shader failure.
- **Initialization and first-draw success are not proof.** `FIRST_DRAW_REQUEST: fvf=0x252
  prim=4 count=8` and `FIRST_DRAW_SUBMITTED: submitted=1 refused=0` describe one submitted
  draw, not a composited menu or a correct depth/blend result.

#### Comparison with MYSOREZ `GeneralsZH-Android-Port`

The reference is D3D8 fixed-function only; its programmable shader creation returns
`D3DERR_NOTAVAILABLE`, and it has no D3D9 `D3DX` path. Its safe patterns for this phase are:
disable GL dithering (adapted as `GlesState::Dither`), use explicit state/shader semantics
rather than desktop defaults, and treat flat shading as a real interpolation mode. Its D3D8
state block, two-stage texture limit, FVF parser, render thread, command ring, virtual
backbuffer, ANGLE option and DXVK build are not transplanted. The primitive-order rewrite is
target-owned D3D9 logic, not a D3D8 port.

#### Verification recorded with RAW 8.5

Run in the development container (Linux x86-64, no Android NDK, no `glslangValidator`):

- `run_gles_texcoord_test.sh` — 126 checks passed; generated programs written; GLSL validation
  skipped because `glslangValidator` is absent.
- `run_gles_state_test.sh` — 85 checks passed, including dither enable/suppress/disable.
- `run_gles_validation_test.sh` — 221 checks passed across 12 GLES validation scenes,
  including primitive order; GLSL validation skipped.
- `run_gles_program_cache_test.sh` — 93 checks passed; 32 generator fields are all present in
  the binary key; the text-key test covers flat, range fog, normalization, constant and result
  argument.
- `architecture`, `buffer`, `draw_path_cost`, `milestones`, `probe2d`, `profiler`,
  `resource_lifetime`, `stage_bindings`, `texture` and `texture_levels` all passed.

Not proved: that the Adreno 810 presents a correct frame, that the first draw is a menu draw,
that the RGB565 window represents the intended colours, or that every engine shader compiles.
The device capture requirements in section 17.11 remain the gate. This audit does not declare
the renderer fixed.

---

## 18. RAW 9.4 — texture storage, row pitch, mip chains and sampler fidelity

This phase followed the RAW 1 pipeline and the RAW 2–8 repairs through the texture and sampler
half of `GlesDevice9::Bind_Textures`. It does not declare the renderer fixed: it records the
defects found, the corrections made, and what still needs an Adreno 810 capture.

### 18.1 Findings and corrections

#### F-9.4-01 — `D3DFMT_R8G8B8` was uploaded as three-byte rows into an RGBA8 texture

| Field | Value |
| --- | --- |
| Source | `GlesTexture.cpp` `Gles_Texture_Storage_Of`; `GlesResources.cpp` `GlesResources::Upload_Level`. |
| Actual | `D3DFMT_R8G8B8` was not mapped; it reached the default refusal (or, on a path that forced RGBA8, `glTexImage2D` read four bytes per pixel from a three-byte row). |
| Expected D3D9 | A 24-bit RGB texture samples as `(r,g,b,1)`; the source row is exactly `width * 3` bytes. |
| Why it can cause the observed defect | The upload either fails with `GL_INVALID_ENUM`/`GL_INVALID_OPERATION` (black texture) or reads one byte into the next pixel/row (corrupted colours and edge pixels). |
| Evidence | `Gles_Texture_Storage_Of` had no `D3DFMT_R8G8B8` case; `posixFormatLayout` reports three bytes per pixel. Confidence: high. |
| Proposed correction | Expand each row to RGBA8 with alpha 255 before upload; keep the texture's internal format `GL_RGBA8`. |
| Implemented | Yes. `Gles_Texture_Expand_RGB888` and the `ExpandRGB888` flag in `Gles_Texture_Storage`. |
| Regression risk | Low: only 24-bit textures take the CPU expansion; the extra allocation is bounded by the level size. |

#### F-9.4-02 — `D3DFMT_A1R5G5B5` / `D3DFMT_X1R5G5B5` used the wrong component order

| Field | Value |
| --- | --- |
| Source | `GlesTexture.cpp` `Gles_Texture_Storage_Of`. |
| Actual | Both formats were mapped to `GL_UNSIGNED_SHORT_5_5_5_1` and uploaded unchanged. D3D9's word is `A R G B` (high to low); GL's `5_5_5_1` word is `R G B A`. The alpha bit therefore became part of red and red became green. |
| Expected D3D9 | `A1R5G5B5` samples `(r,g,b,a)`; `X1R5G5B5` samples `(r,g,b,1)` and ignores the unused high bit. |
| Why it can cause the observed defect | Menu icons, fonts and 16-bit terrain using these formats get wrong colours and wrong transparency; the X form can acquire a spurious alpha edge. |
| Evidence | The FVF-independent texture format mapping and the D3D9/GL component order. Confidence: high. |
| Proposed correction | Repack each word into `R G B A` with `Gles_Texture_Repack_A1R5G5B5`; OR the alpha bit to 1 for the X format. |
| Implemented | Yes. `Repack` and `OpaqueAlpha` in `Gles_Texture_Storage`, `GlesResources::Upload_Level`. |
| Regression risk | Low: one CPU pass over 16-bit levels; the source image is not modified. |

#### F-9.4-03 — `D3DFMT_A8B8G8R8` / `D3DFMT_X8B8G8R8` had no direct mapping

| Field | Value |
| --- | --- |
| Source | `GlesTexture.cpp` `Gles_Texture_Storage_Of`. |
| Actual | The two formats reached the unsupported-format refusal even though they are byte-for-byte `GL_RGBA` on GLES. |
| Expected D3D9 | `A8B8G8R8` is RGBA8; `X8B8G8R8` is RGBA8 with alpha ignored. |
| Why it can cause the observed defect | Any caller using these formats gets no texture storage; the draw samples unit 0 or is refused. |
| Evidence | Missing switch cases; D3D9 layout is `R,G,B,A`/`R,G,B,X`. Confidence: high. |
| Proposed correction | Map both to `GL_RGBA8`/`GL_RGBA`; swizzle alpha to `GL_ONE` for the X format. |
| Implemented | Yes. |
| Regression risk | Low. |

#### F-9.4-04 — Compressed and padded rows were sized by the whole image, not by the level's row plan

| Field | Value |
| --- | --- |
| Source | `GlesResources.cpp` `GlesResources::Upload_Level`; `GlesTexture.cpp` `Gles_Texture_Row_Plan_Of`, `Gles_Texture_Pack_Rows`. |
| Actual | The uploader used `image.size()` directly and did not validate the row pitch against the packed row. A padded level would upload padding as texels; a truncated DXT level could be passed to `glCompressedTexImage2D` with a size that did not describe its blocks. |
| Expected D3D9 | A level's rows are `ceil(width / blockWidth) * bytesPerBlock`; the last row need not include trailing pitch padding. A compressed upload's `imageSize` is exactly the block rows. |
| Why it can cause the observed defect | Shifted/streaked textures, reading past the CPU buffer, `GL_INVALID_VALUE` on a compressed upload, or a texture that appears black because the driver rejects the storage. |
| Evidence | Source inspection; the new row-plan tests cover tight, padded, truncated, DXT and trailing-byte cases. Confidence: high for the arithmetic. |
| Proposed correction | Validate dimensions, block layout, pitch, source size and integer overflow; pack padded rows into a tight buffer; pass `plan.TightBytes` to the compressed upload. |
| Implemented | Yes. `Gles_Texture_Row_Plan_Of`, `Gles_Texture_Pack_Rows`, `Gles_Texture_Expand_RGB888`; `Upload_Level` uses them. |
| Regression risk | Low: tight `PosixImage` levels take the no-copy path; padded sources pay one bounded copy. |

#### F-9.4-05 — A failed `glGenTextures` / `glTexImage2D` left a texture object and a cache entry

| Field | Value |
| --- | --- |
| Source | `GlesResources.cpp` `GlesResources::Chain`, `GlesResources::Upload_Level`. |
| Actual | `glGenTextures` was not checked, and a failed `glTexImage2D` did not consume `glGetError`; the texture stayed in the cache with no valid storage and later draws sampled it. |
| Expected D3D9 | A failed texture creation/upload returns an error and the caller does not sample a half-created texture. |
| Why it can cause the observed defect | Black or stale textures, especially when a driver refuses one format; the failure is invisible in the first-draw log. |
| Evidence | New transactional tests make `glGenTextures` and `glTexImage2D` fail and assert no GL name is returned, the object is deleted, and the failure counter rises. Confidence: high. |
| Proposed correction | Drain stale GL errors, check the generated name, check the upload's error, delete the object and erase the cache entry on failure. |
| Implemented | Yes. |
| Regression risk | Low to medium: a driver that reports a stale error is now believed; the drain before the upload keeps unrelated earlier errors from being attributed to the new texture. |

#### F-9.4-06 — Explicit mip chains with only level 0 written sampled transparent black

| Field | Value |
| --- | --- |
| Source | `GlesResources.cpp` `GlesResources::Chain`; `GlesTexture.cpp` `Gles_Mip_Plan_Of`. |
| Actual | Generation was tied only to `D3DUSAGE_AUTOGENMIPMAP`. A texture created with several levels but filled only at level 0 uploaded zero-filled lower levels, then set `GL_TEXTURE_MAX_LEVEL` to the end of that black chain. |
| Expected D3D9 | A texture's authored levels are its storage; if the engine expects the device to complete a chain from level 0, the result must be generated, not zero. |
| Why it can cause the observed defect | At minification (menus, terrain, distant objects) the sampler selects a black mip; the object fades to transparent black even though level 0 is correct. |
| Evidence | `PosixImage::version()` distinguishes untouched zero-filled levels from authored ones; the new level-zero-only test observes `glGenerateMipmap`. Confidence: high for the mechanism, medium for which engine textures rely on it. |
| Proposed correction | If level 0 is authored and every lower level is untouched, upload level 0 and call `glGenerateMipmap`; if any lower level is authored, keep the authored chain. Never generate over compressed storage (refuse instead). |
| Implemented | Yes. |
| Regression risk | Medium: a texture whose lower levels are intentionally zero but never locked would now get generated mips; the version check limits this to genuinely untouched levels. |

#### F-9.4-07 — `D3DSAMP_MAXANISOTROPY`, `D3DSAMP_MIPMAPLODBIAS` and `D3DSAMP_MAXMIPLEVEL` were ignored

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` `GlesDevice9::Bind_Textures`; `GlesStageBindings.h` `GlesStageSampler`; `GlesState.cpp/.h` `GlesState::TextureParameters`; `GlesApi.cpp/.h` `SamplerParameterf`. |
| Actual | The sampler object carried only min/mag filter and wrap S/T. Anisotropy, LOD bias and the maximum mip level had no GLES representation, and `glSamplerParameterf` was not loaded. |
| Expected D3D9 | The sampler state is per stage: `MAXANISOTROPY` caps anisotropic filtering, `MIPMAPLODBIAS` offsets the LOD, and `MAXMIPLEVEL` limits the most detailed mip used. |
| Why it can cause the observed defect | Distant terrain and UI text alias or blur; a non-zero LOD bias shifts texture detail; a maximum mip level can select a black or wrong level. It is a quality/correctness defect, not a complete explanation of a black screen. |
| Evidence | Source had no reads of the three states; `GL_EXT_texture_filter_anisotropic` and `glSamplerParameterf` were absent. Confidence: high that the state was dropped. |
| Proposed correction | Carry the three values in `GlesStageSampler`; add the `SamplerParameterf` entry point and sampler-key fields; apply anisotropy only when the extension is present; clamp `MAXMIPLEVEL` to the texture's actual level count; report unsupported anisotropy rather than silently claiming it. |
| Implemented | Yes. |
| Regression risk | Medium: a driver that advertises the extension but rejects the parameter is now sent one extra call; the extension check and error drain are the guard. |

#### F-9.4-08 — Render-target storage could disagree with the upload swizzle

| Field | Value |
| --- | --- |
| Source | `GlesResources.cpp` `GlesResources::Chain`. |
| Actual | The target path forced shader RGBA8 but the object could retain the BGRA upload swizzle if the same texture had first been uploaded as an image. Packed target formats were also accepted without a storage contract for their CPU bytes. |
| Expected D3D9 | A render target's shader writes logical RGBA; sampling it must not apply the image-upload channel swap. A packed format cannot be silently treated as RGBA8. |
| Why it can cause the observed defect | Red/blue swapped render-to-texture results and corrupted post-processed menus; an over-read on a packed target. |
| Evidence | Source inspection; the target-role cache condition and the four-byte target restriction. Confidence: high. |
| Proposed correction | Restrict target storage to four-byte RGBA formats; reset the swizzle for targets; recreate a texture when it changes from image to target role. |
| Implemented | Yes. |
| Regression risk | Medium: a packed-format render target is now a named refusal instead of undefined storage. |

#### F-9.4-09 — FVF with more than four texture-coordinate sets produced a wrong stride

| Field | Value |
| --- | --- |
| Source | `GlesShaders.cpp` `GlesShaders::Vertex_Layout`. |
| Actual | The layout added only sets 0–3 but `layout.Stride` counted every set. Sets 4+ were in the stride but not in the attribute layout. |
| Expected D3D9 | Every FVF texcoord set occupies its declared width in the stride, and every declared set has an attribute or the draw is refused. |
| Why it can cause the observed defect | Vertices after the fourth set are read from the wrong offsets; geometry and UI quads corrupt while the draw still submits. |
| Evidence | `GlesTexCoord::Stride` vs the `set < 4` condition. Confidence: high; current first draw uses two sets, so this is not the reported first-draw cause. |
| Proposed correction | Refuse an FVF with more than four sets until the generated program has matching inputs. |
| Implemented | Yes. |
| Regression risk | Low: such a draw becomes a named refusal instead of corrupted geometry. |

### 18.2 Areas audited with no new defect in this phase

- `GlesShaders::Make` / `Compile_Stage`: shader creation, compile, link, info-log capture, deletion
  on failure and refused-program caching are transactional; the GLES path does not depend on the
  Windows-only `D3DXCompileShader`.
- `GlesDevice9::Gpu_Draw` primitive mapping and the two-phase `Bind_Textures`: the stale-stage
  bug is already fixed by resolving every stage before binding units; the first draw's
  `fvf=0x252, prim=4, count=8` is consistent with a two-texcoord, diffuse, normal vertex.
- `GlesState` depth, alpha test, blend, separate alpha blend, stencil, cull, colour mask, fog and
  scissor paths: re-read; the new findings are sampler-side, not a new blend/stencil defect.
- `GlesDevice9::Back_Target` / `Present`: the logical `FrameWidth/Height`, the drawable
  `DrawableWidth/Height` and the FBO are kept separate; a size mismatch uses an RGBA8 FBO and a
  fitted blit. This does not prove the Adreno result.

### 18.3 Remaining findings — not declared fixed

- **RGB565 window vs RGBA8888 context, 2390×1077 drawable vs 2640×1200 logical back buffer.**
  `GlesContext::Create` reads the chosen EGLConfig with `SDL_GL_GetAttribute` and sets
  `DefaultRGBA8` from the actual `r/g/b/a` sizes; `Back_Target` uses an RGBA8 FBO when that answer
  is false. The SDL window's surface format is not the EGLConfig. A rotated surface with a
  565/444 default framebuffer still takes the direct path because `glBlitFramebuffer` cannot
  rotate; that path can band or corrupt colours and is **not fixed** here. Device capture must
  record `glGetString(GL_RENDERER)`, the EGLConfig attributes, `glGetIntegerv(GL_VIEWPORT)` and
  the final surface pixels.
- **`D3DXCompileShader` off Windows** remains unavailable by design. The fixed-function path
  generates GLSL in `GlesShaders`; the engine shader path is still a feature gap for water or
  other D3DX bytecode callers.
- **Compressed mip generation** is a named refusal, not emulated. Cube and volume textures are
  refused on a 2D stage. Border and mirror-once address modes fall back to clamp-to-edge with a
  report. Point sprites, point scaling, two-sided stencil, user clip planes, non-solid fill and
  sRGB write remain named refusals.
- **Sampler LOD bias** is applied only when `glSamplerParameterf` exists and the value is
  non-zero; a NaN or infinity from an engine caller is not sanitized.
- **Texture format coverage** still excludes formats not listed in `Gles_Texture_Storage_Of`;
  the default is a named refusal, never a silent conversion.

### 18.4 Verification recorded with this phase

Run in the development container (Linux x86-64, no Android NDK, no `glslangValidator`):

- `run_gles_texture_test.sh` — 149 checks passed; covers the new R8G8B8, A8B8G8R8/X8B8G8R8,
  X1R5G5B5/X4R4G4B4 mappings, padded/tight/truncated row plans, trailing bytes and NPOT mip
  planning.
- `run_gles_texture_levels_test.sh` — 73 checks passed; covers compressed fallback, transactional
  `glGenTextures`/`glTexImage2D` failures and level-zero-only mip generation.
- `run_gles_state_test.sh` — 94 checks passed; covers anisotropic and LOD sampler parameters.
- `run_gles_validation_test.sh` — 253 checks passed across 12 GLES validation scenes.
- `run_gles_buffer_test.sh` — 113 checks; `run_gles_stage_bindings_test.sh` — 23 checks;
  `run_gles_architecture_test.sh` — architecture checks all passed.
- `run_gles_surface_test.sh` — the pure orientation checks pass; the existing source assertion
  for `DefaultFramebufferRGBA8` still fails because that symbol lives in `GlesContext.h`, not
  `GlesContext.cpp`. This is a test-source mismatch unrelated to the texture changes and is not
  presented as a green suite.
- `glslangValidator` is not installed, so generated scene GLSL was not compiled by the host.

Not proved: that the Adreno 810 presents a correct menu, that the first draw is the menu draw,
that the RGB565 window represents the intended colours, or that every engine shader compiles.
Initialization and the first submitted draw remain insufficient evidence. This audit does not
declare the renderer fixed.

## 19. RAW 9.7 — render states, framebuffer, rasterization and frame synchronization

### 19.1 Scope, branch and reference

This phase audits the path that runs after the first successful draw:

- target branch: `Kilo/dist-code-link-fix`;
- target revision before this phase: `e1c043e` (`fix(gles): harden texture uploads and sampler state`);
- reference checkout: `/tmp/GeneralsZH-Android-Port` (the MYSOREZ D3D8 port, technical reference only);
- no rendering code was changed by the RAW 1 audit; RAW 9.1–9.6 remain in the history.

The reference is a D3D8 implementation. Its `d3d8gles.cpp`, `gles_pipeline.cpp`, `gles_dispatch.cpp`
and `gles_thread.cpp` were read for the state rules and for the viewport clear behaviour. Its D3D8
device and command dispatch were not transplanted into this D3D9 renderer.

### 19.2 Files and dependency map

The GLES render layer is under
`GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/`:

| File | Role | Main dependencies |
| --- | --- | --- |
| `PosixDevice9.h/.cpp` | D3D9 device base, render states, transforms, `SetRenderTarget`, `SetViewport`, `SetScissorRect`, present and reset contracts. | `Platform/D3D9Posix.h`, `PosixResources9.h`, `GlesDevice9`. |
| `PosixDevice9Draw.cpp` | `Set_Default_States()`, draw submission and transform setup. | `PosixDevice9`, `GlesDevice9`. |
| `GlesDevice9.h/.cpp` | GLES device: context lifecycle, `Back_Target`, `Bind_Target`, `Apply_State`, `Clear`, `Present`, `Gpu_Draw`, target geometry and rotation. | `GlesContext`, `GlesState`, `GlesResources`, `GlesShaders`, `GlesApi`, SDL3. |
| `GlesState.h/.cpp` | Cached GL state and D3D9→GLES state translation (blend, depth, stencil, cull, masks, viewport, scissor, samplers). | `GlesApi`. |
| `GlesResources.h/.cpp` | Texture/buffer/FBO/depth-renderbuffer caches, target construction, readback and blit targets. | `GlesState`, `GlesApi`, `GlesTexture`. |
| `GlesApi.h/.cpp` | GLES entry-point table and required-procedure checks. | `GLES3/gl3.h`. |
| `GlesContext.h/.cpp` | SDL3 GL context creation, EGLConfig attributes, swap interval, `Swap`. | SDL3. |
| `GlesShaders.*`, `GlesProgramText.*` | Fixed-function GLSL generation, compile/link and uniform binding. | `ffshader`, `ffvertex`, `GlesApi`. |
| `GlesViewport.h` | Pure target geometry: fit, scale, flip, rotation and clear-region arithmetic. | none. |
| `GlesTexture.*` | D3D9 format to GLES storage mapping and CPU row packing. | `PosixImage`. |

The runtime path traced is:

`IDirect3DDevice9`/`PosixDevice9` call → `GlesDevice9` (`Ensure_Context`, `Bind_Target`,
`Apply_State`, `Gpu_Draw`, `Clear`, `Present`) → `GlesResources` target/texture objects →
`GlesShaders` GLSL program and `GlesState` cache → `GlesApi` GLES3 calls → SDL3/EGL default
framebuffer or RGBA8 FBO → `SDL_GL_SwapWindow`.

The supplied device reaches `ENGINE_READY` and `MAIN_LOOP`, and
`FIRST_DRAW_SUBMITTED: submitted=1, refused=0`. That proves only that the first command reached the
driver. It does not prove the viewport, scissor, clear, depth or present state was correct.

### 19.3 Findings

Each finding names the shipping function, the actual behaviour before this phase, the D3D9 contract,
the visual mechanism, the evidence and confidence, the correction made, and the regression risk.

#### F-9.7-01 — `Clear` cleared the scissor (or the whole target), not the viewport, and rect clears ignored both viewport and scissor

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` `GlesDevice9::Clear`. |
| Actual before this phase | With `count == 0` the code called `Apply_Scissor_State()` and then `glClear`. With `count > 0` it clamped each `D3DRECT` only to `FrameWidth`/`FrameHeight`, mapped it and cleared it. It never intersected the clear with `Viewport`, and a rect clear never intersected with the enabled scissor. |
| Expected D3D9 | `IDirect3DDevice9::Clear` clears the viewport, or the listed rectangles in the viewport. Rectangle coordinates are clipped to the viewport bounds. The scissor test also affects `Clear`. The effective clear area is therefore `requested rect ∩ viewport ∩ enabled scissor`. This supersedes the earlier note in §14 that treated the scissor as the only clear bound. |
| Why it can cause the observed defect | A 3D viewport smaller than the target, or a UI pass after a 3D pass, leaves stale colour/depth/stencil outside the viewport or clears pixels D3D9 would preserve. A menu drawn after a sub-viewport frame can show old world pixels in the surrounding area; a rect clear can paint over a clipped region. The first full-frame clear usually has a full viewport, so this finding is not sufficient to explain every first-draw black screen, but it is a direct D3D9-parity defect. |
| Evidence | Microsoft “Scissor Test (Direct3D 9)” says `SetRenderTarget` resets the scissor and that the scissor test affects `Clear`; the `IDirect3DDevice9::Clear` reference says rectangles are clipped to the viewport. Source inspection of the old branch. Confidence: high for the contract, high for the code mismatch, medium for how much of the device picture it explains. |
| Proposed correction | Compute one clear region per call: clamp the requested rectangle to the target, intersect it with the D3D viewport, then intersect with the enabled D3D scissor. Map that region to the drawable/FBO and use it as the GL scissor for the `glClear`. Do the same for every rect. |
| Implemented | Yes. `Clear` now has `clear_region`/`apply_clear_region` and uses them for both the full-viewport and rect paths. |
| Regression risk | Medium. An engine path that relied on clearing a whole target while leaving a sub-viewport bound will now clear only the viewport, which is what Windows D3D9 does. The full-viewport/full-scissor path is unchanged. |

#### F-9.7-02 — Changing render target 0 did not reset the scissor rectangle

| Field | Value |
| --- | --- |
| Source | `PosixDevice9.cpp` `PosixDevice9::SetRenderTarget`; `GlesDevice9` inherited it without an override. |
| Actual before this phase | The base method reset `Viewport` to the new target but left `ScissorRect` from the previous target. |
| Expected D3D9 | `SetRenderTarget` resets the scissor rectangle to the full render target, analogous to the viewport reset. |
| Why it can cause the observed defect | A 3D pass sets a scissor for its world viewport. The next target (a menu, a render-to-texture pass, or the back buffer) inherits the old rectangle. Everything outside it is clipped: menus can lose borders, text and icons; a full-screen UI can render only in the old 3D rectangle. |
| Evidence | Microsoft “Scissor Test (Direct3D 9)” explicitly states the reset. The base method’s viewport reset but absent scissor reset is visible in `PosixDevice9.cpp`. Confidence: high. |
| Proposed correction | Override `SetRenderTarget` in `GlesDevice9`; after the base succeeds for index 0 and a non-null surface, set `ScissorRect` to `(0, 0, image.width(), image.height())`. |
| Implemented | Yes. |
| Regression risk | Low. It restores the D3D9 default; callers that wanted a scissor set it after the target change, as on Windows. |

#### F-9.7-03 — The direct default-framebuffer path accepted a default depth/stencil buffer that could not store the bound D3D9 depth surface

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` `GlesDevice9::Back_Target`; new helper `GlesDevice9::Default_Depth_Usable` and `GlesState.cpp` `Gles_Depth_Format_Bits`. |
| Actual before this phase | The direct path was chosen when the drawable matched the logical size and `Gl.DefaultFramebufferRGBA8()` was true. It did not compare `Gl.DepthBits()`/`Gl.StencilBits()` with the format of the bound `DepthStencil`. A 565/444 EGL config can have no depth, a 16-bit depth buffer, or no stencil. A `D24S8` surface then rendered through the default framebuffer without a usable 24-bit depth or 8-bit stencil. |
| Expected D3D9 | The device creates the depth/stencil surface requested by the presentation parameters or `SetDepthStencilSurface`. `D24S8` needs 24 depth bits and 8 stencil bits; `D16` needs 16 depth bits; `D24X8` needs 24 depth bits and no stencil. A default framebuffer that cannot hold that storage is not a valid substitute. |
| Why it can cause the observed defect | Depth-tested 3D geometry draws in submission order or loses fragments; stencil-based effects/masking are wrong; menus that mix 3D and 2D can have holes or overdraw. It is silent: the draw is submitted and the first-draw counter still says success. |
| Evidence | `GlesContext::Create` reads the actual EGLConfig attributes; the supplied device logs RGB565 and a 2390×1077 drawable. `Back_Target` only checked `DefaultFramebufferRGBA8`. New helper tests cover D16/D24X8/D24S8 requirements. Confidence: high for the mechanism, medium for how much of the Adreno picture it explains. |
| Proposed correction | Query the bound depth surface’s `D3DSURFACE_DESC.Format`; map it to required depth/stencil bits; take the direct path only when the default framebuffer has at least that storage. Otherwise use the existing RGBA8 FBO with a private depth renderbuffer. If a rotated surface must use the direct path, log the mismatch once because a rotated offscreen blit is not available. |
| Implemented | Yes. `Gles_Depth_Format_Bits` is shared by the device and tests. |
| Regression risk | Medium. A device whose EGLConfig lacks depth now gets an FBO instead of a silently depth-less direct draw. The FBO path costs one blit per frame; a device that already has matching depth is unchanged. Rotated surfaces still have the direct-path limitation and only log it. |

#### F-9.7-04 — Direct-path letterbox/pillarbox bars were never cleared

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` `GlesDevice9::Present`, `GlesDevice9::Clear_Default_Bars`; `GlesDevice9::Clear`. |
| Actual before this phase | The FBO present path called `Clear_Default_Colour()` before the fitted blit, so bars were black. The direct path wrote only the fitted viewport (or the rotated fitted viewport) and did not clear the surrounding default-framebuffer area. Since D3D9 `Clear` is now correctly confined to the logical viewport, the bars are outside that clear and retain the previous frame. |
| Expected D3D9 | The default framebuffer outside the logical back buffer is not part of the D3D9 target. A window that is larger than the target must not show stale pixels in that area. |
| Why it can cause the observed defect | On a 2640×1200 logical target in a 2390×1077 drawable, or on a rotated surface, the bars can show the previous frame, a stale menu, or flicker. This is a visible composition defect even when every draw is correct. |
| Evidence | `Back_Target` returns 0 for the rotated direct path and for an exact-size RGBA8 direct path; `Set_Target_Geometry(true)` produces a fitted `TargetPlacement`. The old `Present` only cleared bars in the `presentTarget != 0` branch. Confidence: high for the geometry, medium for the device picture. |
| Proposed correction | In the direct path, after binding the default framebuffer, clear only the four rectangles outside `TargetPlacement` (top, bottom, left, right), using the same rotation transform as the drawable. Target geometry also marks the default framebuffer as rotation-applying so a present with no draw still clears the correct bars. Restore the D3D colour mask and scissor afterwards. |
| Implemented | Yes. `Clear_Default_Bars` is called from `Present` when `presentTarget == 0`. |
| Regression risk | Low. The bars are outside the engine’s logical target; clearing them black matches the existing FBO-present contract. A caller that intentionally draws into the bars through a non-D3D path is not part of this renderer. |

#### F-9.7-05 — A deleted depth renderbuffer could leave a borrowing FBO naming the deleted name

| Field | Value |
| --- | --- |
| Source | `GlesResources.cpp` `GlesResources::Release_Depth`, `GlesResources::Delete_Depth`; `GlesResources::Forget_Targets_With_Depth` was declared but not called by the deletion paths. |
| Actual before this phase | `Forget_Targets_With_Depth` existed but `Release_Depth` erased the `Depths` entry and deleted the renderbuffer without retiring targets that had borrowed it. `Delete_Depth` did the same. The borrowing target’s FBO kept an attachment name that the driver could now reuse. |
| Expected D3D9 | A depth surface’s lifetime is the D3D9 surface lifetime. Any framebuffer that borrowed that storage must be retired before the storage name is deleted or reused. |
| Why it can cause the observed defect | A later render-to-texture or menu target can sample an incomplete FBO: black or corrupted output, or a driver error that is invisible in the first-draw log. The bug is timing-dependent, which matches intermittent menu corruption. |
| Evidence | Source inspection of the unused `Forget_Targets_With_Depth`; new validation test creates an owner target, a borrowing target, releases the owner and asserts both framebuffers and the renderbuffer are retired exactly once. Confidence: high. |
| Proposed correction | Call `Forget_Targets_With_Depth(name)` before erasing/deleting a depth resource in both `Release_Depth` and `Delete_Depth`. |
| Implemented | Yes. |
| Regression risk | Low to medium. A target that borrowed a depth resource is now recreated rather than reused after the owner dies; that is the only correct behaviour. Owned, reference-counted targets keep the existing sharing. |

#### F-9.7-06 — `GlesState::Reset` forgot the packed `Known` bits but not the uniform-block bindings

| Field | Value |
| --- | --- |
| Source | `GlesState.cpp` `GlesState::Reset`; `GlesState::BindUniformBlock`. |
| Actual before this phase | `Reset` cleared `Known`, texture/sampler maps and per-unit bindings, but `UniformBlockKnown`/`UniformBlockBuffer` are separate arrays and were left set. |
| Expected D3D9 | A new GL context has no uniform-buffer bindings. The first draw after a context loss must issue `glBindBufferBase` again. |
| Why it can cause the observed defect | After a surface/context recreation, a draw can skip the uniform block bind. Vertex/pixel constants then come from no buffer or the old buffer name, producing collapsed or wrongly transformed geometry, including UI quads. |
| Evidence | The `Known`/`UniformBlockKnown` split is visible in `GlesState.h`; the new host test resets after a bind and asserts a second `BindBufferBase` is issued. Confidence: high for the cache bug, medium for how often the device loses the context. |
| Proposed correction | Clear `UniformBlockKnown` and `UniformBlockBuffer` for every block in `Reset`. |
| Implemented | Yes. |
| Regression risk | Low. One extra bind per block after a real context reset; no change in the steady state. |

#### F-9.7-07 — Invalid/zero viewports were accepted and then skipped, leaving the previous GL viewport active

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` `GlesDevice9::Apply_State`; new `GlesDevice9::SetViewport` override and `GlesViewport.h` `Gles_Viewport_Valid`. |
| Actual before this phase | `Apply_State` returned early for a zero-width/height viewport without changing GL state. `PosixDevice9::SetViewport` accepted any `D3DVIEWPORT9`; a zero or oversized viewport could be recorded while the last valid GL viewport remained. |
| Expected D3D9 | `SetViewport` rejects a zero-sized or otherwise invalid viewport; the device keeps the previous valid viewport. A draw must not silently use a different viewport than the D3D state records. |
| Why it can cause the observed defect | A zero/invalid viewport during a resize or menu transition leaves the old viewport active while the engine believes a new one is set; UI and 3D can be clipped or scaled incorrectly. |
| Evidence | The old `Apply_State` early return and the base `SetViewport` assignment; new pure tests cover zero, overflow and the valid 2640×1200 case. Confidence: high for the state divergence, medium for the device path. |
| Proposed correction | Validate `X/Y/Width/Height` (non-zero, within `GLint`) in a `GlesDevice9::SetViewport` override and return `D3DERR_INVALIDCALL`; keep the `Apply_State` guard as a second line of defence. |
| Implemented | Yes. |
| Regression risk | Low. Callers that pass a zero viewport to disable drawing must use the D3D9 state they already use on Windows; D3D9 rejects it. |

#### F-9.7-08 — A failed `glGenFramebuffers` in the blit helper was used as framebuffer 0

| Field | Value |
| --- | --- |
| Source | `GlesResources.cpp` `GlesResources::Blit_Target`. |
| Actual before this phase | The generated framebuffer name was not checked. A zero result led to `State.BindFramebuffer(0)` and a `FramebufferTexture2D` call against the default framebuffer. |
| Expected D3D9 | A failed framebuffer allocation is a failure; it must not be treated as a successful blit target. |
| Why it can cause the observed defect | A failed blit leaves the default framebuffer’s attachment state disturbed or produces a GL error; later draws can be black or corrupted. |
| Evidence | Source inspection; the sibling `Framebuffer` path already checks `entry.Framebuffer == 0`. Confidence: high. |
| Proposed correction | Refuse with a named error when `glGenFramebuffers` returns 0. |
| Implemented | Yes. |
| Regression risk | Low. A driver failure becomes a named refusal instead of undefined state. |

#### F-9.7-09 — Releasing the back target left the frame’s recorded target name live

| Field | Value |
| --- | --- |
| Source | `GlesDevice9.cpp` `GlesDevice9::Release_Back_Target`. |
| Actual before this phase | `Release_Back_Target` deleted the FBO/texture/depth and zeroed the back-target fields, but did not clear `FrameBackTarget`/`FrameBackTargetKnown`. |
| Expected D3D9 | A released target must not be presented or blitted later. |
| Why it can cause the observed defect | If the back target is released between a draw and `Present`, `Present` can use a stale name; the driver may treat it as an incomplete FBO or reuse the name, producing black or a previous frame. |
| Evidence | Source inspection; `Reset` and `Present` both rely on `FrameBackTargetKnown`. Confidence: high for the lifetime hole, medium for triggering order. |
| Proposed correction | Clear `FrameBackTarget` and `FrameBackTargetKnown` in `Release_Back_Target`; the next `Bind_Target` records the new target. |
| Implemented | Yes. |
| Regression risk | Low. The target is re-recorded on the next bind; no valid target is forgotten. |

### 19.4 State-by-state audit

| Area | Code path | Result of this phase |
| --- | --- | --- |
| Blend enable/factors/equations/constant colour | `GlesDevice9::Apply_State` → `GlesState::BlendEnabled`, `BlendFuncSeparate`, `BlendEquationSeparate`, `BlendColor`. | Mapping is complete; `BOTHSRCALPHA`/`BOTHINVSRCALPHA` duplicate the factor as GL requires. No new defect found. Added complete factor mapping tests. |
| Depth enable/function/mask/range | `Apply_State` → `GlesState::DepthTest`, `DepthFunc`, `DepthMask`, `DepthRange`. | D3D comparison mapping is complete; `D3DZB_USEW` is refused, not guessed. Clear forces and restores depth writes. New direct-path depth-storage check is F-9.7-03. |
| Stencil enable/function/reference/mask/ops/write mask | `Apply_State` → `GlesState::StencilTest`, `StencilFunc`, `StencilOp`, `StencilWriteMask`. | All eight D3D stencil operations map; `INCRSAT`/`DECRSAT` use `GL_INCR`/`GL_DECR`, wrapping ops use the wrap enums. Two-sided stencil remains a named refusal (pre-existing). Clear forces and restores the write mask. |
| Rasterizer cull/front face/colour mask | `Apply_State` → `GlesState::CullFace`, `FrontFace`, `ColorMask`; flat shading reverses the primitive order. | D3D9 CW front faces map to GL CW; the flat-shading reversal keeps cull parity. No new defect found. |
| Viewport | `GlesDevice9::SetViewport`, `Apply_State`, `Gles_Viewport_Valid`. | New validation and clear intersection; F-9.7-07. |
| Scissor | `GlesDevice9::SetRenderTarget`, `SetScissorRect` (base), `Apply_Scissor_State`, `Clear`. | New target-change reset and clear intersection; F-9.7-01/02. |
| Fog | `GlesDevice9::Apply_State` fog states and shader constants. | Reviewed; no new state translation defect in this phase. |
| Texture stages | `GlesDevice9::Bind_Textures`, `GlesStageBindings`, `GlesState::TextureParameters`. | RAW 9.4/9.6 work remains; no new state-cache defect found here. |
| Framebuffer/targets | `Back_Target`, `Bind_Target`, `GlesResources::Framebuffer`, `Depth_Renderbuffer`, `Blit_Target`, `Release_Depth`, `Delete_Depth`. | F-9.7-03/05/08/09. |
| Clear | `GlesDevice9::Clear`, `Clear_Fresh_Target_Depth`, `Clear_Default_Colour`, `Clear_Default_Bars`. | F-9.7-01/04; write-mask forcing was already present and remains. |
| Present/frame sync | `GlesDevice9::Present`, `GlesContext::Swap`, `Report_Frame_Target`. | The swap is one call per present; bars and target recording are now consistent. No new swap-order defect found. |
| Transformed UI vertices/text/icons | `GlesShaders` 2D path, `GlesDevice9::Apply_State`, texture stages, scissor/clear. | The UI path inherits the clear/scissor/target fixes above; no separate UI-only defect was proven from the first-draw log. |

### 19.5 RGB565, RGBA8888 and logical versus drawable dimensions

The supplied log is not contradictory:

- `GlesContext::Create` asks for RGBA8, but the driver chooses the EGLConfig. `GlesContext` records
  the actual red/green/blue/alpha sizes and sets `DefaultFramebufferRGBA8` from those sizes. A
  reported RGB565 window therefore means the default framebuffer is not RGBA8.
- The engine’s 2640×1200 is the logical back-buffer size (`Parameters.BackBufferWidth/Height`).
  SDL’s 2390×1077 is the drawable pixel size. They are different surfaces, not two answers to the
  same question.
- When the drawable differs from the logical size, `Back_Target` uses the RGBA8 FBO and `Present`
  fits that FBO into the drawable. That preserves the engine’s RGBA8 colour until the final blit;
  the final RGB565 default framebuffer can still band or drop alpha. It does not by itself produce
  a black screen.
- A rotated surface still takes the direct path because `glBlitFramebuffer` cannot rotate. On a
  rotated RGB565 default framebuffer the frame is drawn directly into RGB565; that limitation is
  **not fixed** in this phase and is recorded below.

### 19.6 Comparison with the reference GLES port

The reference’s D3D8 path in `/tmp/GeneralsZH-Android-Port` was used as a technical check:

- its clear path computes an effective viewport and clears only that region, consistent with the
  D3D9 viewport-clear contract in F-9.7-01;
- its state layer invalidates cached state on a context change rather than relying on old bindings,
  which supports the uniform-block reset in F-9.7-06;
- its target/depth lifetime handling is D3D8-specific and was not copied. This repository keeps its
  D3D9 `IDirect3DDevice9` interfaces, RGBA8 FBO fallback, target registry and `GlesState` cache.

No D3D8 command dispatch, D3D8 device object or D3D8 shader path was transplanted.

### 19.7 Source-level tests added (not executed in this phase)

Per the phase rules, no local build or test run was performed. The following checks were added to
the existing host tests and are intended to run in CI:

- `gles_surface_test.cpp` — `test_clear_region_intersection`: contained, overlapping, touching,
  disjoint, empty, negative-coordinate and 64-bit-edge intersections; `test_viewport_validation`:
  zero width/height, `GLint` overflow and the device’s 2640×1200 viewport; `test_outside_rectangles`:
  top/bottom/left/right letterbox bars and the no-bar full-placement case.
- `gles_state_test.cpp` — `test_reset_forgets_uniform_blocks`: a reset context rebinds a uniform
  block; `test_state_translation`: complete depth-comparison, stencil-operation, blend-factor and
  depth-format requirement tables.
- `gles_validation_test.cpp` — `Test_Borrowed_Depth_Retired_With_Owner`: the owner’s last release
  retires the borrowing FBO and the renderbuffer exactly once, and a later target rebuild allocates
  fresh depth storage.

These tests exercise shipping code and pure rules; they are not a claim that the Adreno device now
draws correctly. The existing test suites were not run in this phase.

### 19.8 Remaining device-dependent findings — not declared fixed

- **Rotated RGB565/444 direct path.** `Back_Target` still returns 0 for a rotated surface because
  the present blit cannot rotate. If that default framebuffer is not RGBA8, the direct frame is
  banded or loses alpha. A correct fix needs a rotated present shader or a rotated FBO resolve; it
  is not implemented here.
- **Rotated custom depth surface.** A custom depth target forces an offscreen target, and `Present`
  refuses a rotated offscreen target. The direct path cannot supply a custom depth surface. This is
  a named refusal, not a fixed path.
- **Default depth mismatch on a rotated surface.** F-9.7-03 forces an FBO when the surface is not
  rotated; on a rotated surface the direct path is still used and only logs the mismatch.
- **No device capture.** The RGB565/RGBA8888 and 2390×1077/2640×1200 conclusions are from the
  supplied log and source. A device capture must still record `GL_RENDERER`, the EGLConfig
  attributes, `GL_VIEWPORT`, `GL_SCISSOR_BOX` and the final pixels.
- **Two-sided stencil, user clip planes, point sprites, point scaling, non-solid fill and sRGB
  write** remain named refusals from earlier phases. They are not silently emulated.
- **Shader compilation failures** remain possible on a driver that rejects generated GLSL. The
  first draw being submitted does not prove that every later program compiled or linked.

### 19.9 Phase verdict

The renderer is not declared fixed. This phase found and corrected concrete D3D9-parity defects in
clear-region semantics, target-change scissor reset, default-depth selection, direct-path bar
clearing, borrowed-depth lifetime, uniform-block invalidation, viewport validation, blit-target
creation and stale frame-target recording. It also added source-level tests for those rules. The
remaining rotated-surface and device-capture gaps are explicit, and no device screenshot or
frame-by-frame capture was used to claim a visual fix.

---

## 20. RAW 9.8 — final native GLES integration audit

### 20.1 Scope and branch state

This section is the final integration pass over the native GLES backend. It inspects the code that is
actually present on `Kilo/dist-code-link-fix`, maps the RAW 9.1–9.7 repairs to their commits, audits
the Android build and packaging configuration, and records the CI evidence. It does not modify the
D3D9 interface, the GLES rendering path or the Vulkan path. The only changes made with this section
are build/test plumbing: the GLES workflow now runs every GLES host suite, the surface source check
reads the header that owns the accessor, and the GLES package no longer stages `dxvk.conf`.

The commits inspected are the actual history, because the commit messages do not carry RAW phase
labels:

| Commit | Content used by this audit |
|---|---|
| `4b3cc85` | GLES context attributes, actual EGLConfig readback, window/drawable separation and surface rotation (9.1 foundation). |
| `bcd2b55` | Depth-surface identity, shared depth renderbuffers and framebuffer sharing (9.2). |
| `9b4b253` | Transactional vertex/index/constant buffer uploads and reference tracking (9.3). |
| `2f9559a` | Indexed-draw scanning, BaseVertex handling and flat primitive order (9.4). |
| `e1c043e` | Texture storage, row pitch, mip chains, sampler state and render-target swizzle (9.5). |
| `04e1acf` | Fixed-function shader key, range fog, normal normalization, flat shading and D3D fixed-eye parity (9.6). |
| `0f25247` | Clear/scissor/target state, default-depth validation, borrowed-depth retirement, uniform-block reset, viewport validation and blit-target failure handling (9.7). |
| `4ec6bf0` | Direct-path rotation retained for the present bars (9.7 follow-up). |

No earlier commit was rewritten, deleted or reordered.

### 20.2 Pipeline traced

The native GLES path is:

```
IDirect3DDevice9 calls (DrawPrimitive, DrawIndexedPrimitive, Clear, SetRenderState, SetTexture,
                        SetTransform, SetStreamSource, SetIndices, SetViewport, SetScissorRect)
        |
        v
PosixDevice9 (shared D3D9 state, transforms, lights, material, descriptions, constants)
        |
        v
GlesDevice9::Gpu_Draw / Clear / Present / SetRenderTarget / SetViewport
        |
        +--> GlesProgramKey.cpp      -> key over the fixed-function or engine program description
        +--> GlesProgramText.cpp     -> GLSL ES 3.10 fixed-function or engine program text
        +--> GlesShaders.cpp         -> compile, link, introspect, cache, report refusal
        +--> GlesResources.cpp       -> textures, buffers, framebuffers, depth registry, readbacks
        +--> GlesTexture.cpp         -> D3D format -> GLES storage, row plan, upload, swizzle
        +--> GlesState.cpp           -> GL state cache, samplers, texture units, attribute cache
        +--> GlesStageBindings.h     -> texture-stage resolution before any unit is touched
        +--> GlesApi.cpp             -> checked OpenGL ES 3.1 entry-point table
        |
        v
GlesContext.cpp (SDL-owned EGL/GLES context, actual EGLConfig readback, swap)
        |
        v
SDL_GL_SwapWindow -> Android EGL surface -> Adreno driver -> Android compositor
```

The GLES backend does **not** use SDL3 GPU. `SDL_GPU` and `SDL_VULKAN` are forced off in the GLES
configuration; the SDL_GPU sources (`SdlGpuFrame`, `SdlPipelineCache`, `SdlProgramCache`,
`SdlResourceMirror`, the SDL post/sun-shadow/capture files and `ParticleGpuShader.cpp`) are not
compiled into `gles_backend`. `sdl3shadercompile.cpp` still supplies HLSL -> SPIR-V and
SPIR-V -> GLSL ES, but its SDL_GPU shader-object path is compiled out under
`ZH_RENDERER_GLES_ONLY`.

### 20.3 Source and dependency map

| Area | Files and functions | Dependencies |
|---|---|---|
| Device and target selection | `GlesDevice9.{h,cpp}`: `Gles_Create_Frame`, `Bind_Target`, `Back_Target`, `SetRenderTarget`, `SetViewport`, `Present` | `GlesContext`, `GlesResources`, `GlesShaders`, `GlesState`, `PosixDevice9` |
| Shader creation | `GlesShaders.cpp`: `Program`, `Make`, `Compile_Stage`, `Introspect`, `Release_All`; `GlesProgramKey.cpp`; `GlesProgramText.cpp` | `sdl3shadercompile.cpp`, glslang, SPIRV-Cross GLSL emitter |
| Draw path | `GlesDevice9.cpp`: `Gpu_Draw`, `Scan_Indexed_Draw`, `Upload_Index_List`, `Apply_State`, `Bind_Constants`, `Bind_Textures` | `GlesIndexedDraw.h`, `GlesPrimitiveOrder.h`, `GlesStageBindings.h` |
| Buffers | `GlesResources.cpp`: `Buffer`, `Buffer_Vertex_Range`, `Buffer_Index_Range`, `Mark_Referenced`; `PosixBufferStorage` | `GlesState` binding cache |
| Textures | `GlesTexture.cpp`: `Gles_Texture_Storage_Of`, `Gles_Texture_Row_Plan_Of`, `Gles_Texture_Pack_Rows`, `Gles_Texture_Expand_RGB888`, `Gles_Texture_Decode_DXT`; `GlesResources::Upload_Level`, `Apply_Swizzle` | `PosixImage`, `PosixPixelCodec`, `PosixTexture9` |
| Framebuffers and depth | `GlesResources.cpp`: `Framebuffer`, `Depth_Renderbuffer`, `Release_Depth`, `Forget_Targets_With_Depth`, `Collect_Dead`; `GlesDevice9::Default_Depth_Usable` | `PosixSurface9`, `GlesState` |
| Render state | `GlesDevice9.cpp`: `Apply_State`, `Apply_Scissor_State`, `Validate_State`; `GlesState.cpp` | `GlesApi` |
| Presentation | `GlesDevice9.cpp`: `Present`, `Set_Target_Geometry`, `Clear_Default_Bars`, `Report_Frame_Target`; `GlesContext::Swap` | SDL window, EGL surface, display orientation |
| Android packaging | `.github/workflows/build-android-gles.yml`, `GeneralsMD/Code/Tools/android-packages.sh`, `Tools/android-verify-gles-elf.sh` | CMake, Gradle, NDK, APK verifier |

### 20.4 Integration findings

#### F-9.8-01 — The GLES workflow did not execute the 9.7 surface suite, and its source assertion had drifted

- **Exact source file and function:** `.github/workflows/build-android-gles.yml`, step `Run GLES host tests`; `GeneralsMD/Code/Tests/run_gles_surface_test.sh`.
- **Actual code behavior:** The GLES workflow ran `run_gles_validation_test.sh`, `run_gles_texcoord_test.sh`, `run_gles_texture_test.sh` and `run_gles_state_test.sh`. It did not run `run_gles_surface_test.sh`, `run_gles_buffer_test.sh`, `run_gles_program_cache_test.sh`, `run_gles_stage_bindings_test.sh`, `run_gles_texture_levels_test.sh`, `run_gles_resource_lifetime_test.sh`, `run_gles_profiler_test.sh`, `run_gles_draw_path_cost_test.sh`, `run_gles_milestones_test.sh` or `run_gles_probe2d_test.sh`. The surface script also required the literal `DefaultFramebufferRGBA8` in `GlesContext.cpp`, while the accessor is defined in `GlesContext.h`; running it unchanged would fail on a source assertion rather than on a rendering rule.
- **Expected D3D9 behavior:** Every pure rule and every source-level integration point added by RAW 9.1–9.7 should be exercised by the final GLES CI job, including the clear/scissor/target rules added in 9.7.
- **Why it can cause the observed visual defect:** The 9.7 clear, scissor, default-depth and direct-path bar changes are exactly the rules that prevent stale or black pixels. Leaving their tests out of CI means a future regression in those paths can ship while the workflow remains green. The defect is in validation coverage, not in the shipping draw itself.
- **Evidence and confidence:** Workflow steps before this change contained four test commands and no surface command; `grep` finds `DefaultFramebufferRGBA8` only in `GlesContext.h`; the successful run `46837287953` at `4ec6bf0` reports only the four existing suites (260 validation checks, 24 GLSL programs, 126 texture checks, 14 texture-level programs, 149 state checks and 128 texcoord checks). **High confidence.**
- **Proposed correction:** Add a `Run the remaining GLES host tests` step that executes all ten omitted suites, and make the surface source check read `GlesContext.h` for the accessor. Both are implemented in this phase; no rendering code changes.
- **Regression risk:** Low. The new steps compile and run host-only tests; they add no Android runtime path. The source-check change only corrects the file that owns the symbol.

#### F-9.8-02 — The requested API 28 conflicts with the repository's actual API 34 requirement

- **Exact source file and function:** `.github/workflows/build-android-gles.yml` environment `ANDROID_API`; `android/app/build.gradle.kts` `compileSdk`, `minSdk`, `targetSdk`; `android/app/src/main/AndroidManifest.xml`; `AndroidRequirements.MIN_SDK_INT`.
- **Actual code behavior:** The workflow sets `ANDROID_API: "34"` and configures CMake with `-DANDROID_PLATFORM=android-34`. The Gradle project sets `compileSdk = 34`, `minSdk = 34`, `targetSdk = 34`; the manifest declares API 34; `AndroidRequirements.MIN_SDK_INT` is 34. The Compose path exclusion in `app/build.gradle.kts` is explicitly valid only while `minSdk` is 34.
- **Expected D3D9 behavior:** Not applicable to D3D9. The expected build behavior is one consistent API floor across CMake, Gradle, the manifest and the launcher's compatibility evaluator.
- **Why it can cause the observed visual defect:** It does not directly cause black or corrupt pixels. Downgrading to API 28 would instead change Compose's `PathIterator` selection and invalidate the project's documented runtime assumptions, producing a build or startup failure rather than a corrected frame.
- **Evidence and confidence:** Source lines listed above; the successful GLES CI run used API 34 and produced an AArch64 APK. **High confidence.**
- **Proposed correction:** Preserve API 34 in this phase. The task's API 28 value is a specification mismatch, not a compatible project setting. Any future downgrade requires a product decision and changes to the manifest, Gradle, `AndroidRequirements`, the Compose path test and the compatibility screen.
- **Regression risk:** High if API 28 is forced without those changes; none while API 34 is preserved.

#### F-9.8-03 — The requested SDK platform `android-35` conflicts with the actual `compileSdk 34` and the packaging check

- **Exact source file and function:** `.github/workflows/build-android-gles.yml` SDK installation and `-DANDROID_PLATFORM="android-${ANDROID_API}"`; `GeneralsMD/Code/Tools/android-packages.sh`, `PLATFORM_DIR=$(find "$ANDROID_HOME/platforms" ... -name "android-34")`.
- **Actual code behavior:** The GLES job installs `platforms;android-34` and configures against `android-34`; the packaging script requires an `android-34` platform directory. The Gradle project compiles with `compileSdk = 34`.
- **Expected D3D9 behavior:** Not applicable. The expected build behavior is that the platform installed by the workflow, the platform passed to CMake and the platform required by packaging are the same one the Gradle project compiles against.
- **Why it can cause the observed visual defect:** It does not affect pixels. Installing only `android-35` would make `android-packages.sh` fail at its platform check, so the APK would not be produced.
- **Evidence and confidence:** Workflow lines 23, 71–72 and 128; packaging lines 90–91; `android/app/build.gradle.kts` line 20. **High confidence.**
- **Proposed correction:** Keep `android-34` for this repository's actual `compileSdk 34`. If the project later moves to `compileSdk 35`, update Gradle, the manifest, the workflow variable and the packaging lookup together. Do not install only `android-35` while the packaging script still requires `android-34`.
- **Regression risk:** Medium if the platform is changed without the Gradle and packaging changes; low while it is left consistent.

#### F-9.8-04 — The GLES package still staged a DXVK configuration file

- **Exact source file and function:** `GeneralsMD/Code/Tools/android-packages.sh`, the `dxvk.conf` staging block in the runtime-assets section.
- **Actual code behavior:** Before this phase, the script wrote `Assets/dxvk.conf` into every package, including the native GLES APK, with a comment saying “even though we use SDL3 GPU, keep for compatibility.”
- **Expected D3D9 behavior:** A native D3D9-to-GLES backend has no DXVK translation layer; the APK should not carry a file that configures one.
- **Why it can cause the observed visual defect:** The file does not change rendering, but it is a false dependency signal in the shipped package and can mislead a device diagnostic into expecting DXVK. It also keeps a stale translation-layer artifact in the GLES deliverable the task explicitly says must not depend on DXVK.
- **Evidence and confidence:** The source block was unconditional; the GLES verifier already rejects `libdxvk_*.so` and DXVK `DT_NEEDED` entries, so no runtime dependency existed. **High confidence that the file was staged; low impact on pixels.**
- **Proposed correction:** Stage `dxvk.conf` only for `ZH_RENDERER_BACKEND=VULKAN`; for GLES print that no translation layer is used. Implemented in this phase.
- **Regression risk:** Low. The Vulkan packaging path is unchanged; the GLES APK loses one non-runtime asset.

#### F-9.8-05 — The manifest advertises an OpenGL ES 3.0 floor while the renderer requires 3.1

- **Exact source file and function:** `android/app/src/main/AndroidManifest.xml`, the `uses-feature android:glEsVersion` entry; `GlesContext::Set_Window_Attributes`; `AndroidRequirements.REQUIRED_GLES_VERSION`.
- **Actual code behavior:** The manifest declares `0x00030000` (ES 3.0) with `required="false"`. `GlesContext::Set_Window_Attributes` requests an ES 3.1 context and `GlesContext::Create` refuses a context below 3.1. `AndroidRequirements.REQUIRED_GLES_VERSION` is `0x00030001` (3.1).
- **Expected D3D9 behavior:** Not applicable to D3D9. The expected Android behavior is that the advertised capability floor is not lower than the renderer's hard requirement, or that the lower advertised floor is explicitly documented as a store-visibility choice with the compatibility screen as the real gate.
- **Why it can cause the observed visual defect:** It cannot create a black frame by itself. It can let a store or device report a GLES 3.0 capability that the backend will refuse at context creation, so the failure appears as a startup/refusal rather than a rendering defect.
- **Evidence and confidence:** Manifest line 53, `GlesContext.cpp` version check and `AndroidRequirements.java` line 92. The manifest comment says the 3.0 floor is intentional. **High confidence; the design intent is explicit.**
- **Proposed correction:** Either change the manifest to `0x00030001` when the project wants the manifest to state the real floor, or keep `0x00030000` as the deliberate store-visibility floor and rely on the compatibility screen. This phase preserves the existing intentional setting and records the mismatch; it does not silently raise the advertised floor.
- **Regression risk:** Low either way. Raising the floor with `required="false"` should not filter installs; keeping it leaves the compatibility screen as the gate.

#### F-9.8-06 — RGB565 and the logical/drawable size difference are real, but they are not the black-screen proof

- **Exact source file and function:** `GlesContext::Create` (actual red/green/blue/alpha and depth/stencil readback), `GlesDevice9::Update_Surface_Dimensions`, `GlesDevice9::Back_Target`, `GlesDevice9::Set_Target_Geometry`, `GlesDevice9::Present`.
- **Actual code behavior:** `GlesContext` asks for RGBA8, then reads the chosen EGLConfig and records the actual sizes. If the config is not 8/8/8/8, `DefaultRGBA8` is false and `FramebufferFormatString` names the real format. `Back_Target` uses the RGBA8 offscreen target when the logical frame is not the drawable size, when the default framebuffer is not RGBA8, or when a custom depth surface is bound; otherwise it takes the direct path. `Present` fits the logical target into the drawable and clears the bars. The engine's 2640×1200 is the logical back buffer; SDL's 2390×1077 is the drawable.
- **Expected D3D9 behavior:** The D3D9 back buffer has one explicit format and one viewport; `Present` copies it to the swap chain without an Android compositor choosing a different EGLConfig.
- **Why it can cause the observed visual defect:** A final RGB565 default framebuffer can band gradients and lose alpha precision even when the internal FBO is RGBA8. A logical/drawable aspect mismatch can stretch or crop if the letterbox path is not used. Neither explains a fully black first frame by itself, and the 4ec6bf0 CI run proves the build and host rules, not the device image.
- **Evidence and confidence:** The supplied log's two sizes are consistent with the two fields; `GlesContext` reads the actual config; `Back_Target` selects the FBO; `Present` maps the placement. **High confidence in the source behavior; the device pixels are still unverified.**
- **Proposed correction:** Keep the RGBA8 offscreen target and letterbox path. On a rotated surface, the direct path still writes into the default framebuffer because `glBlitFramebuffer` cannot rotate; a correct fix needs a rotated present shader or a rotated FBO resolve. That remains open and is listed in 20.7.
- **Regression risk:** Low for the existing FBO/letterbox path; medium for changing EGL attributes or adding a rotated present shader.

#### F-9.8-07 — ES 3.1 versus ES 3.2 and `glDrawElementsBaseVertex` are handled by the fallback, not silently ignored

- **Exact source file and function:** `GlesContext::Set_Window_Attributes` (ES 3.1 request), `GlesApi_Load` (optional `DrawElementsBaseVertex`), `GlesDevice9::Gpu_Draw` and `Scan_Indexed_Draw` (BaseVertex fallback), `GlesIndexedDraw::Scan_Indices` / `Add_Base_Vertex`.
- **Actual code behavior:** The context requests ES 3.1. `glDrawElementsBaseVertex` is loaded optionally. A draw with `BaseVertex != 0` on a driver without the entry point is rewritten to a 32-bit index list with the base already added, and `glDrawElements` is used. The scanner applies checked signed arithmetic and refuses negative or wider-than-32-bit final vertices.
- **Expected D3D9 behavior:** D3D9 accepts `BaseVertexIndex` and the driver applies it to every index; the result must be the same geometry, not a dropped draw.
- **Why it can cause the observed visual defect:** Without the fallback, indexed UI or world geometry using a base vertex would disappear. With the fallback, the geometry is submitted; the remaining risk is a device-specific index-format or range issue, not a silent skip.
- **Evidence and confidence:** `GlesDevice9::Gpu_Draw` selects `baseVertexFallback` only when the entry point is absent and uses `Upload_Index_List(RewrittenIndexBuffer, ...)`; `gles_buffer_test.cpp` and `gles_validation_test.cpp` cover the scanner and fallback. **High confidence; no new defect found.**
- **Proposed correction:** No change required for correctness. Requesting ES 3.2 would reduce fallback use on Adreno 810, but it would need an ES 3.1 fallback path; that is a separate optimization.
- **Regression risk:** Low if the fallback is kept; medium if the context request is raised without retaining the fallback.

#### F-9.8-08 — The GLES archive and APK are genuinely free of SDL_GPU/Vulkan/DXVK objects

- **Exact source file and function:** `GeneralsMD/Code/CMakeLists.txt` (`GLSE_BACKEND_SOURCES`, `gles_backend`, SDL configuration), `GeneralsMD/Code/Tests/run_gles_architecture_test.sh`, `Tools/android-verify-gles-elf.sh`.
- **Actual code behavior:** The GLES source list contains the GLES device/context/resources/state/shaders and the shared D3D9 front end; it excludes `SdlGpuFrame`, `SdlPipelineCache`, `SdlProgramCache`, `SdlResourceMirror`, `PosixDevice9Post`, `PosixDevice9SunShadow`, `PosixDevice9Capture`, `PosixDevice9Timing` and `ParticleGpuShader`. SDL is configured with `SDL_GPU=OFF`, `SDL_VULKAN=OFF`, `SDL_OPENGLES=ON`. The shader compiler keeps HLSL -> SPIR-V -> GLSL ES and compiles out its SDL_GPU shader-object path.
- **Expected D3D9 behavior:** The native GLES renderer should be a D3D9 front end over GLES, not a D3D8-to-D3D9 translation layer or a DXVK/SDL_GPU wrapper.
- **Why it can cause the observed visual defect:** A mixed archive can link the wrong device or a stale SDL_GPU object and produce a renderer that looks initialized but draws through the wrong path. The verifier prevents that class of regression.
- **Evidence and confidence:** CI run `46837287953` reports `GLES-ELF OK` for AArch64, `libGLESv3.so`, `libEGL.so`, no `libvulkan.so`, no DXVK/ANGLE/adrenotools dependency, no SDL_GPU device/shader entry point, no SDL_GPU objects in `gles_backend`, and both shader-compiler directions present. **High confidence.**
- **Proposed correction:** None. This is the boundary the task requires; the reference port's D3D8 implementation was not transplanted.
- **Regression risk:** Low while the architecture test and ELF verifier remain in CI.

#### F-9.8-09 — `D3DXCompileShader` failure is an optional diagnostic path, not the fixed-function draw path

- **Exact source file and function:** The engine's D3DX shader path (off-Windows stub), `GlesShaders::Make` / `Compile_Stage`, and `GlesDevice9::Gpu_Draw`.
- **Actual code behavior:** Off Windows, `D3DXCompileShader` is unavailable and returns failure. The GLES backend's fixed-function path does not call it; `GlesDevice9::Gpu_Draw` builds a `GlesProgram` through `GlesProgramText` and `GlesShaders`, and a compile/link refusal is recorded in `program.Refusal` and returned as `D3DERR_NOTAVAILABLE` rather than being treated as success.
- **Expected D3D9 behavior:** A D3D9 shader compile failure is an error; the engine must not draw with a null program. The fixed-function pipeline does not require the D3DX assembler.
- **Why it can cause the observed visual defect:** If the engine used the failed D3DX path for the first draw, the draw would be refused or use a fallback; the supplied `FIRST_DRAW_SUBMITTED: submitted=1` proves the GLES draw path accepted the fixed-function request. A later shader program can still fail on a driver, which is why the failure is named.
- **Evidence and confidence:** The supplied log's D3DX line and the GLES first-draw milestone; `GlesShaders::Make` deletes a failed program and stores the refusal; the 4ec6bf0 CI host suites compile 24 scene programs. **High confidence that D3DX is not the black-screen cause.**
- **Proposed correction:** None in this phase. Keep the named refusal and the device-side shader logs; do not make a failed compile look like a successful draw.
- **Regression risk:** Low.

#### F-9.8-10 — CI rebuilds from source and does not restore a prebuilt engine or `libmain.so`

- **Exact source file and function:** `.github/workflows/build-android-gles.yml`, cache steps and build/package steps; `GeneralsMD/Code/Tools/android-packages.sh`, native-library staging.
- **Actual code behavior:** The workflow restores only ccache and the Gradle home. It does not use `actions/download-artifact`, a cached build directory or a prebuilt `libgenerals.so`. The packaging script locates the `libgenerals.so` produced by the current CMake build and verifies its dynamic dependency closure.
- **Expected D3D9 behavior:** Not applicable. The expected build behavior is that the APK is produced from the checked-out source and the current NDK/CMake configuration, not from an earlier artifact.
- **Why it can cause the observed visual defect:** A stale engine or `libmain.so` could make the APK run code that does not match the branch, so a visual test would not be evidence for the current source. The current workflow avoids that.
- **Evidence and confidence:** Workflow cache paths and keys; no artifact download step; `android-packages.sh` finds `libgenerals.so` in `BUILD_DIR`; the ELF verifier rejects `libmain.so`. **High confidence.**
- **Proposed correction:** None. Keep the source-only build and the cache keys tied to source/NDK.
- **Regression risk:** Low.

### 20.5 Build configuration: requested values versus actual project values

| Setting | Requested by the task | Actual repository value | Decision |
|---|---|---|---|
| Android API | 28 | 34 (`compileSdk`, `minSdk`, `targetSdk`, manifest, `AndroidRequirements`) | Preserve 34; API 28 is incompatible with the current Compose/runtime assumptions. |
| SDK platform | `android-35` | `android-34` in the workflow and packaging check | Preserve 34; changing only the workflow would break packaging. |
| NDK | 27.2.12479018 | 27.2.12479018 | Match. |
| Build tools | 34.0.0 | 34.0.0 | Match. |
| CMake | 3.22.1 | 3.22.1 | Match. |
| Gradle | 8.9 | 8.9 | Match. |
| Java | 17 | 17 | Match. |
| ABI | `arm64-v8a` | `arm64-v8a` | Match. |
| Build type | Release | Release | Match. |
| C++ standard | C++17 | C++17 | Match. |
| Renderer backend | Native GLES | `-DANDROID_RENDERER_BACKEND=GLES` | Match. |

The workflow's actual configure command is the one CI used:

```sh
cmake -S . -B build-android-gles -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK_ROOT/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-34 \
  -DANDROID_RENDERER_BACKEND=GLES \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_C_STANDARD=17
cmake --build build-android-gles --target generals zh_overlay --config Release --parallel 4
```

### 20.6 CI evidence and current status

The final 9.8 commit is covered by three successful native GLES runs:

- `46833449447` at `e1c043e`: success (pre-9.8 code).
- `46837287953` at `4ec6bf0`: success. All steps passed, including configure, native build,
  host tests, ELF verification, APK packaging, APK verification and artifact upload. The uploaded
  `zerohour-gles-arm64-v8a` artifact was 85,615,067 bytes.
- `46839799691` at `0ce5dc9` (this audit commit): success. All steps passed, including the new
  `Run the remaining GLES host tests` step. The uploaded `zerohour-gles-arm64-v8a` artifact was
  85,614,522 bytes.

The successful `4ec6bf0` log records:

- `OK 260 checks passed across 12 GLES validation scenes`;
- `OK 24 scene programs compiled as GLSL ES 3.10`;
- `OK 126 checks passed` (texture), `OK 14 programs compiled` (texture levels), `OK 149 checks
  passed` (state) and `OK 128 checks passed` (texcoord);
- `GLES-ELF OK` for AArch64, `libGLESv3.so`, `libEGL.so`, no `libvulkan.so`, no DXVK/ANGLE/
  adrenotools dependency, no SDL_GPU device/shader entry point, no SDL_GPU objects in
  `gles_backend`, and both shader-compiler directions;
- `GLES-ELF OK` for the APK: only `lib/arm64-v8a`, `libgenerals.so` and `libc++_shared.so`, no
  forbidden stale library.

The final `0ce5dc9` run also records the newly wired suites:

- surface: the four orientation and rotated viewport/scissor rules, clear-region intersection,
  viewport validation and the letterbox-bar rectangles;
- program cache: `OK 93 checks passed`, 32 key fields and all cache/lookup rules;
- stage bindings: `GLES stage binding checks OK: resolved first, bound second`;
- texture levels: `OK 23 checks passed`;
- buffer/indexed draws: `OK 73 checks passed` plus `OK constant, streaming, flat-index and full/rect
  clear source checks`;
- resource lifetime: `OK 113 checks passed`;
- profiler: `GLES profiler checks OK: the phases, the order and the first swap agree`;
- draw-path cost: `OK 36 checks passed`;
- milestones: `OK 41 checks passed`;
- probe2d: `OK 76 checks passed`.

No local Android build, CMake/NDK build, Android test or device/runtime test was performed for this
phase. The host-test commands above are CI evidence, not a local device claim.

### 20.7 Residual device-dependent findings — not declared fixed

1. **No Adreno capture.** The supplied log proves initialization, `ENGINE_READY`, `MAIN_LOOP` and a
   submitted first draw. It does not prove a non-black or correctly composed frame. A screenshot and
   the frame-sample diagnostics are still required.
2. **RGB565/444 final surface.** The internal target is RGBA8, but the EGL default framebuffer can
   still be RGB565. The final blit can band or lose alpha. This is not fixed by the host tests.
3. **Rotated direct path.** On a rotated surface the backend renders directly into the default
   framebuffer because `glBlitFramebuffer` cannot rotate. A non-RGBA8 default framebuffer therefore
   receives the frame in its own format; the direct path is not an RGBA8 guarantee.
4. **Rotated custom depth.** A custom depth surface forces an offscreen target, and `Present`
   refuses a rotated offscreen target. The direct path cannot supply the custom depth surface. This
   is a named refusal, not a fixed path.
5. **Shader compilation on the device.** Generated GLSL can still be refused by a specific Adreno
   driver. The host suite compiles 24 scene programs, but the device driver is the final compiler.
6. **Named unsupported states.** Two-sided stencil, user clip planes, point sprites, point scaling,
   non-solid fill and sRGB write remain explicit refusals. They are not silently approximated.
7. **ES 3.1 base-vertex fallback.** The fallback is correct in code and host tests, but a device with
   a non-conforming 16-bit index path or a driver-specific range limit still needs a device test.

### 20.8 Phase verdict

The final integration audit found no new GLES rendering-path defect in the 9.1–9.7 code. It found
and corrected validation and packaging integration gaps: the GLES workflow now executes every GLES
host suite, the surface source check reads the header that owns its accessor, and the GLES package
no longer stages `dxvk.conf`. It also documented the two requested build values that conflict with
the repository's actual requirements: API 28 versus API 34 and platform `android-35` versus
`android-34`. Those were preserved at the repository's actual values because changing them would
break the existing manifest, Gradle, Compose and packaging assumptions.

The renderer is **not declared fixed** by this phase. Passing the Android build, ELF verifier, APK
verifier and host suites proves the native GLES backend is compiled, linked, packaged and free of
the forbidden SDL_GPU/Vulkan/DXVK dependencies. It does not prove that the Adreno 810 draws correct
menus, text, icons or world geometry. The observed black/corrupt/menu defects remain a device
capture and visual-validation problem until a captured frame shows otherwise.

