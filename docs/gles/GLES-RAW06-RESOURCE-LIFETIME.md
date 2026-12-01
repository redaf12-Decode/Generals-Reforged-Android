# GLES: a resource's GPU copy, and the lifetime that says whose it is

RAW 06. One defect, in two layers, with the code path that caused it and the host test that now holds
it down. Nothing here changes what the renderer draws: the resources, the formats, the programs and the
state cache keep their meanings. What changes is *when* a GL object is released, and *which* record a
release is allowed to touch.

## 1. Files changed

| File | Change |
| --- | --- |
| `PosixResources9.h` | `PosixResourceLifetime` (a number no resource shares); `PosixResourceListener` and its register/unregister calls; `lifetime()`/`containerLifetime()` on every resource; `container()` beside `image()`; the level surface's constructor takes its texture's lifetime |
| `PosixResources9.cpp` | The lifetime clock, the listener registry, and one notification per destroyed resource: identity, type, lifetime. A level surface announces its *texture*, which is what owns its GL objects; the old `posixResourceDestroyed` hook keeps its old meaning and its old callers |
| `GlesResources.h` | `Gles_Owner` (identity + lifetime) replaces the raw owner pointer in every cache record; `Gles_Owner_Of`; `Mark_Referenced`; the deferred queue bound (`MAXIMUM_DEFERRED`) |
| `GlesResources.cpp` | A record is matched on identity *and* lifetime; `Chain`/`Buffer`/`Blit_Target` drop a record whose owner is a dead resource before adopting the address; `Collect_Dead` releases images, buffers and draw targets by lifetime |
| `GlesState.h` / `.cpp` | Sampler objects: one per combination of filters and wrap modes, shared by every unit that asks for it (see §4); `Texture_Object_Parameters`; `Clear_Sampler`; `Release_Samplers`; `ForgetSampler` |
| `GlesApi.h` / `.cpp` | `GenSamplers`, `DeleteSamplers`, `BindSampler`, `SamplerParameteri` as required entry points (core in GLES 3.0, and the renderer asks for 3.1) |
| `GlesDevice9.cpp` | Buffers and blit targets pass their owner; the samplers are released with the context; an empty stage is recorded with no name so phase B clears its unit |
| `Tests/gles_resource_lifetime_test.cpp` + runner *(new)* | The allocator reuses the address; the live resource keeps its GL name and the dead one's is released once |
| `Tests/gles_texture_levels_test.cpp`, `gles_stage_bindings_test.cpp`, `gles_state_test.cpp` | Their assertions follow the new rules (an address is not a resource; an empty stage is cleared; the filters are sampler state) |
| `.github/workflows/build-android.yml` | One more host test step |

## 2. Root cause

### 2.1 An address is not a resource

`PosixTexture9::~PosixTexture9` called `posixResourceDestroyed(this)`, and the GLES side recorded that
pointer in a queue it drained once per frame. A GL texture was released by looking the *pointer* up in
a map keyed by the owner pointer.

The allocator hands the same address out again. So, in one frame:

```
frame N     texture A at 0x1000 → GL texture 42;  A released → queue [0x1000]
frame N     texture B at 0x1000 → chain finds "0x1000 holds GL texture 42" and reuses it
frame N+1   Collect_Dead sees 0x1000 and releases GL texture 42 — which is B's
```

Two failures follow from one mistake: the dead resource's name is either leaked (when the lookup no
longer matches) or the living resource's name is deleted under a draw that is still reading it (when it
does). Neither is visible in a log; the second is a wrong picture, or a driver error, on a phone. The
whole chain had the same property — texture records, buffer records, blit framebuffers and draw targets
were all keyed by a pointer that outlives nothing.

### 2.2 The fix: a lifetime, carried by the notification

Every `Posix*9` resource takes a number from `posixResourceNextLifetime()` when it is constructed, and
can never receive it again. The notification carries the resource's identity, its type and that
lifetime; every GLES record is keyed on `(identity, lifetime)`. An address that has been handed out
again is therefore a *different* record, and a release can only ever match the resource that died.

`GlesResources` registers as a `PosixResourceListener` instead of installing the single hook, so the SDL
mirror's hook keeps working and installing one consumer cannot disable the other. Unregistering waits
for a delivery in flight, which is what makes the destructor safe while another thread is dropping a
resource.

A record whose owner is gone is dropped before the address is adopted:

* `Chain` — a texture at a dead owner's address gets a new GL name, and the dead one is released now;
* `Buffer` — the same, per storage member;
* `Blit_Target` — a framebuffer that attaches a dead texture is not returned for a live image.

### 2.3 What is still deferred, and why

Deleting a GL object is still done on the render thread, at `Collect_Dead`, because the drop that
announces a resource happens on whichever thread released the last reference. The queue is bounded
(`MAXIMUM_DEFERRED`), and a queue that fills up counts the drop and says so on stderr instead of
growing without limit. `Release_All` empties it along with the records: the notifications describe
names from the context that is going away.

## 3. Sampler state, which was the other half of the texture fix

`TextureParameters` applied the four stage parameters to the *texture object*. D3D9's sampler state is
per stage and per texture independently, so two stages of one draw asking for different filters of the
same texture could not both be honoured: the second stage's parameters won, for both.

The filters and wrap modes are now sampler objects — core in GLES 3.0 — one per combination, made on
first use, shared by every unit that asks for the same combination and bound per unit. The texture
object keeps its own four parameters (`Texture_Object_Parameters`), which is what it samples with when
no sampler is bound, and a stage the draw leaves empty clears its unit (`Clear_Sampler`) rather than
sampling the previous draw's texture through the previous draw's sampler.

## 4. Tests

All on the host, all run by `Build Android APK` before the APK is packaged.

| Test | Checks | What it holds down |
| --- | --- | --- |
| `run_gles_resource_lifetime_test.sh` *(new)* | 20 | the allocator really does reuse the address (asserted, not assumed); the live texture keeps its GL name and the dead one's is released exactly once; three deaths between frames release three names; a texture no draw used releases nothing; the same for vertex buffers; a destroyed cache is never called back |
| `run_gles_texture_levels_test.sh` | 25 | per-level mip invalidation, unchanged, plus "each name is released once" for the frame that collects several |
| `run_gles_state_test.sh` | 59 | one sampler per combination, four parameters set once, bound once per unit; a second combination makes a second sampler; two stages of one texture get different samplers; `Clear_Sampler`; `Release_Samplers`; the texture object's own parameters |
| `run_gles_stage_bindings_test.sh` | 23 | the two phases, and an empty stage clearing its unit instead of leaving the previous draw's texture |

Existing suites, unchanged and passing: program cache, texture coordinates (81), texture storage (94),
draw-path cost (78), milestones (41), 2D probe (61), profiler (36), Vulkan probe, Android storage.

## 5. CI

`Build Android APK`, run
[46559474565](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/46559474565)
on `Kilo/dist-code-link-fix`, commit `821d770`: **success** — the arm64-v8a native library compiled
(including `GlesDevice9.cpp`, which no host test compiles), `libgpuinfo.so` packaged and its ELF
dependencies verified, every host suite below, APK packaged and its manifest/ABI validated.

The first run of this commit failed before any test of this work ran: Robolectric's own
`android-all` jar could not be downloaded (`MavenArtifactFetcher` → `HttpURLConnection` → `IOException`),
so nine Android JVM suites, including ones untouched here, failed. The re-run of the same commit was
green. Nothing in this change caused it, and nothing was changed to work around it.

What the green run printed:

```
Run the GLES state host tests                 OK 59 checks passed
Run the GLES program cache host tests         OK 80 checks passed
Run the GLES texture-coordinate host tests    OK 81 checks passed / OK 7 programs compiled
Run the GLES texture storage host tests       OK 94 checks passed
Run the GLES texture-unit binding tests       OK 23 checks passed
Run the GLES mip-level host tests             OK 25 checks passed
Run the GLES resource-lifetime host tests     OK 20 checks passed
Run the GLES profiler host tests              OK 36 checks passed
Run the GLES draw-path cost tests             OK 78 checks passed
Run the first-frame milestone host tests      OK 41 checks passed
Run the 2D probe host tests                   OK 61 checks passed
Run the Vulkan probe host tests               Vulkan probe checks OK: the parser, the JNI contract and the packaging are consistent
[verify-libs] ok: libgpuinfo.so (3 dependencies, 16 undefined symbols)
```

The new step runs before the APK is packaged, so a regression in it fails the build rather than
shipping.

## 6. What a green build does not say

1. **No device or emulator ran this.** A green run is a compiled library, a set of host tests and a
   packaged APK. It is not a frame on a screen, and nothing here claims the renderer is validated on
   Adreno or Mali.
2. **Sampler behaviour on a real driver.** The call sequence is asserted; what an Adreno 810 samples
   when a sampler object overrides a texture's own parameters is the driver's answer.
3. **The deferred release under load.** Releasing a GL name whose draw is still queued is legal in GL;
   how a given Android driver schedules it is not something a host test can show.
4. **The leak this changes.** The old code could leak a dead texture's GL name when its address was not
   reused before the next frame. That is fixed by construction (every notification is released), but a
   device's `glDeleteTextures` traffic is the only proof of when it happens.
