# RAW 10 — GLES integration and regression validation

**Status:** native arm64-v8a GLES build, APK packaging, complete host suite and Vulkan
regression build all pass on the host.  No physical Android device was attached, so the
hardware-only items remain class F.

**Build commit:** `054d3b98d6ac637c7ac908952f83eaa39f7c07c2`
**Validation date:** 2026-12-04
**Backend:** `ANDROID_RENDERER_BACKEND=GLES`, `SDL_GPU=OFF`, `SDL_VULKAN=OFF`,
`SDL_OPENGLES=ON`
**NDK:** 27.2.12479018 (r27c)
**SDK:** platform 34, build-tools 34.0.0
**ABI:** arm64-v8a
**Package:** `com.ports.zerohourreforged`, minSdk/targetSdk 34

This phase changes no renderer source.  It makes the existing GLES backend and the existing
D3D9-compatible front end prove their integration, then records the result.  The Vulkan
backend is deliberately kept as the default and is built separately as the regression control.

## 1. What was added

| Change | Purpose |
|---|---|
| `GeneralsMD/Code/Tests/run_gles_suite.sh` | Runs every `run_gles_*_test.sh`; a missing `glslangValidator` or `spirv-cross` is a failure, not a skip. |
| `GeneralsMD/Code/Tests/run_gles_integration_test.sh` | Checks the CMake source list, target selection, link libraries, verifier contents and workflow separation before a long native build. |
| `.github/workflows/build-android-gles.yml` | Replaces three partial host-test steps with the complete suite; adds shader-tool versions, APK identity/byte checks and a validation-log artifact. |
| `Tools/android-verify-gles-elf.sh` | Adds a `gles_backend` archive scan for Vulkan/SDL_GPU entry points and `SDL_ShaderCross_`. |
| `.gitignore` | Ignores the `build-android-gles/` tree so a local build cannot be committed by accident. |

The integration test is intentionally source-level.  It does not replace the Android
ELF/APK verifier; it catches a broken target graph before a 1,600-step native build.

## 2. Dependency graph

`gles_backend` is the only renderer archive for this build.  It contains the GLES device,
the shared Direct3D 9 front end, the GLES resource and state layer, the effect fallbacks,
the water factories and the renderer identity code.  It does not contain an SDL_GPU
implementation, a Vulkan implementation or a post-processing backend.

| Layer | Objects | Linked through |
|---|---|---|
| Device / context | `GlesApi`, `GlesCapabilities`, `GlesContext`, `GlesDevice9`, `GlesDirect3D9`, `GlesDiagnostics`, `GlesMilestones`, `GlesProbe2D` | `gles_backend` |
| Shader pipeline | `GlesProgramKey`, `GlesProgramText`, `GlesShaders`, `sdl3shadercompile`, `glslang`, `SPIRV-Cross` | `gles_backend` → `sdl3shadercompile` → `glslang` / `spirv-cross-c` |
| Resources / state | `GlesResources`, `GlesTexture`, `GlesState`, `PosixResources9`, `PosixImage`, `PosixImageOps`, `PosixPixelCodec` | `gles_backend` |
| Rendering | `PosixDevice9`, `PosixDevice9Draw`, `PosixDevice9Lighting`, `PosixDevice9Resources`, `PosixD3D9Caps`, `GlesEffectStubs`, `GlesWaterFactories` | `gles_backend` |
| Presentation | `GlesDevice9` framebuffer cache, `GlesResources` depth keys, SDL EGL window | `gles_backend` → `GLESv3 EGL android log` |
| Engine integration | `W3DShaderManager`, `W3DDisplay`, `W3DScene`, `W3DView`, terrain/models/particles/water/GUI | `generals` → `d3d9_backend` → `gles_backend` |

`d3d9_backend` is an interface target: in the GLES build it selects `gles_backend`; in the
Vulkan build it selects `posixd3d9`.  No translation layer, DXVK, ANGLE or Vulkan loader is
linked into the GLES package.

## 3. Host suite

Command:

```bash
ZH_GLES_LOG_DIR="$PWD/docs/gles/validation/RAW10/host-suite" \
  bash GeneralsMD/Code/Tests/run_gles_suite.sh
```

Result:

- 21 of 21 `run_gles_*_test.sh` scripts passed.
- 310 validation checks passed across 12 GLES scenes.
- 24 scene programs compiled as GLSL ES 3.10.
- 2 engine vertex and 14 engine pixel programs were generated, compiled to SPIR-V,
  translated to GLSL ES 3.10 and compiled again.
- 17 engine programs reached the validator in total.
- The suite refuses to run without `glslangValidator` and `spirv-cross`; there is no
  silent shader-language skip.

The complete log and one log per test are in `docs/gles/validation/RAW10/host-suite/`.

## 4. Native build

Configure:

```bash
export ANDROID_HOME="$HOME/android-sdk"
export ANDROID_NDK_HOME="$HOME/android-sdk/ndk/27.2.12479018"
export ZH_SOURCE_COMMIT="$(git rev-parse HEAD)"

cmake -S GeneralsMD/Code -B build-android-gles -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-34 \
  -DANDROID_STL=c++_shared \
  -DZH_PLATFORM_ANDROID=ON \
  -DANDROID_RENDERER_BACKEND=GLES \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
```

The configure log records:

```text
-- Renderer backend: GLES (native OpenGL ES; SDL_GPU/Vulkan source excluded)
-- SDL backend: SDL_GPU=OFF SDL_VULKAN=OFF SDL_OPENGLES=ON
-- Android native build commit: 054d3b98d6ac637c7ac908952f83eaa39f7c07c2
```

Build:

```bash
cmake --build build-android-gles --target generals zh_overlay \
  --config Release --parallel 4
```

Result:

- The clean build at `dc50a0a` completed 1,633 of 1,633 steps.
- The final code commit `054d3b9` then rebuilt the two objects that embed the source
  commit and relinked: 6 of 6 steps, 0 errors.
- 0 compiler errors in both runs.
- `build-android-gles/libgenerals.so` linked as an AArch64 shared library.
- 8,676 warnings were emitted; they are the pre-existing 2003-era warning set seen in
  the Vulkan build too.  No warning was promoted to an error, and no GLES source failed.
- `zh_overlay` staged 1,164 files.

Artifacts:

| Artifact | Size | SHA-256 |
|---|---|---|
| `build-android-gles/libgenerals.so` | 299 MiB | `01b42d0f9a73481a8d412bcc1a31d21e4a91653e361a20199b6e6d67864e024f` |
| `artifacts/ZeroHourReforged.apk` | 124 MiB | `9d4cdcfac5c096abc3d4bdc18623da43f361b2c95ac3452069b16099600074a8` |

## 5. Native dependency verification

```bash
GAME_LIB=build-android-gles/libgenerals.so
GLES_ARCHIVE=build-android-gles/libgles_backend.a
SHADER_ARCHIVE=build-android-gles/libsdl3shadercompile.a
Tools/android-verify-gles-elf.sh "$GAME_LIB" artifacts/ZeroHourReforged.apk \
  "$GLES_ARCHIVE" "$SHADER_ARCHIVE"
```

Observed:

- `libgenerals.so` is AArch64.
- `DT_NEEDED` contains `libGLESv3.so` and `libEGL.so`; it does not contain
  `libvulkan.so`, `libdxvk_*`, `libd3d*`, ANGLE or adrenotools.
- The final library defines no `SDL_GPU` device/shader entry point and no Vulkan entry
  point.
- `libgles_backend.a` contains `GlesDevice9` and `GlesContext`, and no
  `SdlGpuFrame`/`SdlProgramCache`/`SdlPipelineCache`/`SdlResourceMirror` object.
- The archive has no `SDL3_Create_Shader`, `SDL_ShaderCross_`, `SDL_CreateGPU*` or
  `vkCreate*` entry point.
- `libsdl3shadercompile.a` keeps `SDL3_Compile_HLSL_To_SPIRV` and
  `SDL3_Translate_SPIRV_To_GLSL_ES`, and has no SDL_GPU shader-object path.

The full verifier output is `docs/gles/validation/RAW10/gles-elf.log` and
`docs/gles/validation/RAW10/gles-apk.log`.

## 6. APK identity and payload

Packaging command:

```bash
ANDROID_HOME="$HOME/android-sdk" \
ANDROID_NDK_HOME="$HOME/android-sdk/ndk/27.2.12479018" \
ZH_SOURCE_COMMIT="$(git rev-parse HEAD)" \
  GeneralsMD/Code/Tools/android-packages.sh \
    --build build-android-gles --config Release --out artifacts
```

The packaged identity is:

```text
backend=gles
native=zh-renderer=gles
cmake=GLES
library=libgenerals.so
commit=054d3b98d6ac637c7ac908952f83eaa39f7c07c2
elf_build_id=f1cd5c3f5906bb7976b24ac35ac93a02c39c97af
build_sha256=01b42d0f9a73481a8d412bcc1a31d21e4a91653e361a20199b6e6d67864e024f
packaged_sha256=17aea6dc87016bbea1732e9524a0beecf375a997ced2385f72c94efd790dd1fd
```

Verified from the APK itself, not only from the build tree:

- `assets/renderer-identity.txt` names GLES in all three places (`backend`, `native`,
  `cmake`).
- `lib/arm64-v8a/libgenerals.so` hashes to `packaged_sha256`.
- Its ELF build ID matches `elf_build_id`.
- The APK contains only `lib/arm64-v8a/libgenerals.so` and
  `lib/arm64-v8a/libc++_shared.so`.
- The APK contains no `libgpuinfo.so`, `libvulkan.so`, `libdxvk*`, `dxvk.conf` or
  `libmain.so`.
- `aapt2 dump badging` reports package `com.ports.zerohourreforged`, version 1.0 (1),
  minSdk/targetSdk 34, native code `arm64-v8a`.

## 7. Vulkan regression control

The same source was configured with `ANDROID_RENDERER_BACKEND=VULKAN` and built
separately.

- `posixd3d9` built from 325 of 325 steps with 0 errors.
- The full `generals` target built from 1,649 of 1,649 steps with 0 errors; the result is
  `build-android-vulkan-check/libgenerals.so` (305 MiB,
  SHA-256 `1def29e2844a0a4de97b364d4ac43e9fbabed129596e41e2b4e8627754153891`).
- The Vulkan build still selects `posixd3d9`, still compiles the `SdlGpu*` sources, and
  exports `SDL_CreateGPUDevice`; it contains no `libgles_backend.a`.
- The Vulkan configure log says `Renderer backend: VULKAN (SDL_GPU)` and
  `SDL_GPU=ON SDL_VULKAN=ON`.

This is the regression check that the shared `PosixDevice9`/`PosixDevice9Draw` changes and
the new test/CI wiring did not disturb the default backend.

## 8. Class F items — no hardware validation

These cannot be closed on this host and remain class F:

- Runtime shader compilation and link success on an Adreno/Mali driver.
- First-frame appearance, terrain/model/particle/water rendering, shadows and GUI on a
  device.
- Surface rotation, letterboxing and present/swap behaviour on a real Android surface.
- Frame time and the RAW 09 performance counters under a real GPU.
- Absence of visual artifacts from depth/stencil, blending or sampler state.

The APK is packaged and integrity-checked; installing it on a device and capturing
`logcat`, a screenshot and `ZH_GLES_DIAGNOSTICS` output is the next evidence step.

## 9. CI

`.github/workflows/build-android-gles.yml` now runs the complete suite, records the
shader-tool versions, builds and verifies the native library, packages the APK, verifies
the packaged bytes, and uploads `zerohour-gles-validation-logs` (logs plus APK and
unstripped library).

The workflow's `push` trigger covers `Kilo/dist-code-link-fix`.  If it is dispatched by
hand:

```bash
gh workflow run build-android-gles.yml --ref Kilo/dist-code-link-fix
```

## 10. Log index

All paths are under `docs/gles/validation/RAW10/`:

| File | Contents |
|---|---|
| `environment.txt` | Host, CMake, Ninja, JDK, NDK, SDK, build-tools, glslang versions |
| `cmake-configure-gles.log` | Full GLES configure output |
| `cmake-cache-gles.txt` | Backend, ABI, STL and SDL switches from `CMakeCache.txt` |
| `native-build-gles-full.log.gz` | Clean 1,633-step build log (`dc50a0a`) |
| `native-build-gles-incremental.log.gz` | Final 6-step rebuild log (`054d3b9`) |
| `host-suite.log` | Complete host-suite transcript |
| `host-suite/*.log` | One log per GLES host test |
| `gles-elf.log` | Native ELF/archive verification |
| `gles-apk.log` | ELF/APK verification |
| `apk-package-gles.log` | Packaging and Gradle output |
| `apk-identity.txt` | Identity asset extracted from the APK |
| `apk-badging.txt` | `aapt2 dump badging` output |
| `checksums.txt` | SHA-256 of the native library and APK |
| `vulkan-backend-check.log` | Vulkan `posixd3d9` regression build |
| `vulkan-full-build-check.log.gz` | Vulkan full-game regression build |
| `cmake-configure-vulkan.log` | Vulkan control configure output |
