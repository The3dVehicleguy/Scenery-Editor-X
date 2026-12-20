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
- **FND-031 (confirmed)**: the scene lights' 8192 x 8192 D32 shadow atlas (256 MB of VRAM) is never drawn into: no pass
  renders scene-light shadow maps (the sun's are the cascades), yet `UpdateShadowAtlas` packed rectangles for every
  shadowed light (0.36 ms at KORD at night) and a shadowed light would compare against depths nothing wrote. Only X-Plane
  spill lights exist today, created unshadowed.
- **FND-032 (confirmed)**: the screen-space shadow pass (`Pass_ScreenSpaceShadows`, `sss_bend`) has no caller, so its
  array is never written, yet `light.slang` read it for lights flagged for screen-space shadows (in that slot: whatever
  was bound last, the cloud shadow cascades).
- **FND-033 (confirmed)**: the bounding-box buffer (512 KB) was cleared and uploaded every frame for the per-draw
  indirect cull, which no longer exists; no shader reads it.
- **FND-034**: the frame constants' `cloud_coverage` / `cloud_shadows` are always 0; the dead `lighting` / `skysphere`
  chain read them, and so did `light.slang`'s `sample_cloud_shadow` (removed in TASK-017), which returned 1 because both
  were 0 (`cloud_shadows.slang` has its own constants).
- **FND-035**: `fast_sqrt` (an integer bit trick, -2.2% to +4.5% off) computed the g-buffer's camera distance (the
  terrain's lit / far fades, the water normal fade, the specular anti-aliasing weight), the tangent normal's z, the
  specular anti-aliasing roughness, SSAO's `fast_acos` and the instance rotation quaternion. Upright instances never
  take the quaternion's identity branch (the octahedral up decodes to y = 0.999992), so the non-unit quaternion drew
  every CPU-instanced 3D tree up to 4.5% narrower, depending on its yaw (height unchanged). A GPU `sqrt` is one
  instruction.
- **FND-036 (not changed)**: the scene-light GGX (`brdf.slang` `D_GGX`, `+ FLT_MIN` in the denominator) caps the peak
  of a highlight on smooth surfaces: at a highlight's center it is 1 + 1e-8 / (pi alpha^4) times dimmer than GGX, so
  the epsilon dominates below alpha 0.0075 (roughness 0.087): about 3 times for a puddle at the default water film gloss
  0.95 (roughness 0.08), about 80 times at roughness 0.05, up to about 3500 times for X-Plane art at gloss 1 (roughness
  0.03125). The sun's GGX (`environment_lighting.slang`) has no such floor. Not unified (TASK-023): either way changes the night image; it
  needs comparing with X-Plane 12 at a wet test airport first.
- **FND-037**: the per-pass GPU timer counters keep the last value of a scope that no longer runs: "brdf lut" (made
  once) reads 0.33 ms in every report. The total is measured from the frame's first to last stamp and is right.
- **FND-038**: `Pass_Lut_BrdfSpecular` pushes no constants, yet `light_integration.slang` chose between the BRDF table
  and its environment-filter mode by `pass_get_f3_value().y > 1`: whatever the command buffer last pushed, or nothing
  defined if no pass had pushed yet. The table came out right because that value was never above 1. TASK-022 removed
  the filter mode and the read with it.
- **FND-039 (confirmed)**: the cascade shadow casters (`depth_light.slang`, pipeline `csm_casters`) export the whole
  g-buffer vertex, 8 interpolants per vertex of every cascade, to a fragment shader that reads 3 (the validation layer's
  `OutputNotConsumed`). The pass had its own varyings until the forest LOD switch needed the world position.
- **FND-040 (confirmed)**: a second review of what TASK-017 - TASK-023 removed found more left without a user: the
  4096 x 4096 RGBA16F `blur` target (128 MiB) and the `outline` target, made for deleted shaders; 12 `Renderer_Shader`
  cases without a registration; `LightFlags::ShadowsScreenSpace` / `Volumetric`, which nothing reads; the light record's
  screen-space shadow slice, the draw record's AABB index and the AABB's occluder flag, written or read by nothing;
  `DrawIndexedIndirectCount`, `SetF2Value` / `SetF3Value2` and their shader getters; declared bindings no shader reads
  (`tex_uav3`, the texture-compression UAVs, the bindless `aabbs`, the cloud noise SRVs); helpers in `resources`,
  `depth`, `transforms`, `common` and `terrain` whose callers were the deleted files; `math.slang` down to SSAO's
  `fast_acos`; water's own copy of `sample_material_texture`; bloom's fallback entry point, which no registration
  compiles; and the line and icon buffers, which nothing draws.

### Requirements

- **REQ-001**: No visible change from a performance task: captures of the same scenarios before and after match,
  except where a bug fix means to change the image (FND-028 - FND-030, FND-035).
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

### Phase 3 - Shaders: fixes, dead code, consolidation (FND-019 - FND-037)

| Task | Description | Completed | Date |
| -------- | --------------------- | --------- | ---------- |
| TASK-017 | Shadowed and directional lights read the shadow atlas from the slot `Pass_Light` binds it to (`tex`); the cloud shadow read removed from `light.slang` (the sun's cloud shadows are `environment_lighting.slang`'s) (FND-028) | ✅ | 2026-12-13 |
| TASK-018 | `light.slang` returns for threads past the frame's size (FND-029) | ✅ | 2026-12-13 |
| TASK-019 | `fog.slang` deleted with the rest of the dead chain: its only live importer was `light.slang`'s volumetric fog (TASK-021) (FND-030) | ✅ | 2026-12-13 |
| TASK-020 | The material table holds one entry per material at its ordinal (index / `MATERIAL_SLOT_STRIDE`, 36); the g-buffer stores the ordinal, exact in FP16 up to 2048 (`MAX_MATERIALS` 1820); `GetMaterial()` divides; the table is 1820 entries, not 65536, and an upload writes one entry per material, not 36 (FND-019) | ✅ | 2026-12-13 |
| TASK-021 | `light_volumetric` write, target and fog import removed (FND-022) | ✅ | 2026-12-13 |
| TASK-022 | Unrequested registrations (12), the duplicate `light_integration` and its environment-filter mode, bloom's `BLEND_FRAME`, the `INDIRECT_DRAW` variants with their buffers and bindings, the non-CSM `depth_light`, the uncalled screen-space shadow pass, its target and the Bend dispatch-list header it alone used (with its Apache-2.0 notice), and 37 dead shader files (about 10,800 lines) removed (FND-025, FND-032, FND-033) | ✅ | 2026-12-13 |
| TASK-023 | One `sample_material_texture` (`xp_material.slang`) and one Cornette-Shanks phase; `luminance.slang` removed (no caller); `fast_sqrt` / `fast_length` / `fast_sin` / `fast_cos` removed, `fast_acos` on `sqrt`; helpers of removed features gone (micro-shadowing, multi-scatter energy, volumetric attenuation, `rotation_from_to`). GGX D / Smith / Schlick stay two (FND-036); the material flag accessors stay on both structs (the material and the surface built from it) (FND-021, FND-027, FND-035) | ✅ | 2026-12-13 |
| TASK-024 | `light_tile.slang` scans with wave operations (FND-026). Deferred to Phase 2: the light tiles take 0.17 - 0.46 ms, most of it each tile testing every light in view, not the scan; and a wave prefix sum needs subgroups made of consecutive invocations, which Vulkan doesn't promise | | |
| TASK-025 | Startup compiles independent programs in parallel (FND-024). Deferred: with a warm cache the 73 startup programs (71 after TASK-022) load within the same second; only a cold cache compiles | | |
| TASK-026 | A slimmer light record for the tiled lights (FND-023) | | |
| TASK-029 | `SCENE_LIGHT_SHADOWS_DRAWN` (off until a pass draws scene-light shadow maps): the atlas is 1 x 1 (256 MB of VRAM back), `UpdateShadowAtlas` doesn't run, no light uploads the shadowed flag, and shadow / screen-space / volumetric flags no longer keep a light off the tiles (FND-031, FND-032) | ✅ | 2026-12-13 |
| TASK-030 | The frame constants' cloud fields become padding (same layout); their accessors and the unused `cvar_cloud_coverage` removed (FND-034) | ✅ | 2026-12-13 |
| TASK-031 | The GPU timer zeroes the counter of a scope that didn't run in the frame it reports (FND-037) | ✅ | 2026-12-13 |
| TASK-032 | The cascade casters get their own varyings: clip position, UV, world position, material (FND-039); what FND-040 lists is removed, the unused GPU fields become padding at the same offsets, `tex_uav_sss` is named for the cloud shadows it holds, `fast_acos` moves into `ssao.slang`, and water uses `xp_material`'s `sample_material_texture` with its sampler as a parameter | ✅ | 2026-12-13 |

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
- **TEST-003**: `EnvironmentTests` and `XPlaneFormatTests` (`scripts/ci/build_unit_tests.sh`). The per-pass cache
  `Entity::GetMatrix(WorldMatrixCache &)` keeps its matrices in (TASK-005) is `utils/pass_cache.h`, standard library
  only, so `EnvironmentTests` checks it (`PassCacheTests.cpp`: a pass finds only what it stored, a second store
  replaces the first in place, a new pass lets the last one's values go, an 8-bit pass counter wraps and matches no
  older or unwritten slot). Each of nine broken copies of the header (no wrap handling, no clear at the wrap, a wrap
  to pass 0, no pass check, a first pass of 0, values kept across passes, a second store ignored, a second store
  appended, a second store that empties the old entry and appends) fails the cases.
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

**Phase 3** (TASK-017 - TASK-023, TASK-029 - TASK-032), Phase 1 -> Phase 3, the final build on an idle machine:

| View | fps | Render thread | Main thread | VRAM (MiB) |
|---|---|---|---|---|
| KORD `aerial_sunp40` | 59.9 -> 59.9 | 9.3 -> 8.6 | 3.4 -> 3.3 | 2383 -> 1928 |
| KORD `aerial_night` | 31.4 -> 29.9 | 16.5 -> 17.2 | 15.0 -> 16.1 | 2411 -> 1963 |
| KORD `rwy_night` | 29.1 -> 26.3 | 18.7 -> 20.3 | 15.3 -> 17.2 | 2415 -> 1966 |
| KDEN `rwy_sunp40` | 36.6 -> 36.0 | 21.0 -> 21.8 | 6.0 -> 5.8 | 7460 -> 7017 |
| KDEN `aerial_sunp40` | 43.1 -> 43.9 | 17.1 -> 16.8 | 5.9 -> 5.8 | 7452 -> 7014 |
| KDEN `aerial_night` | 27.3 -> 27.4 | 21.1 -> 21.1 | 15.2 -> 15.2 | 7561 -> 7025 |
| LEBL `aerial_night` | 47.1 -> 49.3 | 13.9 -> 13.2 | 7.0 -> 6.9 | 2441 -> 1992 |
| EGLL `rwy_night` | 54.5 -> 58.7 | 10.2 -> 9.4 | 8.0 -> 7.4 | 5213 -> 4761 |
| OMDB `rwy_night` | 50.9 -> 55.3 | 11.5 -> 10.5 | 8.0 -> 7.3 | 2545 -> 2094 |

Phase 3 fixes and removes; it was not meant to change the frame time, and it doesn't beyond the noise between runs.
Three more captures of the same build at KORD at night put its main thread at 14.8 - 16.1 ms (`aerial_night`) and 15.1 -
17.2 ms (`rwy_night`), around Phase 1's single 15.0 and 15.3 ms; code Phase 3 didn't touch (`Objects: animation, LOD,
lights`) varies as much. The GPU allocations shrink by 440 - 535 MiB in every view: the 256 MiB shadow atlas, the
128 MiB `blur` target, the screen-space shadow array, the `outline` and volumetric targets and the indirect buffers.
Without `UpdateShadowAtlas` (0.36 ms at KORD at night), `Lights: sort out` takes about 0.2 ms more: the atlas's walk over
every light entity had brought the light components into the cache just before it.

The GPU times of these views can't be compared from run to run. At the 60 fps cap the GPU is about 30 % busy and the
driver moves its clock between 285 and 1770 MHz within one capture, so KORD `aerial_sunp40`'s shadow pass measured
1.46, 2.56, 3.76 and 3.82 ms with the same shaders. What the GPU runs was compared instead: every registered program
was compiled before and after and its SPIR-V optimized and compared (TEST-004). Before TASK-032, 68 programs were
identical; every program that reads material parameters gained one integer division (the ordinal, TASK-020); the
CPU-instanced vertex shaders gained one `sqrt`, the g-buffer's fragment shaders two and SSAO three (FND-035); the light
pass lost about 1,100 instructions (TASK-017, TASK-021) and the BRDF table its mode branch (FND-038). TASK-032 changes
the code of the four cascade programs only (3 interpolants instead of 8); five others differ in ID numbering alone.

The captures match Phase 1 (TEST-002): KORD `aerial_night` and `rwy_night` differ in at most 449 pixels by more than
6 % (their flashing lights; 433 in Phase 1), every other view in 117 or fewer, and KDEN `rwy_sunp40` in none. Once KDEN
`aerial_sunp40` differed in 1,953: two captures of the same build differ there by 1,942, the parked aircraft and
service vehicles caught in another pose. The Debug build's validation layer (core, synchronization and best practices)
reports no errors at KORD by day or at night.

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
