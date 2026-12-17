# GLES performance: what was measured, what was changed, what is left

RAW 04. The rule this document follows: a number here was measured, and anything that was not is
labelled as not measured. No device was attached to the machine that produced it, so no frame rate,
no swap time and no shader-compile time on an Adreno 810 appears below — those are the device's
numbers and the profiler now prints them.

## 1. Root causes

Three costs were paid on every draw, whatever the driver did, and none of them was visible in a frame
rate:

1. **The first-frame evidence built its text on every draw.** `GlesDevice9::Gpu_Draw` called
   `Milestones.Counters()` (which builds a `std::string`) and `snprintf`'d a 160-byte line, then
   handed it to `GlesMilestones::Once`, which returned false because that stage had already fired on
   the first draw of the session. The work was thrown away 2000 times a frame. The same was true of
   `Clear`, with a `std::string` built per draw in the submit path.
2. **The program lookup read the clock twice per draw** (`SDL_GetTicksNS` before and after
   `Quick.Find`), whether or not `ZH_GLES_PROFILE` asked for the timing.
3. **The vertex-attribute disable step walked the layout per draw.** For each of eight locations the
   draw scanned every attribute to ask "does this layout use it", eight times the layout's size, to
   answer a question one bit per location answers.

A fourth cost was paid once per *session*, and is a design decision rather than a bug: a program is
built once, cached by its description's bytes, and rebuilt only if the context is lost
(`GlesShaders::Release_All` clears the map and the cache together, because a GL program name from a
dead context is not a program).

## 2. Files changed

| File | Change |
| --- | --- |
| `GlesProfiler.h` | Phases (`cold start` / `first frame` / `running`), a one-shot cold-start summary, and the slowest single program build named with its phase split |
| `GlesDevice9.cpp/.h` | Milestone text built only while its stage has not fired; cold-start summary at the first swap; the phase after it; build reporter; attribute disable by mask |
| `GlesShaders.cpp/.h` | Lookup timing taken only while profiling; per-build phase times and a build reporter; `Layout::UsedLocations` |
| `Tests/gles_profiler_test.cpp` + runner | The profiler's bookkeeping, 24 checks |
| `Tests/gles_draw_path_cost_test.cpp` + runner | The three per-draw costs, before against after, 78 checks |
| `Tests/run_gles_program_cache_test.sh` | Three more assertions: the key carries `BACKEND_TAG`; a cache hit reports no build; the only clock read on the lookup path is the profiler's |
| `.github/workflows/build-android.yml` | The two new host test steps |

Nothing in the rendering path changed behaviour: the state cache, the program cache, the key, the
generators and the translators are untouched. The only semantic change is *when* text is built and
*when* the clock is read.

## 3. Supported texture-coordinate modes

`GlesTexCoord` maps the D3D9 texture-coordinate generation modes onto the vertex program:

| D3DTSS_TCI | Meaning in the generated program |
| --- | --- |
| `PASSTHRU` | the vertex's own coordinate set, unchanged |
| `CAMERASPACEPOSITION` | the position in camera space (terrain shroud, screen-space overlays) |
| `CAMERASPACENORMAL` | the normal in camera space (environment maps) |
| `CAMERASPACEREFLECTIONVECTOR` | the reflection vector in camera space (environment maps) |

A coordinate set may carry one to four components, and the FVF's declared width decides the attribute
type, the GLSL input and the byte offset together, so a one-float set is a `float` and a four-float
set a `vec4` in the same vertex.

## 4. Supported texture transformations

`D3DTTFF_COUNT1..4` and `D3DTTFF_PROJECTED` per stage:

* `COUNT1..4` says how many components the stage's transform matrix consumes; `D3DTTFF_DISABLE` means
  no matrix is applied at all.
* `PROJECTED` divides the first two components by the third, which is how the engine's projected
  textures (the shroud, the shadow of a building on terrain) are sampled.

## 5. FVF formats implemented

`GlesShaders::Vertex_Layout` lays out:

| Part | Attribute | Type |
| --- | --- | --- |
| `D3DFVF_XYZ` | location 0, 3 components | `float` |
| `D3DFVF_XYZRHW` | location 0, 4 components | `float` (the interface's own vertices) |
| `D3DFVF_NORMAL` | location 1, 3 components | `float` |
| `D3DFVF_DIFFUSE` | location 2, 4 components | normalised `ubyte` |
| `D3DFVF_SPECULAR` | location 3, 4 components | normalised `ubyte` |
| `D3DFVF_TEX0..8` | locations 4+, 1-4 components each | `float` |

`D3DFVF_PSIZE` is skipped in the stride, as D3D9's point size is not a vertex attribute here. A
blend-weighted position (`XYZB1..5`) is refused with that reason: no engine FVF carries one — W3D
skins on the CPU — so the refusal is correct rather than a gap.

## 6. Restored rendering features

Restored by RAW 01–03 and unchanged here: the fixed-function pipeline (lighting with up to four
lights, fog, alpha test, the eight-stage texture combiner, specular add), the engine's own vertex and
pixel programs through HLSL → SPIR-V → GLSL ES, render targets and their read-back, the DXT/S3TC
fallback path, and the seven 2D interface shapes the graphics probe draws and verifies.

## 7. Loading and first-frame behaviour

Unchanged by RAW 04 except that the evidence is cheaper to collect:

* the loading screen is the engine's own `LoadScreen`, drawn through the same 2D path as every other
  rectangle, so its appearance follows from the 2D cases the probe verifies;
* `FIRST_FRAME_PRESENTED` is written by the GLES device after `SDL_GL_SwapWindow` returns, with a
  once-per-context sample of nine 32×32 blocks saying how much of the frame was not black (a
  diagnostic, taken only with `ZH_GLES_DIAGNOSTICS`, because each block is a GPU synchronisation);
* `RUNNING` names the frames the device accepted, and the launcher's journal no longer treats
  `RUNNING` as a presented frame.

## 8. Before/after measurements

### 8.1 Measured on the host (this change)

`GeneralsMD/Code/Tests/run_gles_draw_path_cost_test.sh`, best of three runs, same input on both
sides, `-O2`:

| Per-draw CPU cost | Before | After |
| --- | --- | --- |
| Stage text built for a stage that already fired | 297 ns | 0.58 ns |
| Clock reads timing a lookup that was not asked to be timed | 59 ns | 0.29 ns |
| Vertex-attribute disable step | 7.17 ns | 3.90 ns |
| **Total per draw** | **≈ 363 ns** | **≈ 4.8 ns** |

At 2000 draws a frame and 60 frames a second that is ≈ 43 ms of CPU per second, about 4% of one
core, removed from the draw path. That figure is an estimate built on the two assumptions named in
the sentence; the per-draw costs themselves are measured.

The same test on the CI runner (run 46541229210) measured the same three, so the numbers are the
shape of the change rather than one machine's quirk:

| Per-draw CPU cost | Before | After |
| --- | --- | --- |
| Stage text | 360 ns | 0.62 ns |
| Lookup clock | 65 ns | 0.04 ns |
| Attribute disables | 7.46 ns | 0.46 ns |

### 8.2 Not measured here (needs a device)

| Metric | Before | After |
| --- | --- | --- |
| Engine initialization | not measured | not measured |
| First draw | not measured | not measured |
| First completed swap | not measured | not measured |
| First shader build | not measured | not measured |
| Shader cache hit rate | not measured | not measured |
| Draw refusals | not measured | not measured |
| Average CPU frame time | not measured | not measured |
| Average swap time | not measured | not measured |

These are the device's numbers. No Adreno 810 / GLES 3.2 profile log is present in this repository,
and no device or emulator is attached to the machine that wrote this document, so filling the table
would mean inventing numbers. What RAW 04 did instead is make the measurement possible and
trustworthy:

```
adb shell am start -n com.ports.zerohourreforged/.SetupActivity   # with ZH_GLES_PROFILE=1 in the game's env
adb logcat -s SDL:V GlesDevice9:V | grep -E "GLES perf|FIRST_PRESENT_RETURNED"
```

* `GLES perf: cold start: … ms to the first swap; N frame(s), M draw(s), K program build(s) …` is the
  start's own line, printed once, at the first swap;
* every two-second window now begins with `GLES perf: phase=cold start|first frame|running`, so a
  menu's frame rate and gameplay's are not averaged together;
* `GLES perf: slowest program build <key>: … ms (gen … tr … cmp … lnk …)` names the one variant that
  cost the most — the number that matters for "first encounter with a new shader variant";
* the memo line gives the cache hit rate (`memo N/M hit (P%)`) and the refusal count directly.

## 9. CI

`Build Android APK`, run
[46541229210](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/46541229210)
on `Kilo/dist-code-link-fix`, commit `40c665a`: **success** — arm64-v8a native library, ELF check,
every host test, APK packaging and the APK/ABI/manifest validation.

Host tests added by this change:

* `run_gles_profiler_test.sh` — 24 checks;
* `run_gles_draw_path_cost_test.sh` — 78 checks (including the mask-agrees-with-the-scan property
  for every layout a draw can carry);
* `run_gles_program_cache_test.sh` — three more assertions (80 checks in the C++ half).

The full suite (`state`, `program cache`, `texcoord`, `texture`, `profiler`, `draw-path cost`,
`milestones`, `2D probe`, `Vulkan probe`, Android storage) runs before the APK is packaged, so a
regression in any of them fails the build rather than shipping.

## 10. Remaining device-specific limitations

1. **No device run.** Every number in 8.2 is still the device's to produce; a green CI run is a build
   and host-test result, not a frame on a screen.
2. **No GPU time.** GLES has no core timer query, and `EXT_disjoint_timer_query` cannot be assumed;
   GPU cost is inferred from CPU and swap times, as the profiler's own header says.
3. **A context loss rebuilds every program.** That is deliberate — a program name from a dead
   context is not a program. A persistent program-binary cache could avoid it, and is evaluated
   below rather than implemented.
4. **Adreno-specific behaviour is unverified here**: `glProgramBinary` format stability across
   driver updates, and whether a given Adreno driver's `VK_INCOMPLETE`/`GL_OUT_OF_MEMORY` behaviour
   during a program build differs from a desktop driver's.

## 11. Persistent program-binary caching: evaluated, not implemented

The reference branch keeps a `glProgramBinary` cache. The target could use one, but every condition
below would have to hold, and none of them can be established in this environment:

1. **The extension is supported.** `glGetProgramBinary`/`glProgramBinary` are core in ES 3.0, but a
   driver may report zero binary formats; the check is a device fact.
2. **The key includes the source.** A binary is valid only for the exact program text, so the key
   must hash the generated GLSL, not just the description.
3. **The key includes the vendor and renderer**, because a binary from another driver is not merely
   wrong, it can crash it.
4. **The key includes the GLES and GLSL ES versions.**
5. **A driver-version change invalidates the cache.** `GL_VERSION` and `GL_RENDERER` strings are the
   only portable signal, and they are not guaranteed to change when a driver is updated.
6. **A failed binary falls back to source compilation**, and the entry is deleted.
7. **Writes are atomic and corruption-safe** — temp file, `fsync`, rename, and a length- and
   checksum-checked header on read.

Implementing this without a device would ship a code path whose failure mode is a wrong picture or a
driver crash, on a path that runs once per session and costs nothing when it fails safely. So the
decision is: **not implemented**. What a future change needs is a device that can answer (1) and (5),
and a test that feeds a deliberately corrupted cache file and expects the source-compile fallback.
