# GLES: texture unit binding, per-level mip invalidation, and the first frame's own numbers

RAW 05. Three source-level defects, each with the code path that caused it and the host test that now
holds it down. Nothing here redesigns the renderer: the state cache, the program cache and its key,
the generators, the translators and the format tables are untouched.

## 1. Files changed

| File | Change |
| --- | --- |
| `GlesStageBindings.h` *(new)* | The draw's texture units as a two-phase record: resolve every stage, then bind every stage |
| `GlesDevice9.cpp` | `Bind_Textures` rewritten as the two phases; `Present` closes the frame before describing it and names the `FIRST_FRAME` phase; destroyed resources drained in `Clear` and `Present` |
| `GlesDevice9.h` | `GlesStageBindings StageBindings;` member |
| `GlesResources.h` | `TextureEntry` carries per-level version snapshots, the upload's level count and `GL_TEXTURE_MAX_LEVEL`, and its owner; a deferred dead list; `Owner_Destroyed` |
| `GlesResources.cpp` | `Chain` uploads level by level; `Collect_Dead` deletes the GL textures of destroyed owners; `Mark_Uploaded` marks one level |
| `Tests/gles_stage_bindings_test.cpp` + runner | New: the two-phase rule, before and after |
| `Tests/gles_texture_levels_test.cpp` + runner | New: per-level mip invalidation against the real `GlesResources` |
| `Tests/gles_profiler_test.cpp` + runner | The device's own order, and the phase audit |
| `.github/workflows/build-android.yml` | Two more host test steps |

## 2. Root cause of each defect

### 2.1 Texture-unit binding corruption

`Bind_Textures` resolved and bound one stage at a time:

```
for each stage:  name = Resources->Texture(...);  State.BindTexture2D(stage, name);  ...
```

`GlesResources::Chain` has to bind the texture it is writing into, and it binds unit 0
(`State.BindTexture2D(0, entry.Texture)`) for the swizzle, the parameters and every `TexImage2D`.
So stage 0 bound unit 0 to A, stage 1 created and uploaded B — which bound unit 0 to B — then bound
unit 1 to B, and stage 2 did the same again: unit 0 ended up holding C while stage 0 read C too. The
unit that loses is always unit 0, and the larger the draw's texture work, the more it looked like a
shader bug rather than a binding one.

The fix is the two phases the mission names: `Chain` still binds unit 0 while it uploads (it must),
and the units are bound afterwards, from the record, so nothing can take a unit's texture away after
it was bound.

### 2.2 Per-level mipmap invalidation

`TextureEntry` held one `Version`, compared against `first.version()` — the version of level 0.
`PosixTexture9::LockRect(level, ...)` writes a single level, and each level is its own `PosixImage`
with its own counter, so a level 1 rewritten while level 0 stood still moved no number the mirror
looked at. The stale level 1 stayed on the GPU: correct-looking in a log, wrong on the screen.

The entry now keeps one snapshot per uploaded level, plus the level count and `GL_TEXTURE_MAX_LEVEL`
it was uploaded with (a chain that grew or shrank re-uploads whole, because the snapshots no longer
line up). Only the levels whose snapshot moved are uploaded. `AUTOGENMIPMAP` keeps its meaning: the
CPU holds level 0, the driver generates the rest, and the chain is regenerated when the upload changed
anything.

Destruction is handled by deferral, not by guessing: `PosixTexture9::~PosixTexture9` calls
`posixResourceDestroyed`, which now records the pointer (no GL, it may be any thread), and
`Collect_Dead` — called from `Clear` and `Present`, on the thread that owns the context — deletes the
GL texture and drops the entry. A texture re-created at the same address therefore starts from a new
GL name and a full upload.

### 2.3 Cold-start summary ordering

`Present` wrote the summary from the `PresentReturned` milestone, *before* `Profiler.End_Frame` — and
`End_Frame` is what calls `Accumulate` to add the frame's counters to the cumulative ones the summary
reads. The line therefore described the frame it was called for as "0 frames, 0 draws", and only the
elapsed time was right.

`End_Frame` is now called once, before the summary, and the summary is written from the same values
that closed the frame: 1 frame, its draws, its builds and refusals, its state changes, its texture,
buffer and uniform uploads.

### 2.4 The phase audit

`FIRST_FRAME` existed and nothing set it. Rather than deleting it, it now has the meaning the
profiler's own header gives it — *the frame the first swap is waiting on*:

* `COLD_START` — everything before that frame's present: init, loading, the work of frame 1;
* `FIRST_FRAME` — entered at the first `Present`, so a two-second window that lands inside frame 1
  says so instead of calling itself a cold start;
* `RUNNING` — entered after the first swap returns and its summary is written.

The alternative (leaving `FIRST_FRAME` unreachable and writing a comment saying it is not needed) was
rejected: a phase that is never named is a phase that lies by omission in every window line.

## 3. Tests added, and their results

All on the host, all run by `Build Android APK` before the APK is packaged.

| Test | Checks | What it holds down |
| --- | --- | --- |
| `run_gles_stage_bindings_test.sh` | 22 | stages 0/1/2 with A/B/C resolve to A/B/C on units 0/1/2; the old one-at-a-time order is shown to end at C/B/C; a stage 1 re-upload moves nothing; a stage with no texture is not bound; the record's bound is respected; `Bind_Textures` has no unit bind while resolving |
| `run_gles_texture_levels_test.sh` | 25 | the real `GlesResources` against a recording GLES: the whole chain once, nothing when unchanged, `LockRect(1)` re-uploads level 1 only, level 3 only, levels 0 and 4 together, a 3-level chain, `AUTOGENMIPMAP` generating once and regenerating on change, a destroyed texture's GL name deleted at the next frame with a fresh name for its successor, and `Mark_Uploaded` respected |
| `run_gles_profiler_test.sh` | 36 + 4 source assertions | the summary says 0 frames before `End_Frame` and 1 frame, 812 draws, 4 builds, 1 refusal, 64/900 state changes, 5/8192 B textures, 2/4096 B buffers, 6/256 B uniforms after it; `End_Frame` is called once; `FIRST_FRAME` is entered before the frame is closed and `RUNNING` after the summary |

Existing suites, unchanged and passing: state 46, program cache (key, cache, draw path), texture
coordinate 7 programs, texture storage 94, draw-path cost 78, milestones 41, 2D probe 61, Vulkan
probe, Android storage.

## 4. CI

`Build Android APK`, run
[46550306619](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/46550306619)
on `Kilo/dist-code-link-fix`, commit `2551567`: **success** — arm64-v8a native library compiled, ELF
and runtime-dependency checks, every host suite below, APK packaged and its manifest/ABI validated.

What the run itself printed:

```
Run the GLES state host tests                 OK 46 checks passed
Run the GLES program cache host tests         GLES program cache checks OK: the key, the cache and the draw path agree
Run the GLES texture-coordinate host tests    OK 81 checks passed
Run the GLES texture storage host tests       OK 94 checks passed
Run the GLES texture-unit binding tests       GLES stage binding checks OK: resolved first, bound second
                                              OK 22 checks passed
Run the GLES mip-level host tests             OK 25 checks passed
Run the GLES profiler host tests              GLES profiler checks OK: the phases, the order and the first swap agree
                                              OK 36 checks passed
Run the GLES draw-path cost tests             OK 78 checks passed
Run the first-frame milestone host tests      OK 41 checks passed
Run the 2D probe host tests                   OK 61 checks passed
```

The two new steps run before the APK is packaged, so a regression in either fails the build rather
than shipping.

## 5. Device-only behaviour that remains unverified

1. **No device or emulator ran this.** A green run is a build, a set of host tests and a packaged
   APK; it is not a frame on a screen, and nothing here claims the renderer is validated on Adreno.
2. **Multi-stage shading on a real driver.** The A/B/C case is proven at the call level (the right
   names reach the right units). What a driver samples from them — and whether an Adreno 810's
   sampler state interacts with the per-texture swizzle as GLES specifies — is a device fact.
3. **The per-level upload path on a real driver.** Whether `glTexSubImage2D`-free full-level
   re-uploads and `glGenerateMipmap` interleave correctly for a driver's own mip handling is a device
   fact; the call sequence is asserted, the picture is not.
4. **`posixResourceDestroyed` ownership.** The GLES library installs the hook only if it is NULL, as
   `SdlResourceMirrors` does; a backend that keeps the hook and then loses it to a switch would leave
   the deferred delete as the only path. Only one backend lives at a time by design, but that
   assumption is the driver's to confirm.
5. **Deferred deletion timing.** Deleting a GL texture whose draw is still queued is legal in GL; how a
   given Android driver schedules it is not something a host test can show.
6. **The cold-start numbers themselves.** The summary now includes the first frame by construction;
   what that frame actually costs is the device's number, printed once per run under
   `ZH_GLES_PROFILE=1`.
