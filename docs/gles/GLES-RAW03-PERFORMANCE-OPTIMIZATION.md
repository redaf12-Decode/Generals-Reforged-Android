# RAW 3 — GLES Performance Optimization After Terrain Correctness

**Branch:** `Kilo/dist-code-link-fix`
**Scope:** the existing native GLES backend. No second renderer, no D3D9 compatibility-layer
replacement, no SuperTuxKart code copied, no Vulkan work.
**Rule:** every change preserves the submitted triangles, their order, their state and the bytes
the programs read. This pass changes CPU work and diagnostics, not the image.

## 1. Baseline

The only device capture available for this pass is the Adreno 810 session recorded in
`GLES-COMPLETION-MASTER-AUDIT.md` §20. Its shutdown summary reports:

| Measurement | Value |
| --- | ---: |
| Draw requests / submissions / refusals | 1,842,091 / 1,842,091 / 0 |
| Presents / swaps | 2,065 / 2,065 |
| CPU time before swap | 237,246.5 ms |
| Swap time | 1,881.6 ms |
| Programs built / refused | 98 / 0 |
| Program-cache lookups answered | 1,841,993 of 1,842,091 |
| Cache probes / rehashes / distinct programs | 627,715 / 2 / 98 |
| Median / p95 / worst frame span | 274.4 / 968.6 / 1,692.8 ms |
| Frames over 50 ms | 219 of the last 256 |

Arithmetic:

- `1,842,091 / 2,065 = 892.05` draws per present.
- `237,246.5 / 2,065 = 114.89 ms` CPU per present.
- `114.89 / 892.05 = 128.8 µs` CPU per requested draw, as a **span**, not a profiler sample.
- `1,881.6 / 2,065 = 0.911 ms` swap per present.

The span includes engine traversal, state work, buffer lookup, constant construction, driver
submission and any driver back-pressure. It is not one `glDrawElements`. The capture also has no
draw-category breakdown, no GPU timer and no `ZH_GLES_PROFILE` window.

## 2. Investigation: what the 892 draws are not

The previous audit was explicit: **terrain is not proven to be the dominant cost**. The capture
cannot split terrain, models, effects, water, the sun capture and the interface. Changing terrain
subdivision, LOD or draw batching from the 892 total alone would violate the “optimize only the
proven bottleneck” rule.

This pass therefore adds the missing split before touching terrain:

- `GlesDevice9::Gpu_Draw` classifies each submitted draw once, after the draw succeeds, into
  `TerrainDraws`, `ModelDraws`, `WaterDraws`, `ShadowDraws` and `UiDraws`.
- Terrain is the two FVFs `HeightMap` submits (`XYZ | DIFFUSE | TEX2` and
  `XYZ | NORMAL | DIFFUSE | TEX2`).
- Water is a program key naming `water`, `river` or `ocean`.
- The sun capture is every draw while `SunActive` is true.
- The interface is pretransformed (`XYZRHW`) geometry.
- Everything else is a model.

The shutdown summary now prints:

```text
GlesDevice9: GLES session draw categories terrain=<n> model=<n> water=<n> shadow=<n> ui=<n>
```

This line is the measurement the next capture needs. No terrain rendering change is made in this
pass; the audit's decision rule remains in force until that line exists.

## 3. Change 1 — fixed-function constant memo

### Current implementation

`GlesDevice9::Gpu_Draw` (`GlesDevice9.cpp`, around the `buildVertexConstants` /
`buildPixelConstants` block) called `PosixDevice9::Build_Constants` for every draw whose linked
program declared a vertex or pixel block. `Build_Constants` (`PosixDevice9Draw.cpp:458`) does:

- two 4×4 multiplies for `WorldViewProjection`;
- an inverse-transpose for `NormalTransform`;
- four texture-matrix copies;
- material ambient/diffuse/specular/emissive packing;
- ambient, fog, viewport, point-size and up to four light packs.

`GlesDevice9::Upload_Constants` then byte-compared the block and often skipped the upload. The
comparison saved the GL store, not the CPU build. RAW 09 had already stopped building a block the
linked program does not declare; this pass stops rebuilding an unchanged block for the next draw.

### Change

New `GlesConstantCache.h` defines `GlesConstantMemo`: a state serial plus two validity bits. The
memo answers `Needs_Vertex(serial)` and `Needs_Pixel(serial)`; `Built(vertex, pixel, serial)`
records exactly the halves a build produced. A serial change forgets both halves, so a later
program that declares the other half still builds it.

`PosixDevice9` now has `ConstantsSerial` and `Touch_Constants()`. Every setter that feeds
`Build_Constants` calls it:

| Setter | File |
| --- | --- |
| `SetTransform` | `PosixDevice9.cpp` |
| `SetViewport` | `PosixDevice9.cpp` |
| `SetMaterial` | `PosixDevice9.cpp` |
| `SetLight` | `PosixDevice9.cpp` |
| `LightEnable` | `PosixDevice9.cpp` |
| `SetRenderState` | `PosixDevice9.cpp` |
| `Set_Light_Environments` | `PosixDevice9Lighting.cpp` |
| `Set_Hemi_Ambient` | `PosixDevice9.h` |
| `Begin_Sun_Shadow` / `End_Sun_Shadow` | `PosixDevice9SunShadow.cpp` |

A setter that is handed the value it already holds does not bump the serial. `DX8Wrapper` defers
world and view transforms and can re-issue the same matrix on a later draw; without the comparison
the memo would be invalidated by a no-op and the terrain run would rebuild every tile anyway. The
comparison changes no stored value: it only avoids counting a write that wrote nothing.

`GlesDevice9::Make_Constant_Buffers` and `GlesDevice9::Reset` call `ConstantMemo.Invalidate()`,
because a new constant store or a reset can rewrite the inputs behind the setters. A context loss
goes through the same path.

The draw path now:

1. reads `Constants_Serial()`;
2. asks the memo whether each half the program declares is still valid;
3. calls `Build_Constants` only for the invalid halves;
4. copies the memoised block into the per-draw locals that `Bind_Constants` already consumed.

The byte comparison in `Upload_Constants` remains the authority for the GL store. The memo never
decides what is uploaded, only whether the CPU block is rebuilt.

### Why this is safe

- The serial is deliberately **broad**: every constant-feeding setter invalidates, including
  states the builder does not read. A false invalidation costs a build; a false reuse would be a
  wrong picture, which the broad serial makes impossible for the setters the engine uses.
- `Build_Constants` is still called with `staticLights=false`, the same mode as before.
- The block is copied only when the linked program declares it, exactly the RAW 09 rule.
- A draw that changes only geometry (terrain tile vertex buffer/index range) does not touch any
  constant input; its block is reused unchanged.
- A draw that changes world/view/projection, material, lights, fog, viewport, sun state or a
  render state rebuilds.

### Test

`run_gles_constant_cache_test.sh`:

- compiles and runs `gles_constant_cache_test.cpp` — 18 checks over initial state, reuse, serial
  changes, half-only builds, later half builds, invalidation and a state-identical 892-draw run
  that builds once and reuses 891 times;
- checks the production draw path calls `Needs_Vertex`, `Needs_Pixel` and `Built`;
- checks every constant-feeding setter above contains `Touch_Constants()`;
- checks `Make_Constant_Buffers` and `Reset` invalidate the memo.

## 4. Change 2 — skip identical dynamic buffer uploads

### Current implementation

`GlesResources::Buffer` (`GlesResources.cpp:842`) uploads whenever
`PosixBufferStorage::version()` moved. A dynamic buffer locked and rewritten with the same bytes
(a per-frame transform, a re-issued particle batch, a duplicated draw setup) still produced a
whole-store `glBufferData` or a `glBufferSubData`, even though the GL store already held exactly
those bytes.

### Change

`BufferEntry` now keeps `Shadow`, the bytes last uploaded. For a non-static buffer only:

- a whole update whose bytes equal the shadow is skipped;
- a partial update whose dirty range equals the shadow is skipped;
- a real change still uploads and updates the shadow;
- static buffers keep no shadow, so their large CPU images are not duplicated.

The skip updates `Version` and clears the dirty range, so the next bind sees a clean buffer. The
GL store is untouched, which is exactly the image the draw already had.

### Test

`gles_buffer_test.cpp` adds `Test_Identical_Dynamic_Upload`:

- first dynamic upload is a whole store;
- a whole rewrite of the same bytes issues **zero** GL stores;
- a partial rewrite of the same bytes issues **zero** GL stores;
- a changed partial rewrite issues exactly one `glBufferSubData`;
- the changed range is written and the rest is untouched.

The suite is now **125 checks** in `run_gles_buffer_test.sh`, all passing.

## 5. What was deliberately not changed

| Candidate | Decision | Reason |
| --- | --- | --- |
| Terrain tile batching | Deferred | The capture has no category split; batching before it would be a guess. The new category line supplies the measurement. |
| Terrain LOD / subdivision | Not changed | Geometry and image correctness are the RAW 2 contract; LOD needs seam handling and a device comparison. |
| Shader variant reduction | Not changed | 98 programs, 0 refused, 99.995% cache hits. No steady-state variant churn to remove. |
| Persistent program binary cache | Not enabled | Still lacks the driver-identity, format-query and validation gates recorded in RAW 09. |
| Terrain draw-call merge | Not changed | Requires a shared vertex buffer, a global index layout and a device validation pass; not justified by the current evidence. |
| Vulkan / SDL_GPU | Untouched | Out of scope. |

The constant memo is a per-draw CPU reduction, not a draw-count reduction. If the next capture's
`terrain` category is a large share and the tiles are state-identical, the next step is the
audit's row/region vertex-buffer batch; this pass does not pre-empt that measurement.

## 6. Measurements

### Host tests

```text
run_gles_constant_cache_test.sh
  OK 18 checks passed
  OK constant memo, setter invalidation and draw-category source checks

run_gles_buffer_test.sh
  OK 125 checks passed
  OK constant, streaming, flat-index and full/rect clear source checks

run_gles_profiler_test.sh
  OK 44 checks passed
```

The full GLES suite reports **all 23 GLES test scripts passed**.

### What the counters will show on the next device capture

For a run of N state-identical terrain tiles:

- before: `UniformBuilds += N` (one `Build_Constants` per tile);
- after: `UniformBuilds += 1` and `ConstantBuildSkips += N-1` for that run.

The new profiler field is `ConstantBuildSkips`; the periodic line prints it as `cbuild`. The
shutdown category line prints the terrain/model/water/shadow/ui split. Both are needed to decide
whether terrain batching is the next change.

### Honest limitation

There is no local Adreno device and no GPU timer in this workspace. This pass therefore does not
claim a measured device frame-time drop. It demonstrates the CPU work removed (one build instead
of N; zero stores for identical dynamic bytes) and adds the counters that make the device
measurement possible. The next capture should be a 60-second skirmish after loading, with
`ZH_GLES_PROFILE=1` (or the launcher's `gles_profile` extra), and should be compared against the
baseline above.

## 7. Files changed

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesConstantCache.h` (new)
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesProfiler.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixDevice9.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixDevice9.h`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixDevice9Lighting.cpp`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixDevice9SunShadow.cpp`
- `GeneralsMD/Code/Tests/gles_buffer_test.cpp`
- `GeneralsMD/Code/Tests/gles_constant_cache_test.cpp` (new)
- `GeneralsMD/Code/Tests/run_gles_constant_cache_test.sh` (new)

## 8. CI verification

The first run of this change exposed two build-infrastructure defects that were not part of the
performance code but blocked every GLES validation:

- The vendor cache stores the whole `GeneralsMD/Code/Libraries/Source` tree, including the tracked
  `WWVegas` engine sources. A cache hit from before `gles(terrain): convert D3D clip depth to GL`
  restored the old `WW3D2/sdl3shadercompile.cpp`, so `run_gles_engine_shader_test.sh` read
  yesterday's file and failed on code that was already fixed. The prepare action now runs
  `git checkout -- GeneralsMD/Code/Libraries/Source/WWVegas` after the cache restore.
- `PosixD3D9Caps.cpp` called the GLES-only format helpers from the Vulkan build, so the Vulkan link
  failed on `Gles_Target_Format_Supported` / `Gles_Texture_Format_Supported`. The helpers are now
  behind `ZH_RENDERER_GLES_ONLY`, and the Vulkan build keeps its own table.

After those two fixes, run
[`47697663689`](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/47697663689)
at commit `66b9dc82f` is green:

```text
Host tests (backend-independent)        success  (23/23 GLES scripts)
Configure, Build and Package GLES       success
Configure, Build and Package VULKAN     success
Build Summary                           success
```

## 9. Status

- **Image correctness:** preserved. No draw order, triangle data, shader text, blend state,
  depth state or present path changed.
- **CPU work:** reduced for state-identical runs (constant build) and for identical dynamic
  buffer rewrites (GL store).
- **Diagnostics:** the 892-draw session can now be split by category on the next capture.
- **Device frame time:** not yet measured; the required capture is named above.
- **Vulkan:** untouched.
