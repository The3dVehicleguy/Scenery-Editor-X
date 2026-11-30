# Building airport signs

The **SIGN EDITOR** builds airport signs (apt.dat row 20) from glyph tiles instead of X-Plane's sign syntax. You type or click glyphs into the front and back of a sign, see each face drawn flat the way it will look, and then put the finished sign in the scene or write it into a sign you already have. Signs you want again can be kept in a library that is the same in every project.

This chapter only describes the editor. What the signs mean and where they go on an airport is in [Airports](airports.md#editing-airport-elements).

## Opening the SIGN EDITOR

It is open by default, docked on the right of the viewport. If you closed it, show it again from the **Window** menu or the panel strip. **Window › Reset Layout** puts it back where it started.

The panel works with a *working sign* of its own. Nothing you do in it changes the scene until you press **Place in scene** or **Update selected sign**. The working sign, its name and its size stay while the editor runs, even if you close the panel.

> [!NOTE]
> The glyphs are X-Plane's own sign art, read from your X-Plane 12 install. Without one, the panel still works: each glyph is drawn as a labelled box, and a warning under the toolbar says the sign art wasn't found. The sign you build is the same either way.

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
| **Custom set…** | Disabled. Signs from your own art (a custom atlas or object parts) are planned for a later version. |

## The views

Each face is drawn as a flat front elevation, with no perspective: sky, ground, the edge of the concrete pad, two legs, and the housing with a darker strip under it. Both views share the width of the longer face, so a short back sits in the middle of a long front.

The label on a view, for example **FRONT · seen looking 091°**, says which way you are looking. apt.dat gives a sign one heading, and it is the heading of someone looking at the front: a sign with heading 091° is read by a pilot heading east, and its back by someone looking the opposite way, 271°. The editor shows the heading while it is editing a sign of the scene; for a sign you are still building, the views are labelled just **FRONT** and **BACK**.

The footer shows the sign's size in meters (width and height).

Click a view to choose the face you are editing; its outline turns to the accent color. The selected glyphs, and the glyphs of the **SIGN LAYOUT** row under the mouse, are outlined on the views and on the face strips. The cursor is shown in the face strips only.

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

## Putting the sign in the scene

Two buttons at the foot of the panel. Both need a sign that is valid and not empty.

**Place in scene** adds the working sign as a new sign of the open airport:

<!-- class: steps -->

1. Press **Place in scene**. The button changes to **Placing… (Esc to cancel)** and the viewport shows a help line.
2. Click the ground where the sign goes. The sign is added there, facing the way the camera looks, so its front is read looking in the direction of the view, and it is selected.
3. To stop without placing, press the button again, press <kbd>Esc</kbd>, or right-click in the viewport (without dragging).

Moving the camera does not cancel. The click goes to the placement and nothing else, so it picks and moves nothing, even when you click while dragging the camera. Placing a sign is one undo step in the scene: undo removes it. The button is off, with a tooltip, until an airport is open and its scene has loaded, and while the airport is locked (see [Hiding, isolating and locking](selecting-and-editing.md#hiding-isolating-and-locking)): the new sign would be one of its rows. Locking the airport, or opening the Lighting Editor, while a placement waits for its click cancels it.

**Update selected sign** writes the working sign's text and size into the sign selected in the scene, as one undo step. Its tooltip names the sign it writes into, for example *Write into sign 38 of KHVN*: that is always the selected sign, even while the bar says you are editing another one. It is on only while a sign is selected, and it stays off, with a tooltip saying why:

- for a locked sign, or one under a locked row, until you unlock it;
- when the selected sign already shows the working sign: the same glyphs in the same colors and the same size. Its text is then left exactly as it is written, so a sign you didn't edit is never rewritten in the editor's spelling.

To put a library sign into a sign of the scene, select the target sign first, then click the library card, then press **Update selected sign**. Selecting a sign loads it, so a card loaded first would be replaced when you select the target (<kbd>Ctrl+Z</kbd> brings the card back).

When you select a sign in the scene, the panel loads it into the working sign and shows **Currently editing: Sign 37 of KHVN** (the sign's row and the airport). If the working sign has changes of its own, the panel doesn't discard them: it shows **Another sign is selected in the scene** and a **Load selected sign** button. Loading and selecting never change a sign's text; only **Update selected sign** does.

The panel keeps track of the sign it is editing by what that sign holds (its text, size, position and heading), not only by its row number:

- Deleting or restoring other signs moves the sign to another row. The panel finds it there, and the bar shows its new number.
- An edit of that sign elsewhere (in **PROPERTIES**, or by undo or redo in the scene) is taken into the working sign if you haven't changed it in the panel. Moving or turning the sign keeps it as the sign being edited.
- If the sign is deleted, the panel stops calling it the sign being edited, and the working sign stays as it was. It never turns into the sign that now has that row number, so a placement you started places the sign you built, even if you deleted the original first.

## SIGN LIBRARY

Signs you want again live in your sign library, kept by name. It is one file for the editor, so it is the same in every project and airport.

- **Save current sign to library** keeps the working sign under its name. A saved sign with the same name is replaced, and the hint line says whether the sign was saved or replaced. A sign must be valid, not empty, and have a name.
- **Search saved signs** matches the name or the sign's text.
- The filter chips show one kind of sign: **All**, **Location**, **Direction**, **Mandatory**, **Distance** or **Symbols**. The kind comes from the sign's colors.
- Each card shows a small preview, the name, the kind and the size code (for example *Direction · 2*); its tooltip adds the size's name and the sign's text. **Click a card** to load it into the working sign (the sign you had is one <kbd>Ctrl+Z</kbd> away). **Right-click** it for **Rename…** and **Delete**. A new name can't be empty or the name of another saved sign.

The library is `sign_library.json`, in the editor's settings folder (see [Where Scenery Editor X keeps files](file-locations.md)). It is written whole and replaced in one step, so a crash can't leave half a file.

Several copies of the editor can share the library. Each save, rename and delete reads the file again first, makes that one change to what it read, writes it and then shows the result, so signs another editor saved in the meantime are kept and appear in the list. A rename or delete finds its sign by name; if another editor renamed or deleted it already, the change is refused and the hint line says so.

Editors of different versions can share it too. Whatever a version doesn't understand in the file (a field or a kind of entry a newer version added) is written back as it was when that version saves, so nothing is lost. Entries it can't show as signs move to the end of the list in the file.

If the file can't be read, the editor doesn't overwrite it. It sets the damaged file aside as `sign_library.broken.json` (or `sign_library.broken.1.json`, `sign_library.broken.2.json` and so on, never replacing an earlier one), starts with an empty library, and tells you under **Save current sign to library**. If the file can't be set aside either, saving is turned off for the session, and the panel says so, so your old signs can't be lost.

## What isn't here yet

- Signs made from your own art: **Custom set…** is disabled, and custom sign kits come in a later version.
- Free placement of glyphs: glyphs always run in a row.
- The distance remaining signs X-Plane generates for runways.
