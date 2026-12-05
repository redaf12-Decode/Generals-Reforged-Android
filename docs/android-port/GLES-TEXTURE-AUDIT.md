# GLES Texture Formats, DXT Decoding and Upload Audit — RAW 8.2

Status: implementation and host validation complete; Adreno 810 device validation is still outstanding.
Branch: `Kilo/dist-code-link-fix`
Host date: 2026-12-01
Renderer: `GlesDevice9` (D3D9 API -> native OpenGL ES 3.x)
Reference (algorithmic only): `MYSOREZ/GeneralsZH-Android-Port`, native GLES D3D8 path.

This phase fixes concrete texture-path defects found by reading the code that ships, counting the
actual shipped texture formats, and decoding real DDS assets. A green texture upload or a first draw
is not evidence that the texture path is correct; the device still has to show the frame.

## 1. Scope and sources

The upload path is:

```text
D3D9 texture API
  -> PosixTexture9 / PosixSurface9 / PosixImage          (CPU D3D9 storage, tight block rows, versions)
  -> TextureClass / DDSFileClass / Targa / textureloader (assets become D3D9 bytes)
  -> GlesResources::Texture / Chain / Upload_Level        (CPU image -> GL texture, mip chain, lifetime)
       -> GlesTexture::Gles_Texture_Storage_Of         (D3D9 format -> GL internal/external/type/swizzle)
       -> GlesTexture::Gles_Mip_Plan_Of                (levels, MAX_LEVEL, autogen)
       -> GlesTexture::Gles_Texture_Decode_DXT         (CPU BC1/BC2/BC3 fallback)
  -> GlesState::BindTexture2D / TextureParameters        (texture unit + sampler object cache)
  -> GlesDevice9::Bind_Textures / Gpu_Draw               (per-stage resolve, then bind)
  -> Android GLES driver -> default framebuffer / presentation
```

Files inspected or changed:

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesTexture.{h,cpp}`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.{h,cpp}`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesState.{h,cpp}`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixResources9.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixImage.cpp`
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/ddsfile.cpp`
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/ww3dformat.cpp`
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/textureloader.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixD3D9Caps.cpp`

The native GLES backend does not use `SdlGpuDevice9` for these calls. `GlesDevice9` reaches GLES
through `GlesApi`; SDL3 owns the Android window/context. This distinction matters when comparing the
MYSOREZ reference, whose D3D8 renderer also has a native GLES path.

## 2. Actual shipped texture formats

Counted from the repository, not inferred from the capability table:

```text
DDS: 51 files, all DXT5
     48 have MipMapCount=0 (one level), 3 have 7 or 8 source levels
TGA: 303 files
     160 type-2, 24-bit  -> R8G8B8 -> engine converts to X8R8G8B8
     128 type-2, 32-bit  -> A8R8G8B8
      11 type-10, 32-bit -> A8R8G8B8
       4 type-3,  8-bit  -> L8 (grayscale)
```

The game also creates `A4R4G4B4` font, metal-map and thumbnail textures at runtime; 16-bit texture
settings can request `A1R5G5B5`/`R5G6B5`; `A8`, `A8L8` and `L8` are reachable through surface and
texture code. The supported format set was checked against `Gles_Texture_Storage_Of` and
`PosixD3D9Caps.cpp::isTextureFormat`; there is no shipped format outside that set.

## 3. Findings

| ID | Severity | Confidence | Area | Finding |
|---|---|---|---|---|
| T-01 | Critical | High | Render-target textures | Sampling a render-target texture dropped the texture the framebuffer wrote and uploaded a stale CPU image. |
| T-02 | High | High | DXT fallback | A compressed upload refused by the driver returned failure instead of falling back to CPU decoding; a mixed compressed/decoded mip chain was not possible to repair. |
| T-03 | High | High | DXT5 alpha | The DXT5 alpha index extractor read past the 16-byte block for the last texels. |
| T-04 | Medium | High | DXT decode input | The decoder did not reject a truncated block image before reading it. |
| T-05 | Medium | High | Mip plan | A level count larger than the dimensions' chain, or an explicit count on an autogen texture, could set `GL_TEXTURE_MAX_LEVEL` past the last real level and make a mipmapped texture incomplete. |
| T-06 | Medium | High | Mip generation | `glGenerateMipmap` failure was ignored, and a missing entry point silently left an incomplete chain. |
| T-07 | Medium | High | Sampler filtering | D3D9's separate `MINFILTER` and `MIPFILTER` were collapsed into one GL filter, choosing the wrong minification filter for mixed modes. |
| T-08 | Low | High | Anisotropy | Caps advertise anisotropic filtering and `MaxAnisotropy=16`; the sampler treats anisotropic as plain linear. Quality issue, not corruption. |
| T-09 | Low | Medium | Address modes | Border and mirror-once addressing are refused and replaced with clamp. No shipped call site uses them. |
| T-10 | Low | High | DXT2/DXT4 | They are decoded/uploaded as DXT3/DXT5. That preserves the stored premultiplied values but does not unpremultiply. No shipped DDS uses them. |

### T-01 — Sampling a render-target texture destroys the render-to-texture result

- Source: `GlesResources::Chain`, `GlesResources.cpp:120` (owner/target reconciliation at
  `:141-159`); `GlesResources::Framebuffer`, `:472`; `GlesResources::Texture`, `:363`.
- Actual behavior before this phase: `Framebuffer` called `Texture(surface->image(), owner, refusal,
  true)` and recorded `TextureEntry::Target = true`. A later `Bind_Textures` call uses
  `GlesResources::Texture(PosixTexture9&)`, which calls `Chain(..., target=false)`. The reconciliation
  test was `found->second.Target != target`, so `target=true` followed by `target=false` dropped the
  GL texture, its framebuffer attachment, and then created a new non-target texture from the CPU
  image. The CPU image of a render target is stale or empty until a readback.
- Expected D3D9 behavior: a texture used as a render target and later sampled has one storage object;
  sampling reads the pixels the GPU wrote, not a CPU shadow copy. D3D9 does not recreate the surface
  when it changes from `SetRenderTarget` to `SetTexture`.
- Why it produces the observed defect: every render-to-texture effect (water reflection, shadows,
  bloom-style effects, any target sampled by a later pass) can become the stale/black CPU image or
  lose its framebuffer. The draw can still be submitted successfully, so a green first draw and a
  black or corrupted world/menu are consistent.
- Evidence: the old condition is visible in the diff; the new host test creates a render-target
  texture, builds its framebuffer, samples the texture through `Texture(PosixTexture9&)`, and checks
  that no upload occurs, no GL name is deleted, and the framebuffer still attaches the same texture.
  That test fails against the old condition and passes now (`run_gles_texture_levels_test.sh`, 55
  checks).
- Correction: keep an existing target texture when it is sampled; only drop a non-target texture when
  a target is requested. A target texture is GPU-owned storage, because its CPU image is not the
  source of truth.
- Regression risk: medium. A target texture that is deliberately written through its CPU image and
  then sampled will now use the GPU contents. That is the D3D9 contract for a render target; if a
  future path needs CPU upload into a render-target texture, it needs an explicit invalidation rather
  than the old implicit drop. The test covers the intended render-to-texture direction.

### T-02 — A refused compressed upload had no decoded fallback and could not repair a chain

- Source: `GlesResources::Upload_Level`, `GlesResources.cpp:273` (compressed branch at `:325-342`);
  `GlesResources::Chain` retry at `:212-224`; detection in `compressed_textures` at `:53-63`.
- Actual behavior before this phase: `compressed_textures` returned true when
  `glCompressedTexImage2D` and `GL_EXT_texture_compression_s3tc` were both present. If the driver
  then rejected a DXT upload, `Upload_Level` returned failure, `Chain` counted an upload failure,
  dropped the texture, and every subsequent bind retried the same failing upload.
- Expected behavior: S3TC support is not a promise that every DXT format and every mip level is
  accepted. When a required compressed upload fails, the same blocks must be decoded to RGBA8 and
  uploaded uncompressed; DXT is a storage encoding, not a different picture.
- Why it produces the observed defect: a driver that advertises S3TC but refuses `DXT5` (or a
  particular level) leaves affected DXT5 HUD/terrain textures without storage. The draw is refused,
  or the texture is absent/black. With the old code there was no second path.
- Evidence: the first fallback test sets `GetError` to `GL_INVALID_ENUM` on the compressed upload and
  asserts that the texture still resolves, one compressed attempt was made, a decoded RGBA upload
  followed, and `Texture_Upload_Failures` stayed zero. A second test refuses level 1 of a four-level
  chain: level 0 succeeds compressed, level 1 fails, then the whole chain is dropped and re-uploaded
  decoded. That distinction matters because GL does not allow a compressed level and an RGBA level in
  the same mip texture. Both tests pass.
- Correction: on a compressed upload failure set the device-wide compressed path off, drop the
  partial texture, and retry the chain from level 0 with `Gles_Texture_Storage_Of`'s `Decode=true`
  storage. Later DXT textures go directly to CPU decode. The fallback is logged once.
- Regression risk: medium. Disabling S3TC for the rest of the process after one refusal is
  conservative: it increases texture memory and upload cost for every later DXT texture, but avoids
  repeating the failing driver call. If the failure was transient (`GL_OUT_OF_MEMORY`), a later
  context could still retry compressed upload; this implementation deliberately chooses correctness
  over a second guess. The decoder has source-size validation before use.

### T-03 — DXT5 alpha index extraction reads past the block

- Source: `interpolated_alpha`, `GlesTexture.cpp:69-98` (old extraction was at the start of the
  function); reached through `Gles_Texture_Decode_DXT`, `GlesTexture.cpp:233`.
- Actual behavior before this phase: for a texel whose 3-bit index started near the end of the
  alpha field, the code read `alpha[base]`, `alpha[base + 1]` and, when `bit % 8 > 5`,
  `alpha[base + 2]`. For the last texels `base` can be 7, so `alpha[8]` and `alpha[9]` are outside
  the 8-byte alpha block. Those bytes belong to the colour block in a DXT5 block or to the next block
  at the end of a buffer.
- Expected behavior: the six index bytes are one 48-bit little-endian value; extracting
  `(bits >> (texel * 3)) & 7` reads no byte outside bytes 2..7 of the 8-byte alpha block.
- Why it produces the observed defect: at minimum it is an out-of-bounds read on every DXT5 decode,
  which can corrupt or crash under sanitizers and is undefined in optimized code. The value can be
  wrong when the over-read is what the compiler chooses to use for the final texels, which changes
  alpha on the last row/column of every DXT5 block, i.e. HUD portraits and terrain alpha edges.
- Evidence: the host test now writes index 7 for texel 15 (`dxt5[7] = 7 << 5`) and asserts the alpha
  is 36 from the seven-step ramp; it also tests the last DXT3 high nibble. `gles_texture_test.cpp`
  passes 109 checks. A real `ReforgedHudTurkiyeTalents.dds` (2048x1024 DXT5) decodes to the same
  FNV-1a hash as an independent Python BC3 decoder: `b5a0d4d5bbf26f25`.
- Correction: read the 48-bit index field into `uint64_t` before extracting all 16 indices.
- Regression risk: low. The decoded values for every pre-existing test and the real DDS are unchanged;
  only the out-of-bounds access is removed.

### T-04 — DXT decode accepted truncated source data

- Source: `Gles_Texture_Decode_DXT`, `GlesTexture.cpp:233`; caller `Upload_Level`,
  `GlesResources.cpp:352-355`.
- Actual behavior before this phase: the decoder trusted `width`/`height` and read
  `blocksWide * blocksHigh * blockBytes` from the pointer. It had no source length.
- Expected behavior: a truncated or malformed compressed level is refused before decoding, not read
  past its allocation. D3D9 returns an error for a bad locked rectangle/update rather than reading
  unrelated memory.
- Why it produces the observed defect: a truncated DDS download or a bad mip level becomes an
  out-of-bounds read during upload. The visible result can be random texture noise or a crash; the
  successful draw counter says nothing about it.
- Evidence: the decoder now takes an optional `sourceBytes`; `Upload_Level` passes
  `image.size()`. Tests refuse a 7-byte DXT1 block and a 15-byte DXT5 block and accept the complete
  block.
- Correction: compute `required` and reject `sourceBytes != 0 && sourceBytes < required` before
  allocating or reading.
- Regression risk: low. A zero `sourceBytes` preserves the old test/API behavior; shipping uploads
  always pass the true image size.

### T-05 — Mip plan could name a level past the chain

- Source: `Gles_Mip_Plan_Of`, `GlesTexture.cpp:205`; used by `GlesResources::Chain` and
  `GlesDevice9::Bind_Textures`.
- Actual behavior before this phase: `plan.Uploaded = levels` and `plan.MaxLevel = levels - 1`
  except for autogen. If a caller passed more levels than the dimensions can hold, or passed an
  explicit count on a 1-level autogen texture, `GL_TEXTURE_MAX_LEVEL` named a level with no storage.
  `PosixTexture9::create` clamps its allocation, but the plan did not.
- Expected behavior: D3D9 clamps a mip count to the full chain for the dimensions; an
  `AUTOGENMIPMAP` texture has level 0 on the CPU and the device makes the rest.
- Why it produces the observed defect: a mipmapped min filter on an incomplete GL texture samples
  black (`(0,0,0,1)`), even though every draw and upload call succeeded. This is the same class as the
  earlier "one-level texture with `GL_LINEAR_MIPMAP_LINEAR`" defect.
- Evidence: tests for `(20,16,16)` clamp to 5 levels / `MaxLevel=5` and `(4,16,16,autogen)` clamp to
  one uploaded level / `MaxLevel=4`.
- Correction: clamp levels to the computed complete chain, and force one uploaded level for autogen
  before deriving `MAX_LEVEL`.
- Regression risk: low. Actual texture creation already clamps; this makes the pure plan agree.

### T-06 — Mipmap generation failure was invisible

- Source: `GlesResources::Chain`, `GlesResources.cpp:233-253`.
- Actual behavior before this phase: `if (plan.Generate && Api.GenerateMipmap != NULL)
  Api.GenerateMipmap(...)`. A null entry point skipped generation; a GL error after the call was not
  read.
- Expected behavior: if the device is asked to complete a chain, failure means the texture has no
  valid mip storage. It should be refused and counted, not sampled with a mipmapped filter.
- Why it produces the observed defect: an incomplete autogen chain samples black or repeats level 0,
  with no upload failure in the log. This can look like a texture that initialized correctly and then
  disappeared at distance.
- Evidence: the code now has explicit refusal for a missing entry point and checks `GetError` after
  generation; the host autogen test's stubbed generator succeeds. `UploadFailures` increments on
  either failure.
- Correction: treat a missing generator as a refusal and a returned GL error as an upload failure;
  drop the texture so the draw is refused instead of sampling an incomplete one.
- Regression risk: low/medium. The GLES 3.0 entry point is required by `GlesApi`, but a driver that
  returns an error for a legal autogen format will now refuse that texture rather than silently use
  incomplete storage. The failure is logged through the existing refusal/diagnostic path.

### T-07 — D3D9 minification and mip filters were collapsed

- Source: `Gles_Translate_TextureFilter`, `GlesState.cpp:822`; new
  `Gles_Translate_MinFilter`, `GlesState.cpp:832`; call site `GlesDevice9.cpp:1076`.
- Actual behavior before this phase: `Bind_Textures` computed a single `mip` boolean
  (`MIPFILTER != NONE`) and passed it to `Gles_Translate_TextureFilter`. A linear min filter with
  point mip sampling became `GL_LINEAR_MIPMAP_LINEAR`; a point min filter with linear mip sampling
  became `GL_NEAREST_MIPMAP_NEAREST`. The two D3D9 filters are independent.
- Expected behavior: D3D9 selects the minification sample from `MINFILTER` and the mip blend from
  `MIPFILTER`, producing `GL_LINEAR_MIPMAP_NEAREST`, `GL_NEAREST_MIPMAP_LINEAR`, etc.
- Why it produces the observed defect: textures with mixed min/mip modes are filtered more
  aggressively or more coarsely than D3D9. Menus and HUD art can look blurred or aliased, and
  distance-dependent texture detail changes. It is not the primary black-screen cause, but it is a
  real visual mismatch.
- Evidence: state tests cover all four point/linear combinations plus `MIPFILTER_NONE`, anisotropic
  fallback, and unknown values; `run_gles_state_test.sh` passes 83 checks.
- Correction: translate `MINFILTER` and `MIPFILTER` together; pass `D3DTEXF_NONE` when the texture has
  no mip chain so a one-level texture never asks for `GL_*_MIPMAP_*`.
- Regression risk: low. It changes only sampler state for textures that use mixed filters; the
  correct D3D9 combination replaces a wrong GL approximation.

### T-08 — Anisotropic filtering is advertised but not implemented

- Source: `PosixD3D9Caps.cpp:190-199` (`MINFANISOTROPIC`, `MAGFANISOTROPIC`, `MaxAnisotropy=16`);
  `GlesState.cpp:822-830`; `GlesDevice9::Bind_Textures` sampler path.
- Actual behavior: caps tell the engine anisotropic filtering is available and `MaxAnisotropy` is 16;
  `D3DTEXF_ANISOTROPIC` is translated to plain linear. `D3DSAMP_MAXANISOTROPY` is not sent to GL.
- Expected D3D9 behavior: anisotropic min/mag filtering with the requested max anisotropy.
- Why it can affect visuals: terrain and roads at grazing angles blur more than on D3D9. It is a
  quality defect, not a black texture or a channel swap.
- Evidence: code inspection; no device capture isolates the difference.
- Correction (follow-up): query `GL_EXT_texture_filter_anisotropic` at context creation, add
  `GL_TEXTURE_MAX_ANISOTROPY_EXT` to the sampler key and sampler object, or stop advertising the
  anisotropic caps. The latter is the safer immediate correction if sampler work is out of scope.
- Regression risk: low if implemented as an extension path; negotiate the extension rather than
  issuing the enum unconditionally.

### T-09 — Address modes with no GLES equivalent are substituted

- Source: `Gles_Translate_AddressMode`, `GlesState.cpp:812`; `Bind_Textures`, `:1083-1090`.
- Actual behavior: `D3DTADDRESS_BORDER` and `D3DTADDRESS_MIRRORONCE` return false; the caller reports
  the unsupported state and uses `GL_CLAMP_TO_EDGE`.
- Expected D3D9 behavior: border color sampling / mirror-once. GLES 3.0 core has no border clamp.
- Why it could affect visuals: a caller relying on a border color would get edge clamping. No shipped
  call site in this tree uses those modes; all terrain/water/UI sampler state uses wrap, mirror or
  clamp.
- Evidence: `PosixDevice9Draw.cpp` and `W3DShaderManager.cpp` call sites use only
  `WRAP`/`MIRROR`/`CLAMP`; the state test deliberately refuses border.
- Correction: keep the refusal and diagnostic; if a future path needs border, implement it with a
  sampler-border extension or a shader edge rule, not a silent clamp.
- Regression risk: none for current assets.

### T-10 — DXT2/DXT4 premultiplied alpha

- Source: `Gles_Texture_Storage_Of`, `GlesTexture.cpp:178-195`; `Gles_Texture_Decode_DXT`,
  `:233`.
- Actual behavior: DXT2 maps to the DXT3 GL format and DXT4 to DXT5; the CPU decoder writes the same
  alpha bytes. D3D9's DXT2/DXT4 define alpha as premultiplied.
- Expected D3D9 behavior: the stored colour is already multiplied by alpha; a consumer that expects
  straight alpha must unpremultiply. The renderer's blend state is what normally makes this correct.
- Why it could affect visuals: none of the 51 shipped DDS files is DXT2/DXT4; only DXT5 is present.
  A future DXT4 asset would need a deliberate premultiplied blend path, not a decode change that
  silently divides by alpha.
- Evidence: DDS survey above; the storage test records that DXT2/DXT4 share DXT3/DXT5 storage.
- Correction: none for current assets. Document the contract; add a format audit if a DXT2/DXT4 asset
  is introduced.
- Regression risk: none.

## 4. Verified format mapping

`Gles_Texture_Storage_Of` maps every shipped format as follows. This table is the answer to "which
GLES format holds which D3D9 format", not a claim that the driver accepts every combination.

| D3D9 format | GL internal | GL client format/type | Channel handling |
|---|---|---|---|
| A8R8G8B8 | GL_RGBA8 | GL_RGBA / UNSIGNED_BYTE | Uploaded BGRA bytes as RGBA; sampler swizzle B,G,R,A |
| X8R8G8B8 | GL_RGBA8 | GL_RGBA / UNSIGNED_BYTE | Swizzle B,G,R,ONE |
| R5G6B5 | GL_RGB565 | GL_RGB / UNSIGNED_SHORT_5_6_5 | Bit order already matches GL |
| A4R4G4B4 | GL_RGBA4 | GL_RGBA / UNSIGNED_SHORT_4_4_4_4 | Swizzle G,B,A,R (A R G B word -> R G B A fields) |
| A1R5G5B5 | GL_RGB5_A1 | GL_RGBA / UNSIGNED_SHORT_5_5_5_1 | CPU repack A1R5G5B5 -> R5G5B5A1 |
| L8 | GL_R8 | GL_RED / UNSIGNED_BYTE | Swizzle R,R,R,ONE |
| A8 | GL_R8 | GL_RED / UNSIGNED_BYTE | Swizzle ZERO,ZERO,ZERO,RED |
| A8L8 | GL_RG8 | GL_RG / UNSIGNED_BYTE | Swizzle R,R,R,G |
| DXT1/2/3/4/5 (S3TC) | COMPRESSED_RGBA_S3TC_DXT1/3/5_EXT | compressed upload | DXT2->DXT3, DXT4->DXT5 |
| DXT1/2/3/4/5 (no S3TC) | GL_RGBA8 | GL_RGBA / UNSIGNED_BYTE | CPU decode via `Gles_Texture_Decode_DXT` |

`Gles_Mip_Plan_Of` now clamps the uploaded level count to the complete chain and forces level 0 for
`AUTOGENMIPMAP`; `Upload_Level` refuses a padded row pitch instead of uploading the wrong stride.
`PosixImage` rows are always tight, so the shipped path uses the packed branch.

## 5. What was checked and deliberately not changed

- `GL_UNPACK_ALIGNMENT` is set to 1 for uploads. `D3DFMT_A1R5G5B5` and `R5G6B5` rows are not
  multiple-of-four bytes; the packed row pitch and alignment-1 store are correct.
- No vertical row flip is applied on upload. D3D9 texture row 0 and the GL texture's t=0 row are both
  the first uploaded row; the engine's UV orientation, not the uploader, decides orientation. The
  separate render-target orientation is RAW 7.1's surface work.
- Render-target textures keep `Swizzle=false`: an FBO receives shader RGBA, not a D3D9 BGRA word.
  T-01 keeps that storage when the texture is sampled.
- The DDS loader's two-lowest-mip drop is an engine loader policy, not a GLES format rule. The
  texture backend uploads the levels `PosixTexture9` actually holds.
- `Gles_Texture_Storage_Of` refuses unknown formats with the `D3DFMT` value in the reason. The engine
  capability table advertises only formats the uploader supports, so shipped assets do not take that
  refusal path.
- `D3DXCompileShader` is still Windows-only and unused on this path; the native GLES renderer generates
  GLSL in `GlesProgramText.cpp`. That is a separate RAW concern from texture formats.

## 6. Tests and evidence

Run:

```bash
for test in GeneralsMD/Code/Tests/run_gles_*.sh; do bash "$test" || exit 2; done
```

Local result after this phase (no `glslangValidator` in this container):

```text
gles_texture_test            109 checks passed
gles_texture_levels_test      55 checks passed
gles_state_test               83 checks passed
gles_validation_test         187 checks passed
gles_texcoord_test           115 checks passed
gles_stage_bindings_test      23 checks passed
gles_program_cache_test       82 checks passed
all other run_gles_*.sh        rc=0
```

The new texture-level cases cover:

1. A render-target texture sampled after its framebuffer was built keeps the same GL texture and
   does not upload the CPU image (T-01).
2. A compressed upload refused by the driver resolves through a decoded RGBA upload, with no
   texture-upload failure (T-02).
3. A refused level 1 in a four-level chain drops the partial chain and re-uploads all levels decoded
   (T-02).
4. DXT5 texel 15 alpha index 7, DXT3 texel 15 high nibble, and truncated DXT1/DXT5 blocks (T-03/T-04).
5. Mip counts past the chain and explicit autogen counts are clamped (T-05).
6. Every D3D9 `MINFILTER`/`MIPFILTER` point/linear combination, including `MIPFILTER_NONE`, is
   translated to the matching GLES filter (T-07).

Independent real-asset check:

```text
ReforgedHudTurkiyeTalents.dds  2048x1024 DXT5
target Gles_Texture_Decode_DXT hash = b5a0d4d5bbf26f25
independent Python BC3 decode hash  = b5a0d4d5bbf26f25
```

The hash match proves block ordering and channel/alpha extraction for that asset; it does not prove
the GL upload or the device sampler.

## 7. Remaining device gate

This audit does not declare the renderer fixed. The following still needs a capture from the reported
Adreno 810 / OpenGL ES 3.2 device:

1. A render-to-texture effect (water reflection, shadow, or a target sampled by a later pass) must show
   the rendered result, not black or a stale CPU image.
2. HUD portraits/terrain/water using DXT5 must show correct colour and alpha edges, with no noisy final
   texel row/column.
3. `ZH_GLES_DIAGNOSTICS` should report `texture_upload_failures` not growing after a successful first
   frame; if a compressed path falls back, the one-time
   `GlesResources: compressed texture upload was refused` line should appear.
4. Menus using `A4R4G4B4` font atlases and 32-bit TGA art must show correct red/blue and visible alpha.
5. `GLES_DIAGNOSTICS` and a screenshot are the evidence; an `ENGINE_READY`/`MAIN_LOOP`/first-draw log
   is not.

Known limitations not claimed fixed:

- `D3DTEXF_ANISOTROPIC` remains quality-only (T-08).
- Border/mirror-once addressing remains refused (T-09).
- DXT2/DXT4 premultiplied-alpha assets are not present; no unpremultiply path was added (T-10).
- A render-target texture that is explicitly locked and written on the CPU after being sampled is not
  re-uploaded; the GPU content is intentionally kept. No shipped render-target path writes through
  the CPU after sampling.
- A single failed non-compressed upload is retried on the next bind because the GL name is dropped.
  This is deliberate: a failed name must not be sampled as texture 0.

## 8. Change summary

- `GlesResources::Chain`: coexist with a framebuffer texture when sampling it; retry a compressed
  chain decoded after a refused compressed level; validate `glGenerateMipmap`.
- `GlesResources::Upload_Level`: no mixed compressed/decoded levels; pass source size to the decoder.
- `GlesTexture`: safe 48-bit DXT5 alpha extraction; truncated-input rejection; clamped mip plan;
  source-size argument.
- `GlesState` / `GlesDevice9`: separate `MINFILTER` and `MIPFILTER` translation.
- Host tests: texture decoder edge cases, target sampling, compressed refusal and mixed-chain retry,
  mip plan limits, sampler combinations.

No MYSOREZ D3D8 interface or render-thread design was transplanted. Its decoder served only as an
algorithmic cross-check for BC1/BC3 block ordering; this renderer keeps D3D9 semantics and the
single-context native GLES architecture.
