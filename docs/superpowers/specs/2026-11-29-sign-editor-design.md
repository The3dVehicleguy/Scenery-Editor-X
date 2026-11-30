# SIGN EDITOR panel (issue #116, part 3): design

Decisions the user made on 2026-11-29 are marked **(user)**; the rest are my calls for the user to check.
Issue: https://github.com/The3dVehicleguy/Scenery-Editor-X/issues/116. Part 1 (signs drawn from X-Plane 12's sign atlas,
`xplane/xp_sign.*`) is merged in `dev` (PR #118). Mockups the user reviewed (version 2 is the agreed layout): https://claude.ai/artifact/AunD6ALAL5bQyW6N6UaoFE

## Intent

Authors write airport signs (apt.dat row 20) as X-Plane sign text by hand today (`{@L}H{@@,@Y,^l}A{^r}`) in PROPERTIES,
without undo, and can't add a sign at all. The SIGN EDITOR, styled after the Cities: Skylines II Road Builder window
**(user)**, lets them build a sign's front and back in a flat-shaded 2D preview from glyph tiles cut out of the sign
atlas, then place it in the scene or update the selected sign with one button **(user)**.

## Goals

1. **A dockable SIGN EDITOR panel**, open by default and docked on the right **(user)**. Its layout is the mockup's
   **A** when the panel is wide: three columns, with sign layout, glyph palette and sign library stacked in the left
   column, the **front view** in the middle and a matching **back view** on the right, and the sign's name, size, text,
   status, "Currently editing" bar and the Update / Place buttons in a footer spanning both views **(user, v2 sketch)**.
   It folds into **B** when narrow, as in the default right dock: one preview (front, back inset) with both face
   strips, then palette / layout / library in collapsible sections **(user)**. Window menu and side-strip entry like the
   others.
2. **Build first, then place or update (user).** The panel holds a working sign of its own. Editing it never touches the
   scene. **Place in scene** arms placement: the next left click on the ground adds the sign there **(user: click to
   place)**. **Update selected sign** writes the working sign into the sign selected in the scene. Each of those is one
   scene undo step.
3. **Flat, straight-on 2D views** **(user)**: each face drawn as a front elevation, no perspective: sky, ground, the
   concrete pad's edge, two legs, the housing with one darker shade along its underside, the face. Front and back views
   share one housing width (the longer face), show which way the face is seen ("FRONT · seen looking 091°"), and the
   footer shows the size in metres. The glyphs are X-Plane's own atlas art drawn flat with the same `LayoutSign` quads
   the 3D sign uses. Clicking a view makes its face the one being edited (outlined in the accent colour).
4. **Editable face strips** under each view (both under the one preview in B): click a face to type into it; A-Z, 0-9, `- . , / *` insert glyphs in
   the current colour, space inserts `_`, Backspace / Delete remove, Left / Right / Home / End move the cursor, Tab
   switches face. Click a glyph to select it (Shift / Ctrl add to the selection); drag glyphs to another slot in the
   same face or onto the other face **(user: reorder only, no free placement)**.
5. **Sign layout column** (Road Builder's lane rows): one row per coloured segment (run) of each face, showing its
   colour and glyphs, with buttons to change the segment's colour, move it left / right, and delete it; plus Swap faces
   and Clear face.
6. **Glyph palette**: tabs Yellow / Red / Location / Distance / Symbols, tiles cut from the atlas for everything the
   parser accepts (A-Z, 0-9, `- * . , / _`, eight arrows, `r1` `r2` `r3`, the divider, and no-entry / critical / safety /
   hazard). A tile inserts at the cursor in that tab's colour; tiles a colour can't show are greyed out. Choosing a tab
   sets the current colour; with glyphs selected it recolours them.
7. **Sign library** **(user)**: the user's saved signs, kept in one file in the editor's settings folder so they are the
   same in every project and airport. Search by name or text, filter chips (Location, Direction, Mandatory, Distance,
   Symbols; derived from the sign's colours), cards with a small preview. Clicking a card loads it into the working sign;
   **Save to library** stores the working sign under its name; right click renames or deletes an entry.
8. Also on the panel: the sign's name (library name and preview title), its size code (1-5), its text (read-only,
   selectable, with any validation errors), the "Currently editing: Sign 37 of KHVN" bar when the working sign came
   from the scene.

## Non-goals (later)

- Custom sign kits (own atlas / modular OBJ parts, exported as pack OBJs): #116 part 4. The toolbar keeps a disabled
  "Custom set…" entry and the layout room for it; nothing else.
- Free placement of glyphs **(user)**; distance-remaining signs X-Plane generates for runways; changes to PROPERTIES.

## Anti-goals

- Changing the scene before the user presses Place or Update.
- Rewriting a sign the user didn't edit (loading or selecting never changes its text).
- Writing text the parser rejects or reads back as different glyphs.
- New project fields or anything in `.edX` / `.sex`.

## Approaches

- **A. A glyph model written back as text (chosen, user).** Parse into `SignText`, edit the glyph lists, write
  canonical text with a new std-only writer; tested against every shipped sign. An edited sign's text comes back in one
  spelling (`{@Y,^l}A` -> `{@Y}{^l}A`), which X-Plane reads the same.
- B. Splicing the original string: keeps the author's spelling but needs fragile token surgery; rejected.
- C. A panel-only model synced to the text: A without the std-only tests; rejected.

## Design

### `xplane/xp_sign.*` (std-only, XPlaneFormatTests)

- `std::string WriteSignText(const SignText &)`: `{@Y}` `{@R}` `{@L}` `{@B}` where the colour changes; `{@@}` before the
  back, then its first colour restated; multi-character glyphs in braces (`{^lu}`, `{r2}`, `{no-entry}`, `{comma}`);
  single characters and `|` bare; fixed symbols don't change the modal colour; back-only signs start with `{@@}`.
- Edit operations on `SignText`: insert, remove, move (within or across faces), set colour, swap faces, clear face.
  Dividers are repaired, not refused: one left at a face's end, beside another divider or a symbol, or between two
  colours is removed in the same operation (the result says so for the hint line); only inserting a divider where it
  can't go is refused. Colours a glyph can't have (arrows on Location, letters on Distance) are refused with a reason.
- `GetGlyphAtlasRect(name, colour)` and the list of glyphs per colour, for the palette, from the existing glyph tables.
- `SignQuad` gains `int glyph = -1` (index into its face; -1 for margins and fill) for hit-testing.
- `SignKind ClassifySign(const SignText &)` for the library filters (Location, Direction, Mandatory, Distance, Symbols).
- Tests: writer round trip for the spec examples and, in the `[library-sweep]` case, every valid Global Airports sign;
  each edit operation's success, repair and refusal cases; palette rects match layout cells; classification.

### Sign library (std-only + `dependency/json`, tested in XPlaneFormatTests)

- `xplane/xp_sign_library.*`: `SignLibraryEntry { name, text, size }`, load / save a JSON file
  (`{ "version": 1, "signs": [ ... ] }`), unknown fields ignored, a broken file backed up and replaced by an empty
  library (logged), written atomically through the VFS. Stored at `user:/sign_library.json`.

### The panel (`source/Editor/panels/sign_editor_panel.*`)

- Registered like FACADE EDITOR (`PanelInfo`, `s_StripPanels`, `AddPanel<SignEditorPanel>(..., true, ...)`), docked into
  `rightBottom` by `BuildDefaultLayout`; dockspace name `_v8` -> `_v9` so existing users get it docked once. Every label
  translated (`TrL` / `Tr` / `TrNoop`).
- Layout switch: three columns (left: layout / palette / library; middle: front view; right: back view; footer under
  both views) at or above a width (about 900 px at 100 % scale), the stacked compact layout below it.
- Atlas: the scene's `FindSignAtlas` made public (e.g. `SceneAirports::FindSignAtlas()`); the panel loads `taxi.dds`
  with `TextureLoader::Load` and holds the `Ref<ImageResource>`; glyph quads drawn with `UI::GetTextureID` each frame,
  uv0 = (s0, t1), uv1 = (s1, t0). The elevation (sky, ground, pad edge, legs, housing and its underside shade) is
  `ImDrawList` rectangles in flat colours, no perspective. No install: glyphs drawn as labelled boxes, with a note that the atlas wasn't found.
- Working sign and scene:
  - Selecting a sign in the scene loads it into the working sign ("Currently editing …") when the working sign has no
    unsaved changes; otherwise the panel offers **Load selected sign** and keeps the user's work.
  - **Update selected sign** is enabled only while a sign is selected; it writes text and size into that row through
    `EditChanges` (one undo step, per-row rebuild).
  - **Place in scene**: a placement mode the viewport tools consult. While armed, a left click on the ground
    (`ViewportView::RayToGround`) adds the row with `AirportEdit::InsertRow`, facing the camera (heading = the camera's
    view heading), as one undo step (undo erases it), then selects it; the click reaches nothing else; a miss keeps the
    hint; right click without drag, Esc or the button again cancels; camera moves don't cancel. Disabled with a tooltip
    when no airport is open.
  - Working-sign edits have their own undo in the panel (Ctrl+Z / Ctrl+Y while the panel has focus, like FACADE
    EDITOR's), separate from the scene's.
- The working sign's name, size and contents survive closing the panel for the session (not saved to disk).

## Left to the builder

- Pixel layout, colours of cursor / selection / drop marker, illustration proportions, hint wording.
- Exact width threshold for the layout switch.
- Keyboard focus handling (typing only while a face strip has focus, so viewport shortcuts don't fire).

## Verification

- XPlaneFormatTests: writer round trip (spec + sweep), edit ops, palette rects, classification, library load / save /
  damage; ProjectFormatTests unchanged; the editor builds on Windows.
- Editor, headless where possible: the panel's layouts at narrow and wide widths, the KHVN sign loaded and compared with
  the 3D sign. Interactive steps (typing, drag, placing, undo) can't be driven headless here; the PR says what was and
  wasn't exercised.
