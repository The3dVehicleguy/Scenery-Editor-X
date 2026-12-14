---
goal: Cut the renderer's per-frame CPU cost and tidy the shader tree - command recording, the night lights, draw-call matrices, dead and duplicated shader code, and the shader bugs found on the way
version: 1.0
date_created: 2026-12-13
last_updated: 2026-12-13
owner: Scenery Editor X renderer (Coalition of Freeware Developers)
status: 'In progress'
tags: [refactor, performance, renderer, vulkan, shaders, lights]
---

# Introduction

![Status: In progress](https://img.shields.io/badge/status-In%20progress-yellow)

Since the last performance pass (GPU scene culling and instancing, two-phase Hi-Z occlusion, the CPU draw list) the
renderer has gained the X-Plane 12 environment passes (atmosphere, CACAO, screen-space reflections, the FFT ocean),
airport signs, sign kits, draped objects and, with #140, tiled lights and X-Plane 12's three-layer light billboards.
This plan records a fresh review of where a frame's time goes and the work that follows from it.

The editor is CPU-bound at the large test airports. At KORD's `aerial_sunp40` view (Release, before this work) a frame
takes 20.4 ms (49 fps): the render thread spends 16.6 ms in `Renderer::Tick` against 8.1 ms of GPU work, and the main
thread 3.5 ms. The main and render threads run one after the other, so a frame costs the sum of both. At night the same
airport drops to about 24 fps: the main thread's `SceneObjects::Tick` takes about 14 ms and the render thread spends
about 10 ms on lights alone.

The review covered three areas, each read by its own reviewer and then checked by an adversarial verifier that tried
to refute every finding against the code: the CPU frame path, the Vulkan backend (`renderer/vulkan/`), and the shader
tree (`resources/shaders/`). The findings below are the ones that survived, with the verifier's verdict.

## 1. Requirements & Constraints

### Findings - command recording (`renderer/vulkan/command_list.cpp`)

- **FND-001 (confirmed)**: `Shader::GetHash()` hashed every stage's whole SPIR-V with FNV-1a on every
  `SetPipelineState` call, about 4-6 MB a frame at KORD - an estimated 3.5-5.5 ms of the 10 ms "Record passes".
- **FND-002 (partly confirmed)**: every graphics pipeline bind ended the dynamic rendering pass and began a new one,
  even when the next pipeline draws into the same attachments without clearing - about 0.3-1 ms a frame, and a load /
  store of every attachment on the GPU each time.
- **FND-003 (partly confirmed)**: dirty flags are set without change checks, so set 0 and the bindless sets are bound
  again after every dirty bind (under 0.5 ms).
- **FND-004 (partly confirmed)**: `SetTexture` read the image's 16 mip layouts (16 locked lookups) into an unused array.
  The global layout mutex itself is needed: worker-thread uploads record barriers too.
- **FND-005**: barrier batching (`FlushBarriers`) is dead code; about 22 single-image barriers a frame. The g-buffer's
  hop through `General` before `ShaderRead` is wasted.
- **FND-006**: the General -> General barrier after a dispatch is a no-op (a latent hazard only).
- **FND-007 (confirmed)**: no `VkPipelineCache` is ever created (`Pipeline::CreatePipelineCache` has no caller),
  `~Pipeline` would destroy a shared one, the pipeline hash includes render-target ids, and pipelines are evicted after
  1024 idle frames - so pipelines are compiled again after a resize or a long idle.
- **FND-008 (confirmed)**: the swapchain acquire waits at `ALL_COMMANDS`; costs about nothing while CPU-bound.
- **FND-009**: cull mode and index buffers are set again for every draw even when unchanged.
- **FND-010**: the drape depth pass and the CPU shadow casters bind a new pipeline at every switch between cut-out and
  opaque materials in their draw order; bloom and exposure fusion set their compute pipeline once per mip.

### Findings - frame path and lights (`renderer/renderer.cpp`, `scene/`)

- **FND-011 (confirmed)**: `UpdateSceneChanges` for lights takes about 5.5 ms at KORD at night and walks every light,
  inactive ones included; by day "Render: Lights" still costs 1.48 ms with no light on.
- **FND-012 (partly confirmed)**: the light table is rebuilt whenever lumens change (flashers) or the lit set changes;
  `fill_light` computes a shadow view-projection for every light, shadowed or not.
- **FND-013 (confirmed)**: `CollectObjectLights` evaluates every lit placement again every night frame.
- **FND-014 (confirmed)**: `LightFrame` is allocated again every frame.
- **FND-015 (confirmed)**: light billboards are expanded to 6 vertices each on the CPU (about 0.5-1.5 ms).
- **FND-016 (partly confirmed)**: `Entity::GetMatrix()` composes the transform and walks the parents by hash lookups;
  a CPU draw calls it in `UpdateDrawCalls`, again in the g-buffer pass (previous matrix) and again in the forward sort.
  It is the largest daytime cost at KDEN's runway views: `UpdateDrawCalls` walks 25,697 active CPU draw-list entries
  (drapes and blended parts, mostly out of view) to draw 385, and takes 14.4 ms. Every entry composes its whole parent
  chain again, though a placement's batches share their groups' parents. The light change check
  (`Scene::UpdateSceneChanges`, about 6.8 ms at KORD at night) walks the spill lights' chains the same way.
- **FND-017**: the per-frame string cost is `ReadDatarefs` for animated placements (`xp_obj8.cpp`, `xp_datarefs.cpp`),
  not the renderer's lookups.
- **FND-018**: running the main and render threads a frame apart is possible but needs the camera's `Scene::Tick` on the
  main thread, a queue mutex (the main thread presents platform windows on the same queue), frame-delayed destruction,
  a cross-platform render-thread sync (Win32 only today) and a copy of ImGui's draw data. Out of scope here.

### Findings - shaders (`resources/shaders/`)

- **FND-019 (partly confirmed, latent)**: the material index is stored in the FP16 `gbuffer_normal.a` as a multiple of
  the material stride (36). It is exact up to the 228th material; past that, materials read a zeroed slot. KDEN has over
  750. Nothing changes on screen today because the fields lost (anisotropy, clearcoat, sheen, subsurface) are zero for
  X-Plane art. The table also uploads 36 times the room it needs.
- **FND-020 (needs a decision)**: the sRGB decode uses the piecewise curve with a 2.2 exponent (`hdr_enabled` is fixed
  at 0), which brightens mid-tones by about 14% against exact sRGB. Changing it changes the whole image against
  X-Plane 12, so it is not changed in this plan without the owner's call.
- **FND-021**: `luminance.slang` uses Rec. 601 weights and has no live caller; `fast_sin`, `fast_cos` and `fast_length`
  in `math.slang` are wrong and unused. `linearize_depth` is correct for the reverse-Z perspective camera.
- **FND-022 (confirmed)**: the light pass writes `light_volumetric`, which nothing reads.
- **FND-023**: the light record is 608 bytes; the CPU side of filling it costs more than the GPU reads.
- **FND-024**: startup compiles 73 programs one after another, one Slang session each, under a global mutex.
- **FND-025 (confirmed)**: about 10 programs are registered that no pass asks for, `light_integration` twice; the
  `INDIRECT_DRAW` variants are unreachable; about 10,000 lines of shader source are dead (the bc* / compressonator
  encoders, `g_buffer`, `pre_pass`, `dof`, `sss`, `camera`, `shader`, `ui`, `hlsl/`, and the
  `pipeline` / `core` / `surface` / `lighting_lib` / `lighting` / `skysphere` chain).
- **FND-026**: `light_tile.slang`'s `gs_scan` is a shared-memory scan that wave operations replace.
- **FND-027**: GGX D, Smith visibility, Schlick, `sample_material_texture` (g-buffer and forward transparent), the
  material flag accessors and `xp_mie_phase` / `cornette_shanks_phase` each exist twice.
- **FND-028 (bug)**: shadowed and directional scene lights read their shadow map from `tex2`, but `Pass_Light` binds
  the shadow atlas to `tex` and the subsurface array to `tex2`; `tex3` (cloud shadows) is never bound.
- **FND-029 (bug)**: `light.slang`'s `main_comp` stores without checking `thread_id < resolution`, so the edge threads
  of a frame whose size is not a multiple of the group size write out of bounds.
- **FND-030 (bug)**: `fog.slang` reads its density from `pass_get_f3_value().y`, which now carries the light count.

### Requirements

- **REQ-001**: No visible change from a performance task: captures of the same scenarios before and after match,
  except where a bug fix means to change the image (FND-028 - FND-030).
- **REQ-002**: Every change builds and behaves the same on Windows, Linux and macOS.
- **REQ-003**: Each phase is measured with `--perf-log` at KORD by day and at night, with the per-pass CPU timers
  ("Record: ...") added in TASK-006, and the numbers are recorded here.
- **REQ-004**: Each shader change compiles offline with `slangc` and passes `spirv-val --target-env vulkan1.3`.
- **CON-001**: The sRGB decode (FND-020) stays as it is until the owner decides.
- **CON-002**: Running the main and render threads a frame apart (FND-018) is a separate piece of work.
- **CON-003**: X-Plane 12's shaders are a reference only; X-Plane 12 RenderDoc captures are never opened.
- **GUD-001**: Shaders compile at run time from `resources/shaders` (cache in `cache:/shaders`); a running editor
  compiles an edited shader again, so no shader is edited while a timing capture runs.

## 2. Implementation Steps

### Phase 1 - Command recording (FND-001 - FND-010, FND-016)

| Task | Description | Completed | Date |
| -------- | --------------------- | --------- | ---------- |
| TASK-001 | `Shader` hashes each stage's SPIR-V once when it is loaded (`m_StageHashes`); `GetHash()` combines the name with those, giving the same value as before | ✅ | 2026-12-13 |
| TASK-002 | `CommandList::SetPipelineState` keeps the active rendering pass when the next graphics pipeline draws into the same attachments, size, view count and layer without clearing, and doesn't write depth into a pass that won't store it (`CanContinueRenderPass`) | ✅ | 2026-12-13 |
| TASK-003 | Cull mode and index buffer set only when they change (`m_CullModeSet`, `m_IndexType_Bound`, forgotten in `ForgetBoundState` and after a pipeline bind); the unused layout read in `SetTexture` removed; copies end the rendering pass themselves | ✅ | 2026-12-13 |
| TASK-004 | Depth-only passes draw their opaque run, then their cut-out run: the drape depth pass and the CPU shadow casters bind two pipelines instead of one per switch | ✅ | 2026-12-13 |
| TASK-005 | `Entity::GetMatrix(WorldMatrixCache &)` composes each parent once per walk (`UpdateDrawCalls`, the light change check); `Renderer::GetDrawCallWorld` reads a draw's world matrix back from its draw data for the g-buffer's previous matrix and the forward sort | ✅ | 2026-12-13 |
| TASK-006 | CPU timers per pass in `ProduceFrame` ("Record: shadows", "Record: gbuffer", ...) | ✅ | 2026-12-13 |
| TASK-007 | A `VkPipelineCache` created once, kept for the device's life and saved to `cache:/`; pipeline hash without render-target ids (FND-007) | | |
| TASK-008 | The g-buffer targets go straight to `ShaderRead` (no `General` hop); barriers batched where a pass changes several images at once (FND-005) | | |
| TASK-009 | Bloom and exposure fusion set their compute pipeline once for all mips (FND-010) | | |

### Phase 2 - Night lights (FND-011 - FND-015, FND-017)

| Task | Description | Completed | Date |
| -------- | --------------------- | --------- | ---------- |
| TASK-010 | `fill_light` computes the slices' view-projections only for the lights that read them (shadowed or volumetric) | ✅ | 2026-12-13 |
| TASK-011 | An index of the active lights; the light hash and the walk in `UpdateSceneChanges` visit only those, with world positions cached by `SceneObjects` | | |
| TASK-012 | A light whose values alone changed (flashers, dimming) refills its own slot instead of rebuilding the table | | |
| TASK-013 | `LightFrame` kept between frames | | |
| TASK-014 | Light billboards drawn instanced from one quad (a per-light record) instead of 6 CPU vertices each | | |
| TASK-015 | `CollectObjectLights` evaluates a lit placement again only when its datarefs or placement change | | |
| TASK-016 | `ReadDatarefs` resolves dataref names to handles once per object | | |

### Phase 3 - Shaders: fixes, dead code, consolidation (FND-019 - FND-030)

| Task | Description | Completed | Date |
| -------- | --------------------- | --------- | ---------- |
| TASK-017 | Shadowed and directional lights read the shadow atlas from the slot `Pass_Light` binds it to; cloud shadows bound or their read removed (FND-028) | | |
| TASK-018 | `light.slang` returns for threads past the frame's size (FND-029) | | |
| TASK-019 | `fog.slang` takes its density from its own constant, not the light count (FND-030) | | |
| TASK-020 | The g-buffer stores the material's ordinal (index / stride) and the shaders multiply it back; exact to 2048 materials (FND-019) | | |
| TASK-021 | `light_volumetric` write, target and fog import removed (FND-022) | | |
| TASK-022 | Unrequested registrations, the duplicate `light_integration`, the `INDIRECT_DRAW` variants and the dead shader files removed (FND-025) | | |
| TASK-023 | One GGX D, Smith visibility, Schlick, `sample_material_texture`, flag accessors and phase function; `luminance.slang` on Rec. 709 or removed; `fast_*` removed (FND-021, FND-027) | | |
| TASK-024 | `light_tile.slang` scans with wave operations (FND-026) | | |
| TASK-025 | Startup compiles independent programs in parallel (FND-024) | | |
| TASK-026 | A slimmer light record for the tiled lights (FND-023) | | |

### Phase 4 - Later

| Task | Description | Completed | Date |
| -------- | --------------------- | --------- | ---------- |
| TASK-027 | Main and render threads a frame apart (FND-018), its prerequisites first | | |
| TASK-028 | The sRGB decode (FND-020), once decided | | |

## 3. Alternatives

- **ALT-001**: Caching the whole `Shader::GetHash()` value. Rejected: a shader's name can change after it is compiled
  (`SetName`, the Slang compiler), and the name is part of the hash; hashing the name is cheap next to the SPIR-V.
- **ALT-002**: Ending the rendering pass in `InsertBarrier` only when a barrier is recorded. Rejected: clears, copies,
  blits and dispatches set a layout first and count on that call to end the pass before their own commands.
- **ALT-003**: Storing each draw's world matrix in `Renderer_DrawCall`. Rejected: it grows every draw list entry by 64
  bytes (draw lists are copied and sorted every frame) when the draw data already holds the matrix.
- **ALT-004**: World matrices kept between frames and checked round-robin, as `GpuScene` does for its instances. Not
  now: the editor's tools move CPU-drawn items (drapes, lines) and expect them to follow in the same frame, and not every
  edit announces itself. `WorldMatrixCache` is exact within its walk; it can differ from `GetMatrix()` only in the last
  bits, since the chain is multiplied from the top down.

## 4. Dependencies

- **DEP-001**: Vulkan 1.3 dynamic rendering and synchronization2 (already required).
- **DEP-002**: The Vulkan SDK's `slangc` and `spirv-val` for the offline shader checks.

## 5. Files

- **FILE-001**: `source/SceneryEditorX/renderer/vulkan/command_list.{h,cpp}` - pass continuation, redundant-state skips.
- **FILE-002**: `source/SceneryEditorX/renderer/vulkan/shader/shader.{h,cpp}` - per-stage SPIR-V hashes.
- **FILE-003**: `source/SceneryEditorX/renderer/renderer_passes.cpp`, `renderer_shadows.cpp` - pass timers, depth-only
  runs, draw matrices.
- **FILE-004**: `source/SceneryEditorX/renderer/renderer.{h,cpp}` - `GetDrawCallWorld`, the light table.
- **FILE-005**: `resources/shaders/` - Phase 3.

## 6. Testing

- **TEST-001**: `--perf-log` captures with `tools/xp12_reference_probe/render_scenarios.py` at KORD
  (`aerial_sunp40`, `aerial_night`, `rwy_night`) before and after each phase; the other test airports' `aerial_sunp40`
  and night views for the wider picture.
- **TEST-002**: The captures' PNGs compared before and after (REQ-001).
- **TEST-003**: `EnvironmentTests` and `XPlaneFormatTests` (`scripts/ci/build_unit_tests.sh`).
- **TEST-004**: Offline `slangc` + `spirv-val` of every changed shader; the editor's Vulkan validation layer in a Debug
  run at KORD.

### Results

Release build, `render_scenarios.py` at 1280 x 720, the median of the last five `[Perf]` reports of each capture
(milliseconds per frame; the frame is the main thread plus the render thread, which run one after the other; present
is capped at 60 fps).

**Phase 1** (TASK-001 - TASK-006, TASK-010), before -> after:

| View | fps | Render thread | Command recording | GPU |
|---|---|---|---|---|
| KORD `aerial_sunp40` | 48.4 -> 59.9 | 16.9 -> 9.3 | 10.1 -> 2.6 | 8.1 -> 5.0 |
| KORD `aerial_night` | 22.6 -> 31.4 | 28.2 -> 16.5 | 10.8 -> 3.4 | 13.1 -> 10.8 |
| KORD `rwy_night` | 21.0 -> 29.1 | 30.3 -> 18.7 | 11.4 -> 3.9 | 10.7 -> 10.5 |
| KDEN `rwy_sunp40` | 32.0 -> 36.6 | 25.1 -> 21.0 | 4.8 -> 0.7 | 7.7 -> 8.5 |
| KDEN `aerial_sunp40` | 29.3 -> 43.1 | 28.0 -> 17.1 | 14.9 -> 3.8 | 13.8 -> 7.9 |
| KDEN `aerial_night` | 19.2 -> 27.3 | 35.7 -> 21.1 | 16.1 -> 4.2 | 24.6 -> 12.1 |
| LEBL `aerial_night` | 34.9 -> 47.1 | 20.7 -> 13.9 | 8.4 -> 3.0 | 9.6 -> 7.3 |
| EGLL `rwy_night` | 39.3 -> 54.5 | 16.7 -> 10.2 | 7.3 -> 1.6 | 8.1 -> 6.1 |
| OMDB `rwy_night` | 37.6 -> 50.9 | 18.0 -> 11.5 | 7.4 -> 2.4 | 8.5 -> 6.2 |

The GPU time falls with the recording time: a pass that no longer ends at every pipeline change no longer stores its
attachments and loads them again. The captures match the baseline (TEST-002): at most 433 of 921,600 pixels (0.05 %,
KORD `rwy_night`'s flashing lights) differ by more than 6 %, and KDEN `rwy_sunp40` is identical.

What Phase 1 leaves, by the new timers: `UpdateDrawCalls` still takes 14 ms at KDEN's runway view (the walk over
25,697 active CPU draw-list entries to draw 385), the forward transparent pass records in 2.3 ms at KDEN, and at night
the main thread spends about 14 ms in `Objects: animation, LOD, lights` and the render thread 6 - 8 ms on lights
(Phase 2).

## 7. Risks & Assumptions

- **RISK-001**: Keeping a rendering pass open across pipelines depends on every operation that can't run inside one
  ending it first. Clears, copies, blits, layout changes and dispatches do; a raw `vkCmd*` recorded on the command
  list's buffer by a caller must call `EndRenderPass()` itself, as `GpuScene` and `ScenePicking` do.
- **RISK-002**: Drawing a depth-only pass in two runs changes the order of its draws; depth testing makes the result the
  same, and each drape keeps its own rank for its depth nudge.
- **ASSUMPTION-001**: The timings are taken with no other editor or GPU-heavy program running.

## 8. Related Specifications / Further Reading

- `plan/feature-xp12-environment-rendering-1.md` - the passes this plan measures.
- `plan/feature-airport-surface-detail-1.md` - the airport lights the night path draws.
