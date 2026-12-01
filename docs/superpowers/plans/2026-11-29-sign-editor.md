# SIGN EDITOR Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A dockable SIGN EDITOR panel (Road Builder style) that builds an airport sign's front and back in flat 2D
views, with a glyph palette, typing, drag to reorder, colours and a saved-sign library, then places it in the scene or
updates the selected sign.

**Architecture:** std-only model code in `xplane/xp_sign.*` (text writer, edit operations, palette lookups,
classification) and `xplane/xp_sign_library.*` (library JSON), tested in XPlaneFormatTests. A panel in
`source/Editor/panels/sign_editor_panel.*` draws and edits a working sign; `source/Editor/core/sign_placement.*` lets
the viewport tools place it; scene changes go through `EditChanges` / `EditorHistory`. A `--sign-selftest` run checks the
scene side headlessly.

**Tech Stack:** C++20, Dear ImGui (docking), Vulkan textures through `UI::GetTextureID`, nlohmann/json, Catch2 v3.

**Spec:** `docs/superpowers/specs/2026-11-29-sign-editor-design.md` (approved 2026-11-29; mockup version 2:
https://claude.ai/artifact/AunD6ALAL5bQyW6N6UaoFE)

## Global Constraints

- `xp_sign.*` and `xp_sign_library.*`: standard library (plus `dependency/json` for the library) only; they build in the
  Catch2 suites on Windows, Linux and macOS. New sources go in `source/Tests/CMakeLists.txt`,
  `scripts/ci/build_unit_tests.sh` and both AGENTS.md g++ recipes.
- Editor text through `TrL` (ImGui IDs) / `Tr` / `TrF` / `TrNoop` (docs/localization-system-documentation.md); logs,
  file contents and settings keys untranslated.
- Never ship or re-encode Laminar's atlas: `taxi.dds` is loaded at runtime from the user's X-Plane folder.
- Tabs, Allman braces, `Type *name`, lines up to 120 columns (tab = 4), `/* @brief */` on declarations.
- The scene changes only on **Place in scene** or **Update selected sign**; each is one scene undo step.
- Loading or selecting a sign never rewrites its text; written text always parses back to the same glyphs.
- Version bump in `source/resource.h` (highest `SEDX_VERSION_STRING` on any branch / worktree + 1) and a CHANGELOG entry,
  in the last task.

## Review Focus

1. Editing a sign whose text doesn't parse: gestures must be refused (panel tools disabled), never silently rewrite it.
   Pinned by Task 2's `"[sign][edit]"` refusal test and Task 5's disabled state.
2. Undo / redo or a PROPERTIES edit changing the sign under the panel: cursor and selection reset, no out-of-range
   index. Pinned by Task 5 step 4 (indices clamped on every frame) and Task 6's self-test undo checks.
3. No X-Plane install or no `taxi.dds`: the panel still works with labelled boxes. Pinned by Task 4 step 5 (capture with
   an empty X-Plane folder setting).
4. A damaged `sign_library.json`: backed up, empty library, logged, never a crash. Pinned by Task 3's damaged-JSON test
   and Task 7 step 3.
5. Placing a sign with no airport open, or clicking the sky: nothing added, the button disabled / hint kept. Pinned by
   Task 6's self-test "click above the horizon adds nothing".

---

### Task 1: Sign text writer, palette lookups, classification

**Files:**
- Modify: `source/SceneryEditorX/xplane/xp_sign.h`, `source/SceneryEditorX/xplane/xp_sign.cpp`
- Test: `source/Tests/xplane_tests/SignTests.cpp`

**Interfaces (namespace `SceneryEditorX::XPlane`):**
- Produces:
  ```cpp
  std::string WriteSignText(const SignText &text);
  struct SignQuad { float x0, x1; SignAtlasRect uv; int glyph = -1; };	// glyph: index into its face, -1 margin / fill
  bool CanShowGlyph(std::string_view name, SignColor color);				// the parser's per-colour rules
  std::vector<std::string> GetPaletteGlyphs(SignColor color);				// palette order (below)
  SignAtlasRect GetGlyphAtlasRect(std::string_view name, SignColor color);	// one tile, no margins; all 0 if it can't show it
  enum class SignKind : uint8_t { Location, Direction, Mandatory, Distance, Symbols };
  SignKind ClassifySign(const SignText &text);
  ```
- Writer rules (spec): `{@Y}` `{@R}` `{@L}` `{@B}` before a glyph whose colour differs from the modal colour; `{@@}`
  before the back, then the back's first colour restated; multi-character glyphs in braces (`{^lu}`, `{r2}`,
  `{no-entry}`, and `,` as `{comma}`); other single characters and `|` bare; Fixed glyphs write no colour and leave the
  modal colour as it was; a back-only sign starts with `{@@}`; an empty sign writes `""`.
- Palette order: Yellow / Red = A-Z, 0-9, `- * . , / _`, `^l ^r ^u ^d ^lu ^ru ^ld ^rd`, `r1 r2 r3`, `|`; Location =
  A-Z, 0-9, `|`; Distance = 0-9; Fixed = `no-entry critical safety hazard`.
- `ClassifySign` precedence: Mandatory (any Red glyph or `no-entry`) > Direction (any Yellow) > Distance (any
  Distance) > Location (any Location) > Symbols (only `critical` / `safety` / `hazard`).

- [ ] **Step 1: Write the failing tests** (tag `[xplane][sign][write]`):
  ```cpp
  TEST_CASE("Sign text writer", "[xplane][sign][write]")
  // WriteSignText(ParseSignText("{@L}H{@@,@Y,^l}A{^r}")) == "{@L}H{@@}{@Y}{^l}A{^r}"
  // WriteSignText(ParseSignText("{@Y,^lu,TERMINAL,|,CARGO,^ru}")) == "{@Y}{^lu}TERMINAL|CARGO{^ru}"
  // WriteSignText(ParseSignText("{@@,@Y,^l}YL")) == "{@@}{@Y}{^l}YL"
  // WriteSignText(ParseSignText("{no-entry}")) == "{no-entry}"
  // WriteSignText(ParseSignText("{@Y}A{comma}B")) == "{@Y}A{comma}B"
  // WriteSignText(ParseSignText("{@Y}A{hazard}B")) == "{@Y}A{hazard}B"   (no directive after a fixed glyph)
  // WriteSignText(SignText{}) == ""
  TEST_CASE("Written sign text reads back as the same glyphs", "[xplane][sign][write]")
  // for each text in a list of 12 spec / shipped examples (the SignTests example list plus "{@L}C{@R}2-20{@@,@Y,^ld}A{@L}C",
  //   "{@B}5", "{@R}{r2}", "{@L,A}"): Parse -> Write -> Parse gives equal (name, color) sequences per side, no errors
  TEST_CASE("Every Global Airports sign survives a write", "[xplane][sign][write][library-sweep]")
  // as the existing sweep (FindXPlane, skip with WARN): for each sign that IsValid(), the round trip above holds;
  // CHECK(mismatches == 0)
  TEST_CASE("Sign palette and classification", "[xplane][sign]")
  // GetPaletteGlyphs(SignColor::Distance).size() == 10; GetPaletteGlyphs(SignColor::Location).size() == 37
  // CanShowGlyph("^r", SignColor::Location) == false; CanShowGlyph("A", SignColor::Distance) == false
  // GetGlyphAtlasRect("A", SignColor::Yellow) has s0 == Approx(811/2048.f), s1 == Approx(898/2048.f)
  // GetGlyphAtlasRect("^r", SignColor::Location) is all zero
  // ClassifySign: "{@L}C{@R}2-20" Mandatory, "{@Y,^l}C{@L}D" Direction, "{@L}B" Location, "{@B}5" Distance,
  //   "{critical}" Symbols, "{no-entry}" Mandatory
  // LayoutSign(ParseSignText("{@Y}A"), 2).front.quads: [0].glyph == -1, [1].glyph == 0, [2].glyph == -1
  ```
- [ ] **Step 2: Run** (recipe below) `XPlaneFormatTests "[sign]"`. Expected: compile errors for the new functions.
- [ ] **Step 3: Implement** in `xp_sign.cpp` from the existing glyph tables (no new atlas data).
- [ ] **Step 4: Run** `XPlaneFormatTests "[sign]"` (includes the sweep). Expected: all pass, 0 mismatches.
- [ ] **Step 5: Commit** "Write sign text and look up palette glyphs (#116)".

Test recipe (Windows, Bash tool): `export TMP=<scratchpad>/tmp TEMP=$TMP; export PATH="/f/msys64/ucrt64/bin:$PATH"`
(never `/f/msys64/usr/bin`), Catch2 prebuilt in `build/unit-tests/catch2` (if missing: configure/build it from the
PowerShell tool with `-G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_CXX_STANDARD=20 -DCMAKE_BUILD_TYPE=Release
-DCATCH_INSTALL_DOCS=OFF -DBUILD_TESTING=OFF`, then write `build/unit-tests/catch2/.sedx-stamp` =
`g++ | <first line of g++ --version> | -std=c++20 -O2 -pthread `), then `bash scripts/ci/build_unit_tests.sh --no-run
XPlaneFormatTests` and `./build/unit-tests/bin/XPlaneFormatTests.exe "<spec>"`.

### Task 2: Sign edit operations

**Files:** Modify `xp_sign.h/.cpp`; Test `SignTests.cpp`

**Interfaces:**
- Consumes: Task 1 (`CanShowGlyph`).
- Produces:
  ```cpp
  struct SignEditResult { bool changed = false; std::string message; };	// message: why refused, or what was repaired
  SignEditResult InsertGlyph(SignText &text, bool back, size_t index, std::string_view name, SignColor color);
  SignEditResult RemoveGlyphs(SignText &text, bool back, std::vector<size_t> indices);
  SignEditResult MoveGlyphs(SignText &text, bool fromBack, std::vector<size_t> indices, bool toBack, size_t toIndex);
  SignEditResult SetGlyphColor(SignText &text, bool back, std::vector<size_t> indices, SignColor color);
  SignEditResult SwapFaces(SignText &text);
  SignEditResult ClearFace(SignText &text, bool back);
  ```
- Rules: every operation refuses (`changed == false`, message `"Fix the sign text first"`) when `text.errors` is not
  empty. `index` / `toIndex` are slots in the face as it is before the operation (0..size). Fixed glyphs are inserted as
  `SignColor::Fixed` whatever `color` says and are never recoloured. A glyph the colour can't show is refused
  (`"'^r' can't go on a location sign"` style, naming the glyph and colour). Inserting `|` is refused unless both
  neighbours exist, neither is a divider or Fixed, and they share a colour; the divider takes that colour. After every
  operation each face is repaired: a divider at a face's start or end, beside another divider or a Fixed glyph, or
  between two colours is removed, and the message says `"Removed a divider that ..."`. Glyph `column`s are set to 0
  (the writer is the source of truth after an edit).

- [ ] **Step 1: Write the failing tests** (tag `[xplane][sign][edit]`), each starting from `ParseSignText(...)`
  and checking `WriteSignText` after the operation:
  ```cpp
  // InsertGlyph("{@Y}A", false, 1, "^r", Yellow) -> "{@Y}A{^r}", changed
  // InsertGlyph("{@L}A", false, 1, "^r", Location) -> unchanged, message contains "location"
  // InsertGlyph("{@Y}AB", false, 1, "|", Yellow) -> "{@Y}A|B"; InsertGlyph("{@Y}A", false, 1, "|", Yellow) refused
  // InsertGlyph("", false, 0, "no-entry", Yellow) -> "{no-entry}"
  // RemoveGlyphs("{@Y}A|B", false, {2}) -> "{@Y}A", message contains "Removed a divider"
  // MoveGlyphs("{@Y}ABC", false, {0}, false, 3) -> "{@Y}BCA"
  // MoveGlyphs("{@L}H{@@}{@Y}A", true, {0}, false, 1) -> "{@L}H{@Y}A"   (back emptied, glyph keeps its colour)
  // SetGlyphColor("{@Y}A|B", false, {2}, Red) -> "{@Y}A{@R}B", divider removed
  // SetGlyphColor("{@Y}{^r}", false, {0}, Location) refused
  // SwapFaces("{@L}H{@@}{@Y}A") -> "{@Y}A{@@}{@L}H"; ClearFace(..., true) -> "{@L}H"
  // any op on ParseSignText("{@Y}A B") (has an error) -> unchanged, message "Fix the sign text first"
  ```
- [ ] **Step 2: Run** `XPlaneFormatTests "[sign][edit]"`. Expected: compile errors.
- [ ] **Step 3: Implement** the operations and the repair pass in `xp_sign.cpp`.
- [ ] **Step 4: Run** `XPlaneFormatTests "[sign]"`. Expected: all pass.
- [ ] **Step 5: Commit** "Edit signs as glyph lists with divider repair (#116)".

### Task 3: Sign library file

**Files:**
- Create: `source/SceneryEditorX/xplane/xp_sign_library.h/.cpp`; Test: `source/Tests/xplane_tests/SignTests.cpp`
- Modify: `source/Tests/CMakeLists.txt` (XPlaneFormatTests: `xp_sign_library.cpp`), `scripts/ci/build_unit_tests.sh`
  (XPlaneFormatTests list), AGENTS.md (XPlaneFormatTests recipe and its description: the sign library file)

**Interfaces:**
- Produces:
  ```cpp
  struct SignLibraryEntry { std::string name; std::string text; int size = 2; };
  struct SignLibrary { std::vector<SignLibraryEntry> signs; };
  bool ParseSignLibrary(std::string_view json, SignLibrary &out, std::string *error = nullptr);
  std::string WriteSignLibrary(const SignLibrary &library);	// {"version": 1, "signs": [{"name","text","size"}]}, 4-space indent, trailing \n
  ```
- Parse: false (with an error) on malformed JSON or a top level that isn't an object with a `signs` array; unknown
  fields ignored; an entry without a string `name` or `text` is skipped; a `size` outside 1..5 becomes 2.

- [ ] **Step 1: Write the failing tests** (tag `[xplane][sign][library]`): write -> parse round trip of 3 entries;
  `{"version":1,"signs":[{"name":"X","text":"{@L}B","size":9,"extra":1}]}` parses to size 2; an entry with no text is
  skipped; `"{not json"` and `"[]"` return false with a non-empty error.
- [ ] **Step 2: Run** `XPlaneFormatTests "[library]"` after adding the source to the build lists. Expected: compile errors.
- [ ] **Step 3: Implement** with nlohmann/json (no exceptions escape: `json::parse(..., nullptr, false)`).
- [ ] **Step 4: Run** the full `bash scripts/ci/build_unit_tests.sh XPlaneFormatTests ProjectFormatTests`. Expected: green.
- [ ] **Step 5: Commit** "Store saved signs as a JSON library (#116)".

### Task 4: Panel shell, atlas, flat views

**Files:**
- Create: `source/Editor/panels/sign_editor_panel.h/.cpp`
- Modify: `source/Editor/core/editor_layer.cpp` (PanelInfo `PANEL_SIGN_EDITOR = {"SignEditor", "SIGN EDITOR###SignEditor",
  TrNoop("Sign Editor"), <a sign-like icon>}`, `s_StripPanels`, `RegisterPanels` with `defaultOpen = true`,
  `BuildDefaultLayout` docks it into `rightBottom`, ASCII diagram, `DOCKSPACE_NAME` `_v8` -> `_v9`, CLI
  `--sign-editor "<text>"`), `source/SceneryEditorX/xplane/xp_airport_scene.h/.cpp` (make the sign atlas lookup public)

**Interfaces:**
- Consumes: Task 1 (`LayoutSign` quads with `glyph`, `WriteSignText`, `ClassifySign`).
- Produces:
  ```cpp
  // xp_airport_scene.h, in SceneAirports:
  struct SignAtlasFiles { std::filesystem::path texture, lit; std::string missing; };
  static SignAtlasFiles FindSignAtlas();		// the existing anonymous-namespace FindSignAtlas, moved
  // sign_editor_panel.h:
  class SignEditorPanel : public UI::EditorPanel { public: explicit SignEditorPanel(EditorContext *context);
      void OnUIRender(bool &isOpen) override; static void RequestText(std::string text); };	// RequestText: --sign-editor
  ```
- Working sign (panel member): name, text, size code, parsed `SignText`, dirty flag, source row (optional Sign index of
  the open airport), plus active face, cursor, selection.
- Drawing: flat front elevation per face (sky, ground, pad edge, two legs, housing with a darker underside strip, the
  face), glyph quads with `UI::GetTextureID(atlas)` each frame, uv0 = (s0, t1), uv1 = (s1, t0); labelled boxes when the
  atlas is missing. Layout A (left column placeholder sections: Sign layout / Glyphs / Sign library, front view, back
  view, footer with name, size, text, status, "Currently editing", Update / Place buttons disabled) at or above ~900 px,
  layout B below it. Selecting a sign in the scene loads it (unless dirty: show **Load selected sign**).

- [ ] **Step 1: Build** the editor (`MSYS_NO_PATHCONV=1 cmake --build build --config Debug --target SceneryEditorX --
  -m:8 -v:minimal`). Expected: compiles (configure first if `build/` is missing, per the worktree recipe in memory
  sedx-build-setup).
- [ ] **Step 2: Implement** the shell, registration, atlas lookup move, drawing and selection loading.
- [ ] **Step 3: Build.** Expected: no errors, no new warnings in the new files.
- [ ] **Step 4: Capture** the editor window with `--xp-airport KHVN --sign-editor "{@L}H{@@,@Y,^l}A{^r}"` at a wide
  (1900 px) and a docked-narrow size with a PowerShell window capture (launch with an isolated APPDATA, SetWindowPos,
  `PrintWindow(hwnd, PW_RENDERFULLCONTENT)`, close). Expected: layout A shows the location H front and the yellow
  "← A →" back side by side; the default dock shows layout B.
- [ ] **Step 5: Capture** once more with the X-Plane folder setting emptied in the isolated profile. Expected: labelled
  boxes and the "atlas not found" note; no crash.
- [ ] **Step 6: Commit** "Add the SIGN EDITOR panel with flat front and back views (#116)".

### Task 5: Editing in the panel

**Files:** Modify `sign_editor_panel.cpp` (and `.h`)

**Interfaces:** Consumes Task 2's operations, Task 1's palette functions.

- [ ] **Step 1: Implement** the face strips (click to focus a face; typing A-Z 0-9 `- . , / *`, space = `_`;
  Backspace / Delete / Left / Right / Home / End / Tab; click / Shift / Ctrl selection; drag and drop with a drop
  marker, onto the other face too), the palette (tabs Yellow / Red / Location / Distance / Symbols, greyed tiles,
  insert at cursor), colour buttons (recolour selection, set current colour), the Sign layout rows (one per run:
  colour, glyph chips, change colour, move left / right, delete), Swap faces, Clear face. Every gesture calls a Task 2
  operation, then rewrites the working text with `WriteSignText`; the operation's message goes to a hint line.
- [ ] **Step 2: Implement** the panel's own undo / redo (stack of working-sign snapshots, at most 100, Ctrl+Z / Ctrl+Y
  through `ImGui::Shortcut` only while the panel is focused, as FacadeEditorPanel does) and disable every glyph tool
  while the working text doesn't parse (the text field and **Clear sign** stay).
- [ ] **Step 3: Build.** Expected: compiles.
- [ ] **Step 4: Check** in code that cursor / selection indices are clamped every frame against the current faces.
  Capture layout A after `--sign-editor "{@Y}A"` (static check of palette / rows / strips). Typing and drag can't be
  driven headless: note it for the PR.
- [ ] **Step 5: Commit** "Edit signs in the SIGN EDITOR: palette, typing, drag, colours (#116)".

### Task 6: Place in scene, update selected sign, sign self-test

**Files:**
- Create: `source/Editor/core/sign_placement.h/.cpp`
- Modify: `source/Editor/core/editor_tools.cpp` (consult placement in `BeginViewport` / hint), `sign_editor_panel.cpp`,
  `source/Editor/core/tools_selftest.h/.cpp` (new `--sign-selftest`), `editor_layer.cpp` (flag)

**Interfaces:**
- Produces:
  ```cpp
  namespace SceneryEditorX::SignPlacement {
      void Arm(std::string text, int size);	// the next ground click adds this sign
      void Cancel();
      bool IsArmed();
      /* @brief Viewport hook: while armed and the image is hovered, takes the mouse; a left click on the ground adds the
         sign. @return true when it took the mouse this frame. */
      bool HandleViewport(EditorContext *context, const ViewportView &view, bool imageHovered);
      std::string GetHint();
      bool AddSign(EditorContext *context, double latitude, double longitude, float heading, const std::string &text, int size);
  }
  ```
- Placement: hit with `view.RayToGround(mouse, hit)`; `SceneAirports::GetProjection().ToGeo({hit.x, hit.z}, lat, lon)`;
  heading = `DirectionToHeading({view.forward.x, view.forward.z})` (the viewer of the front looks the way the camera
  looks). `AddSign` appends at `index = airport.signs.size()` with `AirportEdit::InsertRow`, `EditorAirports::MarkEdited(true)`,
  and pushes an `EditorHistory::Command{"Add sign", undo = EraseRow + MarkEdited, redo = InsertRow + MarkEdited}` guarded
  by the airport document and id (as `editor_tools.cpp`'s deletion does); it then selects the new sign once
  `SceneAirports::FindEntity(AirportElementKind::Sign, index)` returns non-zero (a later frame). Esc, right click without
  drag, or the button again cancels; camera input still works.
- Update selected sign: `EditChanges::Begin()`, `AirportEdit::Capture` before, set `text` / `size`, capture after, push
  the `RowChange`, `Publish`, `Record("Edit sign", ...)`.

- [ ] **Step 1: Write the self-test steps** (`--sign-selftest`, log tag "SelfTest", like `--gizmo-selftest`): on an open
  airport, (a) `AddSign` at the view centre on the ground adds one row with the given text and the camera's heading;
  (b) `EditorHistory::Undo()` removes it and `Redo()` brings it back; (c) a click above the horizon (a screen point in
  the sky through `HandleViewport` with a scripted mouse) adds nothing; (d) updating the selected sign's text writes the
  new text and Undo restores the old text bit for bit; ends with "Done: N passed, M failed".
- [ ] **Step 2: Run** `bin/SceneryEditorX_debug.exe --xp-airport KHVN --sign-selftest --lock-camera` (isolated APPDATA).
  Expected: FAIL lines (nothing implemented).
- [ ] **Step 3: Implement** `sign_placement.*`, the viewport hook, the panel's **Place in scene** / **Update selected
  sign** (disabled with a tooltip when no airport is open / no sign selected).
- [ ] **Step 4: Run** the self-test again and `--tools-selftest` on 5S4 (no regressions). Expected: all PASS, "0 failed".
- [ ] **Step 5: Commit** "Place signs from the SIGN EDITOR and update the selected sign (#116)".

### Task 7: Sign library in the panel

**Files:** Modify `sign_editor_panel.cpp`

**Interfaces:** Consumes Task 3 (`ParseSignLibrary`, `WriteSignLibrary`), Task 1 (`ClassifySign`).

- [ ] **Step 1: Implement** loading `user:/sign_library.json` once (`VFS::Get().Read`), search (name or text,
  case-insensitive), filter chips (All + the five `SignKind`s), cards (name, kind, a small flat preview), click to load
  into the working sign (asks nothing when not dirty; with unsaved work, loads into the working sign as one panel undo
  step), **Save current sign to library** (new entry, or replace one with the same name), right-click Rename / Delete;
  saves with `VFS::Get().Write`.
- [ ] **Step 2: Implement** damage handling: when the file doesn't parse, rename it to `sign_library.broken.json` (no
  overwrite: add a number), log a warning, start empty.
- [ ] **Step 3: Check** with a capture after seeding the isolated profile's `sign_library.json` with three entries,
  and once with a damaged file (backup created, warning in the log, empty library).
- [ ] **Step 4: Commit** "Add the saved-sign library to the SIGN EDITOR (#116)".

### Task 8: Docs, translations, version

**Files:** `docs/manual/chapters/airports.md` (a SIGN EDITOR section: views, palette, typing, drag, colours, Place / Update,
library), `docs/manual/chapters/command-line.md` (`--sign-editor`, `--sign-selftest`), `resources/locale/*` via
`python -I tools/i18n/sedx_i18n.py extract` and `update`, `source/resource.h`, `CHANGELOG.md` ("Unreleased › Added").

- [ ] **Step 1:** Write the manual sections; run `python -I tools/i18n/sedx_i18n.py lint` (expected: no new untranslated
  ImGui literals), `extract`, `update`.
- [ ] **Step 2:** Version = highest on any branch / worktree + 1; CHANGELOG entry naming the version.
- [ ] **Step 3:** Run both unit suites and the editor build. Expected: green.
- [ ] **Step 4: Commit** "Document the SIGN EDITOR and bump to <version> (#116)".
