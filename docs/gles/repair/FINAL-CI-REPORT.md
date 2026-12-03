# FINAL CI REPORT — GLES repair series, RAW 06

Task identifier: **RAW 06 — Final GLES Validation, GitHub Actions Build and CI Failure Resolution**
Branch: `Kilo/dist-code-link-fix`
Repository: `redaf12-Decode/Generals-Reforged-Android`
Verified build commit: **`17ff484a4abcd2c071ce8ff2c20cf4ad474f90b8`**

Status vocabulary: `AUDITED`, `IMPLEMENTED_NOT_TESTED`, `STATICALLY_REVIEWED`, `CI_VERIFIED`,
`DEVICE_VERIFIED`, `BLOCKED`, `NOT_SUPPORTED_IN_AGENT_ENVIRONMENT`. `FIXED` and `VERIFIED` are not
used without evidence.

---

## 1. What this report covers

This is the only phase in which builds and tests were allowed to run, and every build and test ran
through GitHub Actions. Nothing was compiled, built, packaged or executed on the agent's machine;
no emulator and no device were used; no local APK exists and none is cited.

**A green workflow proves the source compiles, the configured host tests pass, the native library
has the dependencies the job asserts, and the APK packages. It does not prove anything about
rendering on a phone.** §9 lists what is still waiting for a device.

---

## 2. Commits

| Commit | Subject | Phase |
| --- | --- | --- |
| `71dc535` | `docs(gles): establish repair baseline and safety contract` | RAW 00 |
| `f4d0b44` | `fix(gles): cache surface dimensions at frame boundaries` | RAW 01 |
| `0655e12` | `fix(gles): key depth attachments by target size` | RAW 02 |
| `d86ac89` | `fix(gles): synchronize Android and GLES orientation` | RAW 03 |
| `3cde3fd` | `fix(gles): negotiate the render size from the launcher` | RAW 04 |
| `9672b61` | `docs(gles): consolidate repair diagnostics and evidence` | RAW 05 |
| `17ff484` | `fix(tests): expect the launcher's automatic render size in the argument list` | RAW 06 (CI correction) |

All seven were preserved from their phases and pushed as one fast-forward from `2fbec13`
(`2fbec13..9672b61`), then `9672b61..17ff484`. No force-push, no reset, no rewritten history.

The report itself is committed after `17ff484` in a documentation-only commit. It changes no
source, CMake, workflow or test, so the verified source commit remains `17ff484`; the workflows
re-run on the report commit as they do on every push, and those runs are in the Actions history.

---

## 3. Workflow runs

| Workflow | Run | Commit | Result |
| --- | --- | --- | --- |
| **Build Android APK (native GLES)** | [`47002556184`](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/47002556184) | `17ff484` | **success** |
| **Build Android APK** (Vulkan) | [`47002556081`](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/47002556081) | `17ff484` | **success** |
| Build Android APK (native GLES) — earlier push | [`46999951150`](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/46999951150) | `9672b61` | success |
| Build Android APK (Vulkan) — earlier push | [`46999951148`](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/46999951148) | `9672b61` | **failure** (see §7) |

Both workflows trigger on push to this branch and were not modified in this series: `git diff
--stat origin/Kilo/dist-code-link-fix..HEAD -- .github` is empty for the whole repair.
`android-ci.yml` (push to `main`/`develop` only) and `android-test-build.yml` (dispatch only) did
not run and are not evidence for this branch.

Job durations at `17ff484`: GLES 20 min 31 s (build step 14 min 7 s, ccache-warm); Vulkan 19 min 9 s.

---

## 4. GLES build — what the job proved

Job `Configure, Build and Package GLES (arm64-v8a)`, 19 substantive steps, all `success`.

### 4.1 Configuration

```
-- Renderer backend: GLES (native OpenGL ES; SDL_GPU/Vulkan source excluded)
-- SDL backend: SDL_GPU=OFF SDL_VULKAN=OFF SDL_OPENGLES=ON
--   SDL_OPENGLES                (Wanted: ON): ON
--   SDL_VULKAN                  (Wanted: OFF): OFF
```

The job itself asserts both lines (`grep -q`), so the workflow fails if the configuration drifts.

### 4.2 Architecture host tests

`run_gles_architecture_test.sh`:

```
OK gles_backend has no SDL_GPU/Vulkan source and does not link posixd3d9
OK the shared front end compiles its SDL_GPU bodies out under ZH_RENDERER_GLES_ONLY
OK no Gles* file names SDL_GPU objects
OK the GLES shader compiler keeps its compilers and excludes SDL_GPU/Vulkan objects
OK GlesContext requests an OpenGL ES context
OK the build script and launcher carry the backend choice
OK renderer capability is compile-time, checked before the window, and packaged as identity
OK graphics backend capability test
OK both SDL activities share the JNI contract and the probe reaches GRAPHICS_PROBE safely
OK the native build commit, ELF build ID and packaged library are independently verified
```

### 4.3 GLES host tests (both steps)

```
OK 303 checks passed across 12 GLES validation scenes
OK 24 scene programs compiled as GLSL ES 3.10
OK diagnostic integration points are present
OK depth attachments are keyed by the target size
OK flat-shading, dither and engine-vertex integration points are present
OK 126 checks passed
OK 14 programs compiled
OK 149 checks passed
OK 128 checks passed
OK 71 GLES surface checks
OK the four orientations and the rotated viewport/scissor rules
OK the source pins the EGL format, display orientation, rotation and Present guards
OK GLES surface source checks
OK 93 checks passed
OK 23 checks passed
OK 73 checks passed
OK 113 checks passed
OK constant, streaming, flat-index and full/rect clear source checks
OK 20 checks passed
OK 36 checks passed
OK 78 checks passed
OK 41 checks passed
OK 76 checks passed
```

These are the suite's existing tests, including the depth-key pins from RAW 02 and the orientation
pins from RAW 03. None was removed, skipped or relaxed for this phase.

### 4.4 ELF validation

`Tools/android-verify-gles-elf.sh`, run once against the built library and again against the
packaged APK:

```
GLES-ELF OK: AArch64 ELF (AArch64)
GLES-ELF NEEDED: libEGL.so libGLESv1_CM.so libGLESv2.so libGLESv3.so libandroid.so
                libc++_shared.so libc.so libdl.so liblog.so libm.so libmediandk.so libz.so
GLES-ELF OK: NEEDED libGLESv3.so
GLES-ELF OK: NEEDED libEGL.so
GLES-ELF OK: libgenerals.so has no libvulkan.so dependency
GLES-ELF OK: libgenerals.so has no DXVK/ANGLE/adrenotools dependency
GLES-ELF OK: libgenerals.so defines no SDL_GPU device/shader entry point
GLES-ELF OK: no SdlGpuFrame/SdlProgramCache/SdlPipelineCache/SdlResourceMirrors in gles_backend
GLES-ELF OK: GlesDevice9 is in gles_backend
GLES-ELF OK: GlesContext is in gles_backend
GLES-ELF OK: gles_backend contains no SDL_GPU shader-object path
```

The job also greps the built library for `${GITHUB_SHA}` and requires an ELF Build ID, so the
artifact provably belongs to `17ff484`.

### 4.5 APK

| Item | Value |
| --- | --- |
| File | `artifacts/ZeroHourReforged.apk` |
| Artifact | `zerohour-gles-arm64-v8a` |
| Size | 85,636,591 bytes |
| SHA-256 | `44a927c923fc7e2a3a2c5d4b064c615a82e00ea812d0f630b5d7bf9b88bd534f` |
| Symbols artifact | `zerohour-gles-unstripped-libgenerals` (93,670,554 bytes, sha256 `2bf49455…fbb2`) |
| Identity | `backend=gles`, `commit=17ff484a…`, ELF build id present, `build_sha256` and `packaged_sha256` both 64 hex |
| `unzip -t` | `No errors detected in compressed data` |

The APK's `assets/renderer-identity.txt` is compared with the freshly built `libgenerals.so`'s
SHA-256 by the job, so the packaged library is the one this commit built.

---

## 5. Vulkan build — regression check

Job `Configure, Build and Package (arm64-v8a)` at `17ff484`: all steps `success`, including the
storage host tests, every GLES host test, the Vulkan probe test, APK packaging, offline dependency
resolution and the APK/ABI/runtime-dependency validation.

| Item | Value |
| --- | --- |
| Artifact | `ZeroHourReforged-arm64-v8a`, 85,923,895 bytes, sha256 `3c4127b2839487d53981efe85223e511ffba1c8c9f078ab1fff59c760616e265` |
| Validation report | `Android-build-validation-report` (1,365 bytes) |
| Build logs | `Android-build-logs` (515,889 bytes) |

No Vulkan source, CMake option or workflow was changed by this series; the workflow built the
existing Vulkan configuration unmodified.

---

## 6. Pre-CI review

- Branch confirmed: `Kilo/dist-code-link-fix`; remote `redaf12-Decode/Generals-Reforged-Android`.
- RAW 00–05 complete; six commits present and unpushed at the time of review.
- Cumulative diff: 31 files, 9 added (headers, tests, runners), 13 modified, 7 documentation files
  added; **no deletions, no renames, no `.github` change**.
- No assets, maps, BIG archives, scripts or shaders touched; no Vulkan file touched; no `SdlGpu*`
  include in any `Gles*` file; `CMakeLists.txt` gained test targets only.
- Repair documentation complete: `REPAIR-STATUS.md` plus `RAW-00` … `RAW-05`, each with an
  eleven-item phase record.

---

## 7. CI failures and corrections

### 7.1 The failure

Run [`46999951148`](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/runs/46999951148)
(Build Android APK, Vulkan), commit `9672b61`, job `Configure, Build and Package (arm64-v8a)`,
step **14 "Run the Android storage host tests"**:

```
== LaunchArguments: -root and -generals
  FAIL the Zero Hour folder and the base game are four arguments  [[-root, /games/Zero Hour, -generals, /games/Generals, -xres, auto, -yres, auto]]
  FAIL an explicit -root in the extras wins  [[-root, /explicit, -xres, auto, -yres, auto]]
```

**Cause.** Two expectations in `GeneralsMD/Code/Tests/android-storage/StorageTests.java` still
described the pre-RAW-04 argument list. RAW 04 made the launcher always append
`-xres auto -yres auto`, and updated most of the Java test with it, but these two cases asserted the
old lengths (`2` and `4`). The failure is in the test's expectations, not in the launcher: the
observed argument lists are the documented RAW 04 contract.

**Correction.** `17ff484` updates the two expectations to the contract and makes them stricter:
the folder arguments must still be the first four, the automatic pair must follow them, and a
`-root` given in the developer extras must appear exactly once (`Collections.frequency == 1`).
No product code changed; no test was removed, skipped or weakened.

### 7.2 The re-run

Both workflows were re-run on `17ff484`: GLES `47002556184` success, Vulkan `47002556081` success,
with the storage step green (`14. Run the Android storage host tests [completed/success]`).

---

## 8. Gaps this phase did not close

1. **Two host-test runners are not wired into the GLES workflow.**
   `Tests/run_gles_surface_cache_test.sh` (RAW 01) and `Tests/run_gles_orientation_test.sh`
   (RAW 03) exist, and their targets are registered in `CMakeLists.txt`
   (`gles_surface_cache_selfcheck`, `gles_orientation_selfcheck`), but
   `build-android-gles.yml` runs a fixed list of `run_gles_*.sh` scripts that does not include
   them. `test_resolution_request` (RAW 04) is likewise a CMake/ctest target that the Android job
   does not run. The headers they guard (`GlesSurfaceCache.h`, `GlesViewport.h`,
   `ResolutionRequest.h`) **are** compiled by the Android build, so a break in the code they test
   would fail the build; what is unexercised is the test bodies themselves.
   Adding them is a change to an existing workflow, which this phase's rules forbid without a
   demonstrated CI defect, so it was not done. Recommended follow-up: add three lines to the
   "Run the remaining GLES host tests" step.
2. **The `GLES_DIAGNOSTICS`/session lines were not observed on a device.** CI compiles and pins
   them; it cannot show what they print.
3. **Device-only behaviour** (§9).

---

## 9. Awaiting physical-device verification

A green build says nothing about any of these. Each is `BLOCKED` on a device:

- Correct screen orientation on the user's phone (the RAW 03 rotation decision and the present UVs).
- Correct visual rendering of UI elements, water, projected shadows and the letterbox.
- Adreno GPU performance and real gameplay frame rate (the RAW 01 cache's effect on frame time).
- Absence of visual artifacts, including the depth-attachment change of RAW 02.
- Correct touch positioning on the physical device, including the `SurfaceRotation != 0` case that
  R11 records as deliberately unchanged.
- The corrected diagnostics: `depth_renderbuffer`, `present_src`/`present_dst`, the `GLES session`
  summary, and the `NativeActivity`/`GlesDevice9` orientation lines read side by side.

Suggested first device run: `ZH_GLES_PROFILE=1 ZH_GLES_DIAGNOSTICS=1`, one capture, and read
`GlesDevice9: surface …`, `GlesDevice9: backend=OpenGL ES frame_target …` and the `GLES session …`
block against §9's questions.

---

## 10. Not supported in the agent environment

- No local build, test execution, emulator or device — by the phase rules, and CI is the only
  executor.
- No JDK on the agent host, so the Java storage tests could only be run by CI (which is where the
  failure in §7 surfaced).
- No visual inspection of a running game.

---

## 11. Verdict

| Condition | Result |
| --- | --- |
| All repair phases documented | yes — `REPAIR-STATUS.md`, `RAW-00` … `RAW-05`, this report |
| Final source diff has no unintended modifications | yes — 31 files, no deletions, no `.github` change |
| GLES configuration correctly selected | yes — asserted by the job (`Renderer backend: GLES`, `SDL_GPU=OFF SDL_VULKAN=OFF SDL_OPENGLES=ON`) |
| Native GLES compilation succeeds | yes — `libgenerals.so` built at `17ff484` |
| Required CI host tests pass | yes — every test the workflows run is green |
| APK packaging succeeds | yes — verified, identity-bound to `17ff484` |
| Existing Vulkan configuration intact | yes — Vulkan workflow green on the same commit |
| Remaining device-only issues explicitly reported | yes — §8, §9 |

**CI status: `CI_VERIFIED` at `17ff484`.** **Device status: `BLOCKED`** — nothing in this report
is device verification.
