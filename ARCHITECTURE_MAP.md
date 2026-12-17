# GLES Instrumentation Architecture Map

> The `GlesTrace` flight recorder described here was removed in `e296fd0`: the hooks, the
> `GlesTrace*` sources, the test stub and the per-draw terrain forensic block are gone. This
> document is kept as the design record of that work.

## Repository Structure (Release-2.0 branch)

### Core GLES Backend Files
```
/workspace/app/GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/
├── GlesContext.h/cpp              # SDL EGL context management
├── GlesDevice9.h/cpp              # Main GLES device (Direct3D 9 device)
├── GlesApi.h/cpp                  # GLES function pointer table
├── GlesResources.h/cpp            # Texture/buffer/FBO registry
├── GlesShaders.h/cpp              # Shader program cache and compilation
├── GlesState.h/cpp                # GL state cache
├── GlesTexture.h/cpp              # Texture format translation
├── GlesProgramCache.h/cpp         # Program key cache
├── GlesProgramText.h/cpp          # GLSL text generation
├── GlesDiagnostics.h/cpp          # Opt-in diagnostic reporting
├── GlesMilestones.h/cpp           # Milestone tracking
├── GlesProfiler.h/cpp             # Performance profiling
├── GlesViewport.h/cpp             # Viewport management
├── GlesIndexedDraw.h/cpp          # Index buffer handling
├── GlesPrimitiveOrder.h/cpp       # Primitive order (flat shading)
├── GlesCapabilities.h/cpp         # GL capability queries
├── GlesDirect3D9.h/cpp            # D3D9 surface wrappers
├── GlesShaderFailure.h/cpp        # Shader failure logging
├── GlesCreationLog.cpp            # Creation logging
├── GlesDevicePolicy.h/cpp         # Device policy decisions
├── GlesPixelBlockPolicy.h/cpp     # Pixel block policy
├── GlesConstantCache.h/cpp        # Constant buffer memoization
├── GlesSurfaceCache.h/cpp         # Surface dimension caching
├── GlesStageBindings.h/cpp        # Texture stage bindings
├── GlesTexCoord.h/cpp             # Texture coordinate handling
├── GlesWaterFactories.cpp         # Water shader factories
├── GlesProbe2D.h/cpp              # 2D probe
└── GlesEffectStubs.cpp            # Effect stubs
```

### Common Render Files
```
├── PosixDevice9.h/cpp              # Base D3D9 device (both backends)
├── PosixDevice9Draw.cpp            # Draw call resolution (both backends)
├── PosixDevice9Lighting.cpp        # Lighting
├── PosixDevice9Post.cpp            # Post-processing
├── PosixDevice9Capture.cpp         # Frame capture
├── PosixResources9.h/cpp           # CPU-side resource management
├── PosixImageOps.h/cpp             # Image operations
├── PosixD3D9Caps.h/cpp             # D3D9 capability translation
└── SdlSceneContext.h               # SDL scene context (Vulkan only)
```

### Android Integration
```
/workspace/app/GeneralsMD/Code/Main/AndroidMain.cpp   # Android entry point
/workspace/app/android/app/src/main/java/com/ports/zerohourreforged/GlesRenderer.java  # Java renderer bridge
```

---

## Call Graph Analysis

### Frame Lifecycle
1. **BeginScene** → `PosixDevice9::BeginScene()` (line 790)
   - Sets `InScene = true`
   - **Hook point**: Scene start event

2. **Draw Calls** → `PosixDevice9::DrawPrimitive/DrawIndexedPrimitive/DrawPrimitiveUP` (lines 887-932)
   - Creates `DrawCall` struct
   - Calls `Gpu_Draw(call)` (virtual, overridden by GlesDevice9)

3. **GLES Draw Path** → `GlesDevice9::Gpu_Draw()` (line 2401)
   - Validates context, surface, state
   - Builds/gets shader program
   - Binds constants, textures, vertex buffers
   - Issues GL draw call
   - **Hook points**: 
     - Before/after state apply
     - Before/after texture bind
     - Before/after constant upload
     - Before/after draw submission
     - GL error checkpoints

4. **Render Target Changes** → `GlesDevice9::SetRenderTarget()` (line 3166) / `GlesDevice9::Back_Target()` (line 194)
   - FBO creation/binding
   - **Hook point**: FBO lifecycle

5. **Clear** → `GlesDevice9::Clear()` (line 3026)
   - glClear with scissor/viewport
   - **Hook point**: Clear operations

6. **Present/Swap** → `GlesDevice9::Present()` (line 3296) → `Gl.Swap()` (line 3506)
   - Framebuffer blit/rotate
   - EGL swap
   - Frame counter increment
   - **Hook points**: Present enter, blit, swap returned

7. **EndScene** → `PosixDevice9::EndScene()` (line 799)
   - Sets `InScene = false`
   - **Hook point**: Scene end event

### Resource Lifecycle

#### Textures
- **Create**: `GlesResources::Texture()` (line 115, 119) - uploads CPU image to GL
- **Update**: Same function, checks `image.version` for re-upload
- **Delete**: `GlesResources::Collect_Dead()` (line 277) / `Release_All()` (line 280) - triggered by `Resource_Destroyed` notification
- **Bind**: `GlesState::BindTexture2D()` (line 85) / `TextureParameters()` (line 91, 95)

#### Buffers (Vertex/Index)
- **Create**: `GlesResources::Buffer()` (line 152)
- **Update**: Checks `storage.version` for re-upload
- **Delete**: Same as textures via `Collect_Dead()`
- **Bind**: `GlesState::BindBuffer()` (line 80)

#### Shaders/Programs
- **Compile**: `GlesShaders::Program()` (line 94) → `Make()` (line 165) → `Compile_Stage()` (line 166)
- **Cache**: `GlesProgramCache` with `GlesProgramKey`
- **Bind**: `GlesState::UseProgram()` (line 77)

#### Framebuffers (Render Targets)
- **Create**: `GlesResources::Framebuffer()` (line 195) / `Depth_Renderbuffer()` (line 207)
- **Bind**: `GlesState::BindFramebuffer()` (line 78)
- **Delete**: `Collect_Dead()` / `Release_All()`

---

## Event Capture Points (No Behavior Changes)

| Event Category | Capture Location | Method |
|---|---|---|
| Scene Begin | `PosixDevice9::BeginScene()` | Wrapper |
| Scene End | `PosixDevice9::EndScene()` | Wrapper |
| Frame Begin | `GlesDevice9::Gpu_Draw()` first draw | FrameInProgress flag |
| Frame End | `GlesDevice9::Present()` | PresentCount increment |
| Draw Call | `GlesDevice9::Gpu_Draw()` | Full draw parameters |
| Texture Create/Upload | `GlesResources::Texture()` | Before/after upload |
| Texture Delete | `GlesResources::Collect_Dead()` | On notification drain |
| Buffer Create/Upload | `GlesResources::Buffer()` | Before/after upload |
| Buffer Delete | `GlesResources::Collect_Dead()` | On notification drain |
| Shader Compile | `GlesShaders::Compile_Stage()` | Compile/link result |
| Program Link | `GlesShaders::Make()` | Link result |
| Program Bind | `GlesState::UseProgram()` | Program switch |
| FBO Create | `GlesResources::Framebuffer()` | After completeness check |
| FBO Bind | `GlesState::BindFramebuffer()` | Target switch |
| FBO Delete | `GlesResources::Collect_Dead()` | On notification drain |
| State Change | `GlesState::*` methods | Every state call |
| Clear | `GlesDevice9::Clear()` | Before/after glClear |
| Present | `GlesDevice9::Present()` | Enter/blit/swap |
| EGL Swap | `GlesContext::Swap()` | After SDL_GL_SwapWindow |
| GL Error | `GlesDevice9::Check_Gpu_Error()` | Every checkpoint |

---

## Existing Diagnostics Infrastructure

### Environment Variables
- `ZH_GLES_DIAGNOSTICS` - Enable diagnostic record
- `ZH_GLES_DIAGNOSTICS_FRAMES` - Frame interval (default 60)
- `ZH_GLES_PROFILE` - Enable profiling timers
- `ZH_GLES_GPU_ERRORS` - Check GL errors every draw
- `ZH_GLES_CREATION_LOG` - Log slow draw phases

### Milestone System (`GlesMilestones`)
- `ContextReady`, `DrawRequested`, `DrawSubmitted`, `FirstClear`
- `PresentBegin`, `PresentReturned`, `SwapReturned`
- `FirstFrame`, `FirstFramePresented`

### Profiler (`GlesProfiler`)
- CPU frame time, swap time
- State changes, texture binds, program switches, target switches
- Buffer/texture upload bytes
- Program build times (generate/translate/compile/link)

### Android Logging
- `__android_log_print(ANDROID_LOG_INFO, "GeneralsAndroid", ...)`
- `AndroidRunStage(state, detail)` - launcher journal

---

## Key Data Structures for Event Schema

### GlesDevice9 Members (Session State)
- `PresentCount` - Frame counter
- `Draws`, `TerrainDraws`, `ModelDraws`, `WaterDraws`, `ShadowDraws`, `UiDraws`
- `ContextSerial` - Context recreation counter
- `SurfaceGeneration` - Surface resize counter
- `Milestones` - Milestone tracker
- `Profiler` - Performance counters

### GlesResources Members (Resource State)
- `Textures` map - `PosixImage*` → `TextureEntry` (GL name, owner, versions)
- `Buffers` map - `PosixBufferStorage*` → `BufferEntry` (GL name, owner, version, shadow)
- `Targets` map - `IDirect3DSurface9*` → `TargetEntry` (FBO, depth ref)
- `Depths` map - `Gles_Depth_Key` → `DepthEntry` (renderbuffer, ref count)
- Counters: `Uploads`, `UploadedBytes`, `UploadFailures`, `FramebufferChecks`, `FramebufferFailures`

### GlesShaders Members (Shader State)
- `Programs` map - key → `GlesProgram` (GL id, refusal, attributes, samplers)
- `Quick` cache - `GlesProgramCache` for fast lookup
- Counters: `Built`, `Refused`, `Found`, timing per phase

### GlesState Members (GL State Cache)
- Capability bits (blend, depth, stencil, cull, etc.)
- Binding state (program, FBO, buffers, textures, samplers)
- Viewport, scissor, vertex attributes
- Counters: `Calls`, `Suppressed`, `StateChanges`, `TextureBinds`, etc.

---

## Terrain-Specific Paths

### Terrain Identification
In `GlesDevice9::Gpu_Draw()` (lines 2980-2998):
```cpp
const bool terrainFvf = FVF == (D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2)
    || FVF == (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2);
```
- FVF `0x252` = XYZ | DIFFUSE | TEX2 (no normals)
- FVF `0x2D2` = XYZ | NORMAL | DIFFUSE | TEX2 (with normals)

### Terrain Data Path
1. `HeightMapRenderObjClass::Render()` → `PosixDevice9::DrawIndexedPrimitive()`
2. `GlesDevice9::Gpu_Draw()` with terrain FVF
3. Fixed-function vertex pipeline (terrain lighting, fog, texture coords)
4. Texture stages: base, detail, lightmap, shroud (up to 4 stages)
5. Draws per visible tile (indexed, with BaseVertex)

---

## Required New Infrastructure

### 1. Trace Session Manager
- Persistent directory in app internal storage (`/data/data/com.ports.zerohourreforged/files/gles_trace/`)
- Session metadata: device info, GLES version, build commit, config
- JSONL writers for each event stream
- Bounded ring buffers with configurable limits
- Session rotation (max sessions, max size)

### 2. Event Schema (JSONL)
Common fields for ALL events:
```json
{
  "session_id": "uuid",
  "scene_id": "uint64",
  "scene_generation": "uint32",
  "frame_id": "uint64",
  "thread_id": "uint64",
  "timestamp_ns": "uint64",
  "event_type": "string"
}
```

### 3. Configuration (Environment Variables)
- `ZH_GLES_TRACE=0|1` - Master enable
- `ZH_GLES_TRACE_LEVEL=SUMMARY|DETAILED` - Detail level
- `ZH_GLES_TRACE_TERRAIN=0|1` - Terrain forensic module
- `ZH_GLES_TRACE_RESOURCES=0|1` - Resource lifecycle
- `ZH_GLES_TRACE_READBACK=0|1` - GPU readback (disabled default)
- `ZH_GLES_TRACE_GPU_TIMERS=0|1` - Async timer queries
- `ZH_GLES_TRACE_MAX_EVENTS` - Ring buffer size
- `ZH_GLES_TRACE_FRAME_INTERVAL` - Sample interval

---

## Implementation Phases

### Phase A: Architecture Map & Schemas (This Document)
✅ Complete - maps all capture points without code changes

### Phase B: Core Flight Recorder
- `GlesTraceSession` - session lifecycle, JSONL writers
- `GlesTraceConfig` - environment variable parsing
- `GlesTraceRingBuffer` - bounded storage
- Scene registry with dynamic registration
- Frame/pass registry

### Phase C: GLES Resource & State Tracking
- Texture registry events (create/upload/delete/bind)
- Buffer registry events
- Shader/program events (compile/link/bind)
- FBO events (create/bind/completeness/delete)
- State change snapshots
- Draw call flight recorder (SUMMARY/DETAILED modes)

### Phase D: Terrain Forensic Module
- Terrain tile visibility tracking
- Atlas texture tracking
- Terrain draw classification (base vs overlay passes)
- Optional readback for diagnostic captures

### Phase E: Tests & Validation
- Synthetic failure scenarios
- Host-side schema validation
- Existing GLES test suite
- arm64 build/ELF validation