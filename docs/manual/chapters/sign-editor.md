# Building airport signs

The **SIGN EDITOR** builds airport signs (apt.dat row 20) from glyph tiles instead of X-Plane's sign syntax. You type or click glyphs into the front and back of a sign, see each face drawn flat the way it will look, and then put the finished sign in the scene or write it into a sign you already have. Signs you want again can be kept in a library that is the same in every project.

This chapter only describes the editor. What the signs mean and where they go on an airport is in [Airports](airports.md#editing-airport-elements).

## Opening the SIGN EDITOR

It is open by default, docked on the right of the viewport. If you closed it, show it again from the **Window** menu or the panel strip. **Window › Reset Layout** puts it back where it started.

The panel works with a *working sign* of its own. Nothing you do in it changes the scene until you press **Place in scene** or **Update selected sign**. The working sign, its name and its size stay while the editor runs, even if you close the panel.

> [!NOTE]
> The glyphs are X-Plane's own sign art, read from your X-Plane 12 install. Without one, the panel still works: each glyph is drawn as a labelled box, and a warning under the toolbar says the sign art wasn't found. The sign you build is the same either way. A sign drawn with one of your project's sign kits is drawn from the kit's own pieces instead (see [Sign kits](#sign-kits)).

## Two layouts

The panel changes its layout with its width.

| Layout | When | What it shows |
|---|---|---|
| **Wide** | The panel is about 900 pixels wide (at 100% display scale) or more | Three columns: **SIGN LAYOUT**, **GLYPHS** and **SIGN LIBRARY** on the left; the front view in the middle; the back view on the right. The name, size, text and the buttons are under both views. |
| **Compact** | Narrower, as in the default right-hand dock | One preview of the front, with the back as a small inset in its corner; both face strips; the colours, hint and footer; then **GLYPHS**, **SIGN LAYOUT** and **SIGN LIBRARY** as sections you open and close. |

Both layouts have the same controls. Drag the panel's edge, or undock it, to switch.

## The toolbar

| Control | What it does |
|---|---|
| **Name** | The sign's name, used in the library and as the title of its preview. |
| **Size** | The apt.dat size code, 1 to 5: taxiway signs are 1 to 3, distance remaining signs 4 and 5. |
| **Sign kit** (the puzzle-piece button) | What draws the sign: the airport's default kit, X-Plane's own sign, or one of the project's sign kits, and for a kit where it pads the shorter face. The button shows the choice, for example *Airport default (X-Codr AEP taxi signs)*. See [Sign kits](#sign-kits). |

## The views

Each face is drawn as a flat front elevation, with no perspective: sky, ground, the edge of the concrete pad, two legs, and the housing with a darker strip under it. Both views share the width of the longer face, so a short back sits in the middle of a long front.

The label on a view, for example **FRONT · seen looking 091°**, says which way you are looking. apt.dat gives a sign one heading, and it is the heading of someone looking at the front: a sign with heading 091° is read by a pilot heading east, and its back by someone looking the opposite way, 271°. The editor shows the heading while it is editing a sign of the scene; for a sign you are still building, the views are labelled just **FRONT** and **BACK**.

The footer shows the sign's size in meters (width and height).

Click a view to choose the face you are editing; its outline turns to the accent color. **Click a glyph** in a view to select it, as a click on the face strip does (<kbd>Shift</kbd> and <kbd>Ctrl</kbd> too); the strip then takes your typing. The selected glyphs, and the glyphs of the **SIGN LAYOUT** row under the mouse, are outlined on the views and on the face strips. The cursor is shown in the face strips only.

When a sign kit draws the sign, the views show the kit's pieces instead of X-Plane's art: see [Sign kits](#sign-kits).

## The face strips

Under each view is a strip showing that face's glyphs as a row of tiles. This is where you type.

- **Click a strip** to type into it. A cursor shows where the next glyph goes. Clicking between two glyphs puts the cursor there.
- **Type** A to Z, 0 to 9 and `-` `.` `,` `/` `*` `|` (the divider). Lower case is upper-cased, and <kbd>Space</kbd> types a blank (`_`). Anything else is refused, and the hint line says what signs take. The typed glyph takes the **current color** (see [Colors](#colors)).
- <kbd>Backspace</kbd> and <kbd>Delete</kbd> remove the glyph before or after the cursor, or the selected glyphs.
- <kbd>←</kbd> <kbd>→</kbd> <kbd>Home</kbd> <kbd>End</kbd> move the cursor.
- <kbd>Tab</kbd> switches between the front and the back.
- <kbd>Esc</kbd> clears the selection; with nothing selected, it stops typing and gives the keys back to the viewport.

Keys go to the strip only while you are typing into it, so the viewport's shortcuts (<kbd>Q</kbd>, <kbd>W</kbd>, <kbd>Del</kbd>…) still work when you are not.

To work with glyphs you already have:

- **Click a glyph** to select it. <kbd>Shift</kbd>+click selects the glyphs in between; <kbd>Ctrl</kbd>+click adds or removes one.
- **Drag** the selected glyphs to another place in the same strip, or onto the other face. A marker shows where they will land, and a tooltip lists what you are moving. There is no free placement: a sign's glyphs always run in a row, in the order they sit in the strip.
- Choose a color while glyphs are selected and they are recolored.

## GLYPHS

The glyph palette has five tabs.

| Tab | Holds | Color |
|---|---|---|
| **Yellow** | A–Z, 0–9, `- * . , /`, the blank, the eight arrows, the roman numerals I, II and III, the divider | `@Y`: directions |
| **Red** | The same | `@R`: mandatory instructions |
| **Location** | A–Z, 0–9, the divider | `@L`: where the aircraft is |
| **Distance** | 0–9 | `@B`: distance remaining |
| **Symbols** | The no-entry, ILS critical area boundary, runway safety area boundary and hazard signs | Their own art |

Click a tile to insert that glyph at the cursor in the tab's color. Tiles the color can't show are greyed out, with a tooltip saying why (a Location sign shows A–Z, 0–9 and the divider only; a Distance sign shows 0–9 only). Hover a tile to see its name and its text in X-Plane's syntax, for example *Insert Arrow up and left (^lu) at the cursor*.

While a sign kit draws the sign, tiles the kit has no art for in that color, at the sign's size, are greyed out too, and the tooltip gives the kit's reason (for example *kit 'xcodr-aep-taxisigns' can't show '.' in yellow*). A kit with glyphs of its own adds a sixth tab, **Kit** (see [Sign kits](#sign-kits)).

Choosing a tab sets the current color. Clicking a color tab, the open one too, does what that color's button does.

## SIGN LAYOUT

One row for each *segment* of each face: a run of glyphs that share a color. The rows list the front first, then the back.

| Control | What it does |
|---|---|
| Color swatch | Opens a list of the four colors for the segment. Symbols keep their own. |
| Chevron buttons (left, right) | Move the segment before the previous segment or after the next one. |
| Bin | Deletes the segment. |
| **Swap faces** | Exchanges the front and the back. |
| **Clear face** | Removes every glyph of the face being edited. |

Pointing at a row outlines its glyphs in the strips and views.

## Colors

The **Colour** swatches above the hint line are the current color: **Yellow**, **Red**, **Location** and **Distance**. Glyphs you type or insert take it, and selected glyphs are recolored when you choose one. Each swatch's tooltip says what the color is for.

X-Plane shows only some glyphs in some colors, and the editor follows that. Arrows can't be Location glyphs, and Distance signs take digits only. A change the sign can't take is refused, with the reason in the hint line.

## Dividers and the hint line

The vertical divider (`|`) separates the parts of a side. X-Plane only accepts one between glyphs of the same color: not at the start or end of a face, not beside another divider or a symbol, and not between two colors.

The editor repairs this for you rather than refusing the edit. If deleting, moving or recoloring a glyph would leave a divider where it can't stand, the divider is removed in the same step, and the hint line under the colors says so, for example *Removed a divider that …*. The only divider edit it refuses is inserting one where it can't go.

The hint line also shows what the last action did, what to do next, and why something was refused. It clears when you start a new gesture.

## The sign's text

Under the views the panel shows the sign's text in X-Plane's syntax, which you can select and copy, and whether it is valid: **Valid X-Plane sign**, or the problems the parser found, each as *Column N: message*. The editor always writes text the parser accepts and reads back as the same glyphs. A sign is written in one spelling: `{@Y,^l}A` comes back as `{@Y}{^l}A`, which X-Plane reads the same way.

If a sign loaded from the scene has text the editor can't read, the glyph tools turn off and the hint says to fix or clear the text first. Edit the text in **PROPERTIES**, or press **Clear sign** next to the problem to start again from an empty sign (one undo step).

## Undo

The SIGN EDITOR has its own undo, separate from the scene's: the undo and redo buttons at the right end of the color bar, and <kbd>Ctrl+Z</kbd> / <kbd>Ctrl+Y</kbd> while the panel has focus. It covers the glyphs, colors, name and size of the working sign. Editing the working sign never goes onto the scene's undo list, because it never touches the scene.

Loading a sign is a step of this undo too. When you select a sign in the scene, press **Load selected sign** or click a library card, the sign you had is one <kbd>Ctrl+Z</kbd> away, so a sign replaced by mistake comes back. Two things start the panel's undo afresh: the sign you are editing changed somewhere else (in **PROPERTIES**, or by undo or redo in the scene) while you hadn't changed it in the panel, so its undo can't bring back text the scene has moved past; and `--sign-editor` on the command line.

## Sign kits

A sign kit draws signs from your own modular art instead of X-Plane's sign atlas. A project's kits are listed, imported and removed in the **PROJECT** panel's **SIGN KITS**; the SIGN EDITOR only chooses one for the sign you are building. (Kits themselves, what the export makes of kit signs, and how a kit folder is laid out are described in [Sign kits](sign-kits.md).)

The **Sign kit** button in the toolbar opens a list:

| Choice | What draws the sign |
|---|---|
| **Airport default (…)** | The airport's default kit, named in brackets (the airport's **Default sign kit** in **PROPERTIES**). If the airport's default is X-Plane, it reads *Airport default (X-Plane)*. A new sign starts here. |
| **X-Plane** | X-Plane's own sign (apt.dat row 20), whatever the airport's default is. |
| A kit's name | One of the project's sign kits. A kit the sign names that the project doesn't list is shown as *id (missing)*. |
| **Kit default (Start / End)**, **Start**, **End** | Shown when the choice is a kit: which end of the shorter face the kit fills with blank pieces when the front and back aren't as long as each other, in that face's reading order. **Kit default** is the kit's own choice, named in brackets. Greyed out at a size where the kit centres the shorter face (see [Choosing the kit a sign is drawn with](sign-kits.md#choosing-the-kit-a-sign-is-drawn-with)). |
| **Manage sign kits…** | Opens the **PROJECT** panel at **SIGN KITS**. A project without kits shows **Import a sign kit in PROJECT…** instead of a list of kits. |

Each choice is one step of the panel's undo, like an edit of the glyphs. The choices mean what they mean in **PROPERTIES**, so a sign keeps them when you place it or write it into a sign of the scene.

Sign kits belong to a project. Outside one (an airport opened from a scenery pack or from X-Plane's own airports) the button reads **X-Plane** and is off, with a tooltip saying that sign kits need a project. `--sign-kit` on the command line previews a kit in the viewport only; the SIGN EDITOR shows X-Plane's sign then.

A kit doesn't change what the text means: a sign is still X-Plane's sign text, read by X-Plane's rules. A kit only adds glyphs of its own, written in braces like the built-in names (`{half}`), which only that kit's signs can use.

### The kit's preview

When a kit draws the sign, the front and back views show the sign built from the kit's pieces, flat and straight on, the same way the viewport builds it: the glyph pieces, the blank pieces of the shorter face, the housing and the supports, standing on the pad. The back view is the sign turned round, so its glyphs read left to right as someone behind the sign reads them. Clicking a glyph selects it, the selection and the hovered **SIGN LAYOUT** row are outlined, and the footer gives the size of the kit's sign. The status line reads *Valid sign, drawn with the sign kit …*.

If the kit can't show the sign (a glyph it has no piece for, a color or size it doesn't have, a kit the project can't read), both views show the reason in red, in the viewport's words, for example *kit 'xcodr-aep-taxisigns' can't show '.' in yellow*. The status line says so too: the viewport draws such a sign as the red invalid-sign marker, and the export writes it as X-Plane's own sign. The glyph tools keep working, so you can change the text until the kit can show it.

The preview is laid out again only when the sign or the kit changes, not on every frame. Reloading the kit in **SIGN KITS** reads its pieces again.

### The Kit tab

A kit with glyphs of its own (a logo, AEP's `half`) adds a **Kit** tab to **GLYPHS**. Each tile is drawn from the glyph's own piece; clicking it inserts the glyph at the cursor, written `{name}` in the sign's text. A glyph goes in in the current color when the kit has art for it there, otherwise in the first color it has art for (the tooltip names it, for example *Insert {half} (Distance) at the cursor*). A tile the kit has no art for at the sign's size is greyed out, with the reason.

## Putting the sign in the scene

Two buttons at the foot of the panel. Both need a sign that is valid and not empty.

**Place in scene** adds the working sign as a new sign of the open airport:

<!-- class: steps -->

1. Press **Place in scene**. The button changes to **Placing… (Esc to cancel)** and the viewport shows a help line.
2. Click the ground where the sign goes. The sign is added there, facing the way the camera looks, so its front is read looking in the direction of the view, and it is selected.
3. To stop without placing, press the button again, press <kbd>Esc</kbd>, or right-click in the viewport (without dragging).

Moving the camera does not cancel. The click goes to the placement and nothing else, so it picks and moves nothing, even when you click while dragging the camera. Placing a sign is one undo step in the scene: undo removes it. The button is off, with a tooltip, until an airport is open and its scene has loaded, and while the airport is locked (see [Hiding, isolating and locking](selecting-and-editing.md#hiding-isolating-and-locking)): the new sign would be one of its rows. Locking the airport, or opening the Lighting Editor, while a placement waits for its click cancels it.

**Update selected sign** writes the working sign's text and size into the sign selected in the scene, as one undo step; in a project it writes the sign kit choice and padding too. Its tooltip names the sign it writes into, for example *Write into sign 38 of KHVN*: that is always the selected sign, even while the bar says you are editing another one. It is on only while a sign is selected, and it stays off, with a tooltip saying why:

- for a locked sign, or one under a locked row, until you unlock it;
- when the selected sign already shows the working sign: the same glyphs in the same colors, the same size and (in a project) the same kit and padding. Its text is then left exactly as it is written, so a sign you didn't edit is never rewritten in the editor's spelling.

If only the kit or the padding differ, only they are written (one undo step, *Edit sign kit* or *Edit sign padding*, as in **PROPERTIES**); the sign's text keeps its spelling. **Place in scene** gives the new sign the working sign's kit and padding too.

To put a library sign into a sign of the scene, select the target sign first, then click the library card, then press **Update selected sign**. Selecting a sign loads it, so a card loaded first would be replaced when you select the target (<kbd>Ctrl+Z</kbd> brings the card back).

When you select a sign in the scene, the panel loads it into the working sign, with its sign kit and padding, and shows **Currently editing: Sign 37 of KHVN** (the sign's row and the airport). If the working sign has changes of its own, the panel doesn't discard them: it shows **Another sign is selected in the scene** and a **Load selected sign** button. Loading and selecting never change a sign's text; only **Update selected sign** does.

The panel keeps track of the sign it is editing by what that sign holds (its text, size, position and heading), not only by its row number:

- Deleting or restoring other signs moves the sign to another row. The panel finds it there, and the bar shows its new number.
- An edit of that sign elsewhere (in **PROPERTIES**, its kit and padding included, or by undo or redo in the scene) is taken into the working sign if you haven't changed it in the panel. Moving or turning the sign keeps it as the sign being edited.
- If the sign is deleted, the panel stops calling it the sign being edited, and the working sign stays as it was. It never turns into the sign that now has that row number, so a placement you started places the sign you built, even if you deleted the original first.

## SIGN LIBRARY

Signs you want again live in your sign library, kept by name. It is one file for the editor, so it is the same in every project and airport.

- **Save current sign to library** keeps the working sign under its name. A saved sign with the same name is replaced, and the hint line says whether the sign was saved or replaced. A sign must be valid, not empty, and have a name.
- **Search saved signs** matches the name or the sign's text.
- The filter chips show one kind of sign: **All**, **Location**, **Direction**, **Mandatory**, **Distance** or **Symbols**. The kind comes from the sign's colors.
- Each card shows a small preview, the name, the kind and the size code (for example *Direction · 2*); its tooltip adds the size's name and the sign's text. **Click a card** to load it into the working sign (the sign you had is one <kbd>Ctrl+Z</kbd> away). **Right-click** it for **Rename…** and **Delete**. A new name can't be empty or the name of another saved sign.
- A sign keeps its sign kit choice and padding in the library. Its card shows a puzzle-piece badge, and the tooltip names the kit. Loading it gives the working sign that kit when the open project has it (or **X-Plane**); when it doesn't, the sign takes **Airport default** and the hint line names the kit it was saved with. Cards always show X-Plane's art.

The library is `sign_library.json`, in the editor's settings folder (see [Where Scenery Editor X keeps files](file-locations.md)). It is written whole and replaced in one step, so a crash can't leave half a file.

Several copies of the editor can share the library. Each save, rename and delete reads the file again first, makes that one change to what it read, writes it and then shows the result, so signs another editor saved in the meantime are kept and appear in the list. A rename or delete finds its sign by name; if another editor renamed or deleted it already, the change is refused and the hint line says so.

Editors of different versions can share it too. Whatever a version doesn't understand in the file (a field or a kind of entry a newer version added, such as the `kit` and `kit-padding` of a sign saved with a kit) is written back as it was when that version saves, so nothing is lost. Entries it can't show as signs move to the end of the list in the file.

If the file can't be read, the editor doesn't overwrite it. It sets the damaged file aside as `sign_library.broken.json` (or `sign_library.broken.1.json`, `sign_library.broken.2.json` and so on, never replacing an earlier one), starts with an empty library, and tells you under **Save current sign to library**. If the file can't be set aside either, saving is turned off for the session, and the panel says so, so your old signs can't be lost.

## What isn't here yet

- Sign kits made from a replacement atlas (only modular kits, built from object pieces, so far).
- Free placement of glyphs: glyphs always run in a row.
- The distance remaining signs X-Plane generates for runways.
