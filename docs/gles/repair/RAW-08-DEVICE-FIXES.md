# RAW 08 — The third session: what the numbers say, and the two fixes they support

Source: `generals-logs(1).zip` — `launcher.log`, `generals-stderr.log`, `crash.log`, build
`cb170514c27671a2fcd8721e61905a1e48a945f9`, Adreno 810, GLES 3.2, `resolution=auto`.

Status: the two defects in §3 and §4 are **STATICALLY_REVIEWED** from source plus this capture, and
the code that addresses them is **CI_VERIFIED** — both workflows green at `ead7b0e` (GLES run
`47019852084`, Vulkan run `47019852097`). Nothing here is **DEVICE_VERIFIED**: the picture and the
frame time on a phone are still unmeasured.

---

## 1. The session

| | Value |
| --- | --- |
| Engine loop | 03:45:57 → 03:47:50, **113 s** (`MAIN_LOOP … 113010 ms`) |
| Presents | **235** |
| Draws requested / submitted / refused | 129,779 / 129,779 / **0** |
| Draws per present | **552** |
| Shader programs built / refused | 22 / 0 |
| Surface refreshes / EGL queries | 2 / 2 |
| Framebuffer binds | 359 |
| Depth renderbuffers created / reused / live at exit | 1 / 0 / 0 |
| CPU in frame before the swap | **105,103.2 ms** over 235 presents |
| Swap | **175.9 ms** over 235 presents (0.75 ms each) |
| Logical back buffer | 2640x1200 (the panel) |
| EGL drawable | 2390x1077 at generation 1, 2640x1200 at generation 2 |
| Depth surface | **2640x1200, `format=0x50` — D3DFMT_D16** |
| Default framebuffer | `r8g8b8a8` |

Two things follow immediately.

- 105 s of CPU inside the frame out of 113 s of session, with a 0.75 ms swap. The frame is where the
  time goes, and the GPU is not waiting at the swap.
- The game ran at **~2 presents a second**. That is a measurement of this session, not a frame-rate
  benchmark; the session includes the player's pause time and menu screens.

---

## 2. The per-draw cost, and why it is not the draw's own work

The same counters exist for the 800x600 session in `RAW-07-DEVICE-EVIDENCE.md`:

| | 800x600 session | this session |
| --- | --- | --- |
| Draws | 51,363 | 129,779 |
| Presents | 224 | 235 |
| Draws per present | 229 | 552 |
| CPU in frame | 21,551 ms | 105,103 ms |
| Cost per draw | **0.42 ms** | **0.81 ms** |
| Pixels | 0.48 MP | 3.17 MP |

A fixed per-draw cost would give the same number in both columns; a fixed per-pixel cost would give
the same cost per megapixel. Neither holds, but a two-term fit does, closely:

```
cost ≈ 0.20 ms per draw + 107 ms per megapixel
```

A 0.20 ms CPU cost for issuing one draw call, and an effective fill rate of 9 megapixels a second,
are both one to two orders of magnitude away from what an Adreno 810 does. Both terms moving with
the same thing — the GPU's queue — is the signature of the CPU being made to wait for the GPU, not
of either term being real work.

### 2.1 What made it wait

Every upload was bracketed by `glGetError`, twice:

| Call site | Per draw |
| --- | --- |
| `GlesDevice9::Upload_Constants` → `Drain_Gpu_Errors`, then `Upload_Error` | 2 |
| `GlesResources::Buffer` (vertex stream) → same pair | 2 |
| `GlesResources::Buffer` (index buffer) → same pair | 2 |

`glGetError` is a query against the command stream, not a register read. A tiled driver answers it
by waiting for the commands already queued, which is why the measured cost tracked the GPU's work
per draw rather than the draw's own CPU work. 129,779 draws × 4–6 queries is roughly half a
million pipeline queries in one session.

The device path already made this trade for draw errors — `Check_Gpu_Error` checks the first eight
draws and presents and then stops, with the reason written in the code ("a release frame does not
pay for a sync point"). The upload path had not adopted it.

---

## 3. Fix one: the upload checks are bounded

`GlesResources::Drain_Gpu_Errors` and `GlesResources::Upload_Error` now answer without touching the
driver once 512 uploads have been checked. 512 is about the first hundred draws: long enough for a
stride, format, size or alignment the driver refuses to be named, which is when it fails. After
that the check is opt-in with `ZH_GLES_UPLOAD_ERRORS=1`, and `ZH_GLES_GPU_ERRORS` or
`ZH_GLES_DIAGNOSTICS` still enable it as before.

What this does not do: it does not make the drawing cheaper, it does not change any GL call that
produces the picture, and it does not remove the counters. A driver that refuses a texture for
memory after the first 512 uploads would now be reported as a black texture rather than a refused
draw.

---

## 4. Fix two: the panel's own size was not a mode the engine could find

The engine picks its depth format from the display-mode list:

1. `DX8Wrapper::Set_Render_Device` → `Find_Color_And_Z_Mode(width, height, bitdepth, …)`.
2. `Find_Color_Mode` enumerates the adapter's modes and requires an **exact** width and height match.
3. On a match, `Find_Z_Mode` tries `D24S8` first and the game gets a 24-bit depth buffer.
4. On no match, `AutoDepthStencilFormat` stays `D3DFMT_UNKNOWN` and the fallback at
   `dx8wrapper.cpp:1676` takes `D32` for a 32-bit game and **`D16` for a 16-bit one**.

The adapter (`PosixDirect3D9::GetAdapterModeCount` / `EnumAdapterModes`) enumerated a fixed list
whose largest entry is 2560x1440. The panel is 2640x1200 — not in the list, and no mode is large
enough — so step 2 failed, step 4 ran, and this capture shows the result:

```
GlesResources: depth surface … target 2640x1200 depth-surface-image 2640x1200 format=0x50
```

`0x50` is `D3DFMT_D16`. The 800x600 session shows `0x4b` — `D3DFMT_D24S8` — because 800x600 *is* in
the list. The same build therefore ran a 24-bit depth buffer at a size that was listed and a 16-bit
one at the panel's own size. A 16-bit depth buffer over Zero Hour's depth range is what makes
terrain decals, roads and the water plane z-fight.

`GetAdapterModeCount` and `EnumAdapterModes` now append the display's own mode, in both
orientations (the app can start before Android has applied the landscape lock), after the fixed
list. A 2640x1200 request is then found, `Find_Z_Mode` runs, and the depth format is `D24S8`.

What this does not do: it does not change the back-buffer size, the viewport, the letterbox or the
present. It changes which depth format the engine asks for at sizes that were previously not in the
list.

---

## 5. What this capture does not explain

| Question | Why it is open |
| --- | --- |
| Is the remaining frame time CPU or GPU? | The 0.75 ms swap says the present does not wait; it does not say where the 105 s went. The phase timers in `GlesProfiler` answer this, and the build that carries them is not the build this capture came from. |
| Are water and terrain wrong because of the depth format, or something else? | `D16` is a proven difference from the working 800x600 session and a known cause of z-fighting, but no capture shows what the picture looked like. |
| Is the image "magnified"? | At `resolution=auto` the frame is drawn at 2640x1200 into a 2640x1200 surface — 1:1, no scale. Generation 1, before immersive fullscreen settles, is the only place the log shows a scale (2640x1200 drawn, 2369x1077 presented). |
| Is the surface `2390x1077` at generation 1 a bug? | It is the window manager's size before fullscreen settles; the device already follows the drawable (`surface refreshes=2`) and the picture is correct at generation 2. |

---

## 6. What to capture next

The build that carries `--ez gles_profile true` and the frame-time distribution is the one after
this commit. One capture is enough to close §5's first two rows:

```
adb logcat -c
adb shell am force-stop com.ports.zerohourreforged
adb shell am start -n com.ports.zerohourreforged/.LauncherActivity
adb shell am start -n com.ports.zerohourreforged/.NativeActivity \
    --ez gles_profile true
# play for a minute, leave the game
adb logcat -d > gles.txt
```

The shutdown line prints `median/p95/worst` frame times and the `>50 ms` count, and the profiler
windows print CPU, swap, draws, state changes, uploads and shader lookups for each window, ending in
a verdict line naming the largest term.
