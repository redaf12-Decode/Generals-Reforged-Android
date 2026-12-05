# The GLES shader generation: reference mapping and the repair

The GLES backend draws the game through SDL's OpenGL ES context, and it generates its own GLSL ES
3.10 for the fixed-function pipeline instead of going through HLSL. This document is the audit of
that generation against the reference port (`redaf12-Decode/Generals-Android-Port`, branch `Afork`,
whose fixed-function text is `ffvertex.cpp`/`ffshader.cpp`) and the record of what was wrong.

It exists because a generation defect is not a rendering defect that shows up as a wrong pixel: a
program the generator refuses is a **draw the game does not make**. Terrain, roads and water were
missing from a device frame, and the device's own refusal log named the programs:

```
gles-3.10:v:578 ... refused
gles-3.10:v:594 ... refused
gles-3.10:v:322 ... refused
gles-3.10:v:274 ... refused
```

`578`, `594`, `322` and `274` are FVFs: `0x242` (XYZ | DIFFUSE | TEX2), `0x252` (XYZ | NORMAL |
DIFFUSE | TEX2), `0x142` (XYZ | DIFFUSE | TEX1) and `0x112` (XYZ | NORMAL | TEX1). Every one of them
is a **fixed-function vertex** description, and every one of them carries two or more texture stages
- the terrain's base and noise layers, the roads' base and light map, the water's surface and its
environment map. So the refusal was in `Gles_Fixed_Function_Vertex_GLSL`, and it was the texture
coordinates: the vertex half was being refused for the coordinates of a *stage*, not for its own
transform or lighting.

## What the generator carried, and what D3D9 asks for

D3D9's texture-coordinate state is two words per stage:

| state | meaning |
| --- | --- |
| `D3DTSS_TEXCOORDINDEX` | the generation mode in the high half, the coordinate set in the low half |
| `D3DTSS_TEXTURETRANSFORMFLAGS` | `D3DTTFF_COUNT1..4` (how many components the stage matrix consumes), `D3DTTFF_PROJECTED`, or `D3DTTFF_DISABLE` |

The GLES generator carried exactly one mode (`D3DTSS_TCI_PASSTHRU`), refused every generated one, and
refused `D3DTTFF_PROJECTED`. The reference carries all of them, and so does Windows D3D9:

| mode | D3D9 coordinate | reference HLSL | now in the GLES text |
| --- | --- | --- | --- |
| `TCI_PASSTHRU` | the vertex's own set | `float4(input.TexCoordN, 1.0, 0.0)` | `vec4(aTexCoordN, 1.0, 0.0)` |
| `TCI_CAMERASPACEPOSITION` | the camera-space position | `float4(view_position.xyz, 1.0)` | `vec4(viewPosition.xyz, 1.0)` |
| `TCI_CAMERASPACENORMAL` | the camera-space normal | `float4(view_normal, 1.0)` | `vec4(texCoordNormal, 1.0)` |
| `TCI_CAMERASPACEREFLECTIONVECTOR` | `2(N.E)N - E`, `E` the vertex's eye or the fixed `(0,0,1)` | `reflect(normalize(view_position.xyz), view_normal)` / `reflect(float3(0,0,1), view_normal)` | the same, as `reflect(...)` |
| `TCI_SPHEREMAP` | sphere mapping | refused | refused, with the mode in the reason |

The stage matrix then applies to that coordinate, and the projected flag divides:

```hlsl
generated0 = mul(generated0, TextureMatrix0);        // the reference, row-vector
generated0.xy /= max(generated0.z, 0.0001);          // D3DTTFF_PROJECTED
```

The GLES text applies the same matrix with the backend's own operator, `mul_rows(TextureMatrix[0],
generated0)`, which is what its vertex transform has always used; the operator was not changed.

## The padding, which is the part that is easy to get wrong

D3D9 pads a coordinate to four components before the stage matrix, and the padding is **not**
`(u, v, 0, 1)`:

| set width | D3D9 pads | why it matters |
| --- | --- | --- |
| 1 | `(u, 1, 0, 0)` | the matrix's second column translates it |
| 2 | `(u, v, 1, 0)` | the matrix's **third** column translates it |
| 3 | `(x, y, z, 1)` | the environment mappers' `+0.5` bias and the water's clip-space matrix |
| 4 | `(x, y, z, w)` | nothing added |

WW3D's scrolling mappers are written for the two-component rule: `LinearOffsetTextureMapperClass`
puts the scroll in `tex_matrix[0].Z` / `tex_matrix[1].Z`, which reaches the third column once
`Set_Transform` has transposed the matrix into D3D's layout. Padded `(u, v, 0, 1)` the scroll is
multiplied by zero and every scrolling texture stands still. That is not a theory: the reference
port records the same bug and its fix for its tank treads, and its comment names the exact failure
("Padded (u, v, 0, 1), the scroll read the fourth row, which is zero, and every scrolling texture
stood still").

The GLES generator padded `(u, v, 0, 1)`, so its stage matrices were translating by nothing.

## The coordinate width

The GLES generator declared **every** coordinate set as `vec2` and fed `glVertexAttribPointer` two
components, whatever the FVF said. The vertex data does not agree: `D3DFVF_TEXCOORDSIZE1` (one float),
`...SIZE3` (three) and `...SIZE4` (four) exist, `DX8_FVF_XYZNUV2DMAP` and `DX8_FVF_XYZNDUV1TG3` use
them, and a set declared `vec2` in the shader while the buffer holds three floats reads the next set's
first float as this set's second. `GlesShaders::Vertex_Layout` also advanced the offset by the real
width while declaring two components, so every set after a mixed-width one was described at an offset
the shader and the pointer disagreed about.

## What changed

| file | change |
| --- | --- |
| `GlesTexCoord.h` | new: the D3D9 coordinate rules as pure functions - mode, set, count, projected flag, set width, offsets, stride, padding, the GLSL type of a width. No GL, so a host test owns them. |
| `GlesProgramText.h/.cpp` | new: the two fixed-function generators moved out of `GlesShaders.cpp` unchanged except for the texture-coordinate block. No GL either, so the whole generator runs on the host and its text goes through a GLSL front end. |
| `GlesShaders.cpp` | the generators are gone; `Vertex_Layout` declares each set at its FVF width and at `GlesTexCoord::Set_Offset`, and the stride is `GlesTexCoord::Stride`. |
| `GlesProgramKey.cpp` | `D3DRS_LOCALVIEWER` is now keyed where a reflection-vector coordinate reads it, not only where lighting does - a key still names one text. |
| `gles_texcoord_test.cpp`, `run_gles_texcoord_test.sh` | the host tests: the rules, every width, the padding, all three generated modes, the missing-set case, the projected divide, the pretransformed draw, and `glslangValidator` over the generated programs. |
| `run_gles_program_cache_test.sh` | reads the generators from their new file. |

The shader architecture is unchanged: the same descriptions, the same `GlesProgramKey` and cache, the
same `GlesProgram`, the same uniforms and varying locations, and the same text for every program that
was already being generated. What changed is the part of the text that was wrong or absent.

## What the tests prove, and what they cannot

`run_gles_texcoord_test.sh` compiles the real generator and checks 81 properties of its output, then
puts 7 generated programs through `glslangValidator` as GLSL ES 3.10 - so the text is valid GLSL, the
padding is the one the engine's matrices are written for, and every mode is generated rather than
refused.

None of that is a device. A host test cannot prove that a phone's driver accepts the program, that the
water's projection lands where the game wants it, or that a scrolling texture scrolls; those need an
Android device (or a GLES-capable emulator) running the game and a captured frame. What the tests do
prove is that the programs the game asks for are no longer refused, which is the difference between
"the terrain is missing" and "the terrain is drawn".

## Known limits

- **Sphere mapping** (`D3DTSS_TCI_SPHEREMAP`) is still refused, with the mode in the reason. No engine
  path sets it; generating a wrong coordinate would be worse than a named refusal.
- **A generated coordinate on a format without normals** falls back to `(0, 0, 1)`, exactly as the
  reference D3D9 program does, rather than refusing the draw.
- **A generated coordinate on a pretransformed vertex** (`D3DFVF_XYZRHW`) uses the same camera-space
  position the vertex transform produces, as the reference does; D3D9 leaves the combination
  undefined, and no engine path draws it.
