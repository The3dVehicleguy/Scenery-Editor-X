# Airport Signs (first slice of #116) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Draw apt.dat row-20 signs from the user's X-Plane 12 sign atlas (day + LIT night glow) and report invalid sign text.

**Architecture:** A std-only `xplane/xp_sign.*` parses sign text and lays glyphs out in metres with a glyph table
measured from X-Plane 12.4.4's `taxi.dds`. The airport scene builds each sign's mesh (two faces, housing, legs) into
the sign's existing placed part, with one atlas material (Color = `taxi.dds`, Emission = `taxi_LIT.dds`).
`ValidateAptAirport` reports parser errors.

**Tech Stack:** C++20, Catch2 v3 (XPlaneFormatTests / ProjectFormatTests), Vulkan renderer materials (MaterialAsset).

**Spec:** `docs/superpowers/specs/2026-11-28-airport-signs-design.md`

## Global Constraints

- `xp_sign.*` uses the standard library only (it builds in the Catch2 suites on Windows, Linux and macOS).
- Never ship, copy or re-encode Laminar's atlas; load it at runtime from `LibraryManager::GetInstallPath() / "Resources/bitmaps/runways"`.
- Nothing copied or transliterated from X-Plane's shaders.
- Tabs, Allman braces, `Type *name`, 120-column lines, `/* @brief */` comments on declarations (docs/coding-style.md).
- Texture coordinates are X-Plane's (origin bottom left): `s = x / 2048`, `t = 1 - y / 1024` for atlas pixel `(x, y)`
  counted from the top left (TextureLoader flips DDS to this convention).
- Moving or turning a sign must not rebuild the airport (geometry stays at the part origin; the entity places it).
- Version bump in `source/resource.h` (max across branches/worktrees + 1) and a CHANGELOG "Unreleased › Added" entry.

## Review Focus

1. Real-world sign text (Global Airports, 194,936 signs): valid signs must not be reported. Pinned by the
   `[library-sweep]` test in Task 1 (failure rate under 0.5 %, top errors printed).
2. Comma form mixing directives, `@@` and glyph strings (`{@@,@Y,^l}`, `{@Y,^lu,TERMINAL,|,CARGO,^ru}`, `{@L,A}`):
   parsed like the brace-per-item form. Pinned in Task 1.
3. Back side longer than the front (or an empty back): both faces span the housing, the shorter side centred with
   blank fill. Pinned in Task 2.
4. No X-Plane install / atlas missing: signs keep the pink marker (a red one only for invalid text; an unreadable atlas draws an untextured box, logged once), the scene still builds. Checked in Task 4 step 5.
5. Size codes outside 1-5 (hand-edited files): drawn as size 2, validation still reports the code. Pinned in Task 2.

---

### Task 1: Sign text parser

**Files:**
- Create: `source/SceneryEditorX/xplane/xp_sign.h`, `source/SceneryEditorX/xplane/xp_sign.cpp`
- Create: `source/Tests/xplane_tests/SignTests.cpp`
- Modify: `source/Tests/CMakeLists.txt` (XPlaneFormatTests: add `xplane_tests/SignTests.cpp` and `xp_sign.cpp`;
  ProjectFormatTests: add `xp_sign.cpp`, it compiles `xp_apt.cpp`)
- Modify: `scripts/ci/build_unit_tests.sh` (add `$SE/xplane/xp_sign.cpp` to XPlaneFormatTests and ProjectFormatTests)
- Modify: `AGENTS.md` (both g++ recipes: `source/SceneryEditorX/xplane/xp_sign.cpp`; XPlaneFormatTests description:
  the sign text parser and layout, `SignTests.cpp`)

**Interfaces (namespace `SceneryEditorX::XPlane`):**
- Produces:
  ```cpp
  enum class SignColor : uint8_t { Yellow, Red, Location, Distance, Fixed };
  struct SignGlyph { std::string name; SignColor color = SignColor::Yellow; size_t column = 0; };
  struct SignSide { std::vector<SignGlyph> glyphs; };
  struct SignError { size_t column = 0; std::string message; };	// column: 0-based byte offset
  struct SignText { SignSide front, back; std::vector<SignError> errors; [[nodiscard]] bool IsValid() const; };
  SignText ParseSignText(std::string_view text);
  ```
  Glyph names: single characters `A-Z 0-9 - * . , / _`, divider `"|"`, `"^u" "^d" "^l" "^r" "^lu" "^ru" "^ld" "^rd"
  "r1" "r2" "r3" "no-entry" "critical" "safety" "hazard"`; `{comma}` becomes name `","`. Fixed glyphs get
  `SignColor::Fixed`. `IsValid()`: no errors and a non-empty front.

Parsing rules: outside braces each character is a glyph (or an error). A `{...}` group splits on `,` into items; an item
is a directive (`@Y @R @L @B @@`), a multi-character glyph name, `|`, or a string of single-character glyphs (each one
checked like an unbraced character). Colour is modal and carries across `@@`. A divider after `@B` is dropped without
an error. Divider rules are checked per side after parsing. Error columns point at the offending character or item.

- [ ] **Step 1: Write the failing tests** in `SignTests.cpp` (tag `[xplane][sign]`), using a helper
  `std::string Names(const SignSide &)` that joins glyph names with spaces:
  ```cpp
  TEST_CASE("Sign text: colours, sides and glyphs", "[xplane][sign]")
  // ParseSignText("{@L}H{@@,@Y,^l}A{^r}"): IsValid; Names(front) == "H", front[0].color == Location;
  //   Names(back) == "^l A ^r", all Yellow
  // "{@L}P2{@R}16-34CAT{r1}{@Y}{@@}{^lu}P2{@L}P2": Names(front) == "P 2 1 6 - 3 4 C A T r1";
  //   front[0].color == Location, front[2].color == Red; Names(back) == "^lu P 2 P 2", back[0].color == Yellow,
  //   back[3].color == Location
  // "{@Y,^lu,TERMINAL,|,CARGO,^ru}": Names(front) == "^lu T E R M I N A L | C A R G O ^ru", valid
  // "{@Y,WEST_APRON,^r}": Names(front) == "W E S T _ A P R O N ^r"
  // "{@L}C{@Y}C5{^r}" (the AirportTests sample): valid
  // "{@B}5": front[0].color == Distance; "{no-entry}": valid, color Fixed; "{@Y}A{comma}B": "A , B";
  // "{@Y}*": "*"; "{@R}{r2}": "r2"; "{@L,A}": "A" Location; "{@B}1|2": valid, Names == "1 2"
  TEST_CASE("Sign text: errors point at the column", "[xplane][sign]")
  // each pair (text, message, column) -> errors.size() >= 1, errors[0].message == message, errors[0].column == column:
  //   ("", "Sign text is empty", 0)
  //   ("{@Y}A B", "Whitespace is not allowed", 5)
  //   ("AB", "Glyph before a colour (@Y, @R, @L or @B)", 0)
  //   ("{@Y}A{", "Unclosed {", 5)
  //   ("{@Y}A}", "Unexpected }", 5)
  //   ("{@Y}{}", "Empty {}", 4)
  //   ("{@Y{@R}}", "Nested {", 3)
  //   ("{@Y}A#", "Unsupported character '#'", 5)
  //   ("{@Y}a", "Unsupported character 'a'", 4)
  //   ("{@Y}{^x}", "Unknown glyph '^x'", 5)
  //   ("{@Q}A", "Unknown directive '@Q'", 1)
  //   ("{@L}A-1", "'-' is not allowed on a location sign (@L takes A-Z and 0-9)", 5)
  //   ("{@B}1A", "'A' is not allowed on a distance-remaining sign (@B takes 0-9)", 5)
  //   ("{@Y}BOOK|{@R}CASE", "Divider between different colours", 8)
  //   ("{@Y}|A", "Divider at the start of a side", 4)
  //   ("{@Y}A|", "Divider at the end of a side", 5)
  //   ("{@Y}A||B", "Two dividers in a row", 6)
  //   ("{@Y}A|{hazard}", "Divider next to a fixed glyph", 5)
  //   ("{@Y}A{@@}B{@@}C", "The back side is already started", 11)
  //   ("{@@}{@Y}A", "The front side is empty", 0)
  // and ParseSignText("{@Y}a b").errors.size() == 3; IsValid() is false for every case above
  TEST_CASE("Sign text: every sign in X-Plane's Global Airports parses", "[xplane][sign][library-sweep]")
  // FindXPlane() as in FacadeWriterTests (skip with WARN when empty); stream
  // "Global Scenery/Global Airports/Earth nav data/apt.dat", take rows starting "20 " (text = 7th field onward),
  // count signs and failures; INFO the 10 most common first-error messages with one example each;
  // CHECK(signs > 100000); CHECK(failures * 200 < signs)
  ```

- [ ] **Step 2: Run to verify they fail**

  Build XPlaneFormatTests with MSYS2 g++ as in AGENTS.md / memory recipe (`/f/msys64/ucrt64/bin` on PATH, shim
  `build_linux_tests/shim/catch2/catch_all.hpp`). Expected: compile error, `xp_sign.h` not found.

- [ ] **Step 3: Implement `ParseSignText`** in `xp_sign.cpp` (declarations in `xp_sign.h`) to the rules above.

- [ ] **Step 4: Run** `XPlaneFormatTests "[sign]"`. Expected: all pass; the sweep prints its failure count. If the sweep
  fails, read its top messages: loosen a rule only when X-Plane's spec allows the text, otherwise keep it.

- [ ] **Step 5: Commit** `git add` the new files, CMakeLists, CI script, AGENTS.md;
  message "Parse X-Plane airport sign text (#116)".

### Task 2: Glyph table and sign layout

**Files:**
- Modify: `source/SceneryEditorX/xplane/xp_sign.h/.cpp`
- Modify: `source/Tests/xplane_tests/SignTests.cpp`

**Interfaces:**
- Consumes: `SignText`, `SignColor` (Task 1).
- Produces:
  ```cpp
  struct SignDimensions { float faceHeight = 0.0f, faceBottom = 0.0f, depth = 0.0f; };	// metres
  SignDimensions GetSignDimensions(int sizeCode);			// codes outside 1..5 use 2
  struct SignAtlasRect { float s0 = 0.0f, t0 = 0.0f, s1 = 0.0f, t1 = 0.0f; };
  struct SignQuad { float x0 = 0.0f, x1 = 0.0f; SignAtlasRect uv; };	// x along the face, viewer's left to right
  struct SignFaceLayout { std::vector<SignQuad> quads; };			// covers 0..width, full face height
  struct SignLayout { SignFaceLayout front, back; float width = 0.0f; SignDimensions dimensions; };
  SignLayout LayoutSign(const SignText &text, int sizeCode);		// width 0, no quads when !text.IsValid()
  SignAtlasRect GetSignHousingRect();		// housing top / bottom / ends / legs
  ```

**Atlas data (pixels in the 2048 x 1024 atlas, top-left origin; every face band is 120 px: rows `band+4 .. band+124`):**
- Scale: metres per pixel = `faceHeight / 120`.
- Yellow bands: row 0 = 0, row 1 = 128. Red: same cells, band + 256. Cells `{ name, x0, x1, row }`:
  `0 60 144 0, 1 144 200 0, 2 200 281 0, 3 281 354 0, 4 354 432 0, 5 432 508 0, 6 508 584 0, 7 584 660 0, 8 660 736 0,
  9 736 811 0, A 811 898 0, B 898 974 0, C 974 1048 0, D 1048 1125 0, E 1125 1200 0, F 1200 1275 0, G 1275 1352 0,
  H 1352 1430 0, I 1430 1477 0, J 1477 1554 0, K 1554 1632 0, L 1632 1708 0, M 1708 1798 0, N 1798 1884 0,
  O 1884 1968 0, P 1968 2048 0, Q 2 86 1, R 86 165 1, S 165 242 1, T 242 317 1, U 317 397 1, V 397 477 1,
  W 477 564 1, X 564 637 1, Y 637 718 1, Z 718 792 1, - 792 849 1, * 849 900 1, ^l 900 980 1, ^r 980 1060 1,
  ^u 1060 1132 1, ^d 1132 1208 1, ^ld 1208 1284 1, ^rd 1284 1360 1, ^lu 1360 1436 1, ^ru 1436 1511 1, . 1511 1556 1,
  , 1556 1601 1, / 1601 1674 1`
- Roman numeral `I`: cell 1674..1738 (row 1); `rN` draws it N times: first `[1674, 1723)`, middle `[1689, 1723)`,
  last `[1689, 1738)`, a single one `[1674, 1738)`.
- Blank background (margins, `_`): yellow `[1800, 2040)` row 1; red the same + 256; distance `[1796, 2044)` band 768.
  Run margin 24 px at both ends of each Yellow / Red / Distance run; `_` is 56 px; divider `|` is the dark slice
  `[1764, 1780)` of row 1 (any colour).
- Location `@L`: index in `"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"`, cell `x = (i % 16) * 128`, band
  `512 + (i / 16) * 128`. Single glyph `[x+4, x+124)`; in a run: first `[x+4, x+116)`, middle `[x+12, x+116)`,
  last `[x+12, x+124)` (one frame around the run). No margins.
- Distance `@B`: index in `"1234567890"`, `x = 512 + k * 128`, band 768, `[x+4, x+124)`.
- Fixed (band 896): hazard `[1156, 1404)`, safety `[1412, 1660)`, critical `[1668, 1916)`, no-entry `[1924, 2044)`.
- Housing `[256, 640)` band 896; blank face fill (`dark panel`) `[640, 1024)` band 896.
- Sizes: legend heights (m) 1: 0.305, 2: 0.381, 3: 0.457, 4: 1.000, 5: 0.640; `faceHeight = legend * 1.875`
  (glyphs are 64 px of the 120 px face). `faceBottom` 0.30 (1-3), 0.60 (4-5); `depth` 0.25 (1-3), 0.35 (4-5).
- Width = the longer side; the shorter side is centred, the rest filled with blank quads; an empty side is one blank
  quad.

- [ ] **Step 1: Write the failing tests** (tag `[xplane][sign]`), with `constexpr float PX = 0.381f * 1.875f / 120.0f`:
  ```cpp
  TEST_CASE("Sign layout: sizes", "[xplane][sign]")
  // GetSignDimensions(2).faceHeight == Approx(0.714375f); faceBottom == Approx(0.30f); depth == Approx(0.25f)
  // GetSignDimensions(4).faceHeight == Approx(1.875f); GetSignDimensions(0).faceHeight == GetSignDimensions(2).faceHeight;
  // GetSignDimensions(9).faceHeight == GetSignDimensions(2).faceHeight
  TEST_CASE("Sign layout: glyph cells, margins and texture coordinates", "[xplane][sign]")
  // LayoutSign(ParseSignText("{@Y}A"), 2): width == Approx(135 * PX); front.quads.size() == 3;
  //   front.quads[1].uv.s0 == Approx(811 / 2048.f), uv.s1 == Approx(898 / 2048.f),
  //   uv.t0 == Approx(1 - 124 / 1024.f), uv.t1 == Approx(1 - 4 / 1024.f); back.quads.size() == 1 (blank, full width)
  // "{@R}A": quads[1].uv.t0 == Approx(1 - 380 / 1024.f)
  // "{@Y}A|B": width == Approx((24 + 87 + 16 + 76 + 24) * PX)
  // "{@B}12": width == Approx(288 * PX); quads[1].uv.s0 == Approx(516 / 2048.f)
  // "{no-entry}": width == Approx(120 * PX), one quad, uv.s0 == Approx(1924 / 2048.f)
  // "{@Y}{r2}": width == Approx((24 + 49 + 49 + 24) * PX)
  TEST_CASE("Sign layout: location runs share one frame", "[xplane][sign]")
  // "{@L}A1": width == Approx(224 * PX); quads[0].uv.s0 == Approx(4 / 2048.f), quads[0].uv.s1 == Approx(116 / 2048.f);
  //   quads[1].uv.s0 == Approx(1420 / 2048.f), quads[1].uv.s1 == Approx(1532 / 2048.f), quads[1].uv.t1 == Approx(1 - 644 / 1024.f)
  // "{@L}H": width == Approx(120 * PX)
  TEST_CASE("Sign layout: both sides span the housing", "[xplane][sign]")
  // L = LayoutSign(ParseSignText("{@L}H{@@,@Y,^l}A{^r}"), 2): width == Approx(295 * PX);
  //   for each side: quads x0 of the first == 0, x1 of the last == Approx(width), each quad's x0 == previous x1;
  //   front.quads.size() == 3 (fill, H, fill), front.quads[0].x1 == Approx(87.5f * PX)
  // LayoutSign(ParseSignText("AB"), 2).width == 0 and no quads
  ```

- [ ] **Step 2: Run** `XPlaneFormatTests "[sign]"`. Expected: compile errors for the missing functions.

- [ ] **Step 3: Implement** the glyph table as `constexpr` data in `xp_sign.cpp` and `GetSignDimensions`,
  `LayoutSign`, `GetSignHousingRect` to the data above.

- [ ] **Step 4: Run** `XPlaneFormatTests "[sign]"`. Expected: all pass.

- [ ] **Step 5: Commit** "Lay out airport signs from X-Plane's sign atlas (#116)".

### Task 3: Sign errors in airport validation

**Files:**
- Modify: `source/SceneryEditorX/xplane/xp_apt.cpp:1700-1707` (sign loop in `ValidateAptAirport`)
- Modify: `source/Tests/xplane_tests/AirportTests.cpp` (the validation test case near line 380)

**Interfaces:** Consumes `ParseSignText` (Task 1). Message format:
`"Sign " + text + ": " + message + " (column " + std::to_string(column + 1) + ")"`. The empty-text check keeps its
existing message ("Sign without text") and skips parsing.

- [ ] **Step 1: Add to the existing validation test:** `airport.signs[0].text = "{@Y}A B";` before validating, and
  `CHECK(has("Whitespace is not allowed (column 6)"));`. The untouched sample (`{@L}C{@Y}C5{^r}`) must still give
  `ValidateAptAirport(airport).empty()`.
- [ ] **Step 2: Run** `XPlaneFormatTests "[apt]"`. Expected: the new CHECK fails.
- [ ] **Step 3: Implement** the loop change.
- [ ] **Step 4: Run** `XPlaneFormatTests` (all, `"~[library-sweep]"`) and `ProjectFormatTests "~[performance]"`.
  Expected: all pass.
- [ ] **Step 5: Commit** "Report invalid sign text when validating airports (#116)".

### Task 4: Signs in the airport scene

**Files:**
- Modify: `source/SceneryEditorX/xplane/xp_airport_scene.cpp` (Paint enum + PAINTS, `Part`, sign loop near line
  998, `GetOverlayMaterial`)

**Interfaces:** Consumes `ParseSignText`, `LayoutSign`, `GetSignHousingRect`, `SignDimensions` (Tasks 1-2),
`LibraryManager::GetInstallPath()`, `TextureLoader::ResolveTexturePath(folder, "taxi.dds")`, `TextureUsage::Lit`.

- [ ] **Step 1: Paint and Part.** Add `Paint::SignInvalid` (`{ "Invalid sign", 0.95f, 0.10f, 0.10f, 1.0f, 0.60f }`)
  before `Count`. Add to `Part`: `fs::path textureLit; float litNits = 0.0f; bool castsShadows = false;`.
- [ ] **Step 2: Material.** In `GetOverlayMaterial`, when `part.textureLit` is set: load it with
  `LoadOverlayTexture(loaded, part.textureLit, TextureUsage::Lit)`, append `"|lit:" + path + nits` to the key, and on
  the new material `SetTexture(MaterialTextureType::Emission, lit)` and
  `SetProperty(MaterialProperty::EmissiveNits, part.litNits)`. In BuildEntities, `SetFlag(CastsShadows, ...)` also
  when `part.castsShadows`.
- [ ] **Step 3: Sign mesh.** In the sign loop: resolve `taxi.dds` / `taxi_LIT.dds` once per build under
  `GetInstallPath() / "Resources" / "bitmaps" / "runways"`. For a valid sign with the atlas present, set
  `part.placed/origin/heading` like `PlaceMarker`, `textured = true`, `texture`, `textureLit`, `litNits = 33.0f`
  (X-Plane's scenery LIT default, as `xp_terrain_scene.cpp`), `castsShadows = true`, and emit with a new
  `EmitSign(Part &, const SignLayout &)`:
  - local frame at heading 0: viewer of the front looks north (-Z); front face at `z = +depth/2`, normal +Z, viewer's
    left = -X; back face at `z = -depth/2`, normal -Z, viewer's left = +X; face from `y = faceBottom` to
    `faceBottom + faceHeight`, `x` from `-width/2` to `+width/2`.
  - housing top, bottom and both ends with `GetSignHousingRect()`; two legs 0.06 m square from `y = 0` to `faceBottom`
    at `x = ±(width/2 - min(0.3, width/4))`, centred in depth, housing rect.
  - counter-clockwise from outside, real normals, tangents along +s.
  - `part.bounds` = square of half-size `max(width, depth) / 2` around the origin.
  Otherwise `PlaceMarker` as today, with `Paint::SignInvalid` when the text is invalid, and log once per build:
  `"{} sign(s) with invalid text drawn as red markers"` and, when the atlas is missing, `"Sign atlas not found: {}"`.
- [ ] **Step 4: Build** `AppCore` and `SceneryEditorX` (Debug). Expected: builds clean.
- [ ] **Step 5: Check in the editor** (`bin/SceneryEditorX_debug.exe --xp-airport KHVN`, cwd = repo root): the KHVN sign
  `{@L}H{@@,@Y,^l}A{^r}` shows "H" on the front (heading 91.2: front faces west, so walking east you read it) and
  "← A →" on the back; set ENVIRONMENT Local time to 22:00: glyphs glow; move the sign with W (no rebuild in the log);
  edit its text to `{@Y}A B`: red marker + validation message. Also open KBOS for a busy airport.
- [ ] **Step 6: Commit** "Draw airport signs from the X-Plane sign atlas (#116)".

### Task 5: Version, changelog, PR

**Files:** `source/resource.h`, `CHANGELOG.md`

- [ ] **Step 1:** Highest `SEDX_VERSION_STRING` across `git for-each-ref refs/heads refs/remotes` and `git worktree list`
  + 1 (patch and build); update `SEDX_PATCH`, `SEDX_BUILD`, `SEDX_VERSION_STRING`, `SEDX_VERSION`.
- [ ] **Step 2:** CHANGELOG "Unreleased › Added": **Airport signs** (version): what users see, that the atlas comes from
  their X-Plane 12 install, night glow, validation messages, and for developers `xplane/xp_sign.*` + `SignTests.cpp`.
- [ ] **Step 3:** Run all unit suites again (`XPlaneFormatTests "~[library-sweep]"`, `ProjectFormatTests "~[performance]"`).
- [ ] **Step 4:** Commit "Bump to <version>", push `feature/116-airport-signs`, open a draft PR into `dev` that says it is
  the first slice of #116 (dev PRs don't auto-close issues).
