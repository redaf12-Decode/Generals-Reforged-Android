# GLES backend performance

The GLES backend (`PosixDevice/Render/Gles*`) renders the game through SDL's OpenGL ES
context. It worked before this change, but it sent the driver the whole of its state on
every draw and re-uploaded every buffer and constant block in full. This document records
what was measured, what was changed, and what is deliberately still not optimised.

## What a draw cost

Per draw, the backend issued, unconditionally:

| where | calls |
| --- | --- |
| `Apply_State()` | 15-18 `glEnable`/`glDisable`/`glBlendFuncSeparate`/`glDepthFunc`/`glCullFace`/`glColorMask`/`glPolygonOffset`/`glViewport`/`glDepthRangef`/`glStencil*` |
| `Bind_Textures()` | 1 `glActiveTexture`, 1 `glBindTexture`, 4 `glTexParameteri` per stage |
| `Bind_Constants()` | 2 `glBindBufferBase` + 2 full `glBufferData` |
| attributes | 8 `glDisableVertexAttribArray` + `glEnableVertexAttribArray` + `glVertexAttribPointer` per attribute |
| program | `glUseProgram` guarded, but a `glUniform1i` per sampler per draw |
| program key | `VertexShader_Key()` and `CombinerShader_Key()`: a dozen `snprintf` into `std::string`, then a `std::map<std::string, …>` lookup |

None of that changes between consecutive draws in the same batch, and drivers charge for
every call: a state call marks state dirty and forces revalidation at the next draw even
when the value is unchanged.

## The layer that decides which calls are real

`GlesState.h/.cpp` is one object owning the cached state of the context. Everything the
backend sets or binds goes through it, including the resource mirror, so the cache cannot
drift from the context. It caches:

- capabilities: blend enable, blend function (separate alpha), blend equation (separate),
  depth test, depth function, depth mask, stencil test, stencil function, stencil ops,
  stencil write mask, cull face and winding, colour mask, polygon offset, viewport, depth
  range, scissor test and rectangle, `GL_PACK_ALIGNMENT`, `GL_UNPACK_ALIGNMENT`;
- bindings: program, framebuffer, array/element/uniform buffer, uniform block slots, active
  texture unit, the texture bound to each unit, and each texture object's four sampler
  parameters (min filter, mag filter, wrap S, wrap T);
- vertex attributes: enabled state and the whole pointer (buffer name, components, type,
  normalisation, stride, offset) per location.

Every entry starts *unknown*, so a fresh context is configured rather than assumed, and
`ForgetTexture`/`ForgetBuffer`/`ForgetFramebuffer`/`ForgetProgram` drop what a deleted name
could poison. `Reset()` forgets everything after context loss. Two counters, issued and
suppressed, make the effect visible; the host test asserts that a thousand repetitions of
one draw's state cost exactly what the first one cost.

## Uploads

`glBufferSubData` into a store a pending draw may still be reading is undefined by the GLES
spec, so the upload paths distinguish two cases, and it is not an optimisation to blur them:

- **the store is being read** (a draw used it since its last upload): the block is
  re-specified with `glBufferData`, which is what the backend did before — an orphan, so the
  pending draws keep the old store. A range-limited change on a referenced `PosixBufferStorage`
  additionally sends only the changed range with `glBufferSubData` after the orphan, which is
  the reference port's `fullBufferUpload` shape;
- **nothing has been drawn from it since**: the change goes in as `glBufferSubData` of the
  dirty range only.

To know which case applies:

- `PosixBufferStorage` records the byte range a writable lock touched, and whether the lock
  was `D3DLOCK_DISCARD` (whole store, old contents not needed) or a plain/`NOOVERWRITE` lock
  (only the locked range). `GlesResources::Buffer()` uploads that range.
- `GlesResources::Mark_Referenced()` is called by the device for the vertex and index buffer
  of every issued draw, and clears on the next upload.
- Constant blocks keep a CPU shadow: a draw whose vertex or pixel constants are byte-identical
  to the last upload of that block sends nothing at all. That is the common case in a scene
  where many objects share a view's constants.
- `DrawPrimitiveUP`'s user-vertex buffer follows the same rule.

## Programs

`GlesShaders::Program()` was keyed by a string built with `snprintf` on every draw. Descriptions
(`VertexPipelineDescription`, `CombinerDescription`) are built with a `memset` first — the DX11
backend already compares them with `memcmp`, padding included — so a four-entry memo of the
description bytes in front of the map answers an unchanged description with two `memcmp`
calls. Sampler uniforms are per program, so they are set when the program is bound, not per
draw.

## Readbacks

`StretchRect` between two render-target surfaces of the same GL format is now
`glBlitFramebuffer`, with the D3D top-left rectangles flipped for GL and the destination's
mirror entry marked current so its stale CPU copy is not uploaded over the result. The
download-and-reupload path remains the fallback for mixed formats and drivers without a
blit entry point, and every remaining readback is counted and timed, because a readback
stalls the pipeline and is the single most expensive thing this backend can do.

## Profiler

`GlesProfiler.h` prints one line every two seconds when `ZH_GLES_PROFILE=1` is in the
environment (off by default; the counters are integer adds either way):

```
GLES perf:  47.3 fps  frame avg 21.1 min 16.4 max 28.7 p95 26.0 ms  cpu 4.2 swap 12.8 ms
  draws 612 (412 indexed)  prog 41  tex 389  fb 6  state 1180/20433  buf 12/20480 B
  ubuf 350/8960 B  texupload 3/786432 B  blits 4  readback 1/1048576 B 1.9 ms  shaders 0
```

`state issued/suppressed` is the direct measure of the cache: suppressed calls are the ones
that used to reach the driver. `cpu` is the time the device spent between the frame's first
state work and the swap; `swap` is the time `SDL_GL_SwapWindow` blocked, which on Android is
where the vsync wait and the mailbox queue show up.

GPU time is deliberately not measured: GLES 3.x has no core timer query. `EXT_disjoint_timer_query`
cannot be relied on to exist, and a synchronous query would stall exactly what is being
measured. GPU cost is inferred from `cpu` and `swap` instead.

## Not implemented, on purpose

- **Persistent buffer mapping** (`EXT_buffer_storage` + `GL_MAP_PERSISTENT_BIT`). The reference
  port uses it to turn a dynamic buffer update into a `memcpy` into coherently mapped memory,
  with several copies per buffer and fences to know when a copy is free. That is a large change
  with driver-specific hazards — the reference's own comments record flickering on tile-based
  GPUs when a write landed in bytes an issued draw still read — and it needs extensions this
  backend does not require. It is not worth doing without a device to verify it on, and a
  fallback that silently degrades would hide the difference.
- **A GPU-side query for occlusion or timing.** Not used by the engine's GLES path.
- **Deferred command submission.** The engine calls the device directly from its render thread;
  the SDL_GPU backend batches, this backend issues immediately, and that difference is part of
  why the two are not sharing code.

## Verification

`GeneralsMD/Code/Tests/run_gles_state_test.sh` compiles `GlesState.cpp` against a mock entry-point
table on the host and drives it: repeated identical state reaches the driver once; every changed
value is passed through; alternating textures bind every time and re-binding the same one does
not; forgotten names re-bind; a reset context is configured from scratch; uniform block slots,
attribute pointers and pixel-store state are tracked independently. It runs in the Android build
workflow next to the storage host tests.

What this does **not** prove is a frame rate on a device. Frame rates, GPU cost and the effect
of the readback elimination need a physical device and a real scene; the profiler above is the
instrument for that, and no runtime measurement has been made here.
