# Graphics backend capability: build-time renderer, not a runtime preference

## Problem

The APK and `libgenerals.so` could disagree about which renderer they contained.

Three independent values were involved:

1. `android/app/build.gradle.kts` wrote `BuildConfig.DEFAULT_GRAPHICS_BACKEND` from
   `ZH_RENDERER_BACKEND`, defaulting to `vulkan`.
2. `GraphicsSettings.backend()` treated that value as a default and let the saved
   `graphics_backend` preference replace it.
3. `GraphicsBackend.cpp` parsed `ZH_GRAPHICS_BACKEND` at runtime and selected either
   `PosixDirect3D9` (Vulkan/SDL_GPU) or `GlesDirect3D9` (OpenGL ES).

The build scripts did pass a backend, but nothing made the Java preference, the Gradle
`BuildConfig`, the CMake tree, the packaged native library and the native selection agree.
A stale preference could ask a Vulkan-only APK for GLES. A GLES-only APK could still show
Vulkan as the saved/default choice. A stale build tree could be packaged behind a different
`BuildConfig`.

## What changed

### One source of truth: the compiled renderer

`GraphicsBackend.cpp` now compiles in exactly one backend:

* `ZH_RENDERER_GLES_ONLY` selects `GlesDirect3D9` / `GlesDevice9`.
* `ZH_RENDERER_VULKAN_ONLY` selects `PosixDirect3D9` / `PosixDevice9`.
* `Graphics_Backend_From_Name()` and `Graphics_Backend_Select()` return the compiled backend.
  A name can no longer select the renderer the library does not contain.
* `Graphics_Backend_Validate()` refuses a `ZH_GRAPHICS_BACKEND` that names the other renderer.
  `SdlGameEngine::createWindowAndroid()` calls it before `SDL_Init` and `SDL_CreateWindow`, so a
  mismatch fails before a surface exists.

CMake defines `ZH_RENDERER_GLES_ONLY=1` on `gles_backend` and
`ZH_RENDERER_VULKAN_ONLY=1` on `posixd3d9`.

### The APK capability is authoritative in Java

`GraphicsSettings` now reads `BuildConfig.DEFAULT_GRAPHICS_BACKEND` as the capability:

* `compiledBackend()` is the renderer in this APK.
* `supportsBackend(value)` answers whether this APK contains that renderer.
* `backend(context)` always returns the compiled backend.
* `requestedBackend(context)` keeps the old preference for diagnostics only.
* `setBackend()` rejects an unsupported value instead of storing it.
* `result()` and `setResult()` ignore an unsupported backend.

`NativeActivity` sets both:

* `ZH_GRAPHICS_BACKEND` to the selected (compiled) backend.
* `ZH_GRAPHICS_BACKEND_REQUESTED` to the stored preference for the log.

### The launcher shows only what exists

`GraphicsSection` draws one renderer row, the compiled one, with the text
"This APK contains only the %1$s renderer. It is fixed at build time and cannot be switched at
runtime." It no longer offers the other backend.

`GraphicsTestsSection` holds that renderer's test - verdict, probe report and action - in its own
section after the render resolution, so the resolution setting is not pushed down by diagnostics.

`SetupActivity` rejects a probe for an absent renderer before starting an `SDLActivity`.
`GraphicsProbeActivity` checks the capability before `super.onCreate`; an unsupported direct
launch writes the capability report and stops before native code or a window.

### Packaging verifies the bytes

`android-packages.sh` now:

* reads `ANDROID_RENDERER_BACKEND` from the CMake cache and refuses a package whose
  `ZH_RENDERER_BACKEND` differs;
* checks `libgenerals.so` for the compile-time marker `zh-renderer=gles` or
  `zh-renderer=vulkan`;
* writes `assets/renderer-identity.txt` with the backend, marker, CMake value and library;
* after Gradle, verifies that asset and the packaged `lib/arm64-v8a/libgenerals.so` carry the
  expected marker and not the other one;
* checks that the GLES APK has no `libgpuinfo.so` and the Vulkan APK does.

Both workflows verify `assets/renderer-identity.txt` after packaging.

## Diagnostics

Startup now records:

* `GRAPHICS_BACKEND compiled=<...> requested=<...> selected=<...> backend_library=libgenerals.so window_type=<...>`
* `GRAPHICS_ADAPTER backend=<...> adapter=<...>`
* `GLES_CONTEXT vendor=<...> renderer=<...> version=<...> glsl=<...> framebuffer=<...> drawable=<WxH>`

The launcher journal records `GRAPHICS_BACKEND` before SDL starts.

## Tests

* `android/app/src/test/kotlin/com/ports/zerohourreforged/GraphicsBackendValueTest.kt`
  covers compile-time capability, stale preference resolution and the unsupported report.
* `GeneralsMD/Code/Tests/graphics_backend_test.cpp` proves a Vulkan build refuses a GLES request.
* `GeneralsMD/Code/Tests/run_gles_architecture_test.sh` pins the compile-time branches, the
  pre-window validation order, the absence of a runtime name-to-backend switch, and the package
  identity checks.

## Not changed

No renderer drawing code, shader translation, FVF conversion, texture upload, render state,
viewport or presentation logic was modified in this phase. This change only decides which
renderer is allowed to start and proves that the packaged APK and its native library agree.
