# Editing the terrain

X-Plane 12's landscape comes from base meshes: one file for each 1 x 1 degree tile, with the ground's shape, its land classes, the water, and the forests, buildings and roads on it. With the **TERRAIN** panel a project can change that ground. It keeps your changes as **layers** on top of the original tile, so nothing in X-Plane's own files is ever touched, and every change can be hidden, reordered or taken back.

![The TERRAIN panel on the left with an edit area, its layer and the view switches; in the viewport a blue outline around a hill by a harbor, colored orange where the ground was raised, with contour lines down its slopes.](../images/terrain-panel.png "The TERRAIN panel and its overlays: ground raised by 150 ft inside an edit area, with its changes and contours shown.")

This is the first part of the terrain editor: it raises, lowers and levels whole areas. Brushes and the rest come later: see [What isn't here yet](#what-isnt-here-yet).

## Making an edit area

An **edit area** is an outline on the ground inside which the project changes the terrain. The editor loads the terrain of every edit area, with half a mile around it, in addition to the terrain it shows with an airport. An area on ground that is shown already needs no loading.

1. Open a project. An airport project shows its airport's terrain; a scenery project shows terrain as soon as it has an edit area.
2. Open the **TERRAIN** tab and press **New area**.
3. Choose how to make it:
   - **Draw it in the viewport:** click the ground for each corner. Click the first corner again, right-click or press <kbd>Enter</kbd> to finish. <kbd>Backspace</kbd> takes the last corner back, <kbd>Esc</kbd> cancels.
   - **Add square:** a square around a latitude and longitude. The fields start with the place in the middle of the viewport.
   - **Add whole tile:** the 1 x 1 degree tile the place is in. This takes a while to load and a lot of memory, and so does changing all of its ground: about 100 MB for each layer that does.

The panel shows the tile the area is on and the scenery pack that tile comes from. That is the terrain X-Plane itself would draw there: a custom mesh if you have one installed, else the Global Scenery.

To change the outline, press the pencil beside the area's name. Drag a corner to move it, or drag a side to add a corner there. <kbd>Del</kbd> removes the corner under the cursor. <kbd>Esc</kbd> or a right-click ends it. An outline can't cross itself, and it can't reach farther than 125 miles from the project's place. It can't cross the 180 degree meridian either: make one area on each side.

> [!NOTE]
> When the edit areas are larger than 25 square miles together, they are shown without the tile's trees, buildings and roads. Those stay in the tile and in the exported pack.

## Changing the ground

Every area starts with one layer. Select a layer, then use **GROUND**:

- **Raise or lower** moves the ground inside the outline up or down by the same amount. Its hills and hollows keep their shape.
- **Level** makes it flat at an elevation above sea level.
- **Blend** is the width of the slope along the inside of the outline, where the ground gets back to its old height. Without a blend the change ends in a steep edge.

**Apply to the area** adds the change to the selected layer, on top of what the layer does already. **Clear the layer** removes all of its changes.

Objects, trees, roads and pavement in the viewport follow the ground. Water keeps its level, and so does the ground right at its edge: the panel says how many of these corners the edits reached and left alone.

## Layers

The layers of an area are listed with the top one first. Each works on the ground the ones below it leave, so their order matters: a layer that levels the ground hides what the layers below it raised.

- The **eye** hides a layer: the ground is then as if the layer weren't there, in the viewport and in an export.
- The **lock** protects a layer from changes.
- The arrows move the selected layer up or down.
- Double-click a name to change it.

Everything here can be undone with <kbd>Ctrl+Z</kbd>.

## Seeing the terrain

**VIEW** draws the terrain's data over the viewport. These switches change nothing in the project.

| Switch | What it shows |
|---|---|
| **Outlines of the edit areas** | The areas' outlines and names |
| **Terrain before the edits** | X-Plane's own terrain, without your layers. Switch it on and off to compare. |
| **Contours** | Lines of equal elevation, every so many feet, with every fifth one heavier |
| **Wireframe** | The triangles of the mesh |
| **Elevation** | Colors from the lowest to the highest ground shown |
| **Slope** | Colors by steepness |
| **Water depth** | Colors by the depth of the water |
| **Changes** | Where the layers raise and lower the ground: all of them together, or only the selected one. The colors reach to the largest change shown. |
| **Land classes** | A color for each land class, with a list of them by area |

**UNDER THE CURSOR** tells the elevation, the slope, the land class, the tile and the place of the ground the cursor points at.

## When the tile changes

With the first edit in an area, the project notes which tile it was made on. When X-Plane updates its Global Scenery, or you install or remove a custom mesh there, the panel says so and applies your layers to the new tile. Look at the result, then press **Use the new tile** to make it the one the edits belong to.

## Flying it

**MESH PACK** writes the edited terrain as a scenery pack X-Plane draws in place of its own.

1. Give the pack a name. It becomes a folder in X-Plane's `Custom Scenery`.
2. Press **Export**. Every tile the shown layers change is written whole, with its forests, beaches, roads and objects. A tile X-Plane has no terrain for, out at sea, is left out, and the panel names it.
3. Restart X-Plane, or load another area and come back.

The pack is listed in `scenery_packs.ini` below the airports. Exporting again replaces the tiles this project wrote, and nothing else: the export stops when another tile is in its place, or when another program has changed one of the project's since. A tile your layers no longer change is written once more without them, so it doesn't keep old edits. The editor passes over the project's own pack when it looks for the original terrain, so your changes are never applied twice.

> [!IMPORTANT]
> X-Plane draws one base mesh for each tile. A mesh pack replaces any other custom mesh of the same tile, and a later one listed above it replaces yours.

The same can be done from the command line with `--project` and `--export-mesh`: see [Command-line options](command-line.md).

## What isn't here yet

- Sculpting with brushes, and fitting the ground to runways and roads.
- Height map import and export.
- Painting land classes, moving shorelines and changing water.
- Editing the tile's own forests, buildings, roads and railways. X-Plane puts them on the new ground by itself, except the few objects a tile places at a fixed elevation: those stay where they were.
