# Airport signs, first slice (issue #116): design

Approved 2026-11-28. Issue: https://github.com/The3dVehicleguy/Scenery-Editor-X/issues/116

## Intent

apt.dat row-20 signs (taxiway location / direction / mandatory signs, runway distance-remaining signs) are drawn as a
pink arrow today. Authors can't see what a sign says, which side faces where, or whether the text is valid, without
exporting to X-Plane 12. This slice draws the real sign from the user's own X-Plane 12 sign atlas, day and night, and
checks the sign text.

## Goals

- Parse X-Plane sign text (Taxi-Sign Specification) into a front and a back side, with errors that carry a column.
- Lay the glyphs out in metres for each size code, using a glyph table measured from the X-Plane 12 atlas.
- Draw each valid sign in the airport scene: two faces back to back, a housing and legs, textured from
  `Resources/bitmaps/runways/taxi.dds`, with `taxi_LIT.dds` as the emissive night texture.
- Report invalid sign text in `ValidateAirport` with the column.
- Unit tests in `XPlaneFormatTests` (all three platforms).

## Non-goals (later slices of #116)

- PROPERTIES live preview and sign text builder.
- Custom sign kits (atlas / modular OBJ), their export as pack OBJs.
- Distance-remaining signs X-Plane auto-generates for runways with the `distanceSigns` flag.
- A concrete base under signs (authors place `taxi_sign_base` objects; unknown whether X-Plane adds one).

## Anti-goals

- Shipping, copying or re-encoding Laminar's atlas: it is loaded at runtime from the user's install only.
- Copying or transliterating X-Plane's sign shaders: behavioural reference only (SEDX is MIT).
- Rebuilding the airport when a sign moves or turns: the sign mesh lives under the sign's own entity, like the marker.

## Constraints found in the code

- `xp_airport_scene.cpp` builds each sign as a placed `Part` (`PlaceMarker`): geometry at the origin, the entity
  transform carries position, terrain height (`SceneTerrain::GetHeight`) and heading. Moving only moves the entity.
- Parts are drawn with one material each; textured parts go through `GetOverlayMaterial`, keyed by texture + flags.
- Emissive: OBJ and terrain materials put LIT textures in `MaterialTextureType::Emission` with
  `MaterialProperty::EmissiveNits` (33 nits default for scenery), always on; exposure hides it in daylight.
- `LibraryManager::GetInstallPath()` gives the X-Plane folder; `TextureLoader` reads DXT1 / DXT5 DDS with mips.
- `xplane/` parsers are std-only so they build in the Catch2 suites on Windows / Linux / macOS.

## Approaches

1. **CPU sign mesh per sign part (chosen).** The sign part gets real geometry instead of the arrow, one atlas
   material (day + LIT) shared by every sign. Fits the existing placed-part / entity model; moves stay free.
2. **Generate an in-memory OBJ8 per sign and place it through the object pipeline.** Reuses OBJ materials and
   instancing, but signs would become objects under another group, lose the AirportElement selection / edit path,
   and need an OBJ writer round trip for nothing.
3. **GPU-built signs (mesh shader, like X-Plane).** Fastest at scale, but a new pipeline for a few hundred signs per
   airport; only if profiling ever asks for it.

## Design

### `xplane/xp_sign.h/.cpp` (std-only)

- `SignColor { Yellow, Red, Location, Distance, Fixed }`.
- `SignGlyph { std::string name; SignColor color; bool divider; }` (name is the glyph: `"A"`, `"^lu"`, `"r2"`,
  `"no-entry"`, `"|"`...).
- `SignSide { std::vector<SignGlyph> glyphs; }`, `SignText { SignSide front, back; std::vector<SignError> errors; }`,
  `SignError { size_t column; std::string message; }`.
- `SignText ParseSignText(std::string_view)`: braces (no nesting / empty), `@Y @R @L @B @@`, comma form
  `{@Y,^lu,TERMINAL,|,CARGO,^ru}` (comma-separated items, each a directive or a glyph string), single-char glyphs
  `A-Z 0-9 - * . , / _`, multi-char glyphs `^u ^d ^l ^r ^lu ^ru ^ld ^rd r1 r2 r3 no-entry critical safety hazard comma`.
  Rules: no whitespace; no glyph before a colour; `@L` only A-Z 0-9; `@B` only 0-9; `|` same colour both sides,
  ignored after `@B`, not next to a fixed glyph or another `|`, not at a side's start or end; unsupported characters
  rejected. Parsing continues after an error where it can, so every error is reported.
- `SignLayout LayoutSign(const SignText &, int sizeCode)`: per side, quads `{x0, x1 (m along the face), y0, y1 (m),
  u0, v0, u1, v1}` plus the face width; both sides are centred on the sign and the housing takes the longer side.
- Glyph table: pixel rectangles measured once from the X-Plane 12.4.4 `taxi.dds` (2048 x 1024), stored as data
  (normalized when used, so a different atlas size scales). `@L` runs drop the inner borders of neighbouring boxes so a
  multi-character location sign has one frame (my call; check against X-Plane).
- Sizes (starting values from FAA AC 150/5345-44 legend / face heights, tuned later against X-Plane screenshots):
  face height, height of the face bottom above the ground, housing depth per size code 1-5.

### Scene (`xp_airport_scene.cpp`)

- For a sign whose text parses and when the atlas loads: build the sign mesh (front face facing the heading, back face
  opposite, housing top / ends from the atlas's grey panel, two legs) into the sign's part, with real normals and UVs.
  Part gets `texture` = the atlas, `textureLit` = the LIT atlas, `litNits`; `GetOverlayMaterial` adds the Emission
  texture and nits to the material (and to its cache key). Sign parts cast shadows.
- Otherwise: today's marker. With no install or no atlas it keeps its pink `Paint::Sign`; only invalid text gets a red
  "invalid sign" paint. An unreadable atlas draws an untextured box (logged once). One log warning per cause.
- Bounds and framing use the sign's footprint.

### Validation

- `ValidateAirport`: `Sign <n> "<text>": <message> at column <c>` for each parser error.

### Tests (`source/Tests/xplane_tests/SignTests.cpp`, added to XPlaneFormatTests in AGENTS.md, CI script, CMake)

- Every example in the spec parses to the expected glyphs and colours; each illegal case listed in the spec fails with
  its error; layout widths and centring for a few strings and sizes; row-20 round trip unchanged.

## Left to the builder

- Exact glyph rectangles (measured from the atlas with a throwaway script).
- Exact housing / leg proportions within the size table.
- LIT brightness: start at the scenery default (33 nits), compare at night in the editor.

## Verification

- Unit tests green with MSYS2 g++ (Windows) as in the unit-test CI recipe.
- Editor: KHVN `{@L}H{@@,@Y,^l}A{^r}` and a busy airport (KDEN / KBOS) by day and at night.
