# GLES Dynamic Vertex and Index Buffer Audit — RAW 8.3

Status: implementation and host validation complete; Adreno 810 device validation is still outstanding.
Branch: `Kilo/dist-code-link-fix`
Host date: 2026-12-01
Renderer: `GlesDevice9` (D3D9 API -> native OpenGL ES 3.x)
Scope: dynamic vertex/index buffer creation, lock/unlock, upload, reuse, draw offsets and bounds.
No render thread, persistent mapping or MYSORE threading design was added.

A buffer bind succeeding, a draw being submitted or `ENGINE_READY` being reached does not prove the
geometry is right. The tests below check the bytes a later draw would read, not just the call count.

## 1. Path and sources

```text
DX8VertexBufferClass / DX8IndexBufferClass
  -> PosixVertexBuffer9 / PosixIndexBuffer9             D3D9 resource + CPU shadow
  -> PosixBufferStorage::lock / mark_dirty / unlock      offset, size, DISCARD/NOOVERWRITE, version
  -> GlesResources::Buffer                               version -> glBufferData/glBufferSubData
       -> GlesState::BindBuffer                         cache-aware target bind
  -> GlesDevice9::Gpu_Draw                              stride, base offset, index offset, Draw*
  -> Android GLES driver
```

Files inspected or changed:

- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesResources.{h,cpp}`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.{h,cpp}`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesDiagnostics.{h,cpp}`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/PosixResources9.{h,cpp}`
- `GeneralsMD/Code/GameEngineDevice/Source/PosixDevice/Render/GlesState.cpp`
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/dx8vertexbuffer.cpp`
- `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/dx8indexbuffer.cpp`
- `GeneralsMD/Code/Tests/gles_buffer_test.cpp`
- `GeneralsMD/Code/Tests/run_gles_buffer_test.sh`

## 2. Findings

| ID | Severity | Confidence | Location | Finding |
|---|---|---|---|---|
| B-01 | Critical | High | `GlesResources::Buffer` (`GlesResources.cpp:381`) | A partial update after a submitted draw orphaned with `glBufferData(NULL)` and then uploaded only the dirty range. Every byte outside the lock became undefined in the new store. |
| B-02 | High | High | `GlesDevice9::Gpu_Draw` (`GlesDevice9.cpp:1354`) | Vertex attributes used `GlesShaders::Layout::Stride` instead of the D3D9 stride supplied by `SetStreamSource`. A padded stream was read at the wrong spacing. |
| B-03 | High | High | `GlesDevice9::Gpu_Draw` | No validation of stream byte offsets, start vertex/index, base vertex, declared vertex count or index count before GLES read them. D3D9 debug validation would catch this; GLES leaves it undefined. |
| B-04 | High | High | `GlesResources::Buffer` | `glBufferData`/`glBufferSubData` errors were ignored and the version was advanced anyway. A failed upload left a stale or undefined store that later draws still used. |
| B-05 | Medium | High | `GlesResources::Buffer` | Every store used `GL_DYNAMIC_DRAW`, including static managed geometry. This is a performance hint defect, not a visual corruption. |
| B-06 | Medium | High | `GlesDevice9::Gpu_Draw` / `GlesResources::Buffer` | The `D3DPT_*` index count (`reads`) and `StartIndex * indexSize` arithmetic had no overflow/limit check, and a zero stream stride was not refused. |
| B-07 | Low | High | `GlesDevice9::Gpu_Draw` streaming UP buffer | `GenBuffers` failure was not handled; the draw could bind name 0 and upload into whatever the driver considered current. |

### B-01 — Partial update after a draw lost untouched vertices

Actual behavior before the fix:

```cpp
} else if (entry.Referenced) {
    Api.BufferData(target, length, NULL, GL_DYNAMIC_DRAW);          // fresh, undefined store
    Api.BufferSubData(target, begin, end - begin, bytes + begin);   // only the dirty range
}
```

`Referenced` is set by `GlesDevice9::Gpu_Draw` after a submitted draw (`Mark_Referenced`). The CPU
shadow (`PosixBufferStorage::m_bytes`) still contains all vertices, but the new GL store receives only
`[begin,end)`. The next draw reads undefined bytes for every other vertex.

This is reachable from normal engine code, not a hypothetical API misuse:

- `DX8VertexBufferClass::AppendLockClass` locks a subrange (`dx8vertexbuffer.cpp:280`).
- `DX8IndexBufferClass::AppendLockClass` does the same for indices (`dx8indexbuffer.cpp:276`).
- `DX8Wrapper::Draw` submits indexed draws immediately after those writes.

Expected D3D9 behavior: `Lock(offset,size)` with no `DISCARD` preserves every byte outside the locked
range. `DISCARD` may throw the old contents away, but a non-discard partial lock may not.

Why it produces the reported symptoms: one draw's partial update erases other vertices from the GL
store. Later draws then show repeated geometry from the dirty range, missing triangles, or vertices
read from undefined memory. The CPU-side picture can be correct while the GPU-side copy is not, which
is exactly the "host/device disagree" shape of the Adreno defect.

Evidence: old branch had `BufferData(NULL)` in the `Referenced` path; the new host test
`gles_buffer_test.cpp` writes a patterned buffer, marks it referenced, changes four bytes, and checks
the untouched bytes. The old code failed that check; the new code passes.

Correction: when a referenced store must be replaced, re-specify the whole CPU shadow:

```cpp
Api.BufferData(target, length, storage.bytes(), entry.Usage);
```

This is a bounded, one-call orphan. It preserves all data and avoids a GPU/CPU wait. When the store
has not been drawn from, a `glBufferSubData` of the dirty range is still used.

Regression risk: bandwidth increases for a partial update after a draw (whole buffer instead of one
range). The alternative is an actual ring or a fence wait; neither is justified in this phase. No
correctness risk to a non-referenced update because that path is unchanged.

### B-02 — The draw used the layout stride, not the stream stride

Actual behavior:

```cpp
unsigned stride = layout.Stride;          // FVF-derived
...
State.VertexAttribPointer(..., stride, baseOffset + attribute.Offset, vertexBuffer);
```

D3D9's vertex stride is the `stride` argument to `SetStreamSource`, stored as `StreamStrides[0]`.
`GlesDevice9::Gpu_Draw` already logged `StreamStrides[0]` in its first-draw diagnostic, but did not use
it for the attributes. `PosixDevice9::SetStreamSource` (`PosixDevice9.cpp:1112`) and
`DX8Wrapper::Set_Owned_Geometry` (`dx8wrapper.cpp:5778`) make the stream stride authoritative.

Expected D3D9 behavior: the vertex buffer is an array of records whose pitch is the stream stride;
the FVF gives the offsets inside a record, not necessarily a tightly packed record.

Why it matters: a stream with padding or a different record size reads each vertex from the wrong
bytes. Position and texture coordinates come from neighbouring vertices, producing stretched,
repeated or garbage triangles. The engine's normal FVF meshes are usually tightly packed, so this
may be latent for many draws; any non-packed path is affected immediately.

Evidence and confidence: source comparison is direct, and `GlesDevice9`'s own diagnostic proves the
two values are separate. Confidence high that the code was wrong; confidence medium that a shipped
draw used a non-equal stride. The correction is still required by the D3D9 contract.

Correction: use `call.UserStride` for `DrawPrimitiveUP` and `StreamStrides[0]` for a stream, as the
draw path now does. Refuse a zero stride instead of silently reading with stride 0.

Regression risk: a caller that set a stride inconsistent with its FVF now reads with that stride
rather than the FVF layout. That is the correct D3D9 behavior; the engine's call sites already pass
the matching `sizeof` or declared stride.

### B-03 — No GPU-side bounds validation

Actual behavior: the draw computed `reads = vertex_count(type, primitiveCount)` and used
`StreamOffsets[0]`, `StartVertex`, `StartIndex` and `BaseVertex` directly. The CPU capture path has
bounds checks (`PosixDevice9Capture.cpp:172` and `:185`), but they are diagnostic and run only when a
capture is requested. The shipping GLES path had none.

Expected D3D9 behavior: the debug runtime validates the vertex/index range; the retail runtime leaves
an invalid range undefined. A renderer must not deliberately hand an out-of-range pointer to GL,
where it can produce a driver error, a read into an adjacent allocation, or silent missing geometry.

Why it matters: an incorrect buffer offset or stale size is exactly the class of defect that appears
as missing or corrupted geometry after a dynamic update. Without a check, the first visible symptom
is on the phone, not in the host tests.

Correction: two pure range rules, used before the draw names the buffers:

- `GlesResources::Buffer_Vertex_Range` (`GlesResources.cpp:449`): checks `streamOffset`, `stride`,
  `firstVertex`, `vertexCount`, overflow, and the end against the CPU shadow length.
- `GlesResources::Buffer_Index_Range` (`GlesResources.cpp:477`): checks `indexSize` (2/4),
  `startIndex`, the primitive index count, overflow, and the index buffer length.

`GlesDevice9::Gpu_Draw` calls them before upload/draw and refuses the draw with a named reason on
failure. Indexed draws use `BaseVertex + MinVertex` and the declared `VertexCount` for the vertex
range when the engine supplied a nonzero count.

Regression risk: a caller that supplied a knowingly-overestimated `VertexCount` or a min/base pair
outside the buffer is now refused rather than drawn. That is a correctness improvement, but the
engine's own draw arguments must be checked on device; a false refusal is visible in the refusal
counter and the named reason.

### B-04 — Upload failures advanced the version

Actual behavior: `GlesResources::Buffer` called `glBufferData`/`glBufferSubData`, then unconditionally
set `entry.Version = storage.version()`, `entry.Length`, and cleared the dirty range. A
`GL_OUT_OF_MEMORY`, `GL_INVALID_VALUE` or another error left the GL name in the cache but not holding
the CPU image. The next draw found the version current and used the bad store.

Expected D3D9 behavior: a failed lock/update is an error; the old contents remain defined or the
resource is lost, but the renderer must not treat a failed update as current.

Correction: after a changed store, check `Api.GetError`; on failure delete the GL name, erase the
cache entry, increment `BufferFailures`, and return 0. `GlesDevice9` refuses the draw when the buffer
is 0. The next bind rebuilds from the intact CPU shadow. `Buffer_Failures` is included in the
opt-in diagnostic line as `buffer_upload_failures=`.

Regression risk: one `glGetError` per changed buffer upload. This is not per draw when the buffer is
unchanged, and it turns an undefined store into a named refusal. A driver that reports a stale error
from an unrelated earlier call can cause a conservative rebuild; that is safer than using the
possibly-stale store.

### B-05 — Usage flags were ignored

Actual behavior: every `glBufferData` used `GL_DYNAMIC_DRAW`. The D3D9 usage flags are kept in
`PosixVertexBuffer9::m_info.usage` / `PosixIndexBuffer9::m_info.usage` but were not consulted.

Expected D3D9 behavior: `D3DUSAGE_DYNAMIC` marks a buffer that is rewritten often; `D3DPOOL_MANAGED`
static meshes are uploaded and then mostly read. The GL hint should follow the resource's expected
access, not be uniformly dynamic.

Why it matters: on Adreno-class drivers a dynamic hint can place or manage the allocation in a way
that is slower for static mesh draws. It does not itself corrupt vertices.

Correction: `PosixVertexBuffer9::usage()` and `PosixIndexBuffer9::usage()` expose the D3D9 flags.
`GlesDevice9::Gpu_Draw` chooses `GL_STREAM_DRAW` for `D3DUSAGE_DYNAMIC` and `GL_STATIC_DRAW` otherwise.
`GlesResources::Buffer` stores the chosen hint in `BufferEntry::Usage` and uses it for the initial and
orphaned stores. `GL_DYNAMIC_DRAW` remains the default for any caller that does not supply a hint.

Regression risk: a managed buffer that is later updated frequently gets `GL_STATIC_DRAW`; the hint is
not a correctness constraint and the CPU shadow still updates it. If profiling shows a hot managed
stream, a future phase can choose by update rate without changing this contract.

### B-06 — Offset arithmetic and zero stride

Actual behavior: the index byte offset was `call.StartIndex * indexSize` with `indexSize` as
`size_t`, and no check that the start plus `reads` fit the index buffer. A zero stream stride was
passed to `VertexAttribPointer`.

Expected D3D9 behavior: `start_index` is a valid index into the index buffer, and a stream has a
nonzero stride. The D3D9 runtime rejects an out-of-range start or an invalid stride.

Correction: `Buffer_Index_Range` checks `startIndex`, `reads` and buffer length, including a
`uint64_t` overflow guard; `Buffer_Vertex_Range` rejects `stride == 0` and checks its arithmetic.
The draw uses `indexRange.Begin` for the GL pointer and refuses on a bad range.

Regression risk: none for valid D3D9 calls; invalid calls now produce a refusal instead of undefined
GPU reads. The range check assumes `reads` is the index count, which is how D3D9 spells a primitive
count for every supported topology.

### B-07 — Streaming UP buffer creation

Actual behavior: `GlesDevice9::Gpu_Draw` called `GenBuffers` if the cache name was zero, then bound and
uploaded without checking that a name was produced. The upload size is an upper bound,
`PrimitiveCount * 3 * stride`, which is safe for every topology (a strip/fan uses fewer than three
per primitive).

Expected D3D9 behavior: a failed resource creation is an error; a draw must not proceed from a null
buffer.

Correction: check `UpVertexBuffer` after `GenBuffers` and refuse with a named reason. The existing
reuse rules remain: grow or orphan when `UpReferenced`, otherwise `BufferSubData` at offset 0. The
buffer is still deleted with the context in `Release_All`.

Regression risk: none; it adds a failure path for a driver refusal that previously produced a
misleading draw.

## 3. Strategies compared

| Strategy | Correctness | Cost / risk | Decision |
|---|---|---|---|
| `glBufferSubData` into the existing store | Correct only when no submitted draw can still read it. | Cheapest. | Used when `Referenced` is false. |
| Orphan with `glBufferData`, then fill the dirty range | **Incorrect** for a partial D3D9 lock: untouched bytes undefined. | Cheap but loses geometry. | Rejected and removed. |
| Orphan with `glBufferData` and upload the whole CPU shadow | Preserves every byte; no CPU wait. | Full buffer bandwidth on a partial update after a draw. | Selected. |
| Ring buffer with rotating offsets | Correct with careful per-draw offsets and bounds. | Requires changing every draw to carry a ring offset, more state, and a safe reuse policy; the engine exposes one D3D buffer, not a ring API. | Deferred. |
| Fences / `glClientWaitSync` | Correct synchronization. | Adds a wait or a fallback path; not needed when the CPU shadow can replace the whole store. | Not used. |
| Persistent mapping | Fastest for some drivers. | Explicitly out of scope; platform/support assumptions. | Not used. |

Selected strategy: **one CPU shadow per D3D9 buffer, in-place subdata until a draw references the
store, then a whole-shadow orphan on the next partial change**. This is the smallest strategy that
keeps D3D9 lock semantics without a render thread or vendor-specific synchronization.

### Synchronization

- `GlesResources::Mark_Referenced` is called after the actual `DrawArrays`/`DrawElements` submission
  in `GlesDevice9::Gpu_Draw`.
- The next changed upload sees `Referenced` and uses `glBufferData` to replace the store instead of
  writing into a store the GPU may still read.
- No `glFinish`, `glFenceSync`, `glClientWaitSync`, persistent map or mapped-range call was added.
- The only new driver query is one `glGetError` after a buffer store changes; it is not on the
  unchanged-buffer fast path.
- A failed store is deleted and rebuilt rather than reused.

## 4. Validation

New focused test: `GeneralsMD/Code/Tests/run_gles_buffer_test.sh` — **49 checks passed**. It drives
the real `GlesResources` against a recording GLES whose buffer stores are real byte arrays:

- first upload writes the complete CPU shadow;
- a partial lock before a draw uses `glBufferSubData` and preserves untouched bytes;
- a partial lock after `Mark_Referenced` re-specifies the whole store and preserves untouched bytes
  (the regression that the old code failed);
- `D3DLOCK_DISCARD` re-specifies the whole store;
- static buffers request `GL_STATIC_DRAW`, dynamic buffers `GL_STREAM_DRAW`;
- an injected `GL_INVALID_OPERATION` returns 0, deletes the GL name, counts one failure, and a later
  bind rebuilds the intact shadow;
- vertex/index range checks cover stream offsets, start vertices, `StartIndex`, index32 element
  sizes, zero stride and overflow;
- `PosixBufferStorage` lock/unlock counts, dirty ranges, out-of-range locks and unmatched unlocks.

The existing suite was rerun unchanged plus this test:

```text
gles_buffer_test              49 checks
gles_state_test               83 checks
gles_texture_test            109 checks
gles_texture_levels_test      55 checks
gles_validation_test         188 checks
texcoord                     115 checks
...
all 14 run_gles_*.sh scripts exit 0
```

`gles_validation_test` also checks the new `buffer_upload_failures=` field in the opt-in diagnostic
line.

Android CI (native arm64 build and APK packaging) is the link proof for the changes in
`GlesDevice9.cpp`; the host tests do not compile that file because it needs the full game headers
and SDL/EGL. The device run remains the visual gate.

## 5. Residual risks and next checks

- No Adreno 810 device run was made in this phase. A green upload count still does not prove the
  frame, water, HUD or dynamic shadows use the right bytes.
- The indexed vertex-range check uses the engine's declared `MinVertex`/`VertexCount`; it does not
  scan every index. A caller that declares a range and then indexes outside it is still undefined,
  as it is in D3D9 without the debug runtime.
- The selected whole-shadow orphan can upload more bytes than the dirty range when partial updates
  follow draws. Profiling should compare `BufferBytes` and frame time before considering a ring.
- `GL_STATIC_DRAW` for managed buffers is a hint; a heavily rewritten managed buffer may be better
  served by a dynamic hint if profiling shows it.
- No vertex-buffer creation or index-buffer format changes were made beyond the usage accessor and
  range validation; texture and framebuffer behavior was not touched.
