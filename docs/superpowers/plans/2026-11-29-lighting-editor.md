# Lighting Editor (issue #110) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Plugins > Lighting Editor workspace that opens an X-Plane OBJ on a blank lit stage, shows its lights as X-Plane
draws them plus a debug overlay, lets the user add lights from `lights.txt`, edit and move them, and save the object or a
variant.

**Architecture:** A standard-library-only core (`xplane/xp_light_edit.*`, `xplane/xp_light_info.*`) turns OBJ text into
an editable light list and back (only light lines change), groups the catalog and computes debug shapes; it is unit
tested. Small engine additions load an object from in-memory text as a private asset, swap a placement's asset, reload a
file's placements, and switch lights off / steady. The editor module (`Editor/core/lighting_editor*`) owns the
workspace: it parks the scene through a session-only stage isolation, places the private copy on a stage with a lit
ground, draws the overlay over the viewport, and hosts three panels.

**Tech Stack:** C++20, Dear ImGui 1.93 (docking), Vulkan renderer (unchanged passes), Catch2 v3, CMake + MSBuild (VS 18),
MSYS2 g++ for the unit suites.

**Spec:** `docs/superpowers/specs/2026-11-29-lighting-editor-design.md` (approved 2026-11-29). Read it first.

## Global Constraints

- Windows, Linux and macOS: core code standard library only; file IO through `VFS` (`VFS::ReadFile`,
  `VFS::WriteFileAtomic`, `VFS::FindCaseInsensitive`); per-OS code only behind all three branches.
- Never name anything `near`, `far`, `small`, or `COLOR_*` (Windows macros).
- UI strings translatable: `Tr` / `TrL` / `TrF` / `Ctx("main-menu", ...)` as the surrounding code does.
- Never write to files outside the open project (Save is disabled for them); never write under the X-Plane install.
- Entering / leaving the workspace and unsaved light edits never mark the project modified, never add project undo
  entries, never change `SceneryProject::view`; the only project changes are the reload after Save and the ticked
  variant swap (one `EditChanges` record).
- Bytes of an OBJ outside edited / deleted / inserted light lines never change on save; written lines use the file's
  line-ending style.
- `lights.txt` and `1000_lights_close.png` are read from the user's install at runtime only; nothing of Laminar's is
  copied into the repository or into tests.
- One version bump in `source/resource.h` for the change set (SEDX_PATCH +1, SEDX_BUILD +1, SEDX_VERSION_STRING,
  SEDX_VERSION hex), taken right before committing as max over every branch / worktree + 1; a CHANGELOG "Unreleased"
  entry naming the version. PR into `dev`.
- New engine / editor `.cpp` files need `cmake -S . -B build` before building (the CMake lists glob without
  CONFIGURE_DEPENDS); new core `.cpp` files go into `scripts/ci/build_unit_tests.sh` (XPlaneFormatTests list) and the
  AGENTS.md recipe.

Commands used below (from the worktree root, Git Bash):
- Unit suite: `PATH=/f/msys64/ucrt64/bin:$PATH bash scripts/ci/build_unit_tests.sh XPlaneFormatTests` → last line
  `All tests passed (...)`; a single case: `PATH=/f/msys64/ucrt64/bin:$PATH build/unit-tests/bin/XPlaneFormatTests "[light-edit]"`.
- Editor: `MSYS_NO_PATHCONV=1 cmake --build build --config Debug --target SceneryEditorX -- -m:4 -v:minimal` → exit 0,
  no `error` lines.
- Self-test: `bin/SceneryEditorX_debug.exe --lighting-selftest` (cwd = worktree root), then read the newest
  `%APPDATA%\SceneryEditorX\logs\SceneryEditorX*.log` from PowerShell for `[SelfTest]` lines.

## Review Focus

1. **CRLF files, tabs, trailing comments on light lines** (`LIGHT_NAMED a 0 0 0 # note`): untouched lines stay
   byte-identical, an edited line keeps its indentation and the file's line ending (pinned in Task 2).
2. **The file changed on disk after it was opened** (a light's source line no longer holds that command): Save fails with
   a message and writes nothing (pinned in Task 2 and Task 7).
3. **Lights inside `IF` / `ELSE` / `ENDIF` blocks and inside `ANIM_begin` groups**: inactive-branch lines are never
   touched, grouped lights are never merged as LOD copies, new lights never land inside a group (pinned in Task 2).
4. **Leaving the workspace while the private copy is still loading, or after it failed to load**: everything is
   restored, the stage is destroyed, nothing is adopted into the project (pinned in Task 10's self-test).
5. **Variants of art whose textures are named `.png` but ship as `.dds`, or sit in a parent folder (`../tex/a.png`)**:
   the copies resolve and the variant's rows point at them (pinned in Task 3).

---

### Task 1: Source lines for OBJ lights

**Files:**
- Modify: `source/SceneryEditorX/xplane/xp_obj8.h` (struct `Obj8Light`)
- Modify: `source/SceneryEditorX/xplane/xp_obj8.cpp` (`Obj8Parser::HandleLight`, `make_light`)
- Test: `source/Tests/xplane_tests/LightEditTests.cpp` (new)

**Interfaces:**
- Produces: `uint32_t Obj8Light::line = 0;` — 1-based line of the command in the parsed text (every legacy `LIGHTS`
  entry gets the `LIGHTS` line); 0 when not parsed from text.

- [ ] **Step 1: Write the failing test** — `TEST_CASE("OBJ lights remember their source line", "[xplane][light-edit]")`:
  parse an OBJ8 string (header `I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n`, then line 7 `LIGHT_NAMED airplane_nav_left_size 1 2 3`,
  line 8 `IF GLOBAL_LIGHTING`, line 9 `LIGHT_PARAM full_custom_halo 0 1 0 1 1 1 1 0.5`, line 10 `ENDIF`); REQUIRE
  `data.lights.size() == 2`, `data.lights[0].line == 7`, `data.lights[1].line == 9`.
- [ ] **Step 2: Run it** — `[light-edit]` fails to compile (no member `line`).
- [ ] **Step 3: Add the field and set it** in `make_light` from `m_Line`.
- [ ] **Step 4: Run** the suite → all pass (existing light tests unchanged).
- [ ] **Step 5: Commit** `xplane: remember each OBJ light's source line (#110)`.

### Task 2: Editable light document and text rewrite

**Files:**
- Create: `source/SceneryEditorX/xplane/xp_light_edit.h`, `xp_light_edit.cpp`
- Modify: `scripts/ci/build_unit_tests.sh` (XPlaneFormatTests list: add `$SE/xplane/xp_light_edit.cpp`), `AGENTS.md` recipe
- Test: `source/Tests/xplane_tests/LightEditTests.cpp`

**Interfaces:**
- Consumes: `Obj8Light::line` (Task 1), `ParseObj8`, `LineReader` / `Tokenize` (`xp_text.h`), `LightDefinition`.
- Produces:
```cpp
namespace SceneryEditorX::XPlane {
struct EditableLight {
    Obj8Light::Kind kind = Obj8Light::Kind::Named;   // Legacy lights are readOnly
    std::string name;                                // Named / Param
    float position[3] = { 0, 0, 0 };                 // In the file's (animation group local) space
    std::vector<std::string> args;                   // Words after the position as written ("150cd" kept); Custom /
                                                     // SpillCustom: 9 numbers then the dataref word
    int node = -1;                                   // Animation group (read-only); new lights: -1
    std::vector<int> lods;                           // LOD of each copy (-1 without ATTR_LOD); parallel to lines
    std::vector<uint32_t> lines;                     // Source line of each copy; empty for a new light
    bool readOnly = false;
};
struct LightLodBand { int lod = -1; uint32_t lastLightLine = 0; uint32_t lastCommandLine = 0; };
struct LightDocument {
    std::vector<EditableLight> lights;               // File order of first copies
    std::vector<LightLodBand> bands;                 // One per ATTR_LOD (one band when the file has none)
    std::vector<uint32_t> originalLines;             // Every light line of the parsed file
    bool crlf = false;
};
bool BuildLightDocument(std::string_view text, const Obj8Data &data, LightDocument &out, std::string *error = nullptr);
std::string FormatLightCommand(const EditableLight &light);       // "LIGHT_PARAM name x y z a b c"
std::string FormatLightNumber(float value);                       // Shortest round trip ("1", "-0.5", "11.6385")
bool ApplyLightEdits(std::string_view text, const LightDocument &document, std::string &out, std::string *error = nullptr);
Obj8Light ToObj8Light(const EditableLight &light);                // For LightCatalog::Resolve previews
std::vector<std::string> DefaultLightArgs(const LightDefinition &definition);
}
```
- Rules (from the spec): copies = top-level (`node == -1`) lights in different LOD bands with identical command words;
  new lights go into every band after `lastLightLine` (top-level lights only), else after `lastCommandLine` (the last
  non-comment line before the next `ATTR_LOD`, or of the file); deleted = lines in `originalLines` no light references;
  an edited line keeps the original line's leading whitespace and trailing `#` comment; a source line whose first word
  is no longer a `LIGHT*` command fails the apply ("line N no longer holds a light: the file changed on disk").
- Defaults by parameter name: R G B A 1, SIZE 1, INTENSITY `"1000cd"`, DX 0, DY 0, DZ 1, WIDTH 0.5, DIR_MAG 1,
  NEG_ONE -1, everything else 0. New `LIGHT_CUSTOM`: `1 1 1 1 1 0 0 1 1 NULL`; `LIGHT_SPILL_CUSTOM`:
  `1 1 1 1 5 0 0 1 0.5 NULL`.

- [ ] **Step 1: Write the failing tests** (all `[xplane][light-edit]`):
  - `"An unedited light document writes the file back byte for byte"`: an OBJ with CRLF endings, tabs, a trailing
    comment and two LODs → `ApplyLightEdits(text, doc, out)`; REQUIRE `out == text`.
  - `"Editing a light rewrites only its line, keeping indentation, comment and CRLF"`: move light 0 to `(1.5, 2, -3)`;
    REQUIRE the line reads `\tLIGHT_NAMED name 1.5 2 -3 # note\r\n` and every other byte equals the original.
  - `"Identical lights in two LODs edit as one"`: two LOD bands each with `LIGHT_NAMED a 0 1 0` → `doc.lights.size() == 1`,
    `lines.size() == 2`; editing changes both lines; deleting removes both.
  - `"New lights go into every LOD band after its last light, or at its end"`: band 0 has a light, band 1 has none and
    ends with `TRIS 0 3` followed by a blank line and `# end` → inserted after the light in band 0 and after `TRIS 0 3`
    in band 1.
  - `"Lights in animation groups and IF branches are never merged or moved"`: a light inside `ANIM_begin` in two LODs
    stays two lights; an inactive-`ELSE` light line is not in `originalLines` and survives a delete of every light.
  - `"LIGHT_PARAM keeps its cd suffix and unchanged words"`: `LIGHT_PARAM x 0 0 0 1 1 1 150cd 0 0 1 0.9` re-formatted
    after a position edit keeps `150cd` and `0.9`.
  - `"Apply fails when the file changed on disk"`: build from text A, apply to text B where line 7 is `TRIS 0 3` →
    returns false, error mentions line 7, `out` untouched.
  - `"Default arguments follow the parameter names"`: a definition with params `R G B INDEX INTENSITY DX DY DZ WIDTH`
    → `{"1","1","1","0","1000cd","0","0","1","0.5"}`.
- [ ] **Step 2: Run** → compile errors (no `xp_light_edit.h`).
- [ ] **Step 3: Implement** `xp_light_edit.*`; numbers via `Utils::FloatChars::ToChars` shortest (as
  `FormatFacadeNumber` in `xp_facade_writer.cpp`, without its fixed format). Add the `.cpp` to the CI list and AGENTS.md.
- [ ] **Step 4: Run** the suite → all pass.
- [ ] **Step 5: Commit** `xplane: editable OBJ light document that rewrites only light lines (#110)`.

### Task 3: Catalog view, debug shapes and variant copies

**Files:**
- Create: `source/SceneryEditorX/xplane/xp_light_info.h`, `xp_light_info.cpp`
- Modify: `source/SceneryEditorX/xplane/xp_facade_authoring.h/.cpp` (expose the OBJ copy through `FileCopier`)
- Modify: `scripts/ci/build_unit_tests.sh`, `AGENTS.md` (add `xp_light_info.cpp`)
- Test: `source/Tests/xplane_tests/LightEditTests.cpp`

**Interfaces:**
- Consumes: `LightCatalog`, `ResolvedLight`, `LightBillboardSpec`, `LightSpillSpec`, `GetBillboardRadius`, `FileCopier`.
- Produces:
```cpp
namespace SceneryEditorX::XPlane {
struct LightSummary {
    std::string name, group;            // group = text before the first '_' ("airplane", "inset", "taxi"...), "other" without one
    std::vector<std::string> params;    // LIGHT_PARAM_DEF names, empty for named lights
    bool billboard = false, spill = false, photometric = false, directional = false, flashing = false, dataref = false;
    bool hasCell = false; float cell[4] = { 0, 0, 1, 1 };   // First billboard's uv (s0 t0 s1 t1, lower-left origin)
};
std::vector<LightSummary> SummarizeCatalog(const LightCatalog &catalog);   // Sorted by group, then name
struct LightShapes {
    bool hasReach = false; float reach = 0; float reachHalfAngleDeg = 180;  // Spill: 180 = sphere, else a cone
    float falloff = 0;                                                     // Distance of half intensity (<= reach)
    bool hasBeam = false; float beamDirection[3] = { 0, 0, 1 }; float beamHalfAngleDeg = 0;
};
LightShapes ComputeLightShapes(const ResolvedLight &light);
// Writes objectText as <folder>/<stem>.obj with every texture its header rows name copied beside it and the rows renamed.
bool CopyObjectWithTextures(std::string_view objectText, const std::filesystem::path &sourceObject, const std::filesystem::path &folder,
    const std::string &stem, std::filesystem::path &written, FacadeFileCopy *report = nullptr, std::string *error = nullptr);
}
```
- `CopyObjectWithTextures` lives in `xp_facade_authoring.cpp` (it reuses `FileCopier`; refactor `FileCopier::Object` so
  its row renaming runs on given text), declared in `xp_facade_authoring.h` next to `CopyFacadeFiles`.
- Shape rules: spill `reach = GetRange()`, cone half angle `acos(width)` when `IsSpot()`; `falloff = reach * 0.5`
  (X-Plane's window reaches 0 at the reach; the builder may refine and must document it); photometric billboards with a
  unit direction: half angle `acos(width)`; legacy directional billboards: the angle where `dot(d̂, v)·|d| + width = 0`
  (`acos(clamp(-width/|d|, -1, 1))`); omnidirectional: no beam. The largest spill / billboard decides.

- [ ] **Step 1: Write the failing tests**:
  - `"The catalog groups lights by name prefix"` on a small inline lights.txt (3 lights: `airplane_nav_bb` param,
    `taxi_g` named, `test` named) → groups `airplane`, `other`, `taxi` in that order with flags set from their records.
  - `"Light shapes follow spill range and cone width"`: a spill spec with size 20, width 0.5 → `reach == 20`,
    `reachHalfAngleDeg ≈ 60`; omnidirectional spill → 180.
  - `"Variant copies bring textures and their twins"` (temp folder via `std::filesystem::temp_directory_path()`): an OBJ
    in `pack/objects/a.obj` naming `../textures/wall.png` where only `wall.dds` exists, plus `TEXTURE_LIT wall_LIT.png`
    → `written == out/a_lit.obj`, `out/wall.dds` exists, the written header row reads `TEXTURE wall.png` (reference keeps
    its kind, as `CopyFacadeFiles` documents), the light lines are byte-identical to the given text.
- [ ] **Step 2: Run** → fails to compile.
- [ ] **Step 3: Implement** `xp_light_info.*` and `CopyObjectWithTextures`.
- [ ] **Step 4: Run** the suite → all pass (FacadeWriterTests' copy cases still pass).
- [ ] **Step 5: Commit** `xplane: light catalog summaries, debug shapes, OBJ copies with textures (#110)`.

### Task 4: Engine — private assets, asset swaps, file reloads, light switches

**Files:**
- Modify: `source/SceneryEditorX/xplane/xp_object.h/.cpp`, `xp_scene.h/.cpp`, `xp_datarefs.h/.cpp`

**Interfaces:**
- Produces:
```cpp
// ObjectAsset
static Ref<ObjectAsset> RequestPrivate(const std::filesystem::path &path, std::string text); // Uncached; parsed from text, textures from path's folder
static void Evict(const std::filesystem::path &path);                                        // Drops the cached asset for path (placements keep theirs)
// SceneObjects
struct PlaceOptions { ...; Ref<ObjectAsset> asset; };  // When set, placed instead of Request(file)
static bool ReplaceAsset(uint64_t rootId, const Ref<ObjectAsset> &asset);   // Destroys what BuildObject made under the root, rebuilds with asset (at once when ready)
static uint32_t ReloadFile(const std::filesystem::path &path);              // Evict + ReplaceAsset(Request(path)) on every placement of it; returns the count
// DatarefEnvironment
bool forceLightsOff = false;   // GetNightFactor() returns 0 (wins over forceLightsOn)
bool steadyLights = false;     // CollectObjectLights: flash and processors evaluate to 1
```
- `ObjectLoadJob` gains `std::string text`; `BuildObjectData` parses it with `ParseObj8` and sets `data.filePath` when
  non-empty. `ReplaceAsset` must clear every vector / cache field of `XPlaneObjectComponent` that `BuildObject` fills
  and remove the draped-placement component it adds; it keeps the root entity, its UUID, transform, `datarefOverrides`
  and `lodOverride`.

- [ ] **Step 1: Implement** the four pieces.
- [ ] **Step 2: Build** the editor → exit 0.
- [ ] **Step 3: Run** `bin/SceneryEditorX_debug.exe --xp-object <a lit OBJ> --xp-lights-on`, close it with
  `taskkill //PID <pid>` (no `//F`) → log has no new errors / leaks against a baseline run (behaviour checked by Task 10).
- [ ] **Step 4: Commit** `xplane: private object assets, asset swap and reload, lights off / steady switches (#110)`.

### Task 5: Session-only stage isolation

**Files:**
- Modify: `source/Editor/core/editor_visibility.h/.cpp`

**Interfaces:**
- Produces: `void SetStage(uint64_t rootId);` (everything but `rootId`'s subtree hidden, base terrain included, scene
  fixtures kept), `void ClearStage();`, `bool IsStaged();`. Not saved (never touches `s.hidden` / project view), no
  revision bump that dirties the project; `ApplyHidden` adds the stage's others to `desired`; hide / isolate commands are
  disabled while staged. `CollectOthers` gains a `keepTerrain` parameter (true for isolation, false for the stage).

- [ ] **Step 1: Implement**; **Step 2: Build** → exit 0; **Step 3: Commit** `editor: session-only stage isolation (#110)`.
  (Checked by Task 10: staging hides the project, clearing restores the exact hidden set, the project stays clean.)

### Task 6: Lighting editor model — document, private copy, undo, save

**Files:**
- Create: `source/Editor/core/lighting_editor.h`, `lighting_editor.cpp` (state, workspace, document, save)
- Create: `source/Editor/core/lighting_stage.h`, `lighting_stage.cpp` (stage root, ground, placement swap)

**Interfaces:**
- Consumes: Tasks 2–5; `EditorCamera::GetRig/SetRig/Frame`, `Renderer::SetGridVisible/SetGroundShown`,
  `Datarefs::GetEnvironment`, `Datarefs::IsPlaying/SetPlaying`, `EditorProjects::GetProjectFolder/GetDocument`,
  `EditChanges::Begin/Publish/Record`, `XPlane::LibraryManager` (virtual path → file), `pfd`.
- Produces (namespace `SceneryEditorX::LightingEditor`):
```cpp
bool IsActive();
void Enter(EditorContext *context);                       // Saves state, stages, shows grid + ground, lights on
bool Leave(EditorContext *context, bool force = false);   // Asks Save / Discard / Cancel when dirty unless force
bool OpenFile(const std::filesystem::path &file, uint64_t fromPlacement = 0, std::string *error = nullptr);
bool OpenLibraryAsset(const std::string &virtualPath, std::string *error = nullptr);
const XPlane::LightDocument *GetDocument();               // nullptr before an object is open
const std::filesystem::path &GetFile();
int GetSelected(); void Select(int light);                // -1 = none
bool Edit(const std::string &label, const std::function<bool(XPlane::LightDocument &)> &edit);  // Undo snapshot + reload
int AddLight(const std::string &catalogName, const float position[3]);                        // Returns its index
bool DeleteLight(int light); int DuplicateLight(int light);
bool Undo(); bool Redo(); bool CanUndo(); bool CanRedo();
enum class LightState : uint8_t { Off, On, Flashing, Custom };
LightState GetLightState(); void SetLightState(LightState state);
bool CanSaveInPlace();                                     // File inside GetProjectFolder() and writable
bool Save(std::string *error = nullptr);                  // ApplyLightEdits + VFS::WriteFileAtomic + SceneObjects::ReloadFile
bool SaveVariant(const std::string &stem, bool usePlacement, std::string *error = nullptr);
uint64_t GetStageObject();                                // Root UUID of the private copy's placement (0 before it's ready)
bool GetLightWorld(int light, float out[3]);              // Through the stage placement's animation-group transforms
void Tick(EditorContext *context);                        // Debounced (0.25 s) private reload; swap when ready
void RegisterCommands();                                  // "lighting.editor" (toggle), "lighting.open", "lighting.save", "lighting.save_variant", "lighting.edit_selected"
}
```
- The stage root is an empty entity named "Lighting Editor" at the origin; the object placement (`onTerrain = false`,
  `frameCamera = false`, `lodOverride = -2`) is parented under it right after `Place` so `SyncFromScene` never adopts
  it; the ground is a child: a 400 m quad at y = -0.02 m, neutral grey (0.35) roughness 0.9, its own `MaterialAsset`
  and `Mesh` (the airport scene's `MakeMaterial` / `AddGeometry` / `CreateGpuBuffers` pattern), not casting shadows;
  `SetStage(stageRoot)`.
- Saved / restored around the workspace: camera rig, `forceLightsOn/Off`, `steadyLights`, `Datarefs::IsPlaying`, grid
  visibility, ground shown, panel open flags, stage. Light states: Off = `forceLightsOff`; On = `forceLightsOn` +
  `steadyLights` + clock paused; Flashing = `forceLightsOn` + clock playing; Custom = On + the stage placement's
  `datarefOverrides`.
- Save as Variant target: project file → its own folder; anything else → `<GetProjectFolder()>/objects/` via
  `CopyObjectWithTextures`; no project → a `pfd::select_folder`. `usePlacement` (only when opened from a project item)
  records the swap for `Leave`, which applies it as one `EditChanges` record replacing the item's `resource` with the
  variant's project-relative path.

- [ ] **Step 1: Implement** both files; `cmake -S . -B build`; **Step 2: Build** → exit 0.
- [ ] **Step 3: Commit** `editor: lighting editor model, stage and saving (#110)`.

### Task 7: Viewport overlay, picking, gizmo and drops

**Files:**
- Create: `source/Editor/core/lighting_overlay.h`, `lighting_overlay.cpp`
- Modify: `source/Editor/panels/scene_viewport.cpp` (before `EditorTools::BeginViewport`, in the drop target, after `EndViewport`)
- Modify: `source/Editor/settings/editor_preferences.h/.cpp`, `source/Editor/core/editor_welcome.cpp` (Interface page)

**Interfaces:**
- Consumes: Task 6, `ComputeLightShapes`, `ViewportView::WorldToScreen/ScreenRay/PixelsPerMeter`,
  `ViewportGizmo::Manipulate/Draw`, `ObjectAsset::GetLightTexture`.
- Produces: `bool LightingOverlay::OnViewportGui(EditorContext *, const ViewportView &, bool allowInput);` (true = owns
  the mouse), `void LightingOverlay::Draw(const ViewportView &);`, `bool LightingOverlay::AcceptDrop(const ViewportView &);`,
  payload `inline constexpr const char *LIGHT_PAYLOAD = "SEDX_XP_LIGHT";` (NUL-terminated catalog name), and
  `EditorPreferences::lightIconScales` (bool, default true) + `lightIconSize` (float: meters when scaling, default 0.25;
  pixels when fixed, default 18), JSON section `"lightingEditor"`.
- Hit test: nearest icon within its drawn radius + 4 px. Gizmo: `Mode::Translate`, `Handle::Everything`; on `finished`,
  one `Edit("Move light", ...)` writing the local position through the inverse of the group's world transform. Drop:
  ray against the document's full-parse triangles (static pose) in object space, else `RayToPlane(y = 0)`, else the
  object's bounds centre. Object payloads (`EditorXPlane::ASSET_PAYLOAD`) while active open the asset instead of placing.

- [ ] **Step 1: Implement**; **Step 2: Build** → exit 0; **Step 3: Commit** `editor: lighting overlay, light picking, gizmo and drops (#110)`.

### Task 8: Panels, Plugins menu, workspace layout

**Files:**
- Create: `source/Editor/panels/light_library_panel.h/.cpp` ("LIGHT LIBRARY###LightLibrary"),
  `source/Editor/panels/lights_panel.h/.cpp` ("LIGHTS###Lights" and "LIGHT PROPERTIES###LightProperties": two classes)
- Modify: `source/Editor/core/editor_layer.h/.cpp` (`PanelInfo`s, `RegisterPanels`, `BuildMainMenus` "Plugins",
  `DrawDockSpace` / a `BuildLightingLayout`, panel flags while active), `source/Editor/panels/properties_panel.cpp`
  ("Edit Lights" button in the X-Plane object section)

**Interfaces:**
- Consumes: Tasks 3, 6, 7; `EditorXPlane::DrawDatarefTable(id, &data.datarefs, &overrides)` for Custom.
- Workspace dockspace id `"SEDX_LightingDockspace_v1"`: LIGHT LIBRARY left (0.22), LIGHTS right-top, LIGHT PROPERTIES
  right-bottom (0.55 down), VIEWPORT centre. `DrawDockSpace` submits that id while active; on enter / leave the
  normal panels' `IsOpen` flags are stored and restored and VIEWPORT is docked back into the normal dockspace's centre
  node (the node `BuildDefaultLayout` creates, found again by the window it holds before entering).
- Toolbar (top of the viewport while active): Open, Save (disabled unless `CanSaveInPlace`), Save as Variant (popup:
  stem field defaulting to `<stem>_lit`, "Use the variant for this placement" ticked when opened from a project item),
  Off / On / Flashing / Custom, overlay toggles (icons, reach, beams, sprites), Ground, Close.
- LIGHT LIBRARY: search box, collapsible groups from `SummarizeCatalog`, each row the sprite cell (atlas uv) + name +
  flag icons + param names in its tooltip; drag source `LIGHT_PAYLOAD`; double-click adds at the selected light (else the
  object's bounds centre). LIGHTS: rows in document order (kind icon, name, position, "×N LODs", group), click selects,
  Delete / Duplicate buttons and context menu.
- While active: Ctrl+Z / Ctrl+Y run `LightingEditor::Undo/Redo` (routed ahead of the project's history), Delete removes
  the selected light, Esc clears the light selection; leaving with unsaved edits opens a Save / Discard / Cancel modal;
  re-entering in the same session reopens the last file.

- [ ] **Step 1: Implement**; `cmake -S . -B build`; **Step 2: Build** → exit 0.
- [ ] **Step 3: Run** `bin/SceneryEditorX_debug.exe --lighting-editor "<install>/Resources/default scenery/1000 autogen/global_objects/objects/RooftopHelipad1.obj"`
  (CLI added here: enters the workspace and opens the file) → log shows the workspace entered and the object loaded, no
  errors; close gracefully.
- [ ] **Step 4: Commit** `editor: Plugins > Lighting Editor panels and layout (#110)`.

### Task 9: Light properties details

**Files:**
- Modify: `source/Editor/panels/lights_panel.cpp`

- [ ] **Step 1: Implement** the properties panel's editors: name combo from `SummarizeCatalog` (switching a Param light
  to another definition re-seeds its args with `DefaultLightArgs`), position, args labelled with their definition's
  param names (R G B as one colour picker, DX DY DZ with Normalize, WIDTH with a cone-angle readout `acos`), `cd` kept on
  intensity slots, Custom / SpillCustom fields + dataref text, a read-only resolved summary (billboards, spills, reach,
  cone, intensity) and the LOD copies / animation group; legacy lights greyed with "Legacy LIGHTS entries are read-only".
  Every change goes through `LightingEditor::Edit`, coalesced per active ImGui item (facade editor pattern).
- [ ] **Step 2: Build** → exit 0; **Step 3: Commit** `editor: light properties editors (#110)`.

### Task 10: Self-test

**Files:**
- Create: `source/Editor/core/lighting_editor_selftest.h/.cpp`
- Modify: `source/Editor/core/editor_layer.cpp` (`--lighting-selftest`)

- [ ] **Step 1: Implement** a step machine (logs `PASS` / `FAIL` under tag `SelfTest`, then
  `Lighting self-test: N passed, M failed`) that writes a temp OBJ (two LODs, one `LIGHT_NAMED`, one `LIGHT_PARAM` in
  an `ANIM_begin` group, CRLF) into a temp pack folder and checks:
  - Enter: the project's hidden set is unchanged afterwards, `EditorProjects::IsDirty()` unchanged, stage isolation on.
  - Open: the private copy becomes ready; lights count matches; the stage object is not a project item.
  - Add a light at the object's centre → the reloaded stage asset has one more resolved light per LOD copy.
  - Move it by (1, 0, 0) → `GetLightWorld` moved by 1 m; Undo restores the position bit for bit; Redo reapplies.
  - Leave while a reload is in flight (edit then `Leave(force)` the same frame) → no crash, stage destroyed, hidden set
    and project dirty flag as before.
  - Save as Variant into the temp folder → the written file parses, has the new light in both LODs, every other line
    byte-identical; textures copied.
  - Light states: Off → 0 visible billboards on the stage placement; On → > 0; leaving restores `forceLightsOn`.
- [ ] **Step 2: Build** and **run** `bin/SceneryEditorX_debug.exe --lighting-selftest` → `0 failed`; also once with a
  project open (`--project <5S4 project>`) → `0 failed` and the project not dirty.
- [ ] **Step 3: Commit** `editor: --lighting-selftest (#110)`.

### Task 11: Docs, changelog, version

**Files:**
- Create: `docs/manual/chapters/lighting-editor.md`
- Modify: `docs/manual/manual.json` and `docs/manual/book.json` (chapter lists, after `facade-editor`),
  `docs/manual/chapters/menus.md` (Plugins), `docs/manual/chapters/panels.md` (three panels),
  `docs/manual/chapters/command-line.md` (`--lighting-editor`, `--lighting-selftest`), `CHANGELOG.md`, `source/resource.h`

- [ ] **Step 1: Write** the chapter (opening, loading, overlay, states, library, properties, saving rules, variants,
  Preferences) and the other entries; `python docs/manual/build.py` builds without errors.
- [ ] **Step 2: Bump** the version (max over branches / worktrees + 1) and add the CHANGELOG "Unreleased" entry.
- [ ] **Step 3: Run** the unit suite and the self-test once more → all pass, `0 failed`.
- [ ] **Step 4: Commit** `Lighting Editor (Plugins > Lighting Editor) (<version>, #110)`.
