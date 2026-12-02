# RAW 05 — Diagnostics accuracy, performance evidence and repair documentation

Task identifier: **RAW 05 — GLES Diagnostics Accuracy, Performance Evidence and Repair Documentation**
Branch: `Kilo/dist-code-link-fix`
Baseline for this phase: `3cde3fd` (RAW 04)
Predecessors: `docs/gles/repair/RAW-00-BASELINE.md` … `RAW-04-RESOLUTION.md`

Status vocabulary: `AUDITED`, `IMPLEMENTED_NOT_TESTED`, `STATICALLY_REVIEWED`, `CI_VERIFIED`,
`DEVICE_VERIFIED`, `BLOCKED`, `NOT_SUPPORTED_IN_AGENT_ENVIRONMENT`. `FIXED` and `VERIFIED` are not
used without evidence.

**This phase's status: `STATICALLY_REVIEWED`.** Two diagnostics defects are corrected and the
session summary is consolidated, every changed line was read back, and every format string in the
device path was checked mechanically. Nothing was compiled, no test was run, and no device ran it.
No rendering behaviour changed: the phase edits log statements and the counter reads behind them.

---

## 1. What was wrong

### 1.1 The frame-target line reported one value per name, except four

`GlesDevice9::Report_Frame_Target` printed one line per distinct frame-target combination (device
creation and each `Present`, deduplicated by a signature). Its format string carried
`default_rgba=%d/%d/%d/%d` — four conversions — while the argument list supplied **five** values
there: `Gl.DefaultFramebufferRGBA8()` and the four `GL_RED/GREEN/BLUE/ALPHA_BITS` values. The
conversions and the arguments after that point were therefore shifted by one:

| Field | What was printed | What the value actually was |
| --- | --- | --- |
| `default_rgba` | `1/8/8/8` | RGBA8 flag / red / green / blue (alpha never printed) |
| `present_src` | `8,x,y,w` | **alpha bits**, then source x, y, width |
| `present_dst` | `h,x,y,w` | **source height**, then destination x, y, width |
| (last argument) | — | destination height, never consumed |

Two consequences, both recorded in the brief:

- The two fields that a letterbox or scale investigation reads first (`present_src`,
  `present_dst`) were wrong in every line ever captured, so no capture made before this phase can
  be used as evidence about the present rectangles.
- The format string had 47 conversions for 48 arguments. A compiler with `-Wformat` says so
  (`-Wformat-extra-args`); this build does not treat that warning as an error, so the line shipped
  wrong rather than failing the build.

### 1.2 The depth-renderbuffer summary could never print

`~GlesDevice9` deleted `Resources` and set it to `NULL` *before* the block that printed the depth
counters:

```cpp
if (Resources != NULL) { ...; delete Resources; Resources = NULL; }
...
if (Resources != NULL) {            // always false
        fprintf(stderr, "GlesDevice9: %u depth renderbuffers live, %u created, %u reused\n", ...);
}
```

The one line that would have shown whether depth storage was being rebuilt (the RAW 02 behaviour)
was dead code. It is the counter the brief's "resource recreation count" asks for.

### 1.3 Values the line could not distinguish

The brief lists fifteen spaces a GLES log must keep apart. Before this phase the line named most of
them, but three were missing or ambiguous:

| Space | Before | Why it was ambiguous |
| --- | --- | --- |
| Effective surface rotation | `surface_rotation=%u` | the stored rotation, not whether it was applied to the current target; a render target is never rotated |
| Framebuffer identity | `target=%s` | the kind (`default`/`backbuffer_fbo`), never the GL name |
| Depth renderbuffer | — | only the D3D9 surface size was printed; the GL storage GL actually holds (target-sized, per RAW 02) was not |

Everything else the brief lists was already present: logical, window points, SDL pixel size, EGL
drawable, display rotation, target pixels, target content rectangle, D3D viewport, GL viewport,
depth surface, present source and destination, surface generation. The surface line
(`Update_Surface_Dimensions`) already names the natural and current display orientations and the
rotation source.

---

## 2. What was changed

### 2.1 `Report_Frame_Target` — one conversion per value

The line now reads (one physical line; wrapped here):

```
GlesDevice9: backend=OpenGL ES frame_target logical=%ux%u window_points=%ux%u
  sdl_drawable=%ux%u egl_drawable=%ux%u display_rotation=%u surface_rotation=%u
  rotation_applies=%u surface_generation=%u target=%s target_id=%u target_pixels=%ux%u
  target_content=%d,%d,%d,%d d3d_viewport=%d,%d,%d,%d gl_viewport=%d,%d,%d,%d
  scissor_enabled=%u gl_scissor=%d,%d,%d,%d depth_surface=%ux%u/0x%x
  depth_renderbuffer=%s default_format=%s default_rgba8=%u
  default_bits=r%d/g%d/b%d/a%d present_src=%d,%d,%d,%d present_dst=%d,%d,%d,%d
```

- `default_rgba8` is the EGL config's RGBA8 flag, `default_bits` its four channel widths: the
  boolean and the four numbers are now five separate names, which is what the argument list always
  carried.
- `rotation_applies` is `SurfaceRotationApplies` — the effective-rotation question ("is this turn
  being applied to the target being drawn") rather than only the rotation value.
- `target_id` is the GL framebuffer name (`0` for the EGL framebuffer).
- The deduplication signature carries the same new fields (except the scissor, which changes per
  draw and would defeat the deduplication). The signature and the printed line now have 46 and 51
  conversions for 46 and 51 arguments respectively.

### 2.2 `depth_renderbuffer` from the registry, not from the target

New accessor `GlesResources::Depth_Storage_Size(key, &width, &height)` returns the size of the
storage the registry actually allocated for a depth key, or `false` when it holds none. The device
records the key of the target the frame was drawn into (`FrameDepthKey`, set in `Bind_Target` from
the same `Gles_Depth_Key_Of(surface, width, height)` the registry uses) and prints:

- `default` — the frame went to the EGL default framebuffer, whose depth is the config's, not a
  renderbuffer;
- `WxH` — the renderbuffer the registry holds, which is the **target's** size and may differ from
  the D3D9 surface's (D3D9 allows a larger depth surface; GL does not);
- `none` — an offscreen target with no depth attachment (colour-only).

That is an actual resource, not an inference from the target size.

### 2.3 One session summary instead of three lines and a dead one

The shutdown block now prints, once, in this order:

```
GlesDevice9: GLES session draws=requested:R/submitted:S/refused:F presents=P swaps=W
GlesDevice9: GLES session programs built=B refused=R, cache H/L lookups answered, E entries in C slots, X probes, G rehashes, U distinct
GlesDevice9: GLES session surface refreshes=R egl_queries=Q invalidations=I generations=G; framebuffer binds=B, back targets rebuilt=T, resets=R
GlesDevice9: GLES session depth renderbuffers live=L created=C reused=U
GlesDevice9: GLES session cpu=X ms before the swap, swap=Y ms over P presents (CPU-observed spans, not GPU time; no FPS derived)
```

The refusal-reason map is still printed after it, unchanged. The depth counters are read before the
registry is destroyed.

### 2.4 A back-target rebuild counter

`BackTargetRebuilds` counts how often an existing back-buffer target had to be released and made
again. A target rebuilt every frame is the resource churn RAW 01 removed, and it is now countable
rather than inferred from a growing depth-created count.

---

## 3. Performance evidence

The brief asks for thirteen numbers, as sampled summaries rather than per-draw messages. Where each
comes from and where it is printed:

| Number | Counter | Where it is printed |
| --- | --- | --- |
| Draw requests | `GlesMilestones::Requests_Count()` | session summary |
| Submitted draws | `GlesMilestones::Submitted_Count()` | session summary |
| Refused draws | `GlesMilestones::Refused_Count()` | session summary; per-reason lines after it |
| Presents | `PosixDevice9::PresentCount` | session summary, `GLES_DIAGNOSTICS` line |
| Swaps | `GlesMilestones::Swaps_Count()` | session summary |
| Surface refresh count | `GlesSurfaceCache::Refresh_Count()` | session summary, `GLES_DIAGNOSTICS` surface line |
| EGL query count | `GlesDevice9::EglQueries` | session summary, `GLES_DIAGNOSTICS` surface line |
| CPU frame time | `CpuMillisecondsTotal` (sum of the per-frame CPU spans) | session summary |
| CPU time before the swap | the same span — the frame's first state work to the swap | session summary |
| Swap duration | `SwapMillisecondsTotal` (around `Gl.Swap()`) | session summary |
| Shader cache hits / misses | `GlesShaders::Memo_Hits()` / `Memo_Lookups()` | session summary (`cache H/L lookups answered`) |
| Framebuffer changes | `GlesState::Target_Switches()` | session summary (`framebuffer binds`) |
| Resource recreation | `Depth_Created_Count`, `BackTargetRebuilds`, `Resets` | session summary |

The per-frame profiler (`ZH_GLES_PROFILE=1`) still prints its own window every two seconds, with
percentiles and a phase label, and it is the only place a *rate* is computed — over a window it
names. The session summary deliberately prints no rate:

- **CPU time is not GPU time.** Both times are wall-clock spans measured on the CPU around the frame
  and around the swap. The backend has no GPU timer query and this phase did not add one.
- **No frame rate is derived from the session.** Presents over the session's length includes the
  cold start, loading, and every stall; the RAW 00 capture (130 presents in ~28.258 s) is exactly
  the case where that division would be meaningless. It is not printed anywhere.

---

## 4. The format audit

A mechanical check was run over every `printf`-family call in
`GeneralsMD/Code/GameEngineDevice/**/*.cpp` (about 300 calls): each call's format string is
reassembled from its literal parts, its conversions are counted (handling `%%`, length modifiers
and flags), and the arguments after the format are counted at parenthesis depth zero. Any call whose
two counts differ is reported.

Result at this phase's HEAD:

- Before the fix: exactly one mismatch — `GlesDevice9.cpp` `Report_Frame_Target`, 47 conversions
  for 48 arguments.
- After the fix: no mismatches in the GLES backend. The remaining reports are five false positives
  in unrelated code, each a format built by concatenating a macro (`VIDEO_LANG_PATH_FORMAT`) or a
  literal the checker does not reassemble (`"%s%.3d.bmp"` next to its arguments); all five were
  read by hand and are correct.

The check is a source reading, not a compilation: it cannot see a type mismatch inside a correct
count (an `%u` given an `int`, say). The GLES lines were additionally read value by value; every
conversion in the frame-target and session lines was matched to its argument and its type.

---

## 5. Files modified

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.cpp`
  — the frame-target line and its signature, the session summary, the rebuild counter, the depth key
  the frame used.
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.h`
  — `FrameDepthKey`, `BackTargetRebuilds`.
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.cpp`,
  `GlesResources.h` — `Depth_Storage_Size`.
- `docs/gles/repair/REPAIR-STATUS.md`, `docs/gles/repair/RAW-05-DIAGNOSTICS.md` (this file), and a
  phase record appended to each of `RAW-00` … `RAW-04`.

## 6. Files deliberately left unchanged

- `GlesDiagnostics.cpp` / `GlesDiagnostics.h`: the `GLES_DIAGNOSTICS` line's format is host-tested
  and parsed, so it keeps its shape; the surface counters stay on their own line beside it.
- `GlesProfiler.h`: the windowed report already separates CPU from swap and already names its
  phase; this phase only made the always-on summary honest.
- Every rendering decision: no draw, state, target, viewport, depth, present or shader path was
  touched. `GlesContext`, `GlesShaders`, `GlesState`, `GlesViewport`, `PosixDevice9` and the
  engine's own code are untouched in this phase.
- `GlesApi`: no new GL entry point was loaded. The depth size comes from the registry that made the
  storage rather than from `glGetRenderbufferParameteriv`, so the API surface did not grow.

---

## 7. Static verification performed

- The format audit in §4, before and after.
- Every changed line read back at HEAD; the frame-target call's 51 conversions were matched to 51
  arguments one by one, and the signature's 46 to 46.
- The dead-code path in §1.2 was confirmed by reading the destructor order (delete, then the
  `Resources != NULL` test).
- `FrameDepthKey` is set on every path that records `FrameBackTarget` (`Bind_Target`'s two
  branches) and cleared wherever `FrameBackTarget` is cleared (`Release_Back_Target`, `Reset`).

## 8. Tests added but not executed

None. This phase adds no test: the changed code is log formatting over counters, and the pure part
of the device that a host test can reach (the registry key) is already covered by
`gles_validation_test.cpp`'s depth-key cases.

## 9. Device-only verification required

- That the new line prints once per distinct frame target, with `depth_renderbuffer` equal to the
  target size and `present_src`/`present_dst` matching the picture's letterbox.
- That `GLES session ...` prints at exit and that `swaps` equals `presents` in a clean run.
- That `back targets rebuilt` stays small (a handful) over a session.

## 10. Items that could not be completed

- No compilation: a type error in a correct-count line would only appear at RAW 06.
- The `present_src`/`present_dst` values from captures made before this phase cannot be recovered;
  they were wrong when written. The brief's instruction to treat them as invalid until the format
  is corrected is recorded here and in `REPAIR-STATUS.md` §3.6.

## 11. Known risks or remaining risks

| # | Risk | Mitigation |
| --- | --- | --- |
| R16 | Any log parser that keyed on the old field names (`default_rgba=`, `present_src=` in the old positions) will read different values now. | The change is intentional and documented; the names are new (`default_rgba8`, `default_bits`), so a parser that matches names fails loudly rather than silently misreading. No in-repo parser keys on them. |
| R17 | `depth_renderbuffer` shows the registry's storage; if a driver ever attaches depth through a path this registry does not own, the line would say `none` for a target that has depth. | Every GLES depth attachment is made by `GlesResources`; the borrow path (external renderbuffer) is used only by the explicit borrow call, which no engine path takes. |
| R18 | The mechanical format audit is not a compiler. | The lines were also read value by value; RAW 06's build with `-Wformat` is the real check. |

## 12. Commit SHA

`docs(gles): consolidate repair diagnostics and evidence` — the commit that adds this file.  A
commit cannot contain its own hash, so the hash is reported with the phase result and is not
written here; RAW 00–04's hashes are in their phase records and in `REPAIR-STATUS.md` §1.
