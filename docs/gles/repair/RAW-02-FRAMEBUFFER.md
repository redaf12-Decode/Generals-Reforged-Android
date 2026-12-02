# RAW 02 — GLES depth attachments and framebuffer compatibility

Task identifier: **RAW 02 — GLES Depth Attachment and Framebuffer Compatibility Repair**
Branch: `Kilo/dist-code-link-fix`
Predecessors: `71dc535` (RAW 00), `f4d0b44` (RAW 01)

**Status: `STATICALLY_REVIEWED`.** Implemented and read back; not built, not run, no device.

---

## 1. The refusal this phase removes

The projected-shadow target is created at 512x512 (`W3DProjectedShadow.cpp:86-87`,
`DEFAULT_RENDER_TARGET_WIDTH/HEIGHT`), the sea reflection at 256x256 and the map-water reflection at
512x512 (`W3DWater.cpp:131-132`), and all three bind the 800x600 back-buffer depth.  The refusal text
the device printed names 512x512, which matches the shadow and map-water targets.

The device log reported, once per refused draw:

```
the depth surface is 800x600 but the color target is 512x512
```

It came from `GlesResources::Depth_Renderbuffer`, which refused any depth surface whose **image
size** differed from the requested colour-target size.

RAW 00 recorded 76 depth-size mismatch refusals and 10,657 render-target refusals, and read the
second number as the refused *draws* that follow each refused target (the refusal is not cached, so
every draw into the same target repeats it — RAW-00-BASELINE §4.4).  That mapping stays a
hypothesis: the capture carries category counts, not target sizes.

The renderer never attaches the D3D9 depth image to GL.  It creates its own renderbuffer
(`glRenderbufferStorage`) and attaches that, so the surface's image size is not what GL sees.  The
check was a proxy for a real GL constraint — GL *does* require the depth attachment to match the
colour attachment — but it applied the constraint to the wrong object, and it made a legal D3D9
binding impossible.

---

## 2. What Direct3D 9 actually does (read from source)

| Fact | Evidence |
| --- | --- |
| A depth surface may be **larger** than its colour target; only `>=` is required. | Microsoft `IDirect3DDevice9::SetRenderTarget`: "the depth stencil surface must have dimensions greater than or equal to the render target". |
| `Set_Render_Target(surface, true)` attaches the **back buffer's** depth surface, at the back buffer's size. | `dx8wrapper.cpp:4556-4557` `_Get_Non_MultiSampled_Depth_Buffer()`, which returns NULL without MSAA (`dx8wrapper.cpp:4410`), else `DefaultDepthBuffer` captured at `dx8wrapper.cpp:4514`. |
| The engine uses that path for the water reflection target. | `W3DWater.cpp:3347` `Set_Render_Target_With_Z(texture)` with no Z texture → `Set_Render_Target(surf, true)` (`dx8wrapper.cpp:4383`). |
| … and clears depth immediately after binding it. | `W3DWater.cpp:3353/3357` `WW3D::Begin_Render(clear, true, ...)` → `ww3d.cpp:878` `DX8Wrapper::Clear(clear, clearz, ...)`. |
| The projected-shadow target uses the same path, and does **not** clear depth. | `W3DProjectedShadow.cpp:2333` → `texproject.cpp:1142` `Set_Render_Target_With_Z(rtarget, NULL)`; `texproject.cpp:1160` `bool zclear = ztarget != NULL;` → false. |
| The shadow pass runs **before** the opaque scene is flushed. | `W3DScene.cpp:1261` `DoShadows(rinfo, false)` precedes `TheDX8MeshRenderer.Flush()` (`W3DScene.cpp:1262`). |
| So at the shadow pass the default depth buffer holds only what the frame's `WW3D::Begin_Render` clear left (1.0), unless an earlier pass drew. | Same call order. |
| Bloom and the post passes use **colour-only** targets. | `W3DShaderManager.cpp:737` `_Set_DX8_Render_Target(s_bloomSurface[0], NULL)`. |
| Depth contents are **never read back** to the CPU. | `GetDepthStencilSurface` appears only to save/restore or to attach (`W3DShaderManager.cpp:733, 3309`, `dx8wrapper.cpp:4514, 4645`); no `LockRect` on a depth surface exists. |
| Depth surfaces are created and released through the D3D9 device; the engine never destroys one that a target still names. | `dx8wrapper.cpp:4408-4423` creates the non-MSAA depth lazily; `_RTTDepthBuffer` is released with the device. |

### 2.1 Conclusion drawn from the audit

The depth *contents* the engine depends on are:

- **cleared** for water (it clears before drawing), and
- **freshly cleared** for the shadow pass in the normal frame order (it runs before the scene
  flush), and
- **never read back**.

A private renderbuffer, created at the target size and cleared once before first use, therefore
reproduces the meaningful behaviour.  It does not reproduce one pathological case — a shadow pass
that runs after the opaque scene has already written depth would, in D3D9, depth-test against the
main scene's depth.  That case is recorded in §6 as unproven, not silently claimed as equivalent.

---

## 3. The model implemented

This is RAW 00 §4.6's **Option 1** — "allocate (or reuse) a depth renderbuffer at the colour
target's size", the rule D3D9 effectively applied.

`Gles_Depth_Key` (`GlesResources.h`) replaces the bare `Gles_Owner` as the depth registry key:

```cpp
struct Gles_Depth_Key
{
        Gles_Owner Surface;   // the D3D9 depth surface object + its lifetime
        unsigned   Width;     // the target size the renderbuffer is made for
        unsigned   Height;
        D3DFORMAT  Format;    // the depth surface's format
        bool       Stencil;   // whether that format carries stencil
};
```

- One renderbuffer per **(surface, lifetime, target size, format, stencil)**.
- Two colour targets of the same size that name the same depth surface share one renderbuffer
  (reference counted, as before).
- Two colour targets of *different* sizes that name the same depth surface get one renderbuffer
  each.  This is the case that was refused 10,657 times.
- `Gles_Depth_Key_Of(depth, width, height)` builds the key; `Depth_Renderbuffer` returns the
  canonical key so callers never construct one by hand.

The D3D9 surface's own image size is now only *reported*, never a constraint.  A depth surface
smaller than the target is also accepted: GLES can store it at the target size, and refusing would
turn a renderable frame into a refusal.  D3D9 would reject that binding, so it cannot occur in the
engine; if it ever does, the log says so.

Everything else is unchanged:

| Property | Where it lives | Status |
| --- | --- | --- |
| Ownership / destruction notification | `DepthEntry::Owner`, `Resource_Destroyed` → `OwnerAlive = false` | unchanged, now applied per size |
| Reference counting | `DepthEntry::References`, `Release_Depth` | unchanged |
| Invalidation on owner death | `Collect_Dead` marks every entry of that owner dead | unchanged (iterates all entries) |
| Context loss | `Release_All` / `Release_Everything` deletes every target then every depth | unchanged |
| Clear-once | `DepthEntry::NeedsClear`, `Take_Depth_Clear` / `Take_Depth_Clear_Key` | unchanged, now per size |
| Completeness | `CheckFramebufferStatus` before a target is returned | unchanged |
| Attachment cleanup | `Delete_Target` releases, never deletes, a registry depth | unchanged |

---

## 4. The case matrix from the brief

| # | Case | Behaviour now | Verified by |
| --- | --- | --- | --- |
| 1 | Matching colour and depth dimensions | One renderbuffer, shared by every same-size target | `Test_Shared_Depth_Identity`, `Test_Depth_Size_Key` |
| 2 | 512x512 colour with a larger 800x600 depth surface | Accepted; a 512x512 renderbuffer is made from the surface's format | `Test_Render_Target_Transitions` (16x16 surface, 8x8 target) |
| 3 | Several colour targets sharing a compatible depth resource | One renderbuffer, reference counted | `Test_Shared_Depth_Identity` |
| 4 | The same depth owner used by differently sized targets | One renderbuffer per size, both live at once | `Test_Depth_Size_Key` |
| 5 | Colour-only targets | No depth attachment, no registry entry | `Test_Color_Only_Target`, `Test_Resources_And_Targets` |
| 6 | Targets requiring depth and stencil | `D24S8` → `GL_DEPTH24_STENCIL8` on `GL_DEPTH_STENCIL_ATTACHMENT`; `D24X8`/`D16` → depth only | `Test_Render_Target_Transitions` |
| 7 | Target destruction while resources are cached | `Delete_Target` releases the reference; the last release deletes the name | `Test_Depth_Size_Key`, `Test_Shared_Depth_Identity` |
| 8 | Context loss and reconstruction | `Release_Everything` deletes targets then depths; a new context re-creates them | code path only (needs a device) |
| 9 | Repeated creation and destruction | `Test_Depth_Surface_Lifetime`, `Test_Depth_Size_Key` | host test |
| 10 | Back-buffer FBO fallback | Keyed by `FrameWidth`x`FrameHeight`; a resize is a new size, so a new renderbuffer | `GlesDevice9::Back_Target` (device-only) |

---

## 5. Diagnostics

Every depth line now names the fields that decide the answer, and is rate-limited (first 24 lines
of a session, then one in 256) so a rebuild storm cannot flood a phone log:

```
GlesResources: depth surface <p> lifetime=<n> made renderbuffer <name>: target 512x512
               depth-surface-image 800x600 format=0x15 stencil=1 refs=1
GlesResources: depth surface <p> lifetime=<n> reuses renderbuffer <name>: target 512x512
               depth-surface-image 800x600 format=0x15 stencil=1 refs=2
GlesResources: framebuffer <fbo> complete 512x512 colour=<t> depth=<rb> with-stencil shared-depth
               refs=2 depth-surface <p> lifetime=<n> image 800x600 depth-storage 512x512
               format=0x15 depth created
```

and on failure:

```
the framebuffer is incomplete (0x8cd6): target 512x512 colour-image 512x512 depth=12
depth-storage 512x512 format=0x15 stencil=1 depth-surface <p> lifetime=<n> image 800x600,
depth created
```

The two size checks that remain also name both sizes:

- `the render-target image is AxB but the target is CxD; GL requires them equal`
- `a borrowed depth surface of AxB cannot be attached to a CxD target`

New session counters, printed with the device's shutdown summary:

```
GlesDevice9: N depth renderbuffers live, C created, R reused
```

A `created` count that keeps climbing over a session means targets are being rebuilt, not that the
sizes are wrong.

---

## 6. Assumptions and cases not proven

| Item | Status | What would settle it |
| --- | --- | --- |
| A shadow pass that runs after the opaque scene would depth-test against stale scene depth in D3D9; GLES tests against the cleared private buffer | **assumption, divergence possible** | `DoShadows` ordering (`W3DScene.cpp:1261`) says the pass runs first, but the water and post passes run later and could reorder on another map; a device A/B of shadow shape |
| A depth surface *smaller* than the target | **accepted deliberately** | cannot occur through `Set_Render_Target`, which would fail in D3D9 |
| Whether the driver really returns `FRAMEBUFFER_COMPLETE` for a depth renderbuffer created at a different size than the D3D9 image | **assumption** | the completeness line on a device; the host test cannot prove a driver |
| Whether depth contents survive between two binds of the same target | **not relied on**; cleared once at creation, and every audited pass clears or ignores depth | a device capture with `ZH_GLES_DIAGNOSTICS=1` |
| Context loss with live targets | code path only | a device background/foreground cycle |

---

## 7. Tests written, not executed

`GeneralsMD/Code/Tests/gles_validation_test.cpp`:

- `Test_Render_Target_Transitions` — the old "mismatched depth is refused" assertion is replaced by
  "a larger depth surface is attached", checking the renderbuffer is made at the target size and
  keeps the surface's format and stencil.
- `Test_Depth_Size_Key` — two target sizes on one surface make two renderbuffers; returning to a
  size reuses it; a second colour target at the same size shares it; releasing the last target of
  each size deletes exactly two names.
- `Test_Depth_Clear_Per_Size` — each size is cleared once, and building the second size does not
  re-arm the first.
- `Test_Color_Only_Target` — no depth attachment, no registry entry, no clear request.
- `Test_Depth_Surface_Lifetime` — destroying the surface retires its renderbuffer once; a
  replacement surface does not inherit the dead one's storage.

`GeneralsMD/Code/Tests/run_gles_validation_test.sh` gains four source pins: the key exists, the
device keys the back-buffer depth by its own size, and the old dimension refusal is gone.

**Neither was compiled or run.** The phase rules forbid building and running tests locally.

---

## 8. Verification state

- **Build executed:** no.
- **Tests executed:** no.
- **Emulator or device used:** no.
- **Static review:** yes — every changed hunk was read back at HEAD.
- **CI:** not run (nothing pushed).
- **Phone verification still required:** yes — the 10,657 refusals should become a handful of
  depth lines; the shadow and water passes should draw; the `created` counter should stay small.

---

## 9. Phase record

1. **Original problem.** The capture recorded 10,657 refusals in the render-target category and 76
   in the depth-size category: draws were being refused, not drawn differently.
2. **Root cause confirmed from source.** `GlesResources::Depth_Renderbuffer` required the D3D9
   depth surface's size to equal the render target's. Direct3D 9 allows the depth surface to be
   *at least* as large (`IDirect3DDevice9::SetRenderTarget`), and the engine relies on that: the
   water and projected-shadow targets attach the 800x600 back-buffer depth to 256x256 and 512x512
   colour targets (`§2`). GL ES requires equality, so the backend refused instead of allocating
   storage at the target's size.
3. **Changes made.** `Gles_Depth_Key` (surface identity and lifetime, target size, format, stencil);
   a registry of shared depth renderbuffers with references, one renderbuffer per
   (surface, size); a private target-sized renderbuffer where D3D9 used the larger shared surface;
   a one-shot clear for freshly made depth; diagnostics that name the surface and its storage
   (`§3`, `§5`).
4. **Files modified.** `GlesResources.h`, `GlesResources.cpp`, `GlesDevice9.h`, `GlesDevice9.cpp`,
   `Tests/gles_validation_test.cpp`, `Tests/run_gles_validation_test.sh`,
   `docs/gles/repair/RAW-02-FRAMEBUFFER.md`.
5. **Files deliberately left unchanged.** Depth formats and the stencil policy; every engine file —
   `dx8wrapper.cpp`, `W3DWater.cpp`, `texproject.cpp` and `W3DProjectedShadow.cpp` are read, not
   edited (`§2`); no draw, state or shader path.
6. **Static verification performed.** Every hunk read back; the key's equality and ordering read
   against its uses; the four source pins of `run_gles_validation_test.sh` executed against HEAD.
7. **Tests added but not executed.** Four depth cases (equal, larger, smaller, shared-then-resized)
   in `gles_validation_test.cpp`, plus the four source pins. Not compiled, not run.
8. **Device-only verification required.** That the 10,657 refusals become a handful of depth lines,
   and that water and projected shadows still look right with target-sized depth (`§6`).
9. **Items that could not be completed.** The shadow pass's depth ordering is argued from source
   but not observed (`§6`).
10. **Known regressions or remaining risks.** R1 (target-sized depth changes depth-buffer contents
    for those passes) and R9 (one D3D9 depth surface now backs several renderbuffers, so contents
    no longer alias across sizes).
11. **Commit SHA.** `0655e12` — `fix(gles): key depth attachments by target size`.

Status: **STATICALLY_REVIEWED**.
