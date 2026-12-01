# Custom sign kits (issue #116, part 4): design

Issue: https://github.com/The3dVehicleguy/Scenery-Editor-X/issues/116, section "4. Custom sign kits". Parts 1-3 (signs
drawn from X-Plane's atlas, the `xp_sign` parser, the SIGN EDITOR) are merged in `dev` (PRs 118 and 134).
Decisions the user made on 2026-11-30 are marked **(user)**; the rest are my calls for the user to check.

## Intent

Authors want airport signs X-Plane's row-20 signs can't make: other housings and proportions, non-FAA layouts, detailed
modular models. Today the only way is a hand-made OBJ per sign, placed as an object, with no link to the sign text. A
**sign kit** lets them place and edit such signs exactly like built-in ones (same placement, properties, text syntax)
and exports each kit sign as a pack OBJ placed in the DSF.

## Scope of this slice

- **Modular OBJ kits first (user: "use the X-Codr AEP modular taxiway signs as the testing kit").** Atlas kits (a
  replacement glyph atlas plus a glyph table) come after, on the same plumbing.
- The issue's part-4 list stays the target: kit manifest and import, SIGN KITS list, a kit per sign or per airport,
  `.edX` / `.sex` storage, export as pack OBJs placed in the DSF with no row-20 line, Gateway and WED warnings,
  kit-specific named glyphs (`{logo}`) accepted only on that kit's signs.

## Non-goals and anti-goals

- No kit art in the repository. AEP is a paid X-Codr Designs product: its pieces are read from the user's own copy, and
  the repository only holds the code and synthetic test pieces. No tool for AEP's private `.tgp` format is committed.
- No change to apt.dat output for signs without a kit; row-20 round trips stay byte-identical.
- A kit sign must never also be written as row 20 (X-Plane would draw a second sign in the same place).

## The test kit: X-Codr's AEP taxi signs (what was measured, 2026-11-30)

AEP's standing signs come from its AEP-Live plugin (`<AEP>/plugins/AEP-Live/Resources/`, user's copy on `K:/`):
`Taxisigns.dds` / `_LIT.dds` / `_NML.png` (one shared atlas), `Support.obj`, `TaxisignsProfile.tgp` (an archive of
plain OBJ8 pieces plus a `RULES` text file) and ~830 OBJs it generated for signs it met (`<code>_Text.obj`).

- Pieces per size folder (`Small`, `Medium`, `Large`, `LargeDist`): `Frame_{1,5,10,20,100,200}.obj`, `Frame_End.obj`,
  `Space_{1,2,5,7,8,9,10,20,100}.obj`, `Support.obj`, the fixed glyphs (`Hold`, `ILS_Boundary`, `Safety`, `No_Entry`),
  and colour folders `Yellow`, `Red`, `Black` (location), `Distance` holding glyphs and `Space_*` fillers in that
  colour. Location runs have `BlackStart.obj` / `BlackEnd.obj` caps.
- A piece starts at x = 0 and extends +x by `width x unit` metres; its face is on +z. A back-face piece is the same piece
  rotated 180 degrees about +y. `RULES` gives each glyph's width in units (`Map A A.obj 31`) and the unit per size
  (Small 0.0075 m, Medium 0.01, Large 0.0125, small distance 0.0125 from `Large`, large distance 0.02 from `LargeDist`),
  `RedExtraIncrements 2` (red pieces are 2 units wider), `SupportIncrements 75`, pads per size.
- A generated sign is all its pieces merged into one OBJ, centred on x = 0, both faces, `LIGHT_SPILL_CUSTOM` lights
  carried from the glyph pieces; supports are separate objects. Matching a generated OBJ's vertices against the pieces
  recovers its layout exactly (scratch script, 2026-11-30). Rules read off them:
  - a yellow, red or distance run at a face's start gets a 15 unit pad, at its end 10; a location run starts / ends
    with its caps (no pad); between runs the next run starts with an 8 unit gap;
  - the gap between two glyphs depends on the pair (0 to 8 units: `2 0 9` 8/8, `C 4` 5, red `A Y 3` 1/6, `L -` 0):
    FAA-style letter-pair spacing that is not in `RULES`;
  - the shorter face is padded (not centred) with `Space_*` pieces, greedy largest first: at its start on 703 of the
    780 signs (AEP-Live's trailing `l`), at its end on 77 (`r`); size 4 centres it (Task 2); the housing body is
    the face width in `Frame_*` pieces, greedy largest first, plus a `Frame_End` at each end (2 units outside).

## Approach

- **A. A data-driven modular layout in std-only code (chosen).** `xp_sign_kit.*` reads a JSON manifest that describes
  the pieces and rules generically (units, folders, glyph widths, pair spacing, pads, caps, fillers, frame series,
  supports), lays a parsed `SignText` out as piece placements, and merges the pieces into one `Obj8Data` with a new
  OBJ8 writer. The viewport draws that merged object; export writes it. Calibrated against AEP-Live's generated OBJs.
- B. Importing AEP's `RULES` / `.tgp` directly: ties SEDX to one vendor's private format and still lacks the spacing
  rules; rejected (a user can convert a kit to the manifest once, outside the repository).
- C. Placing each piece as its own DSF object: no OBJ writer needed, but hundreds of placements per sign, no merged
  lights or LOD, and atlas kits would still need generated geometry; rejected.

## Design

### Kit folder and manifest (`signkit.json`, format 1)

A kit is a folder holding `signkit.json` and the art. The manifest (my call, settled in Task 1):

- `format` (1), `id` (stable, stored in projects), `name`, `kind` (`"modular"`; `"atlas"` later), optional `author`,
  `notes`.
- `sizes`: for each apt.dat size code 1-5, the size folder and `unit` (metres per width unit).
- `colors`: for `yellow`, `red`, `location`, `distance`, `fixed`: the colour folder (inside the size folder), the run
  pads at a face's start / end, optional start / end cap pieces and widths, the gap before a run that follows another,
  `widthExtra` (red +2 when the glyph table is shared).
- `glyphs`: SEDX glyph name (`A`, `0`, `-`, `^lu`, `r2`, `no-entry`, `|`, `_`, and kit glyphs such as `logo`) to piece
  file and width in units, with a table per colour where they differ (distance digits) and the fixed symbols.
- `spacing`: default gap, plus per-pair gaps (or per-glyph spacing classes and a class-pair table), per colour where it
  differs.
- `fillers`, `frame`, `frameEnd`: the filler and housing series (piece and width) and the end cap.
- `support`: piece, and how supports are spaced along the sign; optional `pads` per size (library paths, placed as
  separate objects or skipped).
- Paths are relative to the kit folder, `/` separated, checked so they never leave it.

### Engine

- `xplane/xp_sign_kit.*` (std-only + `dependency/json`): `SignKit`, `LoadSignKit(folder)`, validation with readable
  errors, `ParseSignText(text, kitGlyphs)` overload accepting the kit's own names, `LayoutKitSign(kit, text, size)` ->
  placements `{piece, x, back}` + width, `BuildKitSignObject(kit, layout)` -> merged `Obj8Data` (pieces loaded once,
  transformed, lights carried, textures made relative to the output).
- `xplane/xp_obj8_writer.*` (std-only): writes an `Obj8Data` mesh (textures, attributes used by kits, LODs, lights)
  as OBJ8 text that `ParseObj8` reads back to the same object.
- `AptSign` gains `kit` (empty = X-Plane's row-20 sign); the airport gains a default kit; the project lists its kits
  (id, name, folder relative to the project). All appended to their `Visit()` so old files load. apt.dat writing skips
  kit signs; WED export writes a plain `WED_AirportSign` and logs a warning.
- Viewport: a kit sign draws its merged object under the sign's element entity (same picking, outline, moves, undo,
  hide / isolate / lock); editing its text or size rebuilds only that sign; a kit that is missing or can't show the
  text falls back to the invalid-sign marker with the reason in PROPERTIES.
- Export: one OBJ per distinct (kit, size, text) under the pack's `objects/signs/<kit id>/`, kit textures copied
  beside them, a DSF placement per sign (airport filter as for other airport objects), no row 20.
- Validation: `ValidateAirport` reports kit signs whose text the kit can't show; Gateway validation flags kit signs and
  offers "export as default signs" (row 20 with the same text).
- Editor: "Import sign kit..." (X-PLANE LIBRARY / ASSETS), a SIGN KITS list, a kit choice per sign in PROPERTIES and the
  airport default, the SIGN EDITOR's "Custom set..." entry previewing with the kit.

## Testing

- XPlaneFormatTests: manifest loading and every validation error, kit glyph parsing, layout widths and piece order
  from a synthetic kit (tiny OBJ pieces written by the test), OBJ8 writer round trips, merged objects.
- `[sign-kit-aep]` (skipped unless `SEDX_AEP_SIGN_KIT` names a converted AEP kit folder and `SEDX_AEP_LIVE_DIR` the
  AEP-Live `Resources` folder): every generated sign OBJ whose code decodes is laid out by SEDX and compared piece for
  piece with AEP-Live's output.
- ProjectFormatTests: kit fields round trip in `.edX` / `.sex`, old files load, apt.dat unchanged, export writes OBJs
  and placements and no row 20, WED warning.
- Viewport: headless captures at KHVN with the AEP kit, day and night.

## Decisions made while building (2026-11-30)

- **Padding of the shorter face (user):** a kit sign has its own option, pad the shorter face at its start or its end
  (AEP-Live's `l` / `r`: 703 / 77 of its signs), defaulting to the kit's `shorterFace`. Stored with the sign's kit in
  `.edX` / `.sex`, edited in PROPERTIES.
- **X-Plane's text rules, not AEP-Live's quirks (user):** a kit sign means what its text means to X-Plane. No empty
  location frame for a bare `{@L}`, no `half` piece substituted on same-digit distance signs.
- Supports are separate objects unless the kit says `support.merge` (AEP-Live places them separately); a kit can name
  one atlas for all its signs (`textures`, like AEP's RULES) (my calls, Task 3).
- `AptSign::kit`: `""` follows the airport's default kit, `"xplane"` is X-Plane's own row-20 sign, anything else a kit
  id; kit ids can't be `xplane` (my call, Task 4). `ProjectAirport::defaultSignKit` `""` is X-Plane's signs (an
  `"xplane"` read from a file means the same and is kept as written). `.edX`: `kit` / `kit-padding` on signs,
  `default-sign-kit` on airports (after `other-properties`: new fields are appended), a `SignKits` section; `.sex`: a
  `SKIT` chunk written only when the project has kits. A project without kits saves byte-identical `.edX`.
- Checking that signs name a kit the project lists, and that kit folders stay inside the project, is validation
  (Task 7).
- Viewport (my calls, Task 5): `SceneAirports::SetSignKits` holds the kits (by the id the project names them by) and
  the airport's default; signs resolve with `XPlane::ResolveSignKit` (what `ResolveSignKitId` now calls). A kit sign
  is a placed part with no mesh (selection, framing) plus a private OBJ8 asset `<kit folder>/sedx-sign-<hash>.obj`
  shared by every sign with the same kit, size, padding and canonical text, and each support as its own object standing
  on the terrain under its own position (as a DSF placement would). Pads (`pads`) aren't placed yet. A project's kits
  are read when its airport is shown and again when its kit list, its folder or the airport's default changes; an
  airport opened outside a project has none (`--sign-kit <folder>` previews one on the `--xp-airport` airport, in
  memory). A missing kit, text the kit can't show or pieces that can't be merged draw the red invalid-sign marker
  (`SceneAirports::GetSignKitProblem` says why; logged once per problem).
- Validation (my calls, Task 7): one std-only loader, `ProjectFile::LoadProjectSignKits(project, folder)` ->
  `ProjectSignKits` (`scenery_project.h`), reads each listed id once (the last entry wins) and decides whether its
  signs can use it: not an id of X-Plane's (`xplane`, any case), an id that can name a folder (`objects/signs/<id>`),
  a project folder, a `signkit.json` that loads. The editor gives `GetUsableKits()` to the viewport (so a kit with a
  bad id is now a red marker there too), `ExportSceneryPack` places the signs `ProjectSignKits::CheckSign` passes
  (text with the kit's glyphs, layout, merge, write; its piece cache is shared with the export) and
  `ValidateProject(project, kits)` reports the rest: per airport, signs grouped by cause ("KTST: Sign 3 ({@Y}A) and
  2 more signs: kit 'x' has no red colour, so they are exported as X-Plane's own signs ...: change their text or
  size, or choose another kit"), a default or signs naming an unlisted kit; per kit, listed twice, ids only letter
  case tells apart, `xplane` / non-portable ids, a folder that doesn't load (first 3 errors), a manifest id other than
  the project's (a folder outside the project folder was a finding until Task 8a: linking is the usual way now, see
  below). Findings stay plain
  strings (the model has no severity). `ValidateProject(project)` (no folder) reports listed kits as unreadable; a
  project listing no kits gets the same findings as before. The editor keeps its `ProjectSignKits` (and
  `CheckSign`'s verdicts per distinct sign) until the list or folder changes, so a big kit is read once, not per
  edit. Kit signs that pass are left out of the row-20 text check (`XPlane::AptValidationOptions::kitSigns`); the
  others are checked as row 20, and a kit glyph name on them ("{logo}") is one finding saying X-Plane's signs don't
  have it. PROPERTIES shows `GetSignKitProblem` on the sign.
- Gateway (Task 7; the submit pipeline is on its own unpushed branch): `XPlane::WithKitSignsAsXPlaneSigns(airport,
  defaultKit, &count)` gives the copy to submit (every sign X-Plane's, kit `xplane`, so no default makes one a kit
  sign again; its apt.dat is the same bytes) and `XPlane::DescribeGatewayKitSigns(id, count)` the finding ("KTST:
  Gateway airports can't hold custom objects: 3 signs drawn with sign kits are submitted as X-Plane's own signs with
  the same text"). The pipeline should call it per airport where `project/project_gateway.*` builds the apt.dat it
  packages (with the `ProjectAirport::defaultSignKit`), show the finding as a warning in its validation step
  (`xplane/xp_gateway_validation.*`, not blocking), and never package `objects/signs/` OBJs or their DSF placements
  (when it takes placements from an exported pack, `SelectAirportPlacements` must leave those out).

### Editor UI (user, 2026-11-30)

- **SIGN KITS lives in the PROJECT panel**: a section beside the project's libraries that lists the project's kits
  (name, id, folder, sizes, problems), imports and removes them. The SIGN EDITOR's "Custom set..." entry picks a kit
  from that list for the working sign (and previews with it); PROPERTIES gets the sign's kit (airport default / X-Plane
  / a kit), its padding (kit default / start / end) and, on the airport, its default kit.
- **Import links the kit where it is** (folder stored relative to the project), with an optional "Copy into project"
  that copies it into `<project>/sign kits/<id>/` first. Export copies the files a pack uses either way.
- Task 8a (my calls): a kit linked from outside the project folder is no validation finding any more; its SIGN KITS
  row says "Linked from outside the project" instead. `ProjectFile::CheckSignKitImport` / `MakeSignKitFolderReference`
  / `CopySignKitFolder` (std-only, ProjectFormatTests `[import]`) do the import: the folder relative to the project
  folder with `/`, or absolute (`/` separated) when there is no relative path (another drive); a saved project only;
  refused for an id the project lists (exactly: the dialog offers Reload; or only by letter case), a non-portable id,
  a copy whose folder exists or would land inside the kit; a kit already in the project folder is linked, never
  copied. The copy runs on a worker thread into a hidden sibling folder renamed once complete (Cancel leaves nothing).
  Kit list edits (import, remove), an airport's default kit and a sign's kit / padding are undo steps (EditorHistory,
  like the library browser's saved filters; the sign's through EditChanges, rebuilding only that row); Undo of a
  copied import leaves the copied files on disk. Removing a kit still in use asks first, with how many signs then
  export as X-Plane's own signs; signs and defaults keep naming it. "Make airport default" acts on the airport the
  airport editor shows; Reload re-reads every listed kit, a row's Reload only that kit (polish pass). An airport opened
  from a pack shows "Needs a project" where PROPERTIES has the kit controls. New
  `ProjectDocument::Section::SignKits` (dirty tracking; SKIT isn't cached).
- Task 8b, the SIGN EDITOR (my calls): the toolbar's "Custom set..." became a sign kit button showing the choice
  ("Airport default (<name>)", "X-Plane", a kit) with a popup: the choices, the padding (kit default / start / end)
  for a kit, "Manage sign kits..." and, in a project without kits, "Import a sign kit in PROJECT..." (both open and
  scroll to PROJECT > SIGN KITS). Choices are panel undo steps. Kits need a shown project airport: elsewhere the button
  reads X-Plane and is off; `--sign-kit` stays a viewport preview the panel doesn't use (captures use a project). The
  working text is read with the resolved kit's glyph names (`InsertGlyph` / `SetGlyphColor` overloads taking
  `SignParseOptions`), so kit glyphs survive editing; `SignPlacement` reads texts with the scene's kit for the sign
  (`GetParseOptions`). Update selected sign writes the kit and padding in a project (only they change when the glyphs
  match: "Edit sign kit" / "Edit sign padding"); outside one it keeps the row's. The flat kit preview is std-only
  (`BuildKitSignElevation`: each piece's nearest LOD, triangles facing each viewer by OBJ8's clockwise winding or
  ATTR_no_cull, painted far to near, the back view's x turned); `SignKitPlacement` gained `glyph` and `width`. Clicking
  a glyph in a view selects it (atlas views too). The Kit tab inserts a kit glyph in the current colour when the kit
  has art for it there, else the first colour it has. Library entries keep `kit` / `kit-padding`; a kit the open
  project doesn't list loads as "Airport default" with a hint. Cards keep X-Plane's art, with a kit badge.

## Open questions (to settle while building)

- AEP's support spacing and pads per size code (supports are separate objects in AEP-Live's output).
- Whether size 5 (small distance) centres the shorter face like size 4.
- Atlas kits' glyph table layout (next slice).
