# Sign kits

A sign kit draws airport signs with your own modular sign art instead of X-Plane's. You place and edit kit signs exactly like X-Plane's own: the same placement, the same **PROPERTIES**, the same sign text and the same **SIGN EDITOR**. When you export, each kit sign becomes an object in your scenery pack. This chapter covers using a kit in a project, what the export writes, and, for kit authors, how to make one.

## What a sign kit is

X-Plane draws the airport signs in `apt.dat` (row 20) from one sign atlas of its own. It decides their housing, their proportions and their lettering, and a scenery pack can't change that. A sign kit is a folder of OBJ pieces (letters, arrows, blank panels, housing pieces, posts) and a manifest, `signkit.json`, that says how a sign's text is laid out as pieces. Use one when you want signs X-Plane's can't make: another housing, other proportions, a detailed model, or a layout of your own.

A kit sign is still a sign. It keeps its text in X-Plane's sign syntax, read by X-Plane's rules, so `{@Y}A{@L}B` means the same with a kit as without. A kit can add glyphs of its own, such as a logo, written in braces like the built-in names: `{logo}`.

What happens to it in X-Plane is different:

| | X-Plane's sign | Kit sign |
|---|---|---|
| Drawn from | X-Plane's sign atlas | The kit's pieces |
| In the pack | A row 20 in `apt.dat` | An object in `objects/signs/<kit id>/`, placed in the DSF tile; no row 20 |
| X-Plane draws it | From the row | As any other object |
| Scenery Gateway | Yes | No: Gateway airports can't hold custom objects |
| WorldEditor | Yes | No: WorldEditor has no sign kits, so it gets X-Plane's sign with the same text |

X-Plane can't draw row 20 with other art, so a kit sign is never also written as row 20: X-Plane would draw a second sign in the same place.

## Using a kit in a project

Sign kits belong to a project. An airport opened on its own (from the **Installed** list or a scenery pack) draws X-Plane's signs, and **PROPERTIES** shows *Needs a project* where the kit controls would be.

### Importing a kit

The project must be saved first: the project keeps each kit's folder relative to the project file.

<!-- class: steps -->

1. In the **PROJECT** panel, open **SIGN KITS** and click **Import Sign Kit…**.
2. Choose the kit's folder: the folder that holds its `signkit.json`.
3. The **Import Sign Kit** dialog shows the kit's **Folder**, **Name**, **Id**, **Kind**, **Author** and **Sizes**, or why the folder holds no kit that can be read.
4. Leave **Copy into project** off to link the kit where it is, or tick it to copy the kit into the project folder first.
5. Click **Import**.

**Linked** (the default): the project keeps the kit's folder as a path relative to the project folder, for example `../Shared kits/My taxi signs`, or the full path when there is none (a kit on another drive). The kit stays where it is, so several projects can share it and an edit to the kit reaches all of them. Moving or sharing the project then needs the kit too.

**Copied**: the whole kit folder is copied to `sign kits/<kit id>` in the project folder, and the project links the copy. The project folder then holds everything it needs. A progress bar counts the files; **Cancel** stops the copy and leaves nothing behind. A kit that is already inside the project folder is always linked, never copied.

Either way, an export copies what the kit's signs use into the scenery pack (see [Exporting kit signs](#exporting-kit-signs)).

The dialog won't import a kit, and says why, when:

| It says | What to do |
|---|---|
| *Save the project first* | Save the project, then import. |
| The kit's id can't name a folder in a scenery pack | Give the kit another id in its `signkit.json` (see [Ids](#ids)). |
| The project has the sign kit already | Press **Reload Sign Kits** to read its files again instead. |
| The project has a sign kit whose id only letter case tells apart | Give one of the kits another id: an export can't keep both. |
| The copy's folder exists already | Rename or remove that folder, or link the kit where it is. |
| The project folder is inside the kit's folder | Link the kit instead: it can't be copied into itself. |

Importing and removing a kit are steps of the scene's undo (<kbd>Ctrl+Z</kbd>). Undoing a copied import takes the kit out of the project's list but leaves the copied files on disk.

### The SIGN KITS list

**PROJECT › SIGN KITS** lists the project's kits, one row each:

| Column | Shows |
|---|---|
| **Kit** | A check mark when the kit can be used, or a warning sign; its name, a star when it is the default kit of the airport shown in the airport editor, and its id. A kit that can't be used says why: *Can't be read: its folder isn't there*, *Can't be read: 3 problems* (point at it for the problems), or another reason. *Listed 2 times* means the project lists the id twice; its signs use the last entry. |
| **Sizes** | The sign sizes the kit has: Small, Medium, Large (taxiway signs, sizes 1 to 3), Large distance and Small distance (distance remaining signs, sizes 4 and 5). Point at it for the colors each size has pieces of, for example *Large distance: Distance*. |
| **Folder** | The kit's folder as the project keeps it (point at it for the full path). *Linked from outside the project* when the folder isn't in the project folder: a reminder that moving or sharing the project needs the kit too. |

The buttons at the end of each row:

| Button | What it does |
|---|---|
| Reload | Reads that kit again from its folder and draws its signs again. Use it after you change the kit's files. The other kits aren't read again, and the signs they draw stay as they are. **Reload** next to **Import Sign Kit…** reads every kit again. |
| Show in folder | Opens the kit's folder. |
| Star | Makes the kit the default sign kit of the airport the airport editor shows (click one in the panel's **AIRPORTS** section first). |
| Bin | Removes the kit from the project. |

If signs or an airport still use the kit, **Remove** asks first and says how many signs are drawn with it and which airports have it as their default. Those signs and airports keep naming the kit: without it, the viewport shows the signs as invalid signs and the export writes them as X-Plane's own signs. Importing the kit again, or undo, brings them back.

The editor reads the kits from their folders when it first needs them and keeps them: it reads them again only when the list or the project's folder changes, or when you press a **Reload** button. So after you change a kit's files, press its **Reload**. The editor never writes into a kit's folder.

### Choosing the kit a sign is drawn with

Two settings in **PROPERTIES** decide which kit draws a sign.

On the airport (select the airport itself), **Default sign kit**: **X-Plane** or one of the project's kits. It draws every sign of the airport whose own choice is *Airport default*.

On a sign, **Sign kit**:

| Choice | Draws the sign with |
|---|---|
| **Airport default (…)** | The airport's default kit, named in brackets: *Airport default (X-Plane)* when the default is X-Plane's signs. Signs start here, including every sign read from an `apt.dat`. |
| **X-Plane** | X-Plane's own sign, whatever the airport's default is. |
| A kit's name | That kit. A kit the sign names that the project doesn't list is shown as *id (missing)*. |

So a sign's own choice wins, then the airport's default, then X-Plane's signs. Making a kit the airport's default turns every sign that hasn't chosen otherwise into a kit sign at once, including the signs the airport already had.

A sign drawn with a kit also has **Padding**. When the front and the back aren't as long as each other, the kit fills the shorter face with blank pieces at one end, in that face's reading order: **Start** puts the blank before the text, **End** after it, and **Kit default (Start)** or **Kit default (End)** follows the kit. A kit can centre the shorter face at some sizes instead. At those sizes **Padding** is greyed out, and its tooltip says *This size centres the shorter face*: the kit splits the blank around the face (the padding the sign already has only decides where a difference of one unit goes, which can't be split).

Changing a sign's kit or padding is one undo step (*Edit sign kit*, *Edit sign padding*), and so is changing an airport's default.

### In the SIGN EDITOR

The SIGN EDITOR's **Sign kit** button chooses the kit and the padding for the sign you are building, with the same choices as **PROPERTIES**. Its front and back views then show the sign built from the kit's pieces, the way the viewport builds it, and a **Kit** tab in **GLYPHS** inserts the kit's own glyphs. **Manage sign kits…** opens **PROJECT › SIGN KITS**. See [Sign kits in the SIGN EDITOR](sign-editor.md#sign-kits).

### Signs a kit can't draw

When a kit can't draw a sign, the viewport shows the red invalid-sign marker in its place, and **PROPERTIES** says why under the sign's settings, for example:

- *Drawn as an invalid sign: kit 'my-taxi-signs' can't show '.' in yellow* (the kit has no piece for that glyph in that color);
- *… kit 'my-taxi-signs' has no size 4*, *… has no red colour*, *… has no 'hazard' symbol*;
- *… kit 'my-taxi-signs' has no red pieces at size 4*, *… has no symbols at size 4* (the kit has the color, but not at the sign's size);
- *… kit 'my-taxi-signs' isn't loaded* (the project doesn't list the kit, or the kit can't be read: see **SIGN KITS**);
- *… kit 'my-taxi-signs': the sign text has errors: …* (the text, read with the kit's glyph names, isn't valid);
- *… kit 'my-taxi-signs': its pieces can't be merged: …* (a problem with the kit's pieces; see [Pieces](#pieces)).

The CONSOLE logs each kit problem once, with the first sign it hit. A scenery pack export writes such a sign as X-Plane's own sign with the same text, so no sign is lost; change the text or size, choose another kit, or fix the kit.

Some differences between a kit's pieces don't stop a sign from being drawn, but X-Plane may draw it a little differently from each piece alone: pieces with other object settings than the glyphs (`GLOBAL_luminance` and the like) or LODs that don't fit together (see [Pieces](#pieces)). The CONSOLE logs each such difference once per kit, with how many signs it concerns, for example *Kit 'my-taxi-signs': GLOBAL_luminance 63 for the whole sign (most of its glyphs have it), not 95 as its blank pieces have (727 signs)*, and the export report lists it the same way. They aren't **VALIDATION** findings.

### Validation

**PROJECT › VALIDATION** (and the Export dialog) checks the project's kits and kit signs along with everything else. Signs with the same problem are reported together, for example *KTST: Sign 3 ({@Y}A.B) and 2 more signs: kit 'my-taxi-signs' can't show '.' in yellow, so they are exported as X-Plane's own signs with the same text: change their text or size, or choose another kit*.

| Finding | What to do |
|---|---|
| An airport's default kit, or a sign's kit, isn't one of the project's sign kits | Import the kit, or choose another. |
| Signs the kit can't show, signs whose text has errors when read with the kit, or signs whose pieces can't be merged | Change the text or size, choose another kit, or fix the kit's pieces. |
| A sign drawn by X-Plane uses a kit's glyph (`{logo}`): X-Plane's own signs don't have it | Draw the sign with a kit that has the glyph, or remove it. |
| Two kits whose ids differ only in letter case | Give the kits ids that differ in more: Windows and macOS can't give each its own folder in the pack. |
| A kit listed more than once | Remove the extra entries; the last one is used. |
| A kit with the id `xplane`, or one that can't name a folder | Give the kit another id, in its `signkit.json` and in the project. |
| A kit that can't be read because the project has no folder yet | Save the project. |
| A kit that can't be read (its first three problems) | Fix the kit, or the folder the project names for it. |
| A kit whose `signkit.json` has another id than the project lists | Give the two the same id. |

A kit linked from outside the project folder is not a problem: it is the usual way to share a kit between projects.

### Previewing a kit on any airport

`--sign-kit <folder>` on the command line draws the signs of the airport `--xp-airport` opens with the kit in that folder, as if it were the airport's default kit:

```bat
SceneryEditorX.exe --xp-airport KHVN --sign-kit "D:\Kits\My taxi signs"
```

It is a preview for checking a kit against a real airport's signs: nothing is written to the airport, its pack or a project, the SIGN EDITOR keeps showing X-Plane's signs, and other airports you open draw X-Plane's signs. See [Command-line options](command-line.md).

## Exporting kit signs

**File › Export Scenery Pack…** with **Overlay placements** ticked writes each kit sign as an object placed in the pack's DSF tile, not as a row of `apt.dat`.

### What the pack gets

```text
<pack>/objects/signs/<kit id>/
    sign-1-3f9a0c27d41e8b65.obj      one object per distinct sign
    sign-2-…obj
    Signs.png  Signs_LIT.png  …      the textures those objects name, at their place in the kit
    Small/Post.obj  …                the support pieces the signs stand on, with their textures
```

- **One object per distinct sign.** Signs with the same kit, size, padding and glyphs share one object, the kit's pieces merged. Its name comes from the sign itself, so it stays the same from one export to the next.
- **The textures** the objects name are copied beside them, at the same place they have in the kit, with the `.dds` or `.png` twin X-Plane may load instead. A texture that isn't in the kit folder is a warning.
- **The supports** are objects of their own (unless the kit merges them into the sign). Their pieces are copied with their textures.
- **The DSF** places each sign's object at the sign, turned to its heading, and each support at its place along the sign. Like the airport's other objects, every placement is filtered to the sign's airport, so X-Plane draws them only while your pack's version of that airport is the one it uses.
- **apt.dat** gets no row for those signs.

The kit's glyph pieces themselves aren't copied: they are inside the generated objects. Nothing else of the kit goes into the pack. A kit's ground pads (`pads` in its manifest) aren't placed yet.

The Export dialog reports how many kit signs it placed as objects, how many objects it generated and how many supports it placed.

### When a kit sign becomes X-Plane's sign

A kit sign is written to `apt.dat` as X-Plane's own sign, with the same text and size, when:

- the project doesn't list its kit, or the kit can't be read;
- the kit can't show it, its text has errors, or its pieces can't be merged;
- two of the project's kits would share a folder in the pack (ids that differ only in letter case).

Each reason is a warning in the export report, once per airport, for example *KTST: sign 3 ({@Y}A.B) drawn with a sign kit was written as X-Plane's own sign: kit 'my-taxi-signs' can't show '.' in yellow*. These are the same signs **VALIDATION** lists before you export.

### apt.dat without the DSF tiles

`apt.dat` can't name a sign kit. Whenever it is written on its own, every kit sign goes into it as X-Plane's own sign with the same text, with a warning saying how many: an export with **Airports** but not **Overlay placements**, **File › Export › Airports (apt.dat)…**, and saving an airport into a pack's `apt.dat` from the airport editor. The project keeps the signs' kits.

An export with **Overlay placements** but not **Airports** places the kit signs it can and leaves out the rest, with a warning.

### Sign objects from earlier exports

When signs change, objects an earlier export generated may no longer be used. The export lists them as a warning (*objects/signs/my-taxi-signs: 3 sign objects are left from an earlier export*), or deletes them when **Remove DSF tiles and sign objects the project no longer uses** is ticked. Only files named like generated objects (`sign-<size>-<16 hex digits>.obj`) are ever removed, never the kit's own files or anything else in the folder.

### The Scenery Gateway and WorldEditor

The Scenery Gateway takes airports that use X-Plane's own art: it can't hold the objects a kit sign becomes. Today you upload through WorldEditor (see [Importing and exporting](import-export.md#exporting-for-worldeditor)), and WorldEditor has no sign kits.

- Exporting `earth.wed.xml` (**File › Export › WorldEditor Project (earth.wed.xml)…**, or the **earth.wed.xml** option of a pack export) writes every kit sign as X-Plane's own sign with the same text and size, and warns *KTST: WED has no sign kits; signs drawn with one were written as X-Plane's own signs*. The project keeps the signs' kits.
- When the project has sign kits, or an airport has a default kit, the export also warns that `earth.wed.xml` can't keep them, naming them: *WED has no sign kits: the project's sign kits (my-taxi-signs) and the default sign kit of KTST aren't kept in earth.wed.xml (a .edX or .sex project keeps them)*.
- A project saved as `earth.wed.xml` can't keep sign kits at all: saving it gives the same warnings, and opening the file again finds no kits, no airport default kits and no sign kit choices. Save it as `.edX` or `.sex` to use them.

## Making a kit

The rest of this chapter is for kit authors: how a kit folder is laid out, how the editor builds a sign from it, and every field of `signkit.json`.

### The kit folder

A kit is a folder holding `signkit.json` and its art. Inside it, one folder per sign size; inside each size folder, one folder per color the size has, a folder of blank pieces, and the housing and post pieces:

```text
My taxi signs/
    signkit.json
    Signs.png  Signs_LIT.png  Signs_NML.png
    Small/                      size 1
        Frame_1.obj  Frame_4.obj  Frame_16.obj  Frame_64.obj  Frame_End.obj
        Post.obj
        Yellow/                 A.obj  B.obj  …  Arrow_L.obj  Divider.obj  Logo.obj  Space_1.obj  Space_4.obj  Space_16.obj
        Red/                    the same names, drawn in red
        Location/               the same names, plus Start.obj and End.obj
        Symbols/                Hazard.obj  Crest.obj  Space_*.obj
        Blank/                  Space_1.obj  Space_4.obj  Space_16.obj
    Medium/                     size 2, the same folders
    Large/                      size 3 and size 5, the same folders, plus:
        Distance/               1.obj  2.obj  …  Space_*.obj
```

The folder names are yours: the manifest names each one. The editor finds a piece by joining folders:

| Piece | Path in the kit |
|---|---|
| Glyphs, fillers and caps of a color | `<size folder>/<color folder>/<piece>` |
| Blank pieces of the shorter face | `<size folder>/<blank folder>/<piece>` |
| Housing pieces, the housing's end cap, the post | `<size folder>/<piece>` |

A folder of `""` is the folder above it. Piece names can include folders of their own (`Glyphs/A.obj`). Letter case in names doesn't matter, so a kit made on Windows works on Linux and macOS.

**A size has the colors whose glyph pieces are in its folders.** A size need not have every color the manifest describes: a color none of whose glyph pieces are at a size isn't offered at that size, so distance pieces can be only in the distance sizes' folders and taxiway colors only in the taxiway sizes'. A sign in a color its size doesn't have can't be drawn with the kit (*kit 'my-taxi-signs' has no red pieces at size 4*), and the SIGN EDITOR greys out that color's glyphs at that size. Point at a kit's **Sizes** in **SIGN KITS** to see what each size has.

> [!IMPORTANT]
> The kit doesn't load while a piece it needs is missing (*Missing piece file: Medium/Red/A.obj*):
>
> - a color that has any of its glyph pieces at a size needs all of them there, with its fillers and caps;
> - a size that has any color needs the pieces every sign of it is built on: the blank pieces, the housing pieces and their end cap, and the post;
> - every size must have at least one color (*sizes.1 has none of the colours' glyph pieces (its folder is 'Smal')*: often a misspelled folder), and every color must be at some size (*colors.distance has its glyph pieces in no size's folder (its folder is 'Distance' in each)*).
>
> Two sizes can share a folder when their pieces are the same.

### Pieces

Each piece is a plain OBJ8 object, modelled where it goes on the sign:

- **It starts at x = 0 and runs towards +x.** Its width in the manifest, times the size's unit, is how far the layout moves on after it. Its art may overhang that.
- **Its face looks towards +z**, at someone standing in front of the sign. The same piece serves the back face: the editor turns it 180° about the vertical axis, so a back piece covers the width to the left of where it is placed.
- **Heights are as you model them.** y is up from the ground the sign stands on; pieces aren't moved up or down, so model the panels at the height they have on the posts.
- **Pieces aren't scaled.** The unit only turns widths into meters. Each size folder holds pieces modelled at that size.
- **Housing pieces** run once along the whole sign, from its left end to its right, and aren't turned: model the whole housing, front and back. The housing's **end cap** extends to the −x side of its origin: it is placed as it is at the sign's left end and turned 180° at the right end.
- **The post** is centred on its x = 0 and stands on the ground (y = 0).

The editor merges a sign's pieces into one object, which only works for static objects. A piece can't have animation, manipulators, decals, line or `VLIGHT` geometry, or cockpit geometry (*Piece 'Small/Yellow/A.obj' can't be part of a sign: …*). Also:

- **Textures.** Every piece that draws something must use the same textures (the day, lit and normal textures, with the same normal map settings), unless the manifest names the kit's textures with [`textures`](#textures). A piece names its textures relative to its own file, as usual, and they must be inside the kit folder.
- **Lights.** `LIGHT_CUSTOM` and `LIGHT_SPILL_CUSTOM` lights are kept, and a spill light's aim turns with a back piece. `LIGHT_NAMED` and `LIGHT_PARAM` lights can't be turned, so a piece with one can't be used on the back face.
- **LODs.** The pieces' `ATTR_LOD` ranges are combined by distance. Give every piece the same ranges, or none.
- **Object settings** such as `GLOBAL_luminance`, `GLOBAL_specular`, `BLEND_GLASS` or a layer group apply to the whole merged sign: it takes the values most of its glyph pieces have. Give your pieces the same settings. `GLOBAL_no_blend`, `GLOBAL_shadow_blend` and `GLOBAL_no_shadow` stay with each piece. A setting other pieces have otherwise is a warning naming the kind of piece (other glyphs, caps, fillers, blank pieces, frame pieces, supports), logged once per kit (see [Signs a kit can't draw](#signs-a-kit-cant-draw)).

### How a sign is laid out

The editor builds each face from its text, in the face's reading order: the front from left to right as you look at it, the back from left to right as someone behind the sign looks at it.

A face is a row of **runs**: consecutive glyphs of one color (dividers included), and each symbol a run of its own. Each run is built from its color's settings in the manifest:

<!-- class: steps -->

1. A space before it: `startPad` when it starts the face, `gapBefore` when it follows another run, nothing when its color has `joinPrevious`.
2. Its `startCap`, then `innerPad`.
3. Its glyphs, each as wide as its piece's width plus the color's `widthExtra`, with a gap between each two (see below).
4. `innerPad`, then its `endCap`.
5. A space after it: `gapAfter` when another run follows (nothing when that run has `joinPrevious`), `endPad` when it ends the face. With `loneEndPad` set to `false`, a run of one glyph that follows another run and ends the face gets no `endPad`.

**The gap between two glyphs** comes from the kit's `spacing` (or the color's own, when it has one), in this order: a `pairs` entry for the two glyphs; the `table` entry for the first glyph's right-side class and the second glyph's left-side class; the entry for the first glyph's class and `"*"`; the entry for `"*"` and the second glyph's class; else `defaultGap`. The color's `gapAdjust` is then added, and a gap is never less than 0. This is how a kit spaces letter pairs the way real signs do: `L` and `T` closer than `H` and `I`.

**Spaces are filled with filler pieces.** Every pad and gap is made of the color's `fillers`, largest first; when that leaves a remainder and every width is a whole number of units, the fewest pieces that make it exactly. A color without fillers leaves its spaces empty. Give each filler series a 1-unit piece and any whole number of units can be made.

**The shorter face** is filled to the length of the longer one with `blank` pieces, at its start or its end: the sign's **Padding**, else the kit's `shorterFace`. A size with `centreShorterFace` splits the blank around the face instead, the odd unit after it.

**The housing** runs under the whole sign: its length in housing pieces, largest first, and an end cap at each end.

**The posts** stand `inset` units in from each end of the faces, with more between them, evenly spaced and no more than `spacing` units apart, at least `minCount` in all. A sign with room between the insets always gets at least two; a sign too short for that gets one, in the middle.

The sign is centred on its position: its faces run from minus half its width to plus half.

For example, with the [example kit](#an-example) below, the sign `{@L}B{@Y}A{^r}{@@}{@Y}C` at size 1 is laid out like this:

| Face | Pieces, in reading order | Units |
|---|---|---|
| Front, location run `B` | `Start` cap 5, inner pad 3, `B` 26, inner pad 3, `End` cap 5 | 42 |
| Front, yellow run `A ^r` | gap before 6, `A` 28, gap 4 (`defaultGap`), `Arrow_R` 34, end pad 9 | 81 |
| Back, yellow run `C` | start pad 12, `C` 26, end pad 9 | 47 |
| Back, blank | 123 − 47 = 76, at its end (`shorterFace` is `"end"`) | 76 |
| Housing | 64 + 16 + 16 + 16 + 4 + 4 + 1 + 1 + 1, and an end cap at each end | 123 |

The sign is 123 units, 1.107 m at 0.009 m a unit. Its posts stand 16 units in from each end, 91 units apart, so three posts no more than 60 units apart: at −0.41 m, 0 and +0.41 m.

### The manifest, signkit.json

`signkit.json` is plain JSON: no comments. Fields the editor doesn't know are ignored, so a newer kit still loads. Every path is relative to the kit folder, `/` separated, and can't leave it (no `..`, drive or root). Widths, pads and gaps are in **units**; each size says how many meters a unit is.

#### The kit

| Field | Value | Meaning |
|---|---|---|
| `format` | `1`, required | The manifest format this editor reads. |
| `id` | text, required | The kit's id: projects store it, and the export names the kit's folder after it. See [Ids](#ids). |
| `name` | text, required | The name lists show. |
| `kind` | `"modular"`, required | A kit of OBJ pieces, the only kind so far. |
| `author`, `notes` | text | Shown when you import the kit (`author`), or kept for you (`notes`). |
| `sizes` | object, required | The sign sizes the kit has (below). |
| `shorterFace` | `"start"` or `"end"` (default) | Where the shorter face's blank goes, in that face's reading order, unless its size centres it or the sign chooses. |
| `loneEndPad` | `true` (default) or `false` | `false`: a run of one glyph that follows another run and ends a face gets no end pad. |
| `fillers` | object | Filler series, by name (below). |
| `blank` | object | What fills the shorter face (below). Without it, that space is left empty. |
| `glyphs` | object, required | Glyph tables, by name (below). |
| `colors` | object, required | How each color's runs are built (below). |
| `spacing` | object | The gaps between glyphs (below). Without it, glyphs touch. |
| `frame` | object | The housing (below). |
| `support` | object | The posts (below). |
| `pads` | object | A ground pad per size: `{ "1": "lib/…/pad.obj" }`, keys `"1"` to `"5"`, library paths. Read, but not placed yet. |
| `textures` | object | The textures every sign names (below). |

#### sizes

Keys `"1"` to `"5"` are `apt.dat`'s sign sizes: 1 to 3 small, medium and large taxiway signs, 4 and 5 large and small distance remaining signs. A kit needs at least one.

| Field | Value | Meaning |
|---|---|---|
| `folder` | path, required | The size's folder; `""` is the kit folder. |
| `unit` | number, required | Meters per unit, more than 0. |
| `centreShorterFace` | `true` or `false` (default) | Centre the shorter face at this size. |

#### fillers and blank

`fillers` names series of pieces that fill spaces: `{ "fill": [["Space_16.obj", 16], ["Space_4.obj", 4], ["Space_1.obj", 1]] }`. Each entry is `[piece, width]` (or `{ "piece": …, "width": … }`); the order doesn't matter. A series has no folder of its own: its pieces are looked for in the folder of whatever uses it, so one series can serve every color.

`blank` is `{ "folder": "Blank", "fillers": "fill" }`: the folder of the blank pieces inside each size folder (`""` for the size folder itself), and the filler series they come from (required).

#### glyphs

Glyph tables, by name. Each table maps glyph names to `[piece, width]` (or `{ "piece": …, "width": … }`):

```json
"glyphs": {
  "letters": { "A": ["A.obj", 28], "^l": ["Arrow_L.obj", 34], "logo": ["Logo.obj", 60] },
  "symbols": { "hazard": ["Hazard.obj", 70] }
}
```

Colors name the table they use, so colors whose pieces have the same names and widths (yellow, red and location, drawn in their own folders) can share one. Glyph names are listed under [Glyph names](#glyph-names).

#### colors

One entry per color the kit has, at least one: `yellow` (`@Y`, directions), `red` (`@R`, mandatory instructions), `location` (`@L`), `distance` (`@B`, distance remaining) and `fixed` (the symbols: no-entry, ILS critical area boundary, runway safety area boundary and hazard, and symbols of the kit's own). A sign with a color the kit lacks can't be drawn with it.

| Field | Value | Meaning |
|---|---|---|
| `folder` | path, default `""` | The color's folder in each size folder; `""` is the size folder. |
| `glyphs` | text, required | The glyph table it uses. |
| `fillers` | text | The filler series for its pads and gaps. Without it, they are empty space. |
| `startPad` | units, default 0 | Before a run that starts a face. |
| `endPad` | units, default 0 | After a run that ends a face. |
| `gapBefore` | units, default 0 | Before a run that follows another run. |
| `gapAfter` | units, default 0 | After a run that another run follows. |
| `innerPad` | units, default 0 | Between the caps and the glyphs, at both ends. |
| `startCap`, `endCap` | `[piece, width]` | Pieces that open and close each run, such as the frame of a location sign. |
| `widthExtra` | units, default 0 | Added to every glyph's width in this color (it may be negative), for a color whose pieces are wider than the shared table says. It can't leave a glyph without width. |
| `gapAdjust` | units, default 0 | Added to every gap between two glyphs of this color (it may be negative). |
| `joinPrevious` | `true` or `false` (default) | The run butts against the run before it, with no gap on either side. |
| `spacing` | object | Spacing for this color only, in place of the kit's. |

#### spacing

| Field | Value | Meaning |
|---|---|---|
| `defaultGap` | units, default 0 | The gap when no rule below applies. |
| `left` | `{ class: [glyph, …] }` | The class of each glyph's left side, used when it is the second of two glyphs. |
| `right` | `{ class: [glyph, …] }` | The class of each glyph's right side, used when it is the first. |
| `table` | `[[right class, left class, gap], …]` | The gap after a glyph whose right side has the first class and before one whose left side has the second. `"*"` stands for any glyph, on one side: a row `["*", "*", gap]` would never be used, so it is refused (that gap is `defaultGap`). |
| `pairs` | `[[first, second, gap], …]` | The gap between two particular glyphs, which wins over the classes. |

A glyph can be in only one class on each side. Classes keep the table short: a kit might give `A`, `T`, `V` and `Y` an "open" side, `B`, `D` and `E` a "straight" one, and list the gaps between kinds of side rather than between every pair of letters.

#### frame

| Field | Value | Meaning |
|---|---|---|
| `pieces` | `[[piece, width], …]` | The housing pieces, in the size folder. They must be able to make any sign's width, so include a 1-unit piece. |
| `end` | path | The housing's end cap, in the size folder. It adds no width. |

#### support

| Field | Value | Meaning |
|---|---|---|
| `piece` | path, required | The post, in the size folder. |
| `spacing` | units, required | The most two neighbouring posts are apart, more than 0. |
| `inset` | units, default 0 | From each end of the faces to the outer posts. |
| `minCount` | 1 to 1000, default 1 | The fewest posts a sign has. |
| `merge` | `true` or `false` (default) | `true` puts the posts in the sign's object. `false` places each post as an object of its own, standing on the ground under it. |

#### textures

`"textures": { "day": "Signs.png", "lit": "Signs_LIT.png", "normal": "Signs_NML.png" }` names the textures every merged sign uses, relative to the kit folder, whatever its pieces' own texture lines say. Use it when the pieces share one atlas. `day` is required; `lit` and `normal` are optional; `normalMetalness` (true or false, needs `normal`) says the normal map's blue channel is metalness. The files aren't looked for when the kit loads, because X-Plane loads the `.dds` of a `.png`'s name; the export warns about a texture that is in neither spelling.

Without `textures`, every piece that draws must name the same textures itself.

### Glyph names

A glyph table's keys are glyph names as the sign text gives them:

- the characters `A` to `Z`, `0` to `9`, `-`, `*`, `.`, `,`, `/` and `_` (the blank);
- the divider, `|`;
- the arrows `^u`, `^d`, `^l`, `^r`, `^lu`, `^ru`, `^ld` and `^rd`, and the roman numerals `r1`, `r2` and `r3`;
- the symbols `no-entry`, `critical`, `safety` and `hazard`, in the `fixed` color's table;
- glyphs of the kit's own.

Which glyphs a color can show is X-Plane's rule, not the kit's: a location run takes `A` to `Z`, `0` to `9` and the divider, a distance run only digits. A kit needs a piece only for the glyphs it wants to show; a sign with a glyph it has no piece for (in that color, at that size) can't be drawn with it.

**Glyphs of the kit's own**, such as a logo, have names of two or more characters: lower-case letters, digits, `_` and `-`, with at least one letter. They can't be a built-in name (`r1`, `no-entry`, `comma`…). In the sign's text they are written in braces, `{logo}`. A kit glyph in the `fixed` color's table is a symbol, with art of its own and a run of its own; in another color's table it takes the sign's color, in any color the kit has a piece for. It can't be both. Only signs drawn with that kit can use it.

### Ids

The id names the kit everywhere: projects store it with every sign and airport that uses the kit, and the export writes the kit's objects to `objects/signs/<id>`. So:

- use letters, digits, `.`, `_` and `-`, and make it a folder name every system accepts (not `CON`, `NUL`, `COM1`… in any case or with an extension, not `.` or `..`, not ending in a dot, at most 255 characters): the kit doesn't load otherwise (*id can't name the kit's export folder: "CON" is a reserved name on Windows*);
- never `xplane`, in any case: that id means X-Plane's own signs;
- keep it once projects use the kit: their signs and airports name the kit by it, so to them a kit with a new id is another kit;
- don't give two kits ids that differ only in letter case.

### An example

A complete manifest for a made-up kit, the one the layout example above uses. A real kit lists every glyph it has; this one has only a few.

```json
{
  "format": 1,
  "id": "example-taxi-signs",
  "name": "Example taxi signs",
  "kind": "modular",
  "author": "Your name",
  "notes": "Made-up numbers, for the manual",
  "sizes": {
    "1": { "folder": "Small", "unit": 0.009 },
    "2": { "folder": "Medium", "unit": 0.012 },
    "3": { "folder": "Large", "unit": 0.015 },
    "5": { "folder": "Large", "unit": 0.015, "centreShorterFace": true }
  },
  "shorterFace": "end",
  "fillers": {
    "fill": [["Space_16.obj", 16], ["Space_4.obj", 4], ["Space_1.obj", 1]]
  },
  "blank": { "folder": "Blank", "fillers": "fill" },
  "glyphs": {
    "letters": {
      "A": ["A.obj", 28], "B": ["B.obj", 26], "C": ["C.obj", 26],
      "1": ["1.obj", 14], "2": ["2.obj", 24], "-": ["Dash.obj", 16],
      "|": ["Divider.obj", 6], "^l": ["Arrow_L.obj", 34], "^r": ["Arrow_R.obj", 34],
      "logo": ["Logo.obj", 60]
    },
    "digits": {
      "1": ["1.obj", 30], "2": ["2.obj", 40], "3": ["3.obj", 40]
    },
    "symbols": {
      "hazard": ["Hazard.obj", 70], "crest": ["Crest.obj", 50]
    }
  },
  "colors": {
    "yellow": { "folder": "Yellow", "glyphs": "letters", "fillers": "fill",
                "startPad": 12, "endPad": 9, "gapBefore": 6 },
    "red": { "folder": "Red", "glyphs": "letters", "fillers": "fill",
             "startPad": 12, "endPad": 9, "gapBefore": 6, "widthExtra": 3 },
    "location": { "folder": "Location", "glyphs": "letters", "fillers": "fill",
                  "startCap": ["Start.obj", 5], "endCap": ["End.obj", 5],
                  "innerPad": 3, "gapBefore": 6 },
    "distance": { "folder": "Distance", "glyphs": "digits", "fillers": "fill",
                  "startPad": 12, "endPad": 12 },
    "fixed": { "folder": "Symbols", "glyphs": "symbols", "fillers": "fill",
               "startPad": 6, "endPad": 6, "gapBefore": 6 }
  },
  "spacing": {
    "defaultGap": 4,
    "left": { "straight": ["B", "1"], "round": ["C"] },
    "right": { "straight": ["1"], "round": ["B", "C"] },
    "table": [["straight", "straight", 5], ["round", "round", 3], ["round", "*", 4]],
    "pairs": [["1", "1", 7]]
  },
  "frame": {
    "pieces": [["Frame_64.obj", 64], ["Frame_16.obj", 16], ["Frame_4.obj", 4], ["Frame_1.obj", 1]],
    "end": "Frame_End.obj"
  },
  "support": { "piece": "Post.obj", "spacing": 60, "inset": 16, "minCount": 2 },
  "textures": { "day": "Signs.png", "lit": "Signs_LIT.png", "normal": "Signs_NML.png" }
}
```

What it gives you:

- Sizes 1 to 3, and size 5 (small distance remaining signs) from the large pieces with the shorter face centred. It has no size 4. Its distance pieces are only in `Large/Distance`, so sizes 3 and 5 have the distance color and sizes 1 and 2 don't.
- Yellow, red and location signs from one table of letters, each in its own folder. Red glyphs are 3 units wider than the table says; location runs have caps and no start or end pad.
- `{logo}`, a glyph of the kit's own in any of those three colors, and `{crest}`, a symbol of its own.
- Gaps of 7 units from `1` to `1` (a pair), 3 from `B` to `C` (a round side meets a round side), 5 from `1` to `B` (straight meets straight), and 4 between any other two glyphs (a round side before anything, and the default).
- One shared atlas, and posts no more than 60 units apart, 16 in from the ends.

It can't show a `.`, an `X` or any other glyph its tables leave out: a sign that uses one is drawn as the red invalid-sign marker, with the reason.

### When a kit doesn't load

The import dialog, **SIGN KITS** and **VALIDATION** show what keeps a kit from loading, each problem naming the field or the file:

| Message | Meaning |
|---|---|
| *signkit.json could not be read in …* | There is no `signkit.json` in that folder, or it can't be opened. |
| *signkit.json is not JSON: …* | A JSON syntax error, such as a missing comma or a comment. |
| *format must be 1 (the manifest format this build reads)* | A manifest format this editor doesn't read. Without `format`: *format is missing*. |
| *id must not be "xplane" in any case (it names X-Plane's own signs)* | Choose another id. |
| *id can't name the kit's export folder: "CON" is a reserved name on Windows* | Choose an id every system accepts as a folder name (see [Ids](#ids)). |
| *sizes.6 is not a sign size (1 to 5)* | Sizes are `apt.dat`'s codes 1 to 5; so are the keys of `pads` (*pads.20 is not a sign size (1 to 5)*). |
| *sizes.1.unit must be a positive number* | Every size needs its unit, more than 0. |
| *colors.yellow.glyphs names no glyph table: 'letter'* | A name that doesn't match a table, filler series and so on. |
| *glyphs.letters.Logo is not a glyph name (…)* | Kit glyph names are lower case; see [Glyph names](#glyph-names). |
| *glyphs.letters.A width must be a positive number* | Widths are more than 0 units. |
| *glyphs.letters.A piece must be a path inside the kit folder (…)* | Paths are relative, `/` separated, without `..`. |
| *glyphs 'crest' is both a symbol (colors.fixed) and a yellow glyph* | A kit glyph is either a symbol or a colored glyph. |
| *spacing.table.3 is ["\*", "\*", gap], which is never used: put that gap in spacing.defaultGap* | The gap between two glyphs no other rule covers is `defaultGap`. |
| *Missing piece file: Medium/Red/A.obj* | A piece the kit needs isn't there: a color with some of its glyph pieces at a size needs them all, and a size with any color needs its blank, housing and post pieces (see [The kit folder](#the-kit-folder)). |
| *sizes.1 has none of the colours' glyph pieces (its folder is 'Smal')* | The size has nothing to show: often a misspelled folder. |
| *colors.red has its glyph pieces in no size's folder (its folder is 'Red' in each)* | No size has the color: often a misspelled color folder. |

A kit that loads can still fail to draw a sign. Those problems name the sign's kit and appear where the sign is used (see [Signs a kit can't draw](#signs-a-kit-cant-draw)):

| Message | Meaning |
|---|---|
| *kit '…' can't show '.' in yellow* | No piece for that glyph in that color's table. |
| *kit '…' has no size 4*, *… has no red colour*, *… has no 'hazard' symbol* | The kit doesn't describe that size, color or symbol. |
| *kit '…' has no red pieces at size 4*, *… has no symbols at size 4* | The kit has the color, but its pieces aren't in that size's folders. |
| *kit '…' can't make 9 units from its 'fill' fillers* | The filler series can't add up to a pad or gap; add a 1-unit piece. *… can't make the shorter face's 9 units from its 'fill' fillers* is the same for the blank. |
| *kit '…' can't make the sign's 123 units from its frame pieces* | The same for the housing. |
| *kit '…': its pieces can't be merged: piece '…' names other textures than '…'* | The pieces don't share textures: use the same, or add `textures`. |
| *kit '…': its pieces can't be merged: piece '…' can't be part of a sign: …* | The piece isn't a static object (animation, manipulators and so on). |
| *kit '…': its pieces can't be merged: piece '…' is placed on the back, and its LIGHT_NAMED … can't be turned with it* | Use `LIGHT_CUSTOM` or `LIGHT_SPILL_CUSTOM` in pieces used on the back. |

## Converting a sign set you bought

Some commercial sign sets are modular already: they ship their pieces and a file of rules that their own tool uses to build each sign. Such a set can usually become a sign kit, if you convert it once, for yourself:

<!-- class: steps -->

1. **Get plain OBJ pieces.** Scenery Editor X reads OBJ8 files. If the set keeps its pieces packed in a format of its own, unpack them with the set's own tools, or ask its author how.
2. **Keep its folders.** The manifest names every folder, so there is no need to rename the set's size and color folders.
3. **Map its rules to the manifest.** A unit per size becomes `sizes.<n>.unit`; glyph widths become the glyph tables; a color whose pieces are wider becomes that color's `widthExtra`; pads at the start and end of a run, and the gap between runs, become `startPad`, `endPad` and `gapBefore`; caps become `startCap` and `endCap`; housing pieces and their end become `frame`; the post becomes `support`; a shared texture becomes `textures`.
4. **Find what the rules leave out.** Letter-pair spacing is often built into the set's tool rather than written in its rules. If the set comes with signs its tool built, compare where their pieces sit with your kit's layout and write the spacing you find as classes, a table and pairs.
5. **Check it.** Import the kit into a test project, place signs that use every glyph and color at every size, and compare them with the set's own signs, in the viewport and in the SIGN EDITOR's preview. `--sign-kit` shows it on a real airport's signs.

> [!WARNING]
> The pieces and textures belong to the set's author, and so may the numbers you take from its rules. Keep your converted kit for your own use, out of anything you share, unless the set's licence allows otherwise. An exported pack contains the pieces its signs use, merged into its sign objects, and the textures those name: publish a pack made with a kit only if the kit's licence allows it.

## What isn't here yet

- **Atlas kits:** kits made from a replacement glyph atlas, like X-Plane's own, rather than OBJ pieces. Only modular kits, with `"kind": "modular"`, so far.
- **Ground pads:** a kit's `pads` are read but not placed, in the viewport or the export.
- **Post positions** follow the kit's `support` rule. A sign can't move its posts.
- **Large airports** build kit signs more slowly than X-Plane's: each distinct sign is laid out and merged once, so an airport with a thousand kit signs can take several seconds to show.
