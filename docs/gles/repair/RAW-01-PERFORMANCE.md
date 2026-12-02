# RAW 01 — GLES frame-boundary surface query optimization

Task identifier: **RAW 01 — GLES Frame-Boundary Surface Query Optimization**
Branch: `Kilo/dist-code-link-fix`
Baseline for this phase: `71dc535` (RAW 00 documentation commit)
Predecessor: `docs/gles/repair/RAW-00-BASELINE.md`

Status vocabulary: `AUDITED`, `IMPLEMENTED_NOT_TESTED`, `STATICALLY_REVIEWED`, `CI_VERIFIED`,
`DEVICE_VERIFIED`, `BLOCKED`, `NOT_SUPPORTED_IN_AGENT_ENVIRONMENT`. `FIXED` and `VERIFIED` are not
used without evidence.

**This phase's status: `STATICALLY_REVIEWED`.** The change is implemented and every path was read
back at HEAD, but nothing was built, no test was executed, and no device ran it.

---

## 1. What was wrong

`GlesDevice9::Gpu_Draw` called `Update_Surface_Dimensions()` unconditionally, once per D3D9 draw
call. A draw is not a frame: the captured session issued 35,340 draws between 130 presents, so the
same surface was re-measured roughly 270 times per frame, and each measurement cost:

| Step | Call | Cost |
| --- | --- | --- |
| 1 | `SDL_GetWindowSize` | SDL lock + platform query (points) |
| 2 | `SDL_GetWindowSizeInPixels` | SDL lock + platform query (pixels) |
| 3 | `SDL_GetDisplayForWindow` | display lookup |
| 4 | `SDL_GetNaturalDisplayOrientation` | platform query |
| 5 | `SDL_GetCurrentDisplayOrientation` | platform query |
| 6 | `eglQuerySurface(EGL_WIDTH)` | **EGL round trip** |
| 7 | `eglQuerySurface(EGL_HEIGHT)` | **EGL round trip** |
| 8 | `snprintf` of a 9-field tuple into `char[192]` | formatting |
| 9 | `std::string` construction + compare against `ReportedSurfaceTuple` | **allocation** |

Steps 8–9 ran even when nothing changed; steps 6–7 are the ones that can block on the driver.

The call sites before this phase (all confirmed in source at `71dc535`):

| Site | Line | Frequency |
| --- | --- | --- |
| `Gles_Create_Frame` | 498 | once per device creation |
| `Ensure_Context` | 872 | once per context re-creation |
| `Gpu_Draw` | 1864 | **once per draw call** |
| `Present` | 2632 | once per frame |
| `Reset` | 2915 | once per reset |

---

## 2. What was changed

### 2.1 The rule, as a pure class

New file `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesSurfaceCache.h`.

```cpp
class GlesSurfaceCache
{
public:
        void Invalidate();       // something said the surface changed (counts one transition)
        void Mark_Stale();       // periodic re-read: counts the read, not an invalidation
        bool Needs_Refresh() const;
        void Refreshed();        // the dimensions were read
        bool Current_Dimensions() const;
        unsigned Refresh_Count() const;
        unsigned Invalidation_Count() const;
};
```

It holds no dimensions and includes nothing — no SDL, no EGL, no `android.*` — so the decision it
makes can be tested on a host.

### 2.2 The platform's event edge

New file `GeneralsMD/Code/GameEngineDevice/Include/SdlDevice/Common/SdlSurfaceEvents.h`:

```cpp
extern std::atomic<unsigned> SdlSurfaceEvents;
```

Defined in `SdlGameEngine.cpp` (compiled for every renderer, so no backend depends on the platform
and the platform depends on no backend). The Android SDL event watcher bumps it for
`SDL_EVENT_WINDOW_RESIZED`, `SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED`,
`SDL_EVENT_WINDOW_DISPLAY_CHANGED` and `SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED`.

It is atomic because Android can deliver these events from the activity's thread while the game
thread draws; the device only ever *exchanges* it to zero, on the game thread.

### 2.3 The device

`GlesDevice9.h` / `GlesDevice9.cpp`:

- `Ensure_Surface_Dimensions()` — consumes the event counter, applies the periodic safety check,
  and calls `Update_Surface_Dimensions()` **only** when the cache says a read is due.
- `Invalidate_Surface_Dimensions(reason)` — drops the cache, counts the transition, logs the first
  8 transitions and then one in 64 (so an event storm cannot flood a phone log).
- `FrameInProgress` — true between the frame's first draw/clear and its present.
- New counters: `EglQueries`, `SurfaceInvalidationsLogged`, `LastSurfaceSafetyFrame`,
  `CpuMillisecondsTotal`, `SwapMillisecondsTotal`.

Call sites after this phase:

| Site | Behaviour |
| --- | --- |
| `Gles_Create_Frame` | `Invalidate` + `Ensure` — the one guaranteed initial read |
| `Ensure_Context` | `Invalidate` + `Ensure` — a new context's drawable is read, never assumed |
| `Reset` | `Invalidate` + `Ensure` |
| `Gpu_Draw` | `if (!FrameInProgress) { Ensure; FrameInProgress = true; }` |
| `Clear` | same frame-start guard, before `Bind_Target` |
| `Bind_Target` (back buffer only) | `Ensure` — picks up an event that arrived mid-frame |
| `Present` | `FrameInProgress = false;` then `Ensure` before the blit |

`Update_Surface_Dimensions()` still exists and still does exactly what it did; it now has one
caller, `Ensure_Surface_Dimensions()`. The query was moved, not removed, and nothing about the
geometry maths, the rotation rule or the present blit changed.

### 2.4 Why not simply move the query to `Present`

`Present` runs *after* the frame's draws. A resize that arrives mid-frame would then be applied to
the present blit but not to the frame that was just drawn: the present would scale a frame drawn
with the previous placement. The chosen boundary is therefore the frame's **first draw or clear**,
with `Present` as a second validation point so the blit itself never uses a stale destination. The
periodic re-read (below) bounds the remaining window to 120 presents.

### 2.5 The safety net

The cache trusts the event watcher. If SDL ever fails to report a surface change, the dimensions
would stay stale for the session, which is a worse failure than the one this phase removes. So
`Ensure_Surface_Dimensions()` also re-reads every `SURFACE_SAFETY_FRAMES = 120` presents (about two
seconds at 60 Hz) via `Mark_Stale()`. That read is counted as a refresh, not as an invalidation, so
the invalidation count still means "something said the surface changed".

---

## 3. Expected query frequency

| Event | Reads before | Reads after |
| --- | --- | --- |
| Startup | 1 | 1 |
| Each draw call | 1 | **0** |
| Each frame | 1 (at present) | 0 (cache current) |
| Resize / pixel-size / display event | 1 per draw until the value settles | 1, at the next frame boundary |
| Context re-creation | 1 | 1 |
| Device reset | 1 | 1 |
| Idle, no events | 1 per draw + 1 per present | 1 per 120 presents |

For the captured session (35,340 draws, 130 presents, ~28 s) the expected count falls from 35,340
reads to roughly `1 + 130/120 ≈ 2` reads, plus one per surface event. The count is reported, not
asserted: it has not been measured on a device.

---

## 4. Instrumentation added

| Counter | Where it is kept | Where it is reported |
| --- | --- | --- |
| Surface refresh count | `GlesSurfaceCache::Refresh_Count()` | shutdown line, diagnostics line |
| EGL query count | `GlesDevice9::EglQueries` (incremented at the `eglQuerySurface` pair) | shutdown line, diagnostics line |
| Resize generation count | `GlesDevice9::SurfaceGeneration` (unchanged, bumped on a real change) | existing surface line, diagnostics line |
| Draw count | `GlesDevice9::Draws` (unchanged) | shutdown line, diagnostics line |
| Present count | `PosixDevice9::PresentCount` (unchanged) | shutdown line, diagnostics line |
| CPU frame time | `CpuMillisecondsTotal` — wall clock from the frame's first state work to the swap | shutdown line |
| Swap duration | `SwapMillisecondsTotal` — wall clock around `Gl.Swap()` | shutdown line |

- The extra shutdown line is printed once per session:
  `GlesDevice9: surface N refreshes (M egl queries), I invalidations, G generations; cpu X ms, swap Y ms over P presents`.
- The opt-in diagnostic record (`ZH_GLES_DIAGNOSTICS`) prints a second line with the same surface
  counters at its existing interval (first frame and every `ZH_GLES_DIAGNOSTICS_FRAMES` presents).
  It is a separate line on purpose: `Gles_Diagnostic_Line`'s format is host-tested and parsed, so
  it was not changed.
- **No GPU time is claimed.** `cpu` and `swap` are CPU-observed wall-clock spans. The renderer has
  no GPU timer query and this phase did not add one.
- Per-draw logging was not added, and no per-draw string is built. The one `snprintf` in
  `Update_Surface_Dimensions` now runs once per read, not once per draw.

---

## 5. Tests added, not executed

New host test `GeneralsMD/Code/Tests/gles_surface_cache_test.cpp` (registered as
`gles_surface_cache_selfcheck` in `GeneralsMD/Code/CMakeLists.txt`). It drives the production class,
not a copy of it, and covers:

1. A new cache needs one read; one read makes it current.
2. Three frames of 270 draws read the surface once.
3. 35,340 draws with no surface event read the surface once (the regression this phase exists for).
4. An invalidation is read at the next frame, and the new size replaces the old one.
5. An orientation change is read again and the new rotation is adopted.
6. Four events on a current cache are one invalidation and one read.
7. A re-created surface is read even though no size changed.
8. No old size survives a new generation; an identical size is not a new generation.
9. A periodic re-read counts a refresh and not an invalidation.

New source-pin script `GeneralsMD/Code/Tests/run_gles_surface_cache_test.sh`. It compiles and runs
the pure test on a host and pins the shape of the change: `Gpu_Draw` and `Clear` contain no
`Update_Surface_Dimensions`, no `SDL_GetWindowSize`, no `SDL_GetWindowSizeInPixels`, no
`Refresh_Drawable_Size` and no `SDL_GetDisplayForWindow`; `Present` validates through the cache;
every invalidation path is present; `SdlGameEngine.cpp` bumps the counter for the four event types
and does not include the GLES backend header.

**Neither was executed.** The phase rules forbid building and running tests locally, and the script
is not wired into `.github/workflows/build-android-gles.yml` yet — adding a test step to a workflow
that auto-runs on this branch is a CI change, and this phase does not push. Wiring is left to
RAW 06, where the workflow is already being touched for the push.

---

## 6. Lifecycle behaviour that is not proven here

| Question | What this phase assumes | What would prove it |
| --- | --- | --- |
| Which SDL3 event a rotation produces | `SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` / `RESIZED` / `DISPLAY_CHANGED` / `DISPLAY_SCALE_CHANGED` cover it | A device log with a rotation while the watcher is armed |
| Whether the watcher runs on the activity thread | Yes, so the counter is atomic | Read `SDL_events.c` for this SDL3 version |
| Whether a resize without a context loss is reported | Assumed; otherwise the 120-present re-read bounds it | A resize during play with `ZH_GLES_DIAGNOSTICS=1` |
| Whether `eglQuerySurface` is a round trip on the target driver | Assumed (it is an EGL call into the driver) | The refresh/query counters before and after on the device |
| Whether the frame boundary is really "first draw after a present" | Confirmed from the engine's call order in source; not observed | A frame trace on the device |

The SDL3 headers are not vendored in this checkout (SDL is fetched at build time), so the exact
event names could not be checked against the version that will be compiled. Only names already used
elsewhere in this repository were used. `SDL_EVENT_DISPLAY_ORIENTATION` exists in SDL3 but was not
used, because its presence in this pinned version could not be confirmed.

The event watcher is Android-only (`androidLifecycleWatch`), so on desktop the only invalidation
sources are the frame-boundary re-read and `Reset`/context re-creation. That is unchanged from the
previous behaviour, which also only re-read on those paths plus the per-draw call.

---

## 7. What this phase did not change

- D3D9 draw-call ordering, shader generation/translation, vertex/index buffer behaviour, render
  state, texture binding, depth/stencil behaviour, presentation order and simulation timing: no
  code in those paths was touched.
- Frame pacing, VSync policy, swap interval and `Present` semantics: `Gl.Swap()` is called at the
  same point with the same arguments.
- The Vulkan and SDL_GPU backends: `SdlSurfaceEvents` is defined in the platform layer that every
  renderer links, and no Vulkan file reads it. No GLES header is included by a shared file.
- No FPS limit was introduced; no rendering feature was disabled.
- No diagnostics were removed. `Report_Frame_Target`, the refusal map and the GPU-error sites are
  untouched; the diagnostic line gained a sibling line, not a replacement.

---

## 8. Verification state

- **Build executed:** no.
- **Tests executed:** no.
- **Emulator or device used:** no.
- **Static review:** yes — every changed hunk was read back at HEAD.
- **CI:** not run (nothing pushed).
- **Phone verification still required:** yes — to confirm the read count actually falls, that a
  resize during play is picked up at the next frame, and that no visible geometry change occurred.

---

## 9. Phase record

1. **Original problem.** Every D3D9 draw re-measured the surface: two `eglQuerySurface` round
   trips, five SDL queries, a `snprintf` and a `std::string` compare per draw — roughly 270 times
   per frame in the captured session (`§1`).
2. **Root cause confirmed from source.** The measurement sat on the draw path (`Gpu_Draw`, line
   1864 at `71dc535`) instead of at a frame boundary. A draw is not a frame: the frame boundary is
   the first draw after a `Present` (`§1`, `§2.3`).
3. **Changes made.** `GlesSurfaceCache` (pure rule: when a read is due); `SdlSurfaceEvents` (an
   atomic counter the platform's event watcher bumps); the device validates once per frame and
   re-reads only on an invalidation or every `SURFACE_SAFETY_FRAMES` (120) presents; always-on
   `CpuMillisecondsTotal`/`SwapMillisecondsTotal` and the refresh/EGL-query counters (`§2`, `§4`).
4. **Files modified.** `GlesSurfaceCache.h` (new), `SdlSurfaceEvents.h` (new), `GlesDevice9.h`,
   `GlesDevice9.cpp`, `SdlGameEngine.cpp`, `GeneralsMD/Code/CMakeLists.txt` (test target),
   `Tests/gles_surface_cache_test.cpp` (new), `Tests/run_gles_surface_cache_test.sh` (new),
   `docs/gles/repair/RAW-01-PERFORMANCE.md`.
5. **Files deliberately left unchanged.** Every draw, state, target, shader and present path; the
   `GLES_DIAGNOSTICS` line's format; the Vulkan and SDL_GPU backends (`§7`).
6. **Static verification performed.** Every hunk read back at HEAD; the source-pin Python checks of
   `run_gles_surface_cache_test.sh` were executed against the tree and pass (`§8`).
7. **Tests added but not executed.** `gles_surface_cache_test.cpp` (nine cases, `§5`) and its
   runner. Neither was compiled or run: the phase rules forbid local builds and test execution.
8. **Device-only verification required.** That the refresh count falls from one per draw to a few
   per session, that a resize or rotation during play is picked up at the next frame, and that no
   visible geometry changed (`§6`, `§8`).
9. **Items that could not be completed.** The runner is not wired into
   `.github/workflows/build-android-gles.yml` (a CI change, left to RAW 06), and SDL3's exact
   event names could not be checked against the version that will be compiled, because SDL is
   fetched at build time and is not in this checkout (`§6`).
10. **Known regressions or remaining risks.** R2 (a missed event leaves the old size until the
    120-present re-read) and R8 (the test has never been compiled).
11. **Commit SHA.** `f4d0b44` — `fix(gles): cache surface dimensions at frame boundaries`.

Status: **STATICALLY_REVIEWED**.
