# GLES: D3D9 render state and the draw pipeline

RAW 06. This pass completes the translation of the D3D9 render-state set and the draw submission
path onto the existing native GLES device. It does not add a second renderer, does not replace the
D3D9 compatibility layer, and does not change the engine's graphics integration.

The source of truth remains `GlesDevice9::Apply_State` / `Validate_State`, `GlesState`, and
`GlesPrimitiveOrder`. The work below closes concrete gaps in those paths and adds host tests that
pin the decisions the device makes.

## 1. Render-state matrix

| D3D9 state | GLES implementation | Status |
| --- | --- | --- |
| `ALPHABLENDENABLE`, `SRCBLEND`, `DESTBLEND` | `GlesState::BlendEnabled`, `BlendFuncSeparate`; `Gles_Translate_BlendFactor` | A |
| `SEPARATEALPHABLENDENABLE`, `SRCBLENDALPHA`, `DESTBLENDALPHA` | `glBlendFuncSeparate`; both alpha factors are translated independently | A |
| `BLENDOP`, `BLENDOPALPHA` | `glBlendEquationSeparate`; `Gles_Translate_BlendEquation` | A |
| `BLENDFACTOR` | `glBlendColor`, with the D3D colour unpacked to RGBA | A |
| `ALPHATESTENABLE`, `ALPHAFUNC`, `ALPHAREF` | generated fixed-function pixel shader; `GlesProgramText` refuses unknown comparisons | A |
| `ZENABLE`, `ZFUNC`, `ZWRITEENABLE` | `GlesState::DepthTest/DepthFunc/DepthMask`; `D3DZB_USEW` is refused | A |
| `CULLMODE`, front face | `Gles_Translate_Cull` maps D3D's clockwise front face to GL and keeps the cull face in the same winding space, including the flat-shading reversal | A |
| `COLORWRITEENABLE` | `glColorMask`; bits outside the four D3D9 channels are now refused | A |
| `SCISSORTESTENABLE`, `SetScissorRect` | `glScissor`; top-left D3D rects are flipped once per target | A |
| `SetViewport` | target-mapped viewport; degenerate viewports are rejected | A |
| `STENCILENABLE/FUNC/REF/MASK/FAIL/ZFAIL/PASS/WRITEMASK` | `glStencilFuncSeparate`, `glStencilOpSeparate`, `glStencilMaskSeparate` | A |
| `TWOSIDEDSTENCILMODE` | refused; GLES has no two-sided stencil state | E |
| `SLOPESCALEDEPTHBIAS`, `DEPTHBIAS` | `glPolygonOffset`; the D3D float values are passed as the slope/unit values | B |
| `DITHERENABLE` | `glEnable(GL_DITHER)` / `glDisable` | A |
| `FOGENABLE`, `FOGCOLOR`, `FOGSTART/END/DENSITY`, `FOGVERTEXMODE`, `RANGEFOGENABLE` | generated vertex/pixel shader; table fog and unknown modes are refused | A |
| `LIGHTING`, material, lights, ambient, colour sources | generated fixed-function vertex shader; engine vertex shaders bypass it | A |
| `SHADEMODE` flat/Gouraud | fixed vertex shader flat qualifier plus primitive-order rewrite; PHONG refused | A |
| `POINTSPRITEENABLE`, `POINTSCALEENABLE` | refused; point sprites and the D3D point-scale formula do not exist in GLES | E |
| `SRGBWRITEENABLE` | refused; the swap chain is not sRGB | E |
| `CLIPPING` disabled | refused; GLES has no per-draw clip toggle | E |
| `LASTPIXEL` disabled | refused; GLES has no D3D last-pixel rule | E |
| `MULTISAMPLEANTIALIAS`, `MULTISAMPLEMASK` | single-sampled surfaces only; no MSAA claim is made | E |
| `FILLMODE` point/wireframe | refused; GLES has no point or wireframe fill mode | E |
| `VERTEXBLEND` / blend-weighted FVF | refused by `GlesShaders::Vertex_Layout` | E |
| Texture stage colour/alpha ops, arguments, `TEXTUREFACTOR` | generated fixed-function pixel shader; `GlesProgramText` covers the documented ops | A |
| Sampler filters, address modes, border colour, LOD bias, max mip, anisotropy | `GlesState::TextureParameters` creates sampler objects; unsupported filters/address modes are now refused instead of silently substituted | A |

Status codes: A implemented and host-tested, B implemented but device-only, C partial, D stub,
E unsupported by design, F blocked on hardware validation.

## 2. Draw pipeline

| Function | Change / behaviour | Status |
| --- | --- | --- |
| `GlesDevice9::Gpu_Draw` | validates the primitive type against `GlesPrimitiveOrder::GL_Mode`; an unknown type is refused with its stage named | A |
| Primitive count and vertex count | `GlesPrimitiveOrder::Vertex_Count` overflow checks; zero/overflow refusals name the primitive count | A |
| `DrawPrimitive`, `DrawIndexedPrimitive` | topology, start vertex/index, base vertex, vertex and index ranges | A |
| `DrawPrimitiveUP` | uploads exactly the vertices the topology reads (`reads * stride`), not three per primitive; this fixes an over-read for point lists, line lists, strips and fans | A |
| Indexed draws | index size, start index, base vertex, CPU-shadow scan and range check | A |
| Base-vertex fallback | when `glDrawElementsBaseVertex` is absent, the index list is rewritten and uploaded; flat ordering applies the base after the rewrite | A |
| Flat shading | `GlesPrimitiveOrder::Rewrite` converts strips/fans/lists to the GL primitive whose provoking vertex matches D3D9; front face and cull face are reversed together | A |
| Vertex attributes | FVF layout from `GlesShaders::Vertex_Layout`; a stream stride smaller than the layout is refused | A |
| Vertex/index buffers | `GlesResources::Buffer_Vertex_Range` / `Buffer_Index_Range` before submission | A |
| Texture units | two-phase resolve/bind in `Bind_Textures`; stale units are cleared | A |
| Shader/constant binding | program cache, uniform blocks, refusal if the program has no transcription | A |
| GL submission errors | `Check_Gpu_Error` now returns the error and the draw path refuses with the exact GL site (`draw-bind`, `draw-indexed`, `draw-flat`, `draw-arrays`) | A |
| Render-target transitions | `Bind_Target`, target-sized depth renderbuffers, scissor reset on target change | A |
| Viewport/scissor/clear | target mapping, scissor restore after clear, write-mask neutralisation | A |

## 3. Defects fixed in this pass

1. **Streaming `DrawPrimitiveUP` over-read.** The upload size was `PrimitiveCount * 3 * stride`.
   A line list reads two vertices per primitive and a point list one, so the device read past the
   engine's array. It now uses the topology's own vertex count.
2. **Invalid primitive types were drawn as triangles.** `GL_Mode` now validates every topology and
   `Gpu_Draw` refuses an unknown one before any GL submission.
3. **Unsupported sampler state was silently replaced.** A border address mode without the extension,
   an unknown filter, or anisotropic filtering without the extension used to fall back to clamp or
   nearest. It now refuses the draw with the sampler stage named.
4. **Cull/front-face rules were inline and untested.** `Gles_Translate_Cull` owns the D3D-clockwise
   front face, the flat-shading reversal and the cull-face choice; the state test covers all four
   combinations.
5. **Stale index scans after a device reset.** `GlesDevice9::Reset` now drops the index-scan cache, so
   a buffer that reuses a retired address cannot answer with the previous buffer's min/max.
6. **Capability mismatch.** When the context has no anisotropic filtering, the device no longer
   advertises `MINFANISOTROPIC`/`MAGFANISOTROPIC`; cube-filter caps are also cleared with the
   cube-texture cap.
7. **Draw failures were anonymous.** State, shader, vertex-format, vertex-pipeline, sampler, buffer,
   and GL-submission refusals now name their stage in the refusal string.
8. **State-cache accounting.** Cull face, polygon offset, scissor, pixel-store and uniform-block
   changes now count as issued or suppressed calls like the rest of the cache.

## 4. Tests

Host tests run without a phone:

* `run_gles_state_test.sh` — 151 checks, including the new cull translation and opaque/transparent
  material transitions (blend, separate alpha, depth write, stencil, colour mask, polygon offset,
  scissor), and the unchanged suppression contract.
* `run_gles_validation_test.sh` — 310 checks across 12 scenes, plus source assertions for the
  cull translation, primitive-mode validation and streaming upload count.
* `run_gles_buffer_test.sh` — 116 checks for vertex/index ranges, index scans, base-vertex fallback
  and the streaming size check.
* The remaining `run_gles_*_test.sh` scripts all pass unchanged.

`GlesDevice9.cpp` also passes a host `-fsyntax-only` compile with the test SDL stub and
`ZH_RENDERER_GLES_ONLY`.

## 5. Remaining device-only work

These are implemented in source but cannot be proved by a host test; they remain **B** or **F** until
a device run:

* Every sampler combination on the actual Adreno/Mali driver (including `GL_EXT_texture_border_clamp`
  when present).
* `glPolygonOffset` depth-bias scale against a 16-bit and 24-bit depth buffer.
* Stencil shadow-volume passes on a real swap chain.
* `DrawPrimitiveUP` for point and line topologies on the device.
* Multisampled surfaces, which are deliberately not advertised (`CheckDeviceMultiSampleType` returns
  not-available for anything but `D3DMULTISAMPLE_NONE`).

No second renderer and no replacement of the D3D9 compatibility layer were introduced.
