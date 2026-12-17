# RAW 12 — GLES per-draw/per-frame overhead: trace and terrain-forensic removal

Task identifier: **RAW 12 — GLES per-draw/per-frame overhead: trace and terrain-forensic removal**
Branch: `fix/gles-perf-no-trace` (stacked on `fix/gles-terrain-sampler-names`)
Baseline: `fix/gles-terrain-sampler-names` (`4dc8f6410`)

Status vocabulary: `AUDITED`, `IMPLEMENTED_NOT_TESTED`, `STATICALLY_REVIEWED`, `CI_VERIFIED`,
`DEVICE_VERIFIED`, `BLOCKED`, `NOT_SUPPORTED_IN_AGENT_ENVIRONMENT`. `FIXED` and `VERIFIED` are
not used without evidence.

**This phase's status: `STATICALLY_REVIEWED`.** The changes are in the tree and every edited path
was read back, but this environment has no C++ toolchain and no device, so nothing was compiled
or run. See §6.

---

## 1. Evidence used

The reports `generals-logs(1/4/5/6).zip` are GLES sessions (`GlesDevice9` / `GlesShaders` lines).
The launcher log's `GRAPHICS_BACKEND ... selected=vulkan` lines are a different backend and were
not used for any GLES conclusion.

| Log | Build | Presents | Draws | Terrain draws | CPU before swap | Swap | Frame times (last frames) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | cb170514 | 224 | 51,363 | – | 21,551.8 ms (96.2 ms/present) | 354.0 ms | not recorded (older build) |
| 4 | fd54d100 | 545 | 101,081 | 58,337 (57.7%) | 72,800.3 ms (133.6 ms/present) | 820.6 ms | median 10.0, p95 930.2, worst 1065.2 ms; 104/256 over 50 ms |
| 5 | 07d5c581 | 183 | 38,659 | 21,886 (56.6%) | 23,584.4 ms (128.8 ms/present) | 319.1 ms | median 7.0, p95 916.2, worst 1600.9 ms; 47/183 over 50 ms |

Surface facts from the same logs (Adreno 810, GLES 3.2):

- `logical=2640x1200` but `egl_drawable=2390x1077`; the log states *"the EGL drawable is
  authoritative"* and *"the target is scaled/letterboxed 2640x1200 -> 2390x1077"*.
- `programs built=39`, cache `101042/101081` lookups answered (99.96%), one line per linked
  program, link times 13–60 ms. That is cold start / first use, not a per-frame cost.
- `readbacks` are not per frame: `GetRenderTargetData` / `GetFrontBufferData` only when the engine
  asks, and one startup `Sample_Frame`. No `glFinish`, no per-frame `glReadPixels`.
- Swap is 0.9–1.5 ms/present, i.e. not the bottleneck (same conclusion as the project's
  `GLES-COMPLETION-MASTER-AUDIT.md` §20.4.2).

## 2. What was actually slow in the GLES path

1. **A per-draw terrain forensic block in `Gpu_Draw`.** Every terrain draw (57–58 % of all draws,
   ~107/frame in log 4) ran a block that tracked tile windows and, while the trace was active,
   resolved stages 0–3 through `Resources->Texture(...)` *inside the draw*. That can upload and
   rebind textures in the middle of a draw, and it ran a branch plus per-tile arithmetic on every
   terrain tile even with tracing off. This is the largest removable per-draw cost in the file.
2. **A whole tracing system** (`GlesTrace*`) with hooks on program bind/unbind, shader compile,
   framebuffer bind/clear, buffer/texture bind, scene and frame boundaries. It is off by default
   (`ZH_GLES_TRACE`), but when enabled it adds per-draw and per-frame work, and the terrain block
   above perturbed GL state while measuring. Removing the system removes the hooks, the risk and
   the dead weight.
3. **Per-present GL state queries.** `Report_Frame_Target` called seven `glGetIntegerv` every
   present (viewport, scissor box, scissor test, and the four channel widths) and
   `Make_Default_Opaque` called `glGetIntegerv(GL_ALPHA_BITS)` again. The channel widths are
   properties of the EGL config, not of the frame.

Not changed, with reasons (see §5):

- The swap, shader compilation in steady state, and requested readbacks are not per-frame costs
  in these logs.
- The `Build_Constants`/memo path already has a `GlesConstantMemo` keyed on `ConstantsSerial`
  (the strongest candidate in `GLES-COMPLETION-MASTER-AUDIT.md` §20.5); it was not re-worked here.

## 3. Changes

### 3.1 Remove the trace system
- Deleted `GlesTraceConfig/Types/Json/Utils/Session/Integration.{cpp,h}` and
  `Tests/gles_trace_stub.cpp`.
- Removed every `GlesTrace::` call site in `GlesDevice9.cpp`, `GlesState.cpp`,
  `GlesResources.cpp` and `GlesShaders.cpp`, the includes, the destructor finalize, the
  `Gles_Create_Frame` init, and the `friend`/`namespace` declarations in the two headers.
- Removed the six sources from `CMakeLists.txt`, the entries from `BuildFingerprint.manifest`,
  and `gles_trace_stub.cpp` from the seven host-test scripts (they no longer need it).

### 3.2 Remove the per-draw terrain forensic block
- `Gpu_Draw` now keeps only the draw-category counters (`terrain/model/water/shadow/ui`) and the
  pass counter. The tile min/max/window bookkeeping, the per-tile readback, the anomaly reports
  and the `Resources->Texture` stage resolution are gone. The dead members
  (`TerrainAtlasTexture` … `TerrainMaxTileY`, `LastTerrainTileX/Y`, `TerrainProgramKey`) were
  removed from the header and the constructor.
- Updated `run_gles_forensics_test.sh`: its old guards asserted the removed block; it now asserts
  the block is gone and that no `GlesTrace` reference or per-draw texture resolution remains.

### 3.3 Remove per-present channel-width queries
- Added `GlesDevice9::Refresh_Buffer_Bits()`, cached per `SurfaceGeneration`, and used it in
  `Make_Default_Opaque` and `Report_Frame_Target`. Per present, `glGetIntegerv` calls drop from
  eight to three (viewport, scissor box, scissor test — the values the diagnostic actually reads
  each frame). Behaviour is identical: the bits are re-read whenever the surface generation
  changes.

## 4. Deliberately not changed

- **Present blit / FBO size mismatch.** When the logical back buffer (2640x1200) differs from the
  EGL drawable (2390x1077), `Back_Target` builds an FBO at logical size and `Present` downscales
  it with a full-screen `glBlitFramebuffer` after clearing the default framebuffer. That is real
  extra fill (~30 %) plus one full-screen pass, but changing it means extending the existing
  direct path (`Back_Target` returning 0) to the mismatched case, which changes `FrameWidth/
  Height` vs drawable semantics and the back-buffer readback path. That needs a device run and a
  scaled readback; it is not changed blind here. The existing direct path (used when the sizes
  match) is untouched.
  *Taken up in RAW 13 (`RAW-13-GLES-PRESENT-MISMATCH.md`): the direct path now covers a drawable
  the frame can hold, the FBO present fills the drawable instead of letterboxing it, and the
  readbacks and blits scale into the drawable.*
- **`Build_Constants`.** Already memoised; the serial is bumped by the engine's constant setters,
  so how often it rebuilds is an engine behaviour, not a GLES one.

## 5. Verification

- Statically reviewed: brace balance of every edited file; no `GlesTrace` reference remains
  outside the deleted files; the CMake list and build fingerprint are consistent; the forensics
  guard was updated.
- Not run: no C++ compiler (`c++`/`g++`/`clang++` absent) and no device in this environment, so
  the host tests (`run_gles_state_test.sh`, `run_gles_validation_test.sh`, …) and the app were
  not built or executed. Status is `STATICALLY_REVIEWED`, not `CI_VERIFIED`.

## 6. How to confirm on device

1. Build and run on the Adreno 810 with `ZH_GLES_PROFILE=1`; compare the `cpu=… before the swap`
   total and the frame-time median/p95 against the same capture on the parent branch.
2. With tracing previously enabled, confirm the per-draw `cpu` span drops and that no
   `Resources->Texture` work appears inside a terrain draw (the block is gone).
3. Re-run `bash GeneralsMD/Code/Tests/run_gles_forensics_test.sh` and the GLES host tests; they
   need a C++ toolchain.