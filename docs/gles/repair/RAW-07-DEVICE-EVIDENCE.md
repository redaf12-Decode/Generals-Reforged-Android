# RAW 07 — Device evidence from the first two real sessions

Source: `generals-logs(1).zip` (launcher journal, engine stderr, previous-session stderr, start-up
record), build `cb170514c27671a2fcd8721e61905a1e48a945f9`, Adreno 810, GLES 3.2.

Status: **AUDITED** for everything below. The code added in this phase is
**IMPLEMENTED_NOT_TESTED** until the workflows in §7 pass, and **DEVICE_VERIFIED** only for the
mechanics named in §3 — not for anything visual.

---

## 1. The two sessions

| | Session A | Session B |
| --- | --- | --- |
| Launcher resolution | `auto` | `800x600` |
| Launcher journal | `SDL arguments built: -root=… resolution=auto` | `… resolution=800x600` |
| Native `argc` | 7 (`-root <path> -xres auto -yres auto`) | 7 (`-xres 800 -yres 600`) |
| Logical back buffer | **2640x1200** | **800x600** |
| EGL drawable | 2390x1077, then 2640x1200 | 2390x1077, then 2640x1200 |
| Presented content | 2369x1077 at x=10 | 1600x1200 at x=520 |
| Depth renderbuffer | 2640x1200, D24S8 | 800x600, D24S8 |
| Session length | ~12 s, paused by the player | 29.3 s, ended by the player |

The panel is 1200x2640 with natural orientation 0 and current orientation 90; the window is
2640x1200 points and the EGL surface settles at 2640x1200 after immersive fullscreen
(`surface_generation` 1 → 2). Nothing in either log shows a wrong rotation, a wrong viewport or a
wrong letterbox.

---

## 2. What the logs prove about the repair series

| Phase | Claim | Device evidence |
| --- | --- | --- |
| RAW 01 | Surface dimensions are cached at frame boundaries, not queried per draw | `surface refreshes=2 egl_queries=2` over **224 presents** and **51,363 draws** |
| RAW 02 | Depth attachments are keyed by the target size, and targets are not refused | `refused:0` (the earlier capture recorded 10,657 render-target refusals); `depth renderbuffers live=2 created=2 reused=2`; the 800x600 back buffer and a 512x512 custom target each got storage of their own (`depth-storage 800x600`, `depth-storage 512x512`), both complete with stencil |
| RAW 03 | Rotation is applied once | `display_rotation=90 surface_rotation=0 rotation_applies=1`, and the presented content matches the logical aspect with no transposed geometry |
| RAW 04 | `-xres auto -yres auto` reaches the engine and resolves to the panel | Session A drew at **2640x1200**, the panel's own size, not 800x600 |
| RAW 04 | An explicit size is honoured exactly | Session B drew at 800x600 into a 2640x1200 surface, letterboxed 1600x1200 at x=520 |
| RAW 05 | The session summary reports what happened | the five `GLES session` lines, with no derived frame rate |

These are the first device confirmations in the series. They confirm the **mechanics**; they say
nothing about whether the picture looks right.

---

## 3. What the logs do not show

- No GL error, no refused draw, no incomplete framebuffer, no shader refusal (`programs built=28
  refused=0`), no context loss, no surface invalidation (`invalidations=0`).
- No crash: the launcher recorded `PAUSED`/`EXITED`, never a fault, and the start-up record ends
  with a passing `GRAPHICS_PROBE`.

## 4. Performance: what the numbers do and do not say

Session B: 224 presents, 51,363 draws, `cpu=21551.8 ms before the swap`, `swap=354.0 ms`.

- The swap costs **1.6 ms per present**, so the GPU and the compositor are not the limit: the frame
  is **CPU-bound**.
- The CPU span is ~96 ms per present — and that is at **800x600**, a quarter of Session A's pixels.
  A resolution that low still costing 96 ms rules out fill rate, resolution and the presenter as the
  cause, and rules out "lower the render size" as a remedy.
- 96 ms across 229 draws per frame cannot be draw submission: the state cache and the program memo
  are working (`state` calls suppressed, `cache 51335/51363 lookups answered`, 28 misses in the
  whole session), and the per-draw path does two constant-buffer updates and a handful of cached
  setters.
- The average cannot separate a slow loop from one expensive load. The session included start-up,
  archive mount and model-cache validation (`MODEL_CRC_TOTAL … ms=411.7`), so part of the 21.5 s may
  be loading that happened inside frames.

**Conclusion: the GLES layer is not the bottleneck in these sessions, and no change to it would
have moved that number.** What is missing is the measurement that separates the two cases, and it
could not be taken on the device — see §5.

---

## 5. Why the profiler could not be used on the device

`ZH_GLES_PROFILE` is read from the process environment. Android gives a player no way to set one,
and `NativeActivity` set only `ZH_GLES_DIAGNOSTICS` (from a launch extra). So the profiler — the one
thing that names where a window's time went — could only ever run on a desktop. That is why neither
capture contains a `GLES perf:` line.

---

## 6. Changes in this phase

1. **`NativeActivity`**: `--ez gles_profile true` now sets `ZH_GLES_PROFILE=1` for that launch and
   unsets it otherwise, exactly as `--ez gles_diagnostics true` already did for the diagnostic
   record. A normal play session is unaffected.

   ```
   adb shell am start -n com.ports.zerohourreforged/.NativeActivity --ez gles_profile true
   ```

2. **`GlesProfiler::Write_Frame_Times`** and one new shutdown line: the last frames' own
   `cpu+swap` spans as a count, median, p95, worst and a count over 50 ms. The existing total stays
   as it was; the new line answers the question the total cannot, and derives no frame rate.

   ```
   GlesDevice9: GLES session frame times: samples=224 median=… p95=… worst=… ms, over 50 ms: N
     (per-frame cpu+swap spans of the last frames; not GPU time, not a frame rate)
   ```

   It is filled whether or not the profiler is on, so an ordinary play log now answers it.

3. **`gles_profiler_test`**: the distribution is checked on the host — an empty session, 99 frames
   at 10 ms and one at 400 ms, so the median, p95, worst and the 50 ms count are each asserted.

---

## 7. Verification

| Item | Status | Evidence |
| --- | --- | --- |
| `Write_Frame_Times` and its host test | **CI_VERIFIED** | `run_gles_profiler_test.sh` compiles with `-Werror` and reports `OK 44 checks passed` in both workflows |
| `NativeActivity` `gles_profile` extra | **CI_VERIFIED** (compiles, APK packages) | GLES run `47012578430`, Vulkan run `47012578388` (attempt 2), commit `51d9b00` |
| The new session line on a phone | **BLOCKED** | needs one more capture |
| The profiler's phase report on a phone | **BLOCKED** | needs `--ez gles_profile true` |

Both workflows are green at `51d9b00`. The Vulkan job failed once on attempt 1 in
`:app:testReleaseUnitTest` — 119 Robolectric tests, every one at `MavenArtifactFetcher.java:129`
with `java.io.IOException` from `HttpURLConnection`, i.e. the runner could not fetch Robolectric's
android-all artifact. Re-running the failed jobs passed without any change; it is an infrastructure
flake, not this change.

The change touches no rendering path: a diagnostics field, one log line, one launch extra and one
host test.
