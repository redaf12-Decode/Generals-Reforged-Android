# GLES rendering compatibility (RAW 02): the refusal audit and the texture gaps

This is the second pass over the D3D9-to-GLES path.  It starts from the device's own refusal list
(`GlesDevice9: refused N: <reason>`), decides for each refusal whether game content can reach it, and
fixes the ones that can.  Nothing here changes the backend, weakens a refusal, or substitutes a
different image for one the engine asked for.

## 1. Every refusal site, and whether content reaches it

`Refuse_Draw` and `Refusals[...]` are the two places a refused draw is counted.  The complete list:

| Refusal | Where | Reachable from game content? |
| --- | --- | --- |
| `the GLES context was lost and could not be re-made: …` | `Ensure_Context` | Device loss, not content. |
| `no render target is bound` / `the render target: …` | `Bind_Target` | The engine always sets one before a draw (`SetRenderTarget` with the back buffer or a target texture). |
| `a wireframe fill mode (GLES has none)` | `Gpu_Draw` | Only `EXTRA_PASS_LINE` / `EXTRA_PASS_CLEAR_LINE` (the `-wireframe` debug path in `scene.cpp`).  Not a shipped mode; GLES has no polygon mode at all, so this stays a refusal. |
| `user clip planes` | `Gpu_Draw` | The engine leaves `D3DRS_CLIPPLANEENABLE` at 0 (`Set_Default_States`); `dx8wrapper` never enables one. |
| `a vertex declaration and no FVF` | `Gpu_Draw` | The engine draws through FVFs only. |
| `an engine vertex program with an engine pixel program` | `Gpu_Draw` | The engine binds one or the other, never both (`W3DShaderManager` uses vertex programs for the water/terrain paths and pixel programs for the shader-manager passes). |
| `the vertex format: a blend-weighted position (vertex blending)` | `GlesShaders::Vertex_Layout` | **No.**  Verified: no FVF the engine creates has an `XYZB` position.  `W3D` skins on the CPU (`MeshGeometryClass::Get_Vertex_Array` already holds the transformed positions) and every FVF in `dx8fvf.h` is `XYZ` or `XYZRHW`.  The only mentions of `D3DFVF_XYZB*` in the tree are the D3DX vertex-size helper (`d3dx9portable.cpp`) and `dx8fvf.cpp`'s size table - format arithmetic, not a draw. |
| `more lights enabled than the generator carries` | `PosixDevice9::Build_Vertex_Description` | **No.**  `LightEnvironmentClass::MAX_LIGHTS` is 4 and `MAXIMUM_VERTEX_LIGHTS` is 4; `dx8wrapper` enables `Get_Light_Count()` (≤ 4) lights. |
| `table fog` | `Build_Vertex_Description` | The engine fogs per vertex (`FOGVERTEXMODE` LINEAR); `FOGTABLEMODE` is NONE everywhere outside the deprecated vertex-fog fallback. |
| `fog from the specular alpha (both fog modes NONE)` | `Build_Vertex_Description` | Needs `FOGENABLE` with both modes NONE, which the engine never sets. |
| `a texture-stage colour/alpha operation the GLES generator does not carry` | `GlesProgramText` | The stage operations the engine uses are the set `TEXTURE_OP_CAPS` advertises; a new one is a real refusal and stays one. |
| `a texture format the GLES backend does not store` | `GlesResources` | **Yes - fixed here.**  See §2. |
| `a draw with no stream 0`, `an indexed draw with no index buffer`, `an index buffer with no description`, `… base vertex on a driver without ES 3.2` | `Gpu_Draw` | Malformed input or a capability the driver lacks; the engine always supplies stream 0 and an index buffer. |

Refusing a draw never hides a capability: the counter is printed with the exact reason, and the draw
returns `D3DERR_NOTAVAILABLE` rather than drawing something else.

## 2. The three texture defects that were actually losing the picture

The device's capability table (`PosixD3D9Caps.cpp`, `isTextureFormat`) and the uploader
(`GlesResources::Texture`) disagreed, and nothing reported the disagreement as a capability problem.
The uploader's refusal (`++Refusals[refusal]`) does not refuse the *draw*: the sampler simply binds no
texture, so the draw samples unit 0's previous/no texture.  On screen that is a missing layer, not a
message.

### 2.1 L8, A8L8, DXT2 and DXT4 were "supported" and then refused

`isTextureFormat` accepts `D3DFMT_L8`, `A8L8`, `DXT2` and `DXT4`, so `CreateTexture` succeeded and the
D3DX substitution rule (`d3dx9texturerules.h`) had no reason to replace them.  The uploader's table had
no case for any of the four and refused them at first bind.

The four are exactly the formats the world art uses for its non-colour data: the shroud's coverage map,
the cloud and noise layers, and the water's masks are `L8`/`A8L8` (`surfaceclass.cpp` handles both as
first-class W3D formats), and `DXT2`/`DXT4` are the premultiplied-alpha variants of `DXT3`/`DXT5`.

- `L8` → `GL_R8`, swizzled `(R, R, R, 1)`; `A8L8` → `GL_RG8`, swizzled `(R, R, R, G)`.
- `A8` → `GL_R8`, swizzled `(0, 0, 0, R)` — its old mapping read the alpha into *red*.
- `DXT2`/`DXT4` → the `DXT3`/`DXT5` GL formats: the blocks are identical, the difference is that the
  author premultiplied the alpha, which changes blending, not decoding.

### 2.2 A8R8G8B8 was uploaded through a format GLES 3.0 does not have

GLES 3.0 has no `GL_BGRA` upload format - it is `EXT_texture_format_BGRA8888`, which every current
Android driver happens to expose, which is why this never showed.  A driver without it gets
`GL_INVALID_ENUM` and an empty texture.  The portable answer is the one the format unit now takes:
upload the D3D9 bytes as `GL_RGBA` (D3D9's blue lands in red) and set the sampler's swizzle to
`(B, G, R, A)`.  Same bytes, same image, no extension, no CPU conversion.  `X8R8G8B8` reads alpha as
`1` because D3D9 does, and `A4R4G4B4`/`A1R5G5B5` get the same swizzle over their reversed 16-bit
packings.

### 2.3 A mipmapped min filter on a one-level texture sampled black

`GlesResources::Texture` uploaded **level 0 only**, and `texture_filter` returned
`GL_LINEAR_MIPMAP_LINEAR` whenever `D3DSAMP_MIPFILTER` was not NONE - which W3D sets for trilinear and
anisotropic filtering (`texturefilter.cpp`).  A mipmapped min filter on a texture with one level is an
*incomplete* texture in GLES, and an incomplete texture samples as `(0, 0, 0, 1)`: black, for every
textured draw that asked for mip filtering.

D3D9 does something different and simpler: it clamps the filter to the levels the texture has.  The
fix reproduces that exactly (`Gles_Mip_Plan_Of`):

- every level the image chain holds is uploaded, and `GL_TEXTURE_MAX_LEVEL` names the end of the chain,
  so a chain the loader cut short (`.dds` files that drop their lowest levels) is complete at the
  length it has;
- a texture created with `D3DUSAGE_AUTOGENMIPMAP` gets its chain from the device, as D3D9 gives it one;
- a texture with a single level is filtered **without** mips, which is what D3D9 draws.

### 2.4 A driver without S3TC decodes the blocks instead of refusing them

Half the world's art is `DXT1/3/5`.  A driver that reports neither `GL_EXT_texture_compression_s3tc`
nor the entry point now gets the same image decoded to `RGBA8` on the CPU (`Gles_Texture_Decode_DXT`),
which is the decode DXT's sampler does.  That is slower and larger, and it is still the image the
engine asked for - never a refusal, and never a different format.

## 3. What was checked and left alone

- **State cache initialization.**  `GlesState` starts with every cache entry *unknown*
  (`Known = 0`, `TextureUnitKnown[] = false`, `Attributes[].*Known = false`), so the first draw after
  context creation emits every call, and `Ensure_Context` calls `State.Reset()` plus
  `Shaders/Resources->Release_All()` when a context is re-created.  Nothing was stale.
- **Scissor.**  The engine never enables `D3DRS_SCISSORTESTENABLE` (it is 0 in `Set_Default_States`);
  `Clear` uses the scissor internally and turns it off again.  Nothing to map.
- **`D3DXCompileShader` fails with `D3DERR_NOTAVAILABLE`.**  This is an optional diagnostic, not part of
  the rendering path.  The call is `CombinerShaderCache::Get_Pixel_Shader` (`ffshadercache.cpp`),
  reached only when `CombinerShaders_Are_Enabled()` - the `-ffshader` command line - builds a D3D9
  *bytecode* pixel shader out of a combiner description (`dx8wrapper.cpp`, `CombinerShaderBinding`).
  On POSIX the compiler stub (`d3dx9posix.cpp`) returns `D3DERR_NOTAVAILABLE`, the cache stores `NULL`,
  and the binding returns early: the draw stays on the fixed-function path, which the GLES backend
  generates its own GLSL for from the *same* combiner description (`GlesProgramText`).  So the failure
  costs nothing in the shipped configuration, and the answer is to leave it alone - the fixed-function
  path is the supported one.
- **Vertex blending.**  See §1: no engine FVF carries blend weights.  The refusal is correct and stays.
- **Lights.**  `LightEnvironmentClass::MAX_LIGHTS` is 4, the generator carries 4, the draw is never
  refused for a count.

## 4. Verification

`GeneralsMD/Code/Tests/gles_texture_test.cpp` (run by `run_gles_texture_test.sh`, and by
`build-android.yml` before the native build) covers, without a device:

- the internal format, the client format and the **swizzle** of every format the capability table
  accepts, including `X8R8G8B8`'s alpha of 1 and `A8`'s `(0,0,0,a)`;
- that `DXT2`/`DXT4` land on the `DXT3`/`DXT5` formats and that `DXT*` without S3TC decode to `RGBA8`;
- the mip plan: one level means no mip filter, a truncated chain ends at its last level, a full chain
  ends where the size says, `AUTOGENMIPMAP` asks the device for the rest;
- the DXT decoder block by block: DXT1's two modes (including the punch-through alpha), DXT3's nibble
  alpha, DXT5's two alpha modes, and an image whose size is not a multiple of four;
- the extension-list parser the S3TC decision uses.

The existing GLES host tests (state, program cache, texture coordinates) still pass unchanged.

**None of this proves the picture on a phone.**  A real Vulkan/GLES device or an emulator with a GLES
3.x driver is needed to see that the shroud, the cloud layers, the water masks and the mip-filtered
world textures appear, and that their colours are not swapped; the build passing is not that evidence.
