# GLES backend analysis and `.so` separation

Status: implemented (build + packaging), device verification pending.
Date: 2026-12-03. Branch: `gles/d3d9-screen-clear-alpha`.

This document does two things. It records what the reference repository
(`MYSOREZ/GeneralsZH-Android-Port`, `aeaaf33`, v1.4.3) actually does in its GLES backend and how
it separates graphics layers into shared objects, and it records how this repository now ships its
two renderers as separate `.so` files.

It does **not** re-open `docs/android-port/MYSOREZ-GLES-REFERENCE-AUDIT.md`; that audit remains the
authority on the reference's per-defect findings. This document is about the graphics-layer split.

---

## 1. What the reference does

### 1.1 The GLES translator is static; the GL implementation is loaded at runtime

`Core/Libraries/Source/d3d8gles/CMakeLists.txt` builds `d3d8gles` as a **STATIC** library and its own
comment states the arrangement:

> Statically linked into libmain.so (unlike DXVK, which is dlopen'd at runtime) -- see
> DX8Wrapper::Init()'s backend switch.

So in the reference:

- the D3D8-to-GL **translator** (`d3d8gles`, `gles_pipeline`, `gles_thread`) is engine-side code,
  linked into the engine library;
- the actual **GL implementation** is a separate shared object chosen at runtime;
- the **Vulkan** path (DXVK) is a separate shared object, `dlopen`ed at runtime.

### 1.2 GLES entry points go through a dispatch table, not `DT_NEEDED`

The same `CMakeLists.txt` explains the reason the GLES build deliberately does **not** link the
system `libGLESv3`:

> Direct DT_NEEDED linking against libGLESv3.so can't be repointed at a same-named bundled library --
> Android's linker namespace reserves that name for the system library -- so an explicit dispatch
> table is the only way to route these calls through an app-bundled, differently-named
> implementation.

`src/gles_dispatch.cpp` therefore defines the `gl*` symbols itself and forwards them to function
pointers resolved with `dlopen`/`dlsym` against either:

- `angle-prebuilt/arm64-v8a/libGLESv2_angle.so` (ANGLE, GLES over Vulkan), or
- the system `libGLESv3.so`.

The important architectural facts:

1. **A same-named bundled library cannot shadow a platform name.** `libGLESv3.so` and `libvulkan.so`
   are reserved by the Android linker namespace; an APK cannot ship its own and have `DT_NEEDED`
   resolve to it. Anything that wants a different implementation must `dlopen` it by path and route
   through a dispatch table.
2. **The renderer translation layer stays with the engine.** The reference does not put its
   engine-coupled translator in a `dlopen`ed library; only the leaf graphics implementation is
   separate.
3. **One graphics implementation is loaded at a time.** The reference's backend switch chooses DXVK
   *or* `d3d8gles`; they are not both live in one process.

### 1.3 The reference's GLES behaviours this repository already has

The four behaviour-level patterns the reference audit marked safe (R-01..R-04) are already present in
this repository's `GlesDevice9`:

| Pattern | Reference | Target (already present) |
| --- | --- | --- |
| Request 8/8/8/8 colour in SDL GL attributes | `Core/Main/SDL3Main.cpp:1210` | `GlesContext::Set_Window_Attributes` (`SDL_GL_RED/GREEN/BLUE/ALPHA_SIZE = 8`) |
| Force destination alpha opaque on a screen clear | `gles_pipeline.cpp:3874` | `GlesDevice9::Clear` + `Gles_Screen_Clear_Alpha` (this branch, `c2ff007`) |
| Disable GL dithering | `gles_pipeline.cpp:551` | `GlesState::Dither`, driven by `D3DRS_DITHERENABLE` |
| Two-sided stencil via `glStencilOpSeparate` | `gles_pipeline.cpp:2185` | `D3DDRS_TWOSIDEDSTENCILMODE` path in `GlesDevice9` |

So "apply the reference backend" is complete at the behaviour level. What the reference adds that
this repository did **not** have is the packaging arrangement: the graphics layer as its own shared
object.

---

## 2. What this repository now does

### 2.1 Before

Both renderers were **static archives absorbed into `libgenerals.so`**:

```
libgenerals.so   engine + posixd3d9 (Vulkan/SDL_GPU)  OR  engine + gles_backend (GLES)
libc++_shared.so
```

`ANDROID_RENDERER_BACKEND=VULKAN|GLES` chose which archive was absorbed. One backend per APK, and it
was impossible to see where the engine ended and the renderer began.

### 2.2 After

The selected renderer is its own shared object beside the engine:

```
libgenerals.so    engine only (no renderer object)
libzh_gles.so     GLES renderer      (GLES build)   -- or --
libzh_vulkan.so   Vulkan/SDL_GPU renderer (Vulkan build)
libc++_shared.so
```

`libgenerals.so` has `DT_NEEDED libzh_gles.so` (or `libzh_vulkan.so`). The renderer library contains
the whole graphics layer: the D3D9-shaped device, the state cache, resources, shaders, and the
`Direct3DCreate9` factory. `libgenerals.so` contains no `Gles*`/`SdlGpu*`/`SdlPipeline*` object.

### 2.3 How the split is built

- `cmake/RendererBackendLibrary.cmake` decides the shape: **archive on desktop**, **shared object on
  Android**. The rule is pinned by `Tests/test_renderer_backend_library.cmake` (`cmake -P`).
- `ZH_RENDERER_SEPARATE_SO` (default **ON** for Android, **OFF** everywhere else) selects it.
- `posixd3d9` / `gles_backend` keep their target names (so the test targets that link them are
  unchanged) but become `SHARED` with `OUTPUT_NAME zh_vulkan` / `zh_gles`.
- `android-packages.sh` stages the `DT_NEEDED` closure, so `libzh_gles.so` / `libzh_vulkan.so` is
  copied into `jniLibs` automatically; the renderer marker (`zh-renderer=gles|vulkan`) is now read
  from the renderer library instead of `libgenerals.so`.

### 2.4 The one shared dependency: SDL3

SDL3 must exist **once** in the process. Two copies would each own a separate global window list, and
`SDL_GL_CreateContext(window)` in the renderer would not recognise a window created by the engine.

SDL3 (and `sdl3shadercompile`, which `PUBLIC`-links it) therefore stay **inside `libgenerals.so`**.
The renderer library does not link them; it resolves their symbols from `libgenerals.so` at load
time, which is well defined because `libgenerals.so` is the root of the load group that pulls the
renderer in. The renderer also references two engine symbols -- `AndroidStartupStage` (the startup
stage reporter) and `SdlSurfaceEvents` (the surface-resize counter) -- and those resolve from
`libgenerals.so` the same way. To guarantee the renderer can resolve every SDL/shadercross entry
point it uses, the `generals` target links both archives `--whole-archive`, so every object (not just
the ones the engine references itself) is present and exported.

The NDK toolchain links shared libraries with `-Wl,--no-undefined`, which would reject those
deliberately-undefined symbols. The renderer is therefore linked with `-z undefs` (after the
toolchain's flag on the command line), restoring the default of leaving them for load time.

---

### 2.5 Source-level separation: the Vulkan implementation is in files of its own

The renderer split above is a packaging split. The second half is a source split, so the GLES
library is built from Vulkan-free translation units:

| File | Holds | Compiled by |
| --- | --- | --- |
| `PosixDevice9.cpp`, `PosixDevice9Draw.cpp` | the backend-neutral front end (state, resources, descriptions, the `Draw*` entry points) | GLES and Vulkan |
| `PosixVulkanDevice9.cpp`, `PosixVulkanDevice9Draw.cpp` | the SDL_GPU execution: `Create_Gpu_Frame`, `Gpu_Clear`, `Gpu_Owns`, `Gpu_Download`, `Gpu_StretchRect`, `Present`, `Reset`, `Gpu_Draw`, `Resolve_Target`, `Gpu_Texture_Of`, capture | Vulkan only |
| `PosixDevice9Post.cpp`, `PosixDevice9SunShadow.cpp`, `PosixDevice9Timing.cpp`, `PosixDevice9Capture.cpp` | post, sun shadow, timing, draw capture | Vulkan only |
| `Gles*.cpp` | the native OpenGL ES device, state cache, resources, shaders | GLES only |

The neutral files keep `#ifdef ZH_RENDERER_GLES_ONLY` around the handful of functions that touch
the SDL_GPU objects (the destructor's teardown report, `Backend_Details`, the `Gpu_*` stubs), so the
GLES build compiles those bodies out. `Tests/run_gles_architecture_test.sh` asserts that
`gles_backend`'s source list contains no `PosixVulkanDevice9*` and that the Vulkan files hold the
`Gpu_Draw`/`Gpu_Clear` bodies.

The remaining step toward a fully independent device is the class extraction the next section
describes: `PosixDevice9` is still one class whose header declares the Vulkan-only methods, and
`GlesDevice9` derives from it. The Vulkan *implementation* is already out of the GLES library; the
class-level split (a `PosixVulkanDevice9` subclass and a `PosixDevice9Base` core) is the follow-up.

## 3. Why not both renderers in one APK, selected at runtime

The natural next step -- ship both `libzh_gles.so` and `libzh_vulkan.so`, pick one at startup -- is
**not** done here, because the current device hierarchy makes it unsafe without a larger refactor:

- The Vulkan device **is** `PosixDevice9`; its GPU execution paths live in `PosixDevice9Draw.cpp`
  under `#ifndef ZH_RENDERER_GLES_ONLY`. GLES is `GlesDevice9 : PosixDevice9`, overriding those
  paths. Loading both would mean two definitions of `PosixDevice9`, and the engine (`d3dx9runtime`
  uses `PosixImageOps`) would bind to whichever copy the dynamic linker saw first.
- `GraphicsBackend.cpp` is compile-time-selected (`ZH_RENDERER_GLES_ONLY`). Runtime selection needs
  the window-attribute decision (`GlesContext::Set_Window_Attributes`) to happen **before** any
  backend is loaded, so that logic must move to the engine side first.
- The clean version is a shared `libzh_d3d9_core.so` holding the backend-neutral front end, a
  `VulkanDevice9` subclass extracted from `PosixDevice9`, and a `dlopen` loader with a C factory
  ABI. That is a multi-file refactor that needs a compiler and device runs to validate; it is
  recorded here as the follow-up, not attempted blind.

The reference points the same way: it also keeps its engine-coupled translator static and only
separates the leaf implementation.

---

## 4. Verification

Already checked without a device:

- `cmake -P GeneralsMD/Code/Tests/test_renderer_backend_library.cmake` -> `OK`.
- The CMake rule is unit-tested and part of ctest as `renderer_backend_library_check`.
- `android-packages.sh` and `Tools/android-verify-gles-elf.sh` accept the split layout (renderer
  library beside the engine; `libzh_gles.so`/`libzh_vulkan.so` allowed in the APK; GLES NEEDED and
  renderer symbols checked on the renderer library).

Required to close the item (device/CI, not done in this change):

- Android CI build (`build-android.yml` / `android-ci.yml`) green: `libgenerals.so` DT_NEEDED
  `libzh_gles.so`, both AArch64, `verify-android-libs.sh` passes on the pair.
- On-device launch: the engine loads, the renderer library resolves SDL from `libgenerals.so`
  (no `dlopen failed: cannot locate symbol`), and the first frame matches the pre-split build.
