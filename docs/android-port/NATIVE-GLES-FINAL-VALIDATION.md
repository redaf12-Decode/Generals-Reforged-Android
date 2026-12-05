# Native GLES Final Validation (RAW 8.6)

Status: source, build-configuration, packaging and verifier audit complete; the final native GLES
and Vulkan CI runs are green.  This document does not claim visual correctness.  A real
Adreno/GLES device capture is still required before the renderer can be called visually correct.

## 1. Scope and acceptance

This phase answers one question: can the native GLES APK be configured, compiled, linked, packaged
and statically verified without DXVK, Vulkan, ANGLE or a stale renderer binary, while leaving the
optional SDL_GPU/Vulkan build intact?

Acceptance evidence:

- The GLES CMake configuration selects the native backend and excludes SDL_GPU and SDL's Vulkan
  video path.
- `libgenerals.so` needs `libGLESv3.so` and `libEGL.so`, and does not need `libvulkan.so`.
- The GLES backend archive contains the GLES device/context and no SDL_GPU renderer object.
- The separate shader-compiler archive still contains the two compilers the GLES path actually
  uses, and contains no SDL_GPU shader-object path.
- The APK contains only the expected arm64-v8a libraries and no `libvulkan.so`, DXVK, ANGLE,
  `libmain.so` or Vulkan launcher probe.
- CI rebuilds `libgenerals.so` from the checked-out source; only reusable compiler/Gradle caches are
  restored, never a prebuilt engine or `libmain.so`.
- The Vulkan workflow still configures with `ANDROID_RENDERER_BACKEND=VULKAN`.

Passing these checks does **not** prove the image is correct.  Device-side visual validation
(Adreno 810, GLES 3.2, SDL3) remains the final gate.

## 2. Build configuration

### 2.1 Backend selection

`GeneralsMD/Code/CMakeLists.txt` defines one build-time choice:

```cmake
set(ANDROID_RENDERER_BACKEND "VULKAN" CACHE STRING "...")
set_property(CACHE ANDROID_RENDERER_BACKEND PROPERTY STRINGS VULKAN GLES)
string(TOUPPER "${ANDROID_RENDERER_BACKEND}" ANDROID_RENDERER_BACKEND)
...
set(ZH_RENDERER_GLES_ONLY FALSE)
if(ANDROID_RENDERER_BACKEND STREQUAL "GLES")
  set(ZH_RENDERER_GLES_ONLY TRUE)
  message(STATUS "Renderer backend: GLES (native OpenGL ES; SDL_GPU/Vulkan source excluded)")
else()
  message(STATUS "Renderer backend: VULKAN (SDL_GPU)")
endif()
```

There is no runtime fallback.  A GLES APK cannot select Vulkan, and the Vulkan build does not
silently select GLES.  The GLES workflow passes the value explicitly:

```yaml
-DANDROID_RENDERER_BACKEND=GLES
```

and the legacy workflow now also passes its default explicitly:

```yaml
-DANDROID_RENDERER_BACKEND=VULKAN
```

The latter change is intentional: an explicit value prevents a future default change from turning
the Vulkan validation job into a second GLES job.  `android/app/build.gradle.kts` records the same
choice in `BuildConfig.DEFAULT_GRAPHICS_BACKEND`; `GraphicsSettings` reads it before the user
preference.

### 2.2 SDL3 configuration

In the POSIX SDL3 block, GLES sets:

```cmake
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
set(SDL_OPENGLES ON CACHE BOOL "" FORCE)
set(SDL_OPENGL OFF CACHE BOOL "" FORCE)
```

and emits a configure-time line:

```text
SDL backend: SDL_GPU=OFF SDL_VULKAN=OFF SDL_OPENGLES=ON
```

The Vulkan branch sets `SDL_GPU ON`, `SDL_VULKAN ON`, `SDL_OPENGLES OFF`.  The configure line is
asserted by the GLES workflow, so a cached or partially reconfigured tree cannot silently keep the
Vulkan SDL configuration.

SDL's video/events layer and the GL/EGL backend remain enabled because the GLES device creates an
SDL OpenGL ES context.  SDL links the platform's own GLES/EGL libraries; no private loader or ANGLE
copy is added.

### 2.3 GLES backend target

`gles_backend` is a separate static library.  Its source list contains the GLES device and the
backend-neutral D3D9 front end, but none of the SDL_GPU implementation files:

- `GlesApi.cpp`, `GlesContext.cpp`, `GlesDevice9.cpp`, `GlesDiagnostics.cpp`, `GlesDirect3D9.cpp`
- `GlesMilestones.cpp`, `GlesProbe2D.cpp`, `GlesProgramKey.cpp`, `GlesProgramText.cpp`
- `GlesResources.cpp`, `GlesShaders.cpp`, `GlesState.cpp`, `GlesTexture.cpp`
- `GlesPrimitiveOrder.h`, `GlesViewport.h`, `GraphicsBackend.cpp`, `GraphicsProbe.cpp`
- `PosixDirect3D9.cpp`, `PosixDevice9.cpp`, `PosixDevice9Draw.cpp`, `PosixDevice9Lighting.cpp`,
  `PosixDevice9Resources.cpp`, `PosixD3D9Caps.cpp`, `PosixImage.cpp`, `PosixImageOps.cpp`,
  `PosixPixelCodec.cpp`, `PosixResources9.cpp`
- `GlesCreationLog.cpp`, `GlesEffectStubs.cpp`, `GlesWaterFactories.cpp`

The target links:

```cmake
target_link_libraries(gles_backend PUBLIC SDL3::SDL3-static sdl3shadercompile
  engineshader ffshader ffvertex)
if(ZH_PLATFORM_ANDROID)
  target_link_libraries(gles_backend PUBLIC GLESv3 EGL android log)
endif()
```

`d3d9_backend` is the single interface the rest of the tree links; it points at `gles_backend` only
when `ZH_RENDERER_GLES_ONLY` is true and at `posixd3d9` otherwise.

## 3. Shader compiler separation

### 3.1 What the GLES path actually needs

`GlesShaders.cpp` compiles the engine's HLSL to SPIR-V, then translates that SPIR-V to GLSL ES 3.10
text.  The two required entry points are:

- `SDL3_Compile_HLSL_To_SPIRV` (glslang / HLSL front end)
- `SDL3_Translate_SPIRV_To_GLSL_ES` (SPIRV-Cross GLSL backend)

Both live in `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/sdl3shadercompile.cpp`.  The same source
also contains the Vulkan/Metal SDL_GPU path:

- `SDL3_Translate_SPIRV_To_MSL`
- `SDL3_Shader_Slots`
- `SDL3_Create_Shader`

Before this phase, linking `sdl3shadercompile` into `gles_backend` also compiled and linked the
SDL_GPU path.  That was unnecessary and could pull SDL_GPU/SDL_shadercross references into the GLES
build even when `SDL_GPU` was off.  The source now compiles the SDL_GPU path out under the same
`ZH_RENDERER_GLES_ONLY` define the backend uses:

```cpp
#ifndef ZH_RENDERER_GLES_ONLY
... SDL_shadercross include, shadercross init, MSL translation,
    shader-slot reflection and SDL3_Create_Shader ...
#endif
```

The HLSL compiler and the SPIR-V-to-GLSL-ES translator remain outside the guard.  This is the
required separation: build-time shader translation stays, runtime graphics objects do not.

`GeneralsMD/Code/CMakeLists.txt` now gives the shader target its GLES definition and a GLES-specific
link line:

```cmake
if(ZH_RENDERER_GLES_ONLY)
  target_compile_definitions(sdl3shadercompile PUBLIC ZH_RENDERER_GLES_ONLY=1)
  target_link_libraries(sdl3shadercompile PUBLIC SDL3::SDL3-static
    PRIVATE glslang::glslang glslang::glslang-default-resource-limits spirv-cross-c)
else()
  target_link_libraries(sdl3shadercompile PUBLIC SDL3::SDL3-static
    PRIVATE sdl3_shadercross glslang::glslang glslang::glslang-default-resource-limits spirv-cross-c)
endif()
```

The SDL_GPU storage-buffer source (`sdl3storage.cpp`) is appended only for the Vulkan build.  The
GLES target therefore does not compile it at all.

### 3.2 Shader tools that remain

- glslang is still fetched and built; the GLES path needs its HLSL front end.
- SPIRV-Cross is still fetched and built; the GLES path needs its GLSL emitter.
- SDL_shadercross is built only as needed by the Vulkan path.
- No DXC is introduced.  `SDL_shadercross`'s DXC source path is not enabled.
- No ANGLE is introduced.

### 3.3 Verification

`Tools/android-verify-gles-elf.sh` checks the two static archives separately:

- `libgles_backend.a` must contain `GlesDevice9` and `GlesContext`, and no
  `SdlGpuFrame`/`SdlProgramCache`/`SdlPipelineCache`/`SdlResourceMirrors` members.
- `libsdl3shadercompile.a` must contain `SDL3_Compile_HLSL_To_SPIRV` and
  `SDL3_Translate_SPIRV_To_GLSL_ES`.
- That compiler archive must not contain `SDL3_Create_Shader`, `SDL3_Translate_SPIRV_To_MSL`,
  `SDL3_Shader_Slots`, `SDL_CreateGPUShader` or `SDL_ShaderCross_*`.

`GeneralsMD/Code/Tests/run_gles_architecture_test.sh` also asserts the GLES guard and the separate
link configuration before the long Android build starts.

## 4. Packaging and launcher dependencies

### 4.1 Native library staging

`GeneralsMD/Code/Tools/android-packages.sh` clears `app/src/main/jniLibs/arm64-v8a` before staging,
so an earlier build cannot leave a stale renderer, `libmain.so` or old dependency in the APK.  It
then copies `libgenerals.so` and the non-platform entries of its `DT_NEEDED` closure, with
`libc++_shared.so` supplied by the NDK.

The launcher's Vulkan GPU probe (`libgpuinfo.so`) is deliberately **omitted from a GLES APK**:

```sh
if [[ "$ZH_RENDERER_BACKEND" == "GLES" ]]; then
    say "Skipping libgpuinfo.so: a GLES APK carries no Vulkan loader dependency"
elif [[ -f "$GPU_PROBE_SRC" ]]; then
    ... build libgpuinfo.so -lvulkan ...
fi
```

This is not a missing feature: `NativeVulkanProbe` already turns a failed
`System.loadLibrary("gpuinfo")` into `VulkanProbeOutcome.libraryUnavailable`, and
`EglGpuProbe` still reads `GL_RENDERER`/`GL_VENDOR`/`GL_VERSION` for the GLES screen.  The GLES APK
therefore has no `libvulkan.so` runtime dependency and no Vulkan-only probe artifact.  A Vulkan APK
still builds and packages the probe; the Vulkan workflow continues to require it.

`build-android.sh` now exports `ZH_RENDERER_BACKEND` so a custom `BUILD` directory cannot make
packaging infer the wrong backend.

### 4.2 Expected GLES APK payload

```text
lib/arm64-v8a/libgenerals.so
lib/arm64-v8a/libc++_shared.so
```

No `lib/arm64-v8a/libgpuinfo.so`, `libmain.so`, `libvulkan.so`, `libdxvk_*.so`, `libGLESv3.so`,
`libEGL.so`, `libadrenotools.so` or ANGLE library.  The platform supplies `libGLESv3.so`,
`libEGL.so`, `libc.so`, `libm.so`, `libdl.so`, `liblog.so` and `libandroid.so`.

The manifest's Vulkan feature remains `android:required="false"`; GLES devices are installable.
The GLES feature is also optional in the manifest, while `CompatibilityEvaluator` checks the real
driver version through `EglGpuProbe`.

## 5. Verifier coverage

`Tools/android-verify-gles-elf.sh` now takes:

```text
libgenerals.so [apk] [libgles_backend.a] [libsdl3shadercompile.a]
```

and performs these checks:

| Area | Check |
| --- | --- |
| ELF architecture | `libgenerals.so` and every APK `.so` are AArch64 |
| Engine NEEDED | `libGLESv3.so` and `libEGL.so` present; `libvulkan.so` absent |
| Forbidden NEEDED | no DXVK/d3d8/d3d9/ANGLE/adrenotools library |
| Engine symbols | no undefined/defined `vkCreate*`, `vkEnumerate*`, `vkGetInstanceProcAddr`, SDL_GPU device/shader/command-buffer entry points, or `SDL_ShaderCross_*` |
| Renderer archive | `GlesDevice9`/`GlesContext` present; no SdlGpu* renderer member; no SDL_GPU shader-object symbols |
| Shader archive | HLSL-to-SPIR-V and SPIR-V-to-GLSL-ES present; no SDL_GPU shader-object path |
| APK entries | only `lib/arm64-v8a`; expected `libgenerals.so` + `libc++_shared.so`; no forbidden or unexpected library |
| APK ELF NEEDED | no packaged ELF needs Vulkan/DXVK/ANGLE/adrenotools |
| APK ELF symbols | no packaged ELF has an undefined Vulkan/SDL_GPU entry point |
| Closure | every non-platform `DT_NEEDED` of `libgenerals.so` exists in the APK |

The verifier is run twice in `build-android-gles.yml`: once on the build tree and once on the
APK's actual bytes.  The second run is the one that catches a stale or incorrectly staged library.

## 6. CI rebuild and cache policy

The GLES workflow:

1. Checks out the exact commit with `actions/checkout` and `fetch-depth: 0`.
2. Runs `GeneralsMD/Code/Tools/vendor.sh` to fetch the pinned SDL3, glslang, SPIRV-Cross,
   SDL_shadercross, miniaudio, mbedTLS and FFmpeg sources.
3. Configures a fresh `build-android-gles` tree with `-DANDROID_RENDERER_BACKEND=GLES`.
4. Builds `generals` and `zh_overlay` from source.
5. Runs the architecture and GLES host tests.
6. Packages through `android-packages.sh`, which clears and restages `jniLibs`.
7. Verifies the build-tree ELF and the APK bytes.

The only caches are ccache (compiler output keyed by source/header contents) and the Gradle setup
cache.  There is no cache of `libgenerals.so`, `libmain.so`, an APK, or a complete build tree.  The
packaging step also asserts `git rev-parse HEAD == GITHUB_SHA` before building the APK, so a stale
checkout cannot be packaged as the current run.

## 7. Vulkan path preservation

The Vulkan path was not removed or converted:

- `ANDROID_RENDERER_BACKEND` still defaults to `VULKAN`.
- `posixd3d9` still compiles the SDL_GPU implementation files and links `sdl3shadercompile`,
  `postprocess`, SDL3 and the SDL_shadercross path.
- `SDL_GPU` and `SDL_VULKAN` remain ON in the Vulkan SDL configuration.
- `sdl3storage.cpp` remains in the Vulkan shader-compiler target.
- `android-packages.sh` still builds `libgpuinfo.so` with `-lvulkan` for a Vulkan APK.
- `build-android.yml` now explicitly passes `ANDROID_RENDERER_BACKEND=VULKAN` and asserts the
  configure line, so it cannot silently become a GLES build.
- The existing Vulkan APK validation still requires `libgpuinfo.so`, its JNI export and its
  `libvulkan.so` dependency.

`WW3D2/d3d8shadertranslate.cpp` remains a source-level D3D8-to-D3D9 translator used by the tree;
there is no `d3d8to9` DLL target and no DXVK runtime.  `vendor.sh` does not fetch DXVK.

## 8. CI results

### 8.1 Native GLES (final)

Run `46813620021` on head `4d61e56` completed **success** (`build-android-gles.yml`).  Every
substantive step passed:

- Configure: `Renderer backend: GLES (native OpenGL ES; SDL_GPU/Vulkan source excluded)` and
  `SDL backend: SDL_GPU=OFF SDL_VULKAN=OFF SDL_OPENGLES=ON`; `sdl3_shadercross` is not declared
  in the GLES CMake tree.
- Build: `Build GLES native game library` succeeded.
- Host tests: architecture, GLES state/program/texture/buffer/resource/validation/profiler/
  draw-path/first-frame/2D-probe suites succeeded.
- Build-tree ELF verification: `NEEDED libGLESv3.so`, `NEEDED libEGL.so`, no `libvulkan.so`, no
  DXVK/ANGLE/adrenotools; `gles_backend` has `GlesDevice9`/`GlesContext`, no SdlGpu* renderer
  members and no SDL_GPU shader-object path; the separate shader archive keeps
  `SDL3_Compile_HLSL_To_SPIRV` and `SDL3_Translate_SPIRV_To_GLSL_ES`.
- Package: `[android-packages] Renderer backend: GLES`; APK payload was exactly
  `lib/arm64-v8a/libgenerals.so` and `lib/arm64-v8a/libc++_shared.so`.
- APK verification: no forbidden library, no Vulkan/DXVK/ANGLE DT_NEEDED, no undefined
  Vulkan/SDL_GPU device entry point, and both expected libraries present.

An earlier GLES run `46806783095` also completed successfully and exposed two verifier defects
rather than product defects: an early-closing `grep -q` produced `Broken pipe` warnings, and the
broad `SDL_CreateGPU*` pattern treated SDL_Renderer's `SDL_CreateGPURenderer` /
`SDL_CreateGPURenderState` as SDL_GPU device API.  Both were corrected in the verifier
(commits `65ee8aa` and `a114403`); run `46813620021` is the acceptance run.  The intermediate
`65ee8aa` run failed only in that verifier check, before packaging, and is not a build failure.

### 8.2 Vulkan preservation

Run `46816795370` on head `4d61e56` completed **success** (`build-android.yml`).  Its configure log
contains:

```text
-- Renderer backend: VULKAN (SDL_GPU)
-- SDL backend: SDL_GPU=ON SDL_VULKAN=ON SDL_OPENGLES=OFF
```

The job built the native library, verified the ELF, ran the full host-test matrix (including the
Vulkan probe tests), packaged the APK, validated APK/ABI/runtime dependencies and uploaded the
APK, validation report and build logs.  An earlier Vulkan run `46806876287` on head `31f18a1` also
passed; run `46816795370` is the final-head run.  The
workflow was manually disabled in the repository when this phase started; it was enabled only for
this validation and returned to `disabled_manually` afterwards, preserving its previous state.

There is no device/NPU/GPU capture in either run.  The result is an independent build, link,
package and static-dependency validation; it is not visual qualification.

## 9. Remaining limitations

1. **No device capture in this phase.**  The observed Adreno 810/GLES 3.2 device is not attached to
   the host.  Compilation and static checks cannot prove black-screen, menu corruption or text
   defects are gone.  A frame capture and the existing device gates remain required.
2. **GLES shader compilation is CPU work at startup.**  glslang and SPIRV-Cross are still compiled
   into the GLES binary, as they must be; this is build-time/runtime CPU translation, not a Vulkan
   runtime dependency.  Startup cost is unchanged in kind and must be measured on device.
3. **`libgpuinfo.so` is absent from the GLES APK by design.**  A GLES user who opens a Vulkan
   diagnostic sees "could not verify" rather than a Vulkan device list.  The GLES name comes from
   `EglGpuProbe`; the Vulkan APK keeps the full probe.
4. **A few dormant SDL API symbols remain.**  `SDL_Vulkan_CreateSurface` and the other
   `SDL_Vulkan_*` wrappers are compiled into SDL video even with `SDL_VULKAN=OFF`; they are
   dynamically loaded entry points and are never called by `GlesDevice9`.  `SDL_CreateGPURenderer`,
   `SDL_CreateGPURenderState` and `SDL_GetGPURendererDevice` are SDL_Renderer entry points, not the
   SDL_GPU device API.  The APK has no `libvulkan.so` DT_NEEDED entry, no `vkCreate*`/`vkEnumerate*`
   undefined symbol, and no SDL_GPU device/shader/command-buffer symbol.  A policy that requires
   zero `SDL_Vulkan_*` or `SDL_CreateGPURenderer` symbols would need an SDL source patch;
   removing runtime Vulkan dependency does not.
5. **Visual correctness is not claimed.**  Passing this document's checks only says the GLES APK is
   independently configured, built, linked, packaged and free of the forbidden runtime
   dependencies.  The device still has to show correct menus, text, icons and world rendering.

## 10. Local verification performed

```sh
bash GeneralsMD/Code/Tests/run_gles_architecture_test.sh
# OK: no SDL_GPU/Vulkan source in gles_backend
# OK: no Gles* file names an SDL_GPU object
# OK: GLES shader compiler keeps its compilers and excludes SDL_GPU/Vulkan objects
# OK: GlesContext requests an OpenGL ES context

bash GeneralsMD/Code/Tests/run_gles_validation_test.sh
# OK 221 checks passed across 12 GLES validation scenes

for t in architecture buffer draw_path_cost milestones probe2d profiler \
         resource_lifetime stage_bindings state texcoord texture texture_levels \
         validation program_cache; do
  bash "GeneralsMD/Code/Tests/run_gles_${t}_test.sh"
done
# all GLES host suites passed
```

The APK-only verifier was also exercised locally against the downloaded artifact from run
`46806783095`: it reported the two expected libraries, no forbidden APK entry, no Vulkan/DXVK/
ANGLE NEEDED entry and no SDL_GPU device entry point.  The build-tree archive checks were run by
the GLES workflow on the final head; they cannot be reproduced here without the NDK build tree.
