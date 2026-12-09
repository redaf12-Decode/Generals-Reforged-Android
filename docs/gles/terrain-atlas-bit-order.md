# Terrain atlas bit order

The shell-map ground drew as a green/black tile grid with solid red polygons because the GLES
uploader repacked the standard 16-bit terrain atlas (`D3DFMT_A1R5G5B5`, the log's `fmt=25`) into the
`GL_UNSIGNED_SHORT_1_5_5_5_REV` bit order while `Gles_Texture_Storage_Of` declared
`GL_UNSIGNED_SHORT_5_5_5_1` (R15-11, G10-6, B5-1, A0).  GL therefore read alpha as red's high bit,
red as green, green as blue and blue as alpha: the atlas's blue water/shore tiles became the solid
red polygons, its green tiles lost half their green, and the always-set alpha bit lifted red by
16/31 everywhere.  The fix is one line in `Gles_Texture_Repack_A1R5G5B5` —
`(red << 11) | (green << 6) | (blue << 1) | alpha` — plus `word | 0x0001u` (not `0x8000u`) for the
`X1R5G5B5` opaque-alpha case.

## The shader and stage path is not the defect

The generated programs were dumped and the binding path walked before changing anything; both are
correct, so no shader patch was made:

* `engine:terrain` (HLSL and the GLSL SPIRV-Cross produces) samples
  `texture(SPIRV_Cross_CombinedTexture0Sampler0, input_TexCoord0)` and the same for
  `Texture1`/`TexCoord1`.  `Introspect` finds those uniforms by the stage their name ends at and the
  draw sets each to its own unit, so the atlas is on units 0 and 1.
* The fixed-function vertex writes `vTexCoord0` at location 2 and `vTexCoord1` at location 3, which
  is exactly where the engine pixel reads `TexCoord0`/`TexCoord1`; sets 2 and 3 (cloud/noise) are
  written at 4 and 5 and read there too.  `Vertex_Layout` binds the FVF's two texture streams to
  locations 4 and 5 at the offsets `GlesTexCoord` reports.
* The log's `shader=1` is `ST_TERRAIN_BASE` (the enum starts at `ST_INVALID = 0`), not
  `ST_TERRAIN_BASE_NOISE1`; `cloudMap=0`, the base program and the four passthru stages agree.

`gles_texture_test.cpp` now decodes the repacked word with the GL ES field positions (R15-11,
G10-6, B5-1, A0), so a swapped order cannot pass again, and `gles_engine_shader_test.cpp` pins the
pixel coordinate locations 2..5 that the fixed-function vertex writes.
