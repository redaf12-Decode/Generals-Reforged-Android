# GLES terrain black screen — root cause investigation

Target repository: `redaf12-Decode/Generals-Reforged-Android`
Target branch: `Kilo/dist-code-link-fix`
Reference repository: `https://github.com/MYSOREZ/GeneralsZH-Android-Port` (`main`, 2026-12-04)
Investigation date: 2026-12-07
Mode: static source investigation. No Android device or emulator was available. Nothing in this
document is a device observation.

## 1. Verdict

The reference repository's three terrain fixes are **not all in the target**:

| Reference change | Target `GeneralsMD` (Zero Hour) | Target `Generals` (base game) |
| --- | --- | --- |
| `b86b86ca` — whole-map fog-of-war (shroud) texture | **Present** | **Missing** (fixed in this change) |
| `23a1b942` — terrain LOD draw-org correction | **Present** | **Present** |
| `8962a3ee` — `[GX-TERRAIN]` shader diagnostic | **Missing** (added in this change) | **Missing** (added in this change) |

The Android application builds **Zero Hour only** (`build-android.sh` sets
`SRC="$ROOT/GeneralsMD/Code"`; the package is `com.ports.zerohourreforged`). The base-game shroud
defect is therefore a real defect for the base-game target, but it **cannot explain a black
terrain in the Android Zero Hour application**, because that build never compiles
`Generals/Code`.

For Zero Hour, the reference fixes are already present. The black/missing terrain must come from
the target's own **D3D9→GLES backend** (`GlesDevice9`), which is a different renderer from the
reference's ANGLE-based `d3d8gles` backend. The backend has a documented failure mode that
produces exactly "terrain missing without an error": a terrain program that fails to build is
refused, and the engine ignores the draw result. The shroud texture path has a second, equally
silent failure mode. Neither can be selected between without a device log; §7 ranks them with
source evidence and §8 gives the minimal repair and confirmation plan.

No claim is made that the terrain is fixed on a device. The two code changes in this commit are
exact ports of the reference commits and remove two confirmed gaps; they do not by themselves
prove the Zero Hour frame. The Android build and host suite are green in run
[47932033497](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/47932033497)
(VULKAN and GLES APKs, host tests); that is a build check, not a device frame.

## 2. The reference changes, in full

### 2.1 `b86b86ca1fc77c21c822255677adbbd89b9662ef` — whole-map shroud texture

File: `Generals/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DShroud.cpp` (+26/−5).

The base game sized its destination shroud texture from the terrain **draw window** at map load:

```cpp
dstTextureWidth  = m_numMaxVisibleCellsX = floor((pMap->getDrawWidth()  - 1) * MAP_XY_FACTOR / m_cellWidth)  + 1;
dstTextureHeight = m_numMaxVisibleCellsY = floor((pMap->getDrawHeight() - 1) * MAP_XY_FACTOR / m_cellHeight) + 1;
```

The shared terrain code (`Core/.../HeightMap.cpp::setTerrainDrawSize`) can **grow the draw window
at run time** (a wide phone screen asks for a larger window). The texture never followed. The
shroud pass then multiplied the terrain by the uninitialised part of the texture, which is black:
"the whole field rendered black under the fog layer, only objects showing".

The fix makes the base game use Zero Hour's layout ("Do it all", 3/11/2003):

* `getBorderSize()` → `getBorderSizeInline()` in both the cell count and the render rectangle.
* `dstTextureWidth = m_numCellsX; dstTextureHeight = m_numCellsY;` after the visible-cell
  computation, so the texture covers the whole map.
* In `render()`, force `visStartX = visStartY = 0` and `visEndX = m_numCellsX`,
  `visEndY = m_numCellsY`, so the whole map is refilled each time.

Rendering only: the shroud data and the logic side are unchanged.

### 2.2 `23a1b9422f29986913b12f6b7aecb0b1cb5cbc19` — terrain LOD draw-org correction

File: `Core/GameEngineDevice/Source/W3DDevice/GameClient/HeightMap.cpp` (+3/−1).

`adjustTerrainLOD()` ended with a retail typo: the X origin was passed twice as the Y origin.

```cpp
// before
m_map->setDrawOrg(m_map->getDrawOrgX(), m_map->getDrawOrgX());
// after
m_map->setDrawOrg(m_map->getDrawOrgX(), m_map->getDrawOrgY());
```

The second argument is the **draw origin Y**. After a terrain-detail (LOD) change the draw window
was moved to `(originX, originX)` instead of `(originX, originY)`, which moved the drawn terrain
off the camera on maps whose two origins differ. The fix passes the real Y origin. The other files
in that commit (focus loss, LAN map path, sorting pool, manifest) are outside the terrain
question.

### 2.3 `8962a3ee32bf0708f00817071f4cee43f442a6d7` — terrain shader diagnostic

File: `Core/GameEngineDevice/Source/W3DDevice/GameClient/HeightMap.cpp` (+19/−0).

After `devicePasses = W3DShaderManager::getShaderPasses(st);` in `Render()`, it logs once per
change:

```cpp
fprintf(stderr, "[GX-TERRAIN] shader=%d passes=%d cloudMap=%d lightMap=%d night=%d cloudTex=%s (%s) noiseTex=%s\n", ...);
```

The purpose is stated in the commit: "the next log tells 'never asked for' from 'drawn wrong'".
It is observability, not a rendering change.

## 3. Presence and absence in the target

### 3.1 Zero Hour (`GeneralsMD`)

* `W3DShroud::init` already uses `getBorderSizeInline()` and sets
  `dstTextureWidth = m_numCellsX; dstTextureHeight = m_numCellsY;`
  (`GeneralsMD/Code/GameEngineDevice/Source/W3DDevice/GameClient/W3DShroud.cpp:149-158`).
* `W3DShroud::render` already forces the whole-map rectangle
  (`W3DShroud.cpp:688-711`, "Do it all [3/11/2003]").
* `adjustTerrainLOD` already passes `getDrawOrgY()`
  (`GeneralsMD/.../HeightMap.cpp:1405`, `:2081`).
* The `[GX-TERRAIN]` line was absent; it is added by this change at
  `GeneralsMD/.../HeightMap.cpp:2325-2340`.

### 3.2 Base game (`Generals`)

* Before this change, `W3DShroud::init` used `getBorderSize()` and sized the destination from
  `getDrawWidth()/getDrawHeight()` (`Generals/.../W3DShroud.cpp:128-137`), and `render()` used the
  draw window (`:617-621`). This is exactly the pre-fix code in `b86b86ca`.
* The change in this commit restores the whole-map layout
  (`Generals/.../W3DShroud.cpp:128-145`, `:626-647`).
* `adjustTerrainLOD` already passes `getDrawOrgY()`
  (`Generals/.../HeightMap.cpp:1432`, `:3723`).
* The `[GX-TERRAIN]` line was absent; it is added at `Generals/.../HeightMap.cpp:3925-3940`.

### 3.3 Build scope, and why it matters

`build-android.sh:38` sets `SRC="$ROOT/GeneralsMD/Code"`; the Gradle package is
`com.ports.zerohourreforged` (`android/app/build.gradle.kts:19`). The Android APK therefore
contains the Zero Hour engine and the Zero Hour `W3DShroud.cpp`. The base-game file is not
compiled into it. A black terrain in the APK is a Zero Hour problem, and the Zero Hour shroud and
LOD code already match the reference.

This is the key negative result of the investigation: **the reference commits do not contain the
Zero Hour fix, because Zero Hour never had the base-game bug.** Any claim that `b86b86ca` or
`23a1b942` fixes the APK is unsupported by the build graph.

## 4. The Zero Hour terrain path in the target

The path from the heightmap to the GLES draw, with the places that can drop the terrain:

```
HeightMapRenderObjClass::Render                     GeneralsMD/.../HeightMap.cpp:2190-2530
  W3DShaderManager::getShaderPasses(st)              :2323
  [GX-TERRAIN] diagnostic (new)                      :2325
  W3DShaderManager::setShader(st, pass)              :2354
  DX8Wrapper::Draw_Triangles(0, numPolys, 0, numVertex)  :2391
  shroud pass: renderTerrainPass()                   :2504-2520, draw :2587
    -> DX8Wrapper::Draw -> GlesDevice9::Draw
         Engine_Program_Of(PixelShader, "pixel")     GlesDevice9.cpp:2421
         Shaders->Program(...)                       :2473
         if (program.Program == 0) { Refuse(...); return D3DERR_NOTAVAILABLE; }  :2476-2500
         GlesShaders::Program                        GlesShaders.cpp:150-250
           EngineShader_Pixel_Program(...)           :194
           translate_hlsl(hlsl, false, ...)          :225
             SDL3_Compile_HLSL_To_SPIRV              sdl3shadercompile.cpp:72
             SDL3_Translate_SPIRV_To_GLSL_ES         GlesShaders.cpp:38
           refusal cached, Program = 0               :228-246
```

Two facts matter:

1. `PosixDevice9::CreatePixelShader` always returns `D3D_OK`
   (`PosixDevice9.cpp:1156-1163`); the engine's `SetPixelShader` therefore always succeeds. A
   program that later fails to translate is only discovered inside `GlesDevice9::Draw`.
2. `HeightMapRenderObjClass::Render` ignores the return value of `W3DShaderManager::setShader`
   and `DX8Wrapper::Draw_Triangles` (which returns `void`; the failure is swallowed inside
   `GlesDevice9::Draw`). A refused terrain draw is therefore **not visible to the terrain code**
   and the frame continues without the terrain.

`GlesDevice9::Refuse` records the reason and lets `GlesMilestones::Refusal` print the first
occurrence (`GlesDevice9.cpp:2201-2214`), so a device log should contain either
`GlesShaders: program ... refused ...` or `GlesDevice9: ... refused ...` at least once. On a
release log that has scrolled or been filtered, the terrain simply disappears.

The terrain FVF is `D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX2` (0x242) or the no-normal variant
(0x252). `GlesShaders::Vertex_Layout` accepts XYZ, normal, diffuse, and up to four texture
coordinate sets (`GlesShaders.cpp:497-570`), and `GlesProgramText.cpp` generates the terrain's
texture coordinates. No source-level FVF refusal was found for the terrain.

## 5. The shroud path in the target

```
W3DShroud::render                                    GeneralsMD/.../W3DShroud.cpp:686-797
  visStartX/Y = 0, visEndX/Y = m_numCellsX/Y          :695-711   (whole map)
  DX8Wrapper::_Copy_DX8_Rects(m_pSrcTexture, ...)    :792
    -> DX8Wrapper::_Copy_DX8_Rects                   dx8wrapper.cpp:230-330
       source SYSTEMMEM -> D3DDevice->UpdateSurface  :286-290
         -> GlesDevice9::UpdateSurface               GlesDevice9.cpp:3763-3815
            dest is not a render target, so CPU copy PosixDevice9Resources.cpp:299
            -> posixCopyImage                        PosixImageOps.cpp:219-260
            -> markWritten()                         (version bump)
       the texture is uploaded on the next bind
    -> ShroudTextureShader::set(stage)               W3DShaderManager.cpp:1872-1945
       multiplicative sprite, camera-space texgen,
       texture transform, D3DTS_TEXTURE0+stage
    -> HeightMapRenderObjClass::renderTerrainPass    HeightMap.cpp:2504-2520
```

The shroud is a 16-bit texture. In a release build (`_DEBUG`/`_INTERNAL` off) it is
`WW3D_FORMAT_R5G6B5` (`W3DShroud.cpp:186-190`); the debug fog-of-war path is
`WW3D_FORMAT_A4R4G4B4`. The current GLES texture table handles both formats with ES 3 core types
(`GlesTexture.cpp:140-165`): A4R4G4B4 uses `GL_UNSIGNED_SHORT_4_4_4_4` with the sampler channels
`(G, B, A, R)`, and A1R5G5B5 is repacked to `R5G5B5A1` and uploaded as
`GL_UNSIGNED_SHORT_5_5_5_1`. The historical `_REV` defect (audit F-02) is **fixed**; it is not
the current cause.

The remaining shroud risks are:

* The copy from the system-memory surface to the destination image is unguarded by
  `glGetError` on the upload path (audit F-22). A failed `glTexImage2D`/`glTexSubImage2D` leaves
  the texture incomplete; an incomplete texture samples as `(0,0,0,1)`, which multiplies the
  terrain to black. This is the same class as F-02 but a different call site.
* The A4R4G4B4 `(G, B, A, R)` swizzle is a host-test mapping, not a device-verified one. It only
  applies in debug fog-of-war builds, so it does not explain a release APK.
* `ShroudTextureShader::set` uses `D3DTSS_TCI_CAMERASPACEPOSITION` with
  `D3DTTFF_COUNT2` and a per-stage texture matrix. The GLES generator implements both
  (`GlesProgramText.cpp:469-546`), but the texture matrix and the camera-space position are
  exactly the kind of state that a device check should pin.

## 6. Confirmed findings

| ID | Finding | Evidence | Status |
| --- | --- | --- | --- |
| T-1 | The base-game `W3DShroud.cpp` still had the draw-window-sized texture from `b86b86ca`'s "before" state. | `Generals/.../W3DShroud.cpp:128-137`, `:617-621` before the change; reference patch in §2.1. | **Fixed** in this change. |
| T-2 | The `[GX-TERRAIN]` diagnostic is absent in both games, so a device log cannot distinguish "shader never selected" from "selected and drawn wrong". | `HeightMap.cpp` had no `[GX-TERRAIN]`; reference patch in §2.3. | **Fixed** in this change. |
| T-3 | The Zero Hour shroud and LOD code already match the reference. | `GeneralsMD/.../W3DShroud.cpp:149-158`, `:688-711`; `GeneralsMD/.../HeightMap.cpp:1405`, `:2081`. | Confirmed present. |
| T-4 | A refused terrain program is invisible to the terrain code. | `GlesDevice9.cpp:2476-2500` returns `D3DERR_NOTAVAILABLE`; `HeightMap.cpp:2391` ignores it; `PosixDevice9.cpp:1156-1163` always returns `D3D_OK` from `CreatePixelShader`. | Confirmed mechanism. |
| T-5 | A failed shroud texture upload is silent. | `GlesDevice9::UpdateSurface` -> `PosixDevice9::UpdateSurface` -> `posixCopyImage` -> `markWritten`; the upload happens on bind, and the bind path's failure handling is the audit's F-22/F-03 area. | Confirmed gap. |
| T-6 | The reference backend is not the target backend. | Reference `d3d8gles` is D3D8 fixed-function with an ANGLE option; target `GlesDevice9` is a D3D9 implementation with an engine-shader translator (`GlesShaders.cpp`, `GlesProgramText.cpp`). | Confirmed. |

## 7. Ranked hypotheses for the Zero Hour GLES terrain

The order is by the strength of the source evidence for "terrain missing or black **without a
device log saying why**". None of these is proven; the diagnostic in §8 is what turns the ranked
list into one answer.

### H1 — the terrain engine pixel program is refused (`program.Program == 0`)

**Mechanism.** `HeightMap::Render` selects a terrain shader that binds `terrain.pso`,
`terrainnoise.pso`, or `terrainnoise2.pso` (or the flat variants). `GlesShaders::Program` builds
the engine pixel program by generating HLSL (`EngineShader_Pixel_Program`) and translating it with
glslang + SPIRV-Cross. If either step refuses, the program is cached with `Program = 0`, and
`GlesDevice9::Draw` returns `D3DERR_NOTAVAILABLE` without drawing. The terrain code ignores the
result, so the ground is simply absent.

**Evidence for.** `GlesShaders.cpp:194-246`, `GlesDevice9.cpp:2476-2500`,
`PosixDevice9.cpp:1156-1163`, `HeightMap.cpp:2391`. The audit's GLES-FB-01 records that a refused
engine program drops the draw. The audit's host tests compile the terrain HLSL, but they do not
run the shipping `translate_hlsl` on an Adreno driver, and the driver's GLSL compile/link is the
last step that can fail.

**Evidence against.** The host suite (`gles_engine_shader_test.cpp`, `run_gles_engine_shader_test.sh`)
compiles the generated terrain programs; no known terrain refusal is recorded. The audit's
"Terrain and scene compatibility" table lists terrain as a supported scene.

**Confirmation signal.** A device log containing
`GlesShaders: program ... refused engine=...|engine:terrain... ...` or
`GlesDevice9: ... the shader: ...` together with the new `[GX-TERRAIN]` line. If the log shows
`shader=...` but no terrain, H1 is the answer.

### H2 — the shroud texture samples black (upload, format, or sampler)

**Mechanism.** The shroud pass multiplies the terrain by the shroud texture. If the texture is
incomplete (a failed upload) or contains black where it should be white, the terrain is black
while units and buildings (drawn by their own materials) remain visible. This is the classic
"black world with a live UI" symptom, and it is the symptom `b86b86ca` fixed in the base game.

**Evidence for.** `W3DShroud.cpp:686-797`; `dx8wrapper.cpp:230-330`;
`GlesDevice9.cpp:3763-3815`; `PosixImageOps.cpp:219-260`; `W3DShaderManager.cpp:1872-1945`;
`HeightMap.cpp:2504-2520`. The upload path has no `glGetError` check (F-22), and a failed upload
leaves an incomplete texture that samples black.

**Evidence against.** The Zero Hour texture is whole-map and the reference fix is present. The
`_REV` format defect (F-02) is fixed. In a release build the shroud is R5G6B5, a core ES type; the
A4 swizzle only applies in debug fog-of-war builds.

**Confirmation signal.** The `[GX-TERRAIN]` line plus a one-shot shroud log (texture name, format,
`Is_Initialized`, copy result) and a `glGetError` after the shroud upload. If the log shows a
correct terrain shader but a black frame, H2 is the answer.

### H3 — the terrain base texture (16-bit) is uploaded incorrectly

**Mechanism.** The terrain's stage-0 texture can be `A1R5G5B5` (audit F-02). The current code
repacks it to `R5G5B5A1` on the CPU and uploads `GL_UNSIGNED_SHORT_5_5_5_1`
(`GlesTexture.cpp:155-165`). If the repack or the sampler mapping is wrong, the terrain samples
black or wrong-coloured.

**Evidence for.** `GlesTexture.cpp:155-165`; `TerrainTex.cpp:76,89`; the audit's F-02 note that
"16-bit terrain textures are A1R5G5B5: terrain/roads can be black or wrong-coloured".

**Evidence against.** The repack is a host-tested mapping, and the audit records F-02 as fixed.
No device check has been captured.

**Confirmation signal.** A known 16-bit terrain texture with a device screenshot, or a log of the
terrain texture's D3D format and the GL storage type.

### H4 — the terrain vertex diffuse (lighting) is black

**Mechanism.** The terrain base pass multiplies the terrain texture by the vertex diffuse
(`getStaticDiffuse`). If the light constants or the matrix are wrong, the diffuse is black and the
terrain is black. Objects use their own materials and lights, so they can still be lit.

**Evidence for.** `HeightMap.cpp` `getStaticDiffuse`/`updateVB`; `GlesProgramText.cpp` `mul_rows`
and the constant blocks; the audit's F-01 matrix-transpose finding.

**Evidence against.** F-01 is fixed and host-tested; the terrain's `mul_rows` path is covered by
`run_gles_texcoord_test.sh`.

**Confirmation signal.** A device capture of the terrain with a known light and a log of the
vertex constants; or a comparison of the terrain diffuse values in the vertex buffer.

### H5 — the terrain is culled (winding order)

**Mechanism.** The terrain uses `ShaderClass::CULL_MODE_ENABLE` (`HeightMap.cpp:122`). If the GL
front-face/cull mapping or the projection's handedness is inverted, every terrain triangle is
culled and the ground is missing.

**Evidence for.** `HeightMap.cpp:122`; `GlesState` cull/front-face translation; the `mul_rows`
matrix change can flip the apparent winding if the projection is not handled consistently.

**Evidence against.** The same matrix path draws units and buildings correctly, and those are
visible in the reported frame. The terrain's `Draw_Triangles` is not a special path.

**Confirmation signal.** Disable culling for one frame in a diagnostic build, or log the
front-face/cull state at the terrain draw.

### H6 — the terrain fails the depth test (uncleared or private depth)

**Mechanism.** The terrain is depth-tested and depth-written. If the back target's depth buffer is
private and uncleared, or the depth range is wrong, every terrain fragment can fail the test.

**Evidence for.** The audit's F-05 (custom FBOs allocate a private depth renderbuffer) and F-15
(clear honours write masks) findings; `GlesDevice9::Clear`.

**Evidence against.** F-05 and F-15 are fixed for the common case; the back target shares the
default depth. Units and buildings pass the same depth test.

**Confirmation signal.** A log of the depth attachment and the clear at frame start; a device
capture with depth test disabled for the terrain.

## 8. Minimal repair plan

The two changes already made in this commit are exact reference ports and are safe:

1. **Base-game whole-map shroud** (`Generals/.../W3DShroud.cpp`). This fixes the base-game black
   terrain for any build that compiles `Generals/Code`. It does not change the Zero Hour APK.
2. **`[GX-TERRAIN]` diagnostic** (`GeneralsMD` and `Generals` `HeightMap.cpp`). It logs once per
   shader/pass change and is free at run time.

The next step must be **evidence first**, not a speculative GLES change:

3. Add a one-shot terrain draw log in `GlesDevice9::Draw` (or `GlesShaders::Program`) keyed on the
   terrain FVF (`0x242`/`0x252`): log `program.Program`, `RefusalPhase`, `RefusalStage`,
   `Refusal`, the bound textures, and whether the draw is the shroud pass. Do not change the draw.
4. Add a one-shot shroud log in `W3DShroud::render` (texture name, D3D format, width/height,
   `Is_Initialized`, the `_Copy_DX8_Rects` result) and a `glGetError` after the shroud upload.
5. Capture `logcat` with `ZH_GLES_DIAGNOSTICS=1` (and the new lines) on the affected device.
6. Map the log to H1–H6 and fix **only** the confirmed hypothesis:
   * H1: repair the specific engine program's HLSL/GLSL or its refusal classification; never
     substitute an unrelated fixed-function program.
   * H2: repair the shroud upload/format/sampler; verify with a known checkerboard.
   * H3: repair the 16-bit terrain repack; verify with a known gradient.
   * H4/H5/H6: repair the constant/cull/depth state; verify with a single-tile probe.
7. Do not reduce `MAX_COMMANDS_PER_SET`, change the renderer architecture, or touch Vulkan, GLES
   context creation, JNI, SDL3, or Android packaging as part of this investigation.

## 9. Verification plan

Host checks (no device):

* `bash GeneralsMD/Code/Tests/run_gles_suite.sh` — the 23 `run_gles_*` scripts, including
  `gles_terrain_render_test.cpp` (terrain FVF 0x242/0x252 layouts, indexed ranges, base vertex,
  primitive order) and `gles_engine_shader_test.cpp` (terrain HLSL text).
* `bash GeneralsMD/Code/Tests/run_gles_validation_test.sh` — the twelve-scene composition checks.
* `bash GeneralsMD/Code/Tests/run_gles_texcoord_test.sh` — the `mul_rows`/texture-matrix text.

Local results for this investigation (2026-12-07):

* `run_gles_terrain_render_test.sh`: **OK 922 checks passed**.
* `run_gles_texcoord_test.sh`: **OK 668 checks passed**; the final
  `glslangValidator` compile step was skipped because the tool is not installed in this
  environment (`FAIL glslangValidator is not installed`), which is an environment gap, not a
  source failure.
* `run_gles_engine_shader_test.sh`: the text checks passed; the same `glslangValidator`
  environment gap stopped the final compile step.

Build and CI:

* `ZH_RENDERER_BACKEND=GLES ./build-android.sh Release` — requires the Android NDK; not run in
  this environment.
* GitHub Actions `build-android.yml` on `Kilo/dist-code-link-fix`, run
  [47932033497](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/47932033497)
  at `e6c6e47` (the commit that contains the code changes of `995047e`): **all jobs success** —
  Validate configuration, Host tests (backend-independent), Configure/Build/Package VULKAN
  (arm64-v8a), Configure/Build/Package GLES (arm64-v8a), Build Summary. The host-tests job runs
  the `run_gles_*` suite with `glslangValidator` present. The base-game `Generals/Code` file is
  **not** part of the APK build, so this run does not compile the base-game shroud port; that port
  is an exact reference change, not a CI-verified one.

Device (the only proof of the frame):

* `adb logcat` with `ZH_GLES_DIAGNOSTICS=1`; capture the `[GX-TERRAIN]` line, the
  `GlesShaders: program ...` line, and the shroud log.
* A screenshot of a skirmish on a wide (oversize draw window) map, day, with cloud shadows on and
  off, and a night map.
* A single-tile terrain probe with a known texture and light.

## 10. Remaining issues

* The Zero Hour GLES terrain root cause is **not proven**. H1 and H2 are the two hypotheses with
  a concrete, source-level silent-failure mechanism; the diagnostic and the device log are
  required to choose.
* The base-game fix is outside the Android APK's build graph. It is correct for the base-game
  target, not evidence for the Zero Hour frame.
* The `[GX-TERRAIN]` diagnostic is for shader selection and cloud-texture state. It does not by
  itself prove a terrain draw succeeded; the `GlesDevice9` one-shot log in §8 step 3 is the
  missing half.
* No device, emulator, or CI runner was available. Nothing in this document claims visual or
  gameplay validation.

## 11. Device log and screenshots (build `fd54d10`, GLES)

A device log from the GLES build `fd54d10` (the commit that added the `[GX-TERRAIN]` line) and two
screenshots were supplied. They change the picture from §1-§10: the log rules out a refused shader
and shows the terrain drawn, so the black/rainbow ground is a texture-content or shroud problem,
not the H1 silent-refusal mechanism.

### 11.1 What the log says

Session: Qualcomm Adreno 810, GLES 3.2, 2640x1200, `ZH_GLES` GLES backend.

| Reading | Value |
|---|---|
| Programs built / refused | 39 / **0** |
| Draw requests / submitted / refused | 101081 / 101081 / **0** |
| Terrain / model / water / shadow / UI draws | 58337 / 42554 / 0 / 0 / 190 |
| Frame times (last 256) | median 10.0 ms, p95 **930.2 ms**, worst **1065.2 ms**, 104 over 50 ms |
| CPU before swap | 72800.3 ms over 545 presents (≈133 ms/frame) |
| Surface | logical 2640x1200; first frame letterboxed to 2390x1077, then generation 2 is 2640x1200 |
| `[GX-TERRAIN]` | `shader=1` (`ST_TERRAIN_BASE`) and `shader=4` (`ST_TERRAIN_BASE_NOISE12`), `passes=1`, `cloudMap=1`, `lightMap=1`, `cloudTex=TSCloudMed.tga (loaded)`, `noiseTex=TSNoiseUrb.tga` |

There is **no** `Refus`, `program.Program == 0`, `GL_INVALID`, `incomplete texture`, or texture
upload refusal in the log. The only refusal is `ffprobe.txt` (the install root is read-only),
which is unrelated. H1 (a refused terrain program) is therefore **not** the mechanism for this
frame, and H3's upload-failure form is not present either: the terrain programs link and the
draws submit.

The terrain is drawn in **three** passes: the main ground (`shader=4`, noise12), the reflection
(`shader=1`, base only), and the shroud pass (`ShroudTextureShader`). That is ≈107 terrain draws
per frame at ≈35 visible tiles. It is also the frame-time cost: 58k terrain draws, a 930 ms p95
and 104 frames over 50 ms. The `terrainnoise2` engine program is the only engine terrain program
in the log (`p:engine:engine:terrainnoise2`, 4 texcoords `T0,0:T1,0:T131072,2:T131072,2`); the
base/single-noise `.pso` programs are not used and the base pass falls back to the fixed-function
combiner. That fallback is harmless for the base texture, but it says the base `.pso` is not
reached.

### 11.2 What the screenshots show

* **Shell map**: the ground is black; the ship, rocks and red haze/sun render. The red haze is the
  shroud colour over the far ground, and the near ground is black. The shell map should not carry
  an opaque shroud; a fully opaque shroud (or an unwritten terrain atlas) is the likely cause.
* **Mission**: the ground is black with large rainbow (green/blue/red/purple) rectangular patches
  aligned to the terrain tile grid, plus wide diagonal light streaks. Buildings and units render
  correctly. The rainbow is a **texture-content** signature: the terrain atlas (or the cloud /
  light-map layer) is sampled with garbage or with the wrong format/tile, not a shader failure.
  The diagonal streaks are the camera-space cloud/light-map projection (`T131072,2`).

### 11.3 What this changes

* H1 (refused terrain program) is **ruled out** for this frame.
* H2 (black shroud) is still possible for the shell map, and the red haze says the shroud is
  being sampled.
* H3 (16-bit terrain upload) is **not** an upload refusal, but a **content/format** problem
  remains possible: the rainbow grid is the atlas tiles, and the HD atlas is `A8R8G8B8` (128 px
  tiles) rather than the 16-bit path.
* The performance finding (58k terrain draws, 930 ms p95) is confirmed and is the likely cause of
  the "distortion" that appears while the camera moves.

### 11.4 New diagnostic (commit `36f8f3d`)

* `[GX-TERRAIN]` now also names the terrain atlas (`m_stageZeroTexture`) and whether it is loaded.
* `[GX-TERRAIN-ATLAS]` is printed once per map by `TerrainTextureClass::update`:
  `fmt=%u %dx%d pitch=%d tiles=%d classes=%d firstTile=%d,%d sample=%02x%02x%02x%02x`.
  A black `sample` with a written atlas means the tiles are not placed (or the atlas is not the
  sampled texture); a garbage `sample` means the tile data or the format is wrong.

### 11.5 Next device run

1. Capture the new `[GX-TERRAIN]` / `[GX-TERRAIN-ATLAS]` lines on the shell map and on a skirmish.
2. Toggle **HD Textures off** (falls back to the `A1R5G5B5` atlas). If the rainbow goes away, the
   bug is the HD `A8R8G8B8` atlas path; if it stays, it is the base atlas or the cloud/light-map.
3. Toggle **Light Map off** and **Cloud shadows off** in turn. A change points at
   `m_stageThreeTexture` (light map/noise) or `m_stageTwoTexture` (cloud).
4. Toggle **Fog of War off** on the shell map. If the black ground becomes visible, the shell map
   shroud is the cause.

## 12. The reference repo (`koreazolfakar-droid/GeneralsZH-Android-Port`)

The reference is the GeneralsX port. Its terrain handling is the **original 64 px
`A1R5G5B5`** atlas: `TerrainTextureClass` is always `WW3D_FORMAT_A1R5G5B5`, and the repo has
no `MAX_TILE_PIXEL_EXTENT`, `TheTilePixelExtent` or `TERRAIN_HD_TGA_DIR_PATH`. The HD
`A8R8G8B8` atlas in this target is therefore a Reforged-only addition, and the first suspect
for the rainbow: it is the one terrain path the reference does not exercise.

Its terrain documents are:

* `docs/WORKDIR/archive/reports/SESSION_44_MAGENTA_ROOT_CAUSE.md`
* `docs/WORKDIR/lessons/LESSON_44_MISSING_TEXTURE_DEBUG.md`

They establish that **a failed texture load becomes `MissingTexture`**, a 128×128 tile of
`0x7FFF00FF` — ARGB `A=127, R=255, G=0, B=255`, semi-transparent **magenta** (see
`missingtexture.cpp:97` in the reference, `missingtexture.cpp:109` here). At render scale,
multiplied by the terrain lighting and the cloud/light-map layers, that is exactly the
rainbow patch in the mission screenshot. A whole-map failure would be solid magenta; a
per-tile failure is the tile grid of magenta seen here.

The reference's fix for the TGA/DDS mismatch is the **cross-extension fallback** in
`GameFileClass::Set_Name` (`GeneralsMD/.../W3DFileSystem.cpp:321`, BenderAI 18/02/2026):
regional installs (e.g. Brazilian Steam) store textures with the other extension than the
W3D/INI data requests, so a failed lookup is retried with `.tga` and `.dds` swapped. This
target did not have it.

Ported in `a92dc30`:

* `GameFileClass::Set_Name` retries the localized `Art/Textures/` and `TGA_DIR_PATH`
  lookups with the extension swapped when every other lookup failed.
* `[TEX_MISSING] '<name>'` in `TextureLoadTaskClass::Apply_Missing_Texture`.
* `[GX-TERRAIN-TILE-MISSING] class='...' path='...'` in `WorldHeightMap::readTexClass`
  for a terrain class whose `.tga`/`.dds` is in no archive.

CI run `47946667705` is green at `a92dc30` (GLES + Vulkan).

### What to read in the next device log

* Any `[TEX_MISSING]` line names a texture that fell back to magenta. If `tscloud*.tga`,
  `tsnoise*.tga` or the terrain `.tga` names appear, the rainbow is the missing-texture
  sentinel, not the atlas packing.
* Any `[GX-TERRAIN-TILE-MISSING]` line names a terrain class whose image is in no archive
  and whose tiles are therefore never placed in the atlas (a black or hole-punched ground).
* `[GX-TERRAIN-ATLAS]` still separates an unwritten atlas (`sample=00000000`) from a
  written one that is sampled with the wrong format.

## 13. Root cause confirmed: the A1R5G5B5 upload repack used 1-5-5-5-REV order

The device log for build `07d5c58` (`generals-logs(5).zip`) settled it:

```
[GX-TERRAIN-ATLAS] fmt=25 2048x1024 pitch=4096 tiles=225 classes=16 firstTile=436,196 sample=668c0180
[TEX_MISSING] 'trstrtholecvr.tga'
```

There is **no** `[GX-TERRAIN-TILE-MISSING]` line, and the only missing texture is one road
image (`trstrtholecvr.tga`). So the ground was neither the missing-texture sentinel nor a
missing terrain class.

* `fmt=25` is `D3DFMT_A1R5G5B5`, not `A8R8G8B8` (21): the HD atlas path was **not** active.
* `2048x1024` with `pitch=4096` = 2048 × 2 bytes: the original 16-bit atlas.
* `sample=668c0180` is the first tile's first two D3D words; `0x8c66` is a valid
  `A1R5G5B5` word (A=1, R=3, G=3, B=6), so the atlas **data** was written correctly.

The defect was one step later, in the upload:

```cpp
// before (wrong)
return (unsigned short)((red << 11) | (green << 6) | (blue << 1) | alpha);
```

That is `GL_UNSIGNED_SHORT_1_5_5_5_REV` (A in bit 0, B in 1-5, G in 6-10, R in 11-15),
while `Gles_Texture_Storage_Of` declared `GL_UNSIGNED_SHORT_5_5_5_1` (R in 0-4, G in 5-9,
B in 10-14, A in 15). The GL read every channel from the wrong bits: R got A+B, G got B+G,
B got G+R, A got R's top bit. Every `A1R5G5B5` texture — the terrain atlas above all —
rendered as a channel-shifted rainbow. The host test had encoded the same wrong order, so
it passed.

Fix `ad08acb`:

* repack to `(red << 0) | (green << 5) | (blue << 10) | (alpha << 15)`;
* force the `X1R5G5B5` opaque alpha in bit 15, not bit 0;
* correct the test expectation.

CI run `47952443915` is green at `ad08acb`: host GLES suite (including `gles_texture_test`,
249 checks) plus the GLES and Vulkan APK builds.

Still needs a device: a skirmish screenshot and the shell map, to confirm the ground is
textured and the red shroud on the shell map is a separate shell-map setting.
