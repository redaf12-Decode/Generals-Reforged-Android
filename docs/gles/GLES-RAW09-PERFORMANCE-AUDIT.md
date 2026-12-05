# RAW 09 — GLES Shader and Rendering Performance

**Task:** optimize the existing GLES backend without changing frame correctness.  
**Branch:** `Kilo/dist-code-link-fix`  
**Reference:** `supertuxkart/stk-code` (`sp_shader_manager.cpp`, `shader_files_manager.cpp`,
`sp_mesh_buffer.cpp`) — architecture only.

## Verdict

The backend already had the expensive structural work in place: a hash-keyed program cache, byte
comparison before constant uploads, a state cache, per-level texture versions, cached render targets,
and a profiler that separates the cold start from the first frame from the loop.  RAW 09 adds three
measured reductions and keeps the remaining work explicit:

1. a sampler key cached per texture unit, so a repeated draw does not walk the sampler map for every
   active stage;
2. constant-block construction driven by the linked program's actual blocks, instead of building
   matrices, lights and fog for a block that will never be uploaded;
3. no per-draw re-zeroing of the engine pixel constant block when its size has not changed.

No persistent program binary cache was enabled.  The reasons are recorded in §5; the in-memory cache
already prevents repeated translation and compilation within a session, and a binary cache without a
driver matrix and a hardware validation pass would be speculation.

## 1. Program cache

`GlesShaders::Program` already:

- builds a fixed-size `GlesProgramKey` from the fields the generators read, hashes it while writing,
  and checks an open-addressed table before constructing any text key;
- stores a program map hit as a cache entry, so a cleared table does not recompile;
- stores a refused program as a refusal, so a bad description is not retried every draw;
- carries `BACKEND_TAG` and the GLES shader-language identity in the text key;
- reports `Memo_Lookups`, `Memo_Hits`, `Memo_Misses`, `Map_Hits`, `Programs_Built` and
  `Programs_Refused` to the profiler.

Measured on this host by `run_gles_program_cache_test.sh`:

| Path | Cost per draw |
| --- | ---: |
| `VertexShader_Key()` | 483 ns |
| `CombinerShader_Key()` | 435 ns |
| text key + `std::map` lookup (old miss path) | 1041 ns |
| `GlesProgramKey` + hash lookup (current hit path) | 130 ns |

The cache test also mutates every field the generators read and proves the key changes; the shell
test reads the generator bodies and proves no field is missing.  No duplicate program can be created
from two descriptions that generate the same text.

## 2. Sampler state

Before: `GlesState::TextureParameters` built a `SamplerKey` and performed `Samplers.find(key)` for
every active stage of every draw, even when the unit already held the sampler that key names.

Now: each unit remembers the key its bound sampler was chosen for.  A repeated draw compares the
key and returns without touching the map.  The map is walked only when the state changes.  Invalidation
is explicit in `Reset`, `Forget_All_Bindings`, `ForgetSampler`, `Release_Samplers` and
`Clear_Sampler`; a deleted or context-lost sampler can never be trusted from a stale key.

Measured by `run_gles_draw_path_cost_test.sh`:

```text
sampler state: 8.55 ns/stage before, 2.66 ns/stage after
```

The state test also checks the counters: a repeated state increments `Sampler_Key_Hits` and leaves
`Sampler_Map_Lookups` unchanged; a changed state increments the map lookup exactly once.

## 3. Constant blocks

`Build_Constants` did a matrix multiply, inverse-transpose, four texture matrices, material and light
packing, fog and viewport work on every draw, then `Bind_Constants` compared bytes and often uploaded
nothing.  The byte comparison prevented the GPU upload; it did not prevent the CPU build.

Now `Gpu_Draw` looks up the linked program first and builds only what the program declares:

- an engine vertex program reads `VertexShaderConstants`, so `SdlVertexConstants` is not built;
- a program with no pixel block does not build `SdlPixelConstants`;
- a fixed-function vertex or pixel half still builds its block exactly as before.

The existing byte-for-byte comparison in `Upload_Constants` remains the authority for uploads.  A
changed block after a draw still uses a fresh `glBufferData` store because the old store may still be
read by a pending draw; that is a correctness rule, not a missed optimization.

The engine-pixel `EnginePixelBlock` is now zero-filled only when its size changes.  The tail is never
written by any program, so re-zeroing it every draw was pure CPU work.

`GlesFrameStats` now reports `UniformBuilds` and `UniformBuildSkips`, and the cold-start, periodic and
shutdown lines include them.  This makes the device measurement possible without guessing.

## 4. State, resources and draw submission

No speculative changes were made:

- texture upload already skips unchanged levels by version and reuses target textures and depth
  renderbuffers;
- framebuffer construction is already keyed by colour image, owner, depth key and size;
- sampler objects are already shared per parameter combination;
- vertex attribute locations already use a one-bit-per-location mask;
- `glGetError` is already limited to the first draws unless explicitly requested;
- the state cache already suppresses redundant GL calls and preserves draw ordering;
- no GL work was moved to another thread.

## 5. Persistent program binary cache — decision

Not enabled in this pass.

The renderer's `GlesApi` surface does not expose `glGetProgramBinary`/`glProgramBinary` or query
`GL_NUM_PROGRAM_BINARY_FORMATS`; the backend has no driver-identity storage, no cache directory
policy and no on-device validation matrix.  Enabling binaries without those would risk exactly the
Adreno failure the task warns about.

If this is revisited, the minimum gate is:

1. query program-binary support and the binary format at runtime;
2. key each entry by GPU vendor, renderer, driver version, GLES version, `BACKEND_TAG`, the complete
   shader identity and the complete variant key;
3. validate the restored program by linking and checking its declared blocks/attributes;
4. fall back to source compilation on any read, validation, link or format failure;
5. treat corruption or a stale driver as a cache miss, never as a startup failure;
6. validate on at least the target Adreno/Mali/PowerVR drivers before enabling by default.

The in-memory cache is still a real startup and frame-time win: a program is translated and compiled
once per process, and a scene that alternates descriptions no longer rebuilds text keys per draw.

## 6. Startup

`GlesProfiler` already separates:

- `COLD_START`: device construction through the first swap;
- `FIRST_FRAME`: the first frame on its own;
- `RUNNING`: every frame after it.

`Write_Cold_Start` reports elapsed milliseconds to the first swap, frame/draw/program-build counts,
state, buffer/uniform/texture uploads, and separate shader generation, translation, compilation and
link times.  The slowest single program build is named separately because one 40 ms variant matters
more than a frame average.

Asset loading happens in the engine before the renderer's first draw and is not separately
instrumented by this backend; the cold-start elapsed time includes it, so the renderer does not claim
to attribute it.  The shader phases are separated and are the part this backend owns.

## 7. Tests

- `run_gles_state_test.sh`: **163 checks**, including the sampler key hit/map-lookup counters.
- `run_gles_draw_path_cost_test.sh`: **80 checks** plus host timings for stage text, lookup clock,
  attribute mask and sampler key; source checks prove constant blocks follow the linked program and
  the engine pixel block is not re-zeroed every draw.
- `run_gles_profiler_test.sh`: 44 checks; constant-build counters are part of the report.
- `run_gles_program_cache_test.sh`: 94 checks; key completeness and hit/miss accounting.
- `run_gles_milestones_test.sh`: first-frame stages and ordering.
- The full `run_gles_*_test.sh` suite passes.

## What was deliberately not done

- no multithreaded GL submission;
- no persistent program binary cache without runtime support and hardware validation;
- no GPU timer queries where the extension is unreliable;
- no change to the existing D3D9 compatibility layer or draw ordering.
