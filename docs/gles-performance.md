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
| program key | `VertexShader_Key()` and `CombinerShader_Key()`: a dozen `snprintf` into `std::string`, then a `std::map<std::string, …>` lookup — now a key of bytes and a hash lookup, see Programs |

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

### What a draw paid

A draw names a program with a vertex half and a pixel half, each either an engine program (the game's
own D3D8 shader, transcribed to HLSL and translated HLSL → SPIR-V → GLSL ES) or the fixed-function
generator's, built from the draw's state. `GlesShaders::Program()` answers that on every draw, so its
cost is a cost per draw. It used to be:

| step | per draw |
| --- | --- |
| `VertexShader_Key()` | one `snprintf` plus a `std::string` append per light and per stage |
| `CombinerShader_Key()` | three `snprintf` and three appends per stage, then the pipeline key |
| the program key | two more `std::string` concatenations |
| `std::map<std::string, GlesProgram>::find` | a string comparison per level, about twelve levels |
| **total** | **1075 ns/draw**, measured on the host build |

Split out on that build: `VertexShader_Key()` 499 ns, `CombinerShader_Key()` 451 ns, and the
concatenation plus the map lookup the remaining 125 ns.

In front of that sat a memo of four description pairs searched in order. Four was a guess, and a
scene that alternates five descriptions - terrain, a unit, its shadow, a particle, the water - misses
on every draw after the fifth, so the table above was the cost of most draws in a frame rather than
of a rare one.

The memo also compared whole descriptions with `memcmp`, which is only exact while every byte of both
structs is written. `GlesDevice9::Gpu_Draw` builds the vertex description only for a fixed-function
vertex half, so an engine-vertex draw handed the memo a `VertexPipelineDescription` nobody had
initialised: the comparison read stack bytes, its hits were arbitrary, and it was undefined behaviour
whatever the answer was. The engine half's text does not depend on that description at all.

### The key

`GlesProgramKey` (GlesProgramKey.h/.cpp) is the bytes that decide the text, written field by field:

- the four kinds - fixed/fixed, engine/fixed, fixed/engine, engine/engine - lead the key, so two
  shapes can never share one whatever their descriptions hold;
- an engine half contributes its program id alone, and an engine pixel half also carries the
  `PixelPipelineDescription` it is generated from;
- a fixed-function half contributes the fields its GLSL generator reads, and no others.  A field read
  only inside a branch is written only under the same condition, so two draws that generate one text
  are one key.

Writing the key field by field rather than hashing the structs' memory is what keeps padding and the
stages past `StageCount` out of it: bytes no program reads cannot make two equal descriptions differ.
The host test pins both directions - every field the generators read changes the key, every field they
ignore does not - and the shell script beside it reads the two generator bodies and fails when a field
appears there that the key does not carry, which is the one thing no compiler sees across the two
files.

The text key (`VertexShader_Key`/`CombinerShader_Key` plus the backend tag) still exists, and is still
the name a program is stored under in the map and the name `ZH_GLES_DUMP_PROGRAMS` writes out. It is
built only on the way to building a program.

### The cache

`GlesProgramCache` (GlesProgramCache.h) replaces the four-entry memo: open addressing over a table of
keys, the key's own hash picking the slot, the slot's bytes compared exactly, and a probe walking
forward past a collision. The table grows (load factor 0.7) rather than evicting, because an entry is
a program that still exists in the map behind the cache - dropping it would only cost a rebuild - and
`GlesShaders::Release_All` empties both when the context changes, which is the one time a program must
not be reused. The stored pointer is the address of a `std::map` node, which `std::map` keeps stable
across insertions.

Measured on the same host build, the same eight-description rotation:

| path | per draw |
| --- | --- |
| text key + `std::map<std::string, …>` (what a memo miss cost) | 1075 ns |
| `GlesProgramKey` + hash lookup (what every draw costs now) | 81 ns |

That is the CPU side of the question and nothing else: the driver's `glCompileShader` and
`glLinkProgram` cost is untouched by this and is what the profiler now separates out.

Sampler uniforms are per program, so they are set when the program is bound, not per draw.

### Building programs before the draw that needs them: studied, not done

Three shapes were considered for taking the build off the draw path, and none is here:

- **Compile the scene's programs during the load.**  The engine publishes no list of the descriptions
  a map will draw with; they come out of render state set by the scene as it renders.  A loader that
  guessed them would compile the wrong set, and a program compiled with the wrong description is a
  wrong picture.
- **Keep a table of the programs each map uses.**  It would have to be written by hand per map and
  would drift from the state the map actually sets; nothing would fail when it did, the draws would
  just build again.
- **Compile on a worker thread while the frame runs.**  GLES has one context and it belongs to the
  thread that made it current; `glCompileShader` from another thread without that context is
  undefined.  Moving the work would need a second shared context (not available through the SDL path
  this backend uses) or a command queue that defers every GL call to the render thread - which is
  where the work already is.

What is done instead: a description is built once and every later draw reads it, a refused
description is refused once and the reason is cached, and the profiler counts and times the builds per
two-second window, so a stall during a map load is visible as a number and attributable to generation,
translation, compilation or linking rather than to "shaders".

## Readbacks

`StretchRect` between two render-target surfaces of the same GL format is now
`glBlitFramebuffer`, with the D3D top-left rectangles flipped for GL and the destination's
mirror entry marked current so its stale CPU copy is not uploaded over the result. The
download-and-reupload path remains the fallback for mixed formats and drivers without a
blit entry point, and every remaining readback is counted and timed, because a readback
stalls the pipeline and is the single most expensive thing this backend can do.

## Profiler

`GlesProfiler.h` prints three lines every two seconds when `ZH_GLES_PROFILE=1` is in the
environment (off by default; the counters are integer and double adds either way):

```
GLES perf:  47.3 fps  frame avg 21.1 min 16.4 max 28.7 p95 26.0 ms  cpu 4.2 swap 12.8 ms
  draws 612 (412 indexed)  prog 41  tex 389  fb 6  state 1180/20433  buf 12/20480 B
  ubuf 350/8960 B  texupload 3/786432 B  blits 4  readback 1/1048576 B 1.9 ms  shaders 0
GLES perf: programs 0 built, 0 already compiled, 0 refused of 41  memo 1206/1224 hit (99%)
  lookup 0.10 gen 0.00 translate 0.00 compile 0.00 link 0.00 ms
GLES perf: over 2.0 s, cost is in the present (vsync or mailbox wait): 12.8 of 17.0 ms (75%)
```

`state issued/suppressed` is the direct measure of the state cache: suppressed calls are the ones
that used to reach the driver. `cpu` is the time the device spent between the frame's first
state work and the swap; `swap` is the time `SDL_GL_SwapWindow` blocked, which on Android is
where the vsync wait and the mailbox queue show up.

The program lines are the ones that answer "is this the shaders": how many programs were built and
refused in the window, the memo's hit rate, and the window's time split across the five phases a
program build has - the key and the hash lookup, the GLSL or HLSL text, the HLSL → SPIR-V → GLSL ES
translation, `glCompileShader`, and `glLinkProgram`. The last line names the single largest of those
plus the rest of the CPU and the swap, so a window is attributed to one of: the program cache, shader
generation, translation, compilation, linking, CPU submission, or the present. `ShaderGenerationMs`
and the other four are deltas of `GlesShaders`' own counters, so they cost two `SDL_GetTicksNS` per
draw, about 0.1% of a frame.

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

`GeneralsMD/Code/Tests/run_gles_program_cache_test.sh` is the program half. It compiles the real key
builder against the real `ffvertex.cpp`/`ffshader.cpp` and drives both: the same descriptions make the
same key twice; an engine-vertex draw keyed with a description full of `0xA5` finds the same program
as one keyed with a zeroed description (the bug above); padding and the stages past `StageCount` do
not reach the key; each of the sixteen vertex fields and the fourteen combiner fields the generators
read changes the key when changed; each field they ignore does not; the four kinds never collide;
eight descriptions alternating for a hundred rounds are inserted once and hit 792 times; two hundred
programs grow the table and are all still found; a forced hash collision is resolved by the bytes; a
refused program is not rebuilt on the next draw; a cleared cache hands back nothing, which is what a
new GLES context needs. It also times the two key paths and fails if the new one is not the cheaper
one. The shell script beside it reads the two GLSL generator bodies and fails when a description
field one of them reads is missing from the key, checks that `Gpu_Draw` zeroes the description it does
not build, that the cache is consulted before any text key is built, that `Release_All` empties the
cache, and that a refusal is inserted. It runs in the Android build workflow next to the state tests.

What none of this proves is a frame rate on a device. Frame rates, GPU cost, the driver's real
compile and link times, and the effect of the readback elimination need a physical device and a real
scene; the profiler above is the instrument for that, and no runtime measurement has been made here.
The 1075 → 81 ns/draw figure is the CPU side of the program lookup on an x86-64 host build; it says
nothing about a phone's cache behaviour, and the compile and link numbers it does not include are the
ones that need the device.
