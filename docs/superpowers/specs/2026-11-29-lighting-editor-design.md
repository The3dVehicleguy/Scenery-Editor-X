# Lighting Editor (issue #110): design

Approved 2026-11-29. Issue: https://github.com/The3dVehicleguy/Scenery-Editor-X/issues/110

## Intent

Picking the right X-Plane 12 light for a scenery object is trial and error today: an author edits `LIGHT_*` lines in a
text editor, loads the object in X-Plane at night, looks, and goes back. The Lighting Editor makes that loop happen
inside Scenery Editor X: open an object, see its lights as X-Plane draws them plus a debug view of what each light
does (cone, reach, falloff, sprite, position), try lights from X-Plane's own `lights.txt` by dragging them onto the
object, tune them in a properties panel, and save the object or a variant of it.

The user asked for (issue text): a **Plugins > Lighting Editor** menu item that switches the viewport and panels to a
light-editing setup on a blank grid scene; loading an asset from the library or importing one; a debug view of the
lights (wireframe cone, range from brightness, falloff, the corona / billboard sprite, a position icon that scales with
zoom or stays a fixed size, set in Preferences); seeing lights in their on / off / flashing / custom states; dragging
lights from a library of lights onto the asset; a dockable properties panel for the selected light; saving the asset or
a new variant with the new lighting.

## Decisions taken with the user (2026-11-29)

1. **The open project stays loaded, hidden.** Entering the Lighting Editor hides everything the scene draws (project,
   airport, terrain and tile scenery) without unloading it; leaving restores exactly what was shown. Switching is
   instant and light editing never changes the project.
2. **Variants of X-Plane default assets go into the open project** (`<project>/objects/`), with every texture the
   object uses copied beside the variant and its texture rows rewritten to the copies, so the variant is
   self-contained and ships with the pack.
3. **Unsaved edits render through a private copy of the object.** Each edit rebuilds the OBJ text in memory (only light
   lines change) and loads it as a private object asset that only the Lighting Editor's placement uses; it replaces the
   shown one once ready (no flicker). The debug overlay follows edits immediately; the rendered sprite / spill follows a
   moment later.
4. **Save in place only for files inside the open project** (asset-library projects included), the facade editor's
   rule. Everything else (X-Plane's `Resources/`, Global Scenery, the Landmarks packs, third-party libraries such as
   OpenSceneryX, any other pack) can only be saved as a variant into `<project>/objects/` with copied textures.
5. **"Edit Lights" from a placed project object offers to use the variant**: Save as Variant shows a "Use the variant
   for this placement" box, ticked by default; it is applied when the user leaves the workspace, as one undoable project
   edit (the project is marked modified), so the variant is placed and exported with the pack.
6. **A plain lit ground** under the grid in the workspace (neutral grey, toggle in the workspace toolbar, on by
   default), so spill pools on the ground are visible and lights-only objects show their spill.

## Calls made while writing (not asked; correct them while reading)

- **Saving in place refreshes the hidden project**: placements of a saved file reload, so the project shows the saved
  lights when the workspace closes (the facade editor redraws the project's scenery on save the same way).
- **New lights go into every LOD.** Laminar's guidance (developer.x-plane.com "Lighting Level of Detail"; OBJ8 spec,
  LODs) is to repeat the same lights in every LOD, never to add a light only in a far LOD; X-Plane may draw lights
  beyond their LOD and does not double-draw repeated ones. A new light is inserted into each LOD band; lights whose
  commands are identical across LOD bands are shown and edited as one light (an edit, move or delete changes every
  copy).
- **No project open**: Save is disabled (nothing is the project's) and Save as Variant asks for a folder, with the same
  texture copying. The "use the variant" box only appears for placements that are project items.

## Goals

- **Workspace.** Plugins > Lighting Editor enters / leaves a light-editing workspace: its own dock layout, the scene
  parked (hidden), the grid shown, lights forced on, the camera framed on the edited object; leaving restores the layout,
  scene visibility, camera, environment and clock as they were.
- **Open an object** three ways: drop an Object asset from X-PLANE LIBRARY onto the viewport while in the workspace,
  "Open .obj..." (file dialog), or "Edit Lights" on a selected placed OBJ in the normal editor (enters the workspace with
  that object's file). Library (virtual path) assets resolve to their real file.
- **Debug overlay** per light, drawn over the viewport: position icon (fixed pixels or scaling with zoom, per
  Preferences), spill reach (sphere for omnidirectional spill, cone for spot spill), falloff shell, beam cone of
  directional billboards, billboard quad at its current on-screen size with the sprite cell from the lights texture,
  selection highlight. Overlay toggles in the workspace toolbar.
- **Light states:** Off, On (steady: flashing and processors held at full), Flashing (clock running), Custom (On plus
  sliders for the datarefs the object reads, e.g. hide/show rules that switch lights, LIGHT_CUSTOM datarefs).
- **LIGHT LIBRARY panel:** every light in the user's `lights.txt`, grouped by name prefix (airplane, inset, taxi,
  apron, flood, ...), searchable, each with its sprite cell, what it contains (billboard / spill / photometric /
  directional / flashing / dataref driven) and its LIGHT_PARAM parameter names. Drag a light onto the object: it lands
  on the surface under the cursor. Double-click adds it at the selected light (or the object's center).
- **LIGHTS panel:** the object's lights in file order (kind, name, position, animation group / LOD), selection
  (synced with viewport clicks), delete, duplicate.
- **LIGHT PROPERTIES panel:** edit the selected light: name (from the catalog), position, LIGHT_PARAM values labelled
  with their LIGHT_PARAM_DEF names (colour pickers for R G B, a direction editor for DX DY DZ, a cone-angle helper for
  WIDTH, candela intensities keeping their `cd` suffix), LIGHT_CUSTOM / LIGHT_SPILL_CUSTOM fields and dataref, and a
  read-only summary of what the light resolved to (billboards, spills, reach, cone angle, intensity).
- **Moving lights:** click a light icon to select it; move it with the editor's W gizmo; Delete removes it.
- **Undo / redo** of every light edit inside the workspace (Ctrl+Z / Ctrl+Y while the workspace is active).
- **Save** rewrites the edited light lines of the file in place (atomic write), for files inside the open project only
  (decision 4); placements of the file reload afterwards. **Save as Variant** writes a copy under a new name: next to
  the original for project files; into `<project>/objects/` with copied textures for everything else (decisions 2, 4),
  optionally swapped in for the placement the editor was opened from (decision 5).
- **Ground:** a plain lit ground plane at y = 0 under the grid, toggled in the toolbar (decision 6).
- **Preferences:** light icon size mode (scale with zoom / fixed pixels) and size.
- **Tests:** the light edit core is standard-library only and unit tested in `XPlaneFormatTests` on all three platforms;
  an editor self-test step covers enter / open / add / move / undo / save variant / leave.
- **Docs:** a user manual chapter, CHANGELOG entry, version bump.

## Non-goals (this issue)

- Editing legacy `LIGHTS` / `VLIGHT` lights: shown and selectable, read-only, with a note.
- Creating or editing `lights.txt` definitions, or any change to the lights texture.
- Editing geometry, textures, animation groups or LODs; new lights are not put into animation groups.
- A general plugin system. The Plugins menu holds the Lighting Editor only; it is written so a plugin system can take
  the menu over later (another session, `scenery-editor-plugin-system`, has started one).
- Fixing how the normal scene treats lights inside far LODs (see Constraints) beyond the workspace showing all LODs.

## Anti-goals (would make it a failure even if it works)

- Writing to any file outside the open project: Save is disabled for them.
- Changing the hidden project beyond what the user asked for: no saved hide state, no dirty flag and no project undo
  entries from entering / leaving or from unsaved edits; the only project changes are the reload of a file the user saved
  and the variant swap the user ticked (one undoable edit).
- Any byte of the object outside the edited, deleted or inserted light lines changing on save (line endings included).
- What the viewport shows before saving differing from what the saved file shows.
- Shipping or copying Laminar's `lights.txt` / `1000_lights_close.png` into the repository: read at runtime from the
  user's install only.

## Constraints found in the code

- **One scene.** `Scene` is a single static active scene (`scene/scene.h`); there is no second scene and no workspace /
  layout-switching system. The workspace therefore parks the scene by hiding it and adds one placement of its own.
- **Hiding** goes through `Entity::SetHidden` / the `EditorVisibility` module (`Editor/core/editor_visibility.*`), whose
  hides are saved with the project (#104 decision). The workspace needs a session-only stage isolation on top of the
  saved state that never touches `SceneryProject::view`. Isolation keeps the base terrain today; the workspace hides it
  too and shows the grid (`Renderer::SetGridVisible`, `SetGroundShown` is driven by the terrain scene).
- **Lights are already drawn.** `XPlane::LightCatalog` (`xplane/xp_lights.*`) parses `lights.txt` and resolves OBJ
  lights into billboard and spill specs; `xp_scene.cpp` (`CollectObjectLights`) draws billboards from the lights
  texture (`ObjectAsset::GetLightTexture`) and lights spill entities, with flashing, directionality, processors and
  LOD / hide-show rules. Lights show at night or with `DatarefEnvironment::forceLightsOn`; there is no forced-off or
  steady (no flashing) switch yet.
- **No OBJ8 writer.** `ParseObj8` (`xplane/xp_obj8.*`) keeps no source line per light and folds `150cd` into a plain
  number. Saving needs the light's source line (to be added to `Obj8Light`) and a text rewrite that keeps everything
  else. Lights in inactive `IF` / `ELSE` branches are not parsed and stay untouched.
- **Object assets are shared and cached by path** (`ObjectAsset::Request`, `s_Cache`); placements reference an asset
  (`XPlaneObjectComponent::asset`) and build spill entities and animation-group nodes from it at build time. The private
  copy (decision 3) needs an uncached asset loaded from in-memory text with the original path (so relative textures
  resolve), and a way to place an asset object directly (`SceneObjects::Place` only takes a file). Refreshing placements
  after a save needs a way to drop one path from the cache, reload it, and rebuild every placement of it; nothing does
  that today.
- **Ownership**: the open project's folder comes from `EditorProjects` / the project document; project-relative art
  paths and `copyAssets` (`project/scenery_pack.h`) decide what is exported, which is why a variant must be placed to
  ship.
- **Ground**: the grid (`grid.slang`, `Pass_Grid`) is a line pass, not lit geometry; the lit ground is a new renderable
  (e.g. a large quad entity with a plain material) that receives spill like other g-buffer geometry, hidden outside the
  workspace.
- **Per-placement datarefs** already exist (`XPlaneObjectComponent::datarefOverrides`): the Custom light state sets the
  stage placement's values there instead of the shared dataref table.
- **Overlays** are drawn with the ImGui draw list projected through `ViewportView::WorldToScreen` (as the gizmo and
  tools do); the engine's debug-line functions are private and never drawn. Light billboards are not pickable (GPU
  picking only sees g-buffer geometry), so lights are hit-tested on screen like facade walls and nodes.
- **Drag and drop**: one payload type today (`EditorXPlane::ASSET_PAYLOAD`, a NUL-terminated virtual path) and one drop
  target (`scene_viewport.cpp`). The light library adds a second payload; in the workspace the viewport routes drops to
  the Lighting Editor.
- **Dock layout**: one default layout built by `EditorLayer::BuildDefaultLayout` under `DOCKSPACE_NAME`
  (`SEDX_EditorDockspace_v8`); panels via `PanelManager::AddPanel`; open requests polled each frame (facade editor
  pattern).
- **Preferences**: `EditorPreferences` (`user:/editor_preferences.json`), UI in `EditorWelcome::DrawPreferences`.
- **Lights in far LODs.** Laminar's own art puts lights after its last `ATTR_LOD` (e.g. `RooftopHelipad1.obj`: lights
  after `ATTR_LOD 4000 10000`), and the scene only shows them in that distance band. The workspace's placement shows all
  LODs (`lodOverride = -2`).
- Cross-platform (Windows, Linux, macOS): new core code standard-library only, file IO through the VFS with atomic
  writes; avoid Windows macro names (`near`, `far`, `small`, `COLOR_*`). UI strings translatable (`Tr` / `TrL` /
  `Ctx`). Bump `source/resource.h` and add a CHANGELOG "Unreleased" entry. PR into `dev`.

## Approaches considered (for how unsaved edits show)

1. **Reload a private copy** (picked): rebuild the OBJ text, load it as an uncached asset, swap the placement when
   ready. Exactly the scene's and X-Plane emulation's rendering, spill and dataref states included; the sprite lags an
   edit by a load (debounced ~0.25 s, a parse plus a mesh upload; textures come from the texture cache).
2. Edit the loaded asset in place: instant, but the asset is shared with the hidden project's placements, and spill
   entities are built once per placement, so it needs a private copy anyway plus placement rebuilds.
3. Overlay only: simplest, but until saving the viewport shows a stand-in (no spill, approximate beams and flashing),
   which defeats the purpose.

## Design

### Core (standard library only, `xplane/xp_light_edit.*`, unit tested)

- `Obj8Light` gains `uint32_t line` (1-based source line; 0 when not from text). The parser sets it.
- **Light document model**: from an OBJ's text and its parsed `Obj8Data`, a list of editable lights, each holding
  kind, name, position, the argument words after the position as written (so `150cd` and number spellings survive
  untouched values), dataref, its context (animation group, LOD, hide/show rules: read-only), its source line, and a
  read-only flag for legacy lights. New lights have no source line.
- **Formatting**: one light back to its command (`LIGHT_NAMED`, `LIGHT_PARAM`, `LIGHT_CUSTOM`, `LIGHT_SPILL_CUSTOM`),
  numbers in shortest round-trip form, unchanged argument words reused verbatim, the original line's leading
  indentation kept.
- **LOD copies**: lights with identical commands in different LOD bands form one logical light holding every copy's
  source line; an edit rewrites each copy, a delete removes each copy.
- **Applying edits to text**: changed lights replace their line(s), deleted lights remove them, new lights are inserted
  into every LOD band (no `ATTR_LOD`: the whole file is one band): after the band's last top-level light line, else at
  the band's end (before the next `ATTR_LOD`; for the last band after the last command, before trailing comments /
  blank lines). The file's line-ending style (LF / CRLF) is detected and used for written
  lines. Everything else is copied byte for byte. A light whose source line no longer holds a light command (file
  changed on disk) makes the apply fail with a message.
- **LIGHT_PARAM defaults** for new lights, by parameter name: R G B A 1, SIZE 1, INTENSITY (cd) a sensible default,
  DX DY DZ 0 0 1 (front faces south, lights.txt convention), WIDTH by kind, FREQ / PHASE / INDEX / ZERO / UNUSED 0,
  NEG_ONE -1, DIR_MAG 1; unknown names 0. Exact values are the builder's call, documented in code.
- **Debug geometry**: from a resolved light, the shapes the overlay draws in object space: reach (sphere or cone with
  half angle from WIDTH), falloff shell, billboard beam cone (photometric: WIDTH as cosine; legacy: where
  `saturate(dot + width)` reaches 0), billboard size at a distance (`GetBillboardRadius`).
- **Library grouping**: catalog light names grouped by prefix, plus a per-light summary (record kinds, photometric,
  directional, flashing, dataref driven, parameter names, preview sprite cell).
- **Variant files**: list the texture rows of an OBJ (TEXTURE, TEXTURE_LIT, TEXTURE_NORMAL, TEXTURE_DRAPED,
  TEXTURE_DRAPED_NORMAL, TEXTURE_MAP, decals, WEATHER, TEXTURE_CONTROL / MODULATOR / TERRAIN, DECAL_LIB), with
  `.dds` / `.png` twins, and rewrite those rows to new names (pattern: `XPlane::CopyFacadeFiles`): copy into the target
  folder, `_2` suffix on clashes, identical files reused.

### Engine additions

- `ObjectAsset::RequestPrivate(path, text)`: an uncached asset parsed from in-memory text, textures resolved from
  `path`'s folder, loaded in the background like `Request`.
- `SceneObjects::Place` variant (or `PlaceOptions` field) that places a given asset instead of a file.
- `ObjectAsset` / `SceneObjects` reload of one path: drop it from the cache, load it again, rebuild every placement that
  used it (used after Save).
- The workspace ground plane: a lit renderable at y = 0, created / shown only while the workspace is active.
- Lights environment: a forced-off switch and a steady switch (flash and processors evaluate to full) next to
  `forceLightsOn`, read by `CollectObjectLights`.
- A session-only stage isolation in `EditorVisibility` that hides everything but one root (base terrain and tile scenery
  included) without touching saved view state, and puts the previous state back when cleared.

### Editor (`Editor/core/lighting_editor.*`, panels in `Editor/panels/`)

- Module owns the workspace state: active flag, the light document, the private asset and its stage placement (at the
  scene origin, heading 0, not on terrain, all LODs), selection, undo / redo snapshots, the saved state to restore
  (dock layout, visibility, camera pose, lights environment, clock).
- **Plugins** main menu with "Lighting Editor" (checked while active). Workspace toolbar (in the viewport, as the
  viewport menus are): Open, Save, Save as Variant, light state Off / On / Flashing / Custom, overlay toggles, Close.
- **Layout**: a second dockspace id for the workspace with its own default split (LIGHT LIBRARY left; LIGHTS and LIGHT
  PROPERTIES right, stacked; VIEWPORT centre); the normal dockspace returns on leaving. The other panels are closed
  while in the workspace and reopened as they were.
- **Viewport**: while active, the Lighting Editor takes the viewport's tool input first (light icon hit-test, gizmo on
  the selected light, drop target for library lights and objects) and draws the overlay after the tools.
- **Surface drop**: a CPU ray cast against the object's triangles (static pose, from a full parse kept by the document)
  in object space; falls back to the ground plane, then to the object's centre.
- **Moving a light in an animation group** edits its local position through the inverse of the group's current
  transform.
- **Leaving with unsaved edits** asks Save / Discard / Cancel. Re-entering in the same session reopens the last object.
- **Variant swap** (decision 5): on leaving, if a variant was saved with the box ticked, the originating project item's
  object path is replaced by the variant's (project-relative) path through the normal project edit + `EditorHistory`
  path, so it undoes like any other project edit.
- Self-test step in `--tools-selftest`.

## Left to the builder

- Exact overlay styling (colours from `EditorTheme`, line widths, falloff definition), icon art, default sizes.
- Default parameter values for new LIGHT_PARAM lights and for new LIGHT_CUSTOM lights.
- Debounce interval and how the swap avoids a blank frame.
- How the workspace saves / restores the dock layout (separate dockspace id, panel open flags).
- Panel internals, sorting, search behaviour, tooltips, i18n contexts.
- Where "Edit Lights" appears (PROPERTIES object section, quad menu, X-Plane menu).
- How Save as Variant names the copy (suggested name `<name>_lit.obj`, editable) and where it goes when no project is
  open for a default asset (a folder dialog, same copying rules).
- Splitting the work into commits / phases.
