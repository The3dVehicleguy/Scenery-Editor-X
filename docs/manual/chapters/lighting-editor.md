# Editing an object's lights

The **Lighting Editor** is a workspace for an X-Plane object's lights. It opens an `.obj` on a blank, lit stage, shows its lights the way X-Plane 12 draws them, and draws what each light does on top: where it sits, how far its light reaches, which way its beam points. You can add any of the lights in X-Plane's own `lights.txt`, move and tune them, and save the object or a variant of it.

![The Lighting Editor: the LIGHT LIBRARY on the left with X-Plane's lights grouped by name, a rooftop helipad on a grey ground in the viewport with a yellow icon on each of its lights and the workspace toolbar above it, the object's lights listed in LIGHTS on the right and LIGHT PROPERTIES below them.](../images/lighting-editor.png "The Lighting Editor with Laminar's rooftop helipad open: its 38 lights, and X-Plane's 494 in the library.")

## Opening the Lighting Editor

Choose **Plugins › Lighting Editor**. The editor switches to the lighting workspace:

- Everything the scene was showing (your project, its airport, the terrain) is hidden, but stays loaded. Nothing in it changes, and it comes back exactly as it was when you leave.
- The viewport shows the grid and a plain grey ground, so the light a lamp casts has something to land on.
- Lights are switched on, whatever the time of day.
- The panels change to **LIGHT LIBRARY**, **LIGHTS**, **LIGHT PROPERTIES** and the **X-PLANE LIBRARY**, in the places your **PROPERTIES**, **OUTLINER** and **SCENE SETTINGS** panels had.

To leave, click **Close** on the workspace toolbar, or choose **Plugins › Lighting Editor** again. The panels, the scene, the camera and the lighting all go back to how they were.

## Opening an object

There are three ways to get an object onto the stage:

| How | Notes |
|---|---|
| Drag an object from the **X-PLANE LIBRARY** onto the viewport | Library objects open from the file the library resolves them to. |
| **Open** on the workspace toolbar (or **Plugins › Open Object…**) | Any `.obj` file. |
| Select a placed object in your project, then **Edit Lights** | The button is in the object's section of **PROPERTIES**; also **Plugins › Edit Lights**. The Lighting Editor opens on that object's file. |

The object stands at the stage's origin with every level of detail drawn, so lights placed in a far LOD show too.

## Reading the viewport

Every light has an icon where it sits, in the light's own color. The selected light gets a yellow ring and the move gizmo. A small number next to an icon means the light is repeated in that many LODs (see [Lights in several LODs](#lights-in-several-lods)).

For the selected light (or every light, with the **All** toggle), the viewport also draws:

| Shape | What it shows |
|---|---|
| Blue sphere or cone | How far the light's spill reaches: a sphere for a light that shines all around, a cone for a spot. |
| Dashed blue sphere or cone | Half that distance: there the spill is four times as bright as at its edge. |
| Orange cone | A directional sprite's beam: outside it, the sprite fades out. |
| White square | How big the sprite is from where the camera is now. |

The toggles on the toolbar switch each of these on and off: icons, reach, beams, sprite sizes, **All** (every light's shapes, not just the selected one's) and **Ground**.

Icons can keep their size on screen or scale with zoom, like the object does: see [Preferences](#preferences).

## Light states

The toolbar's four buttons set how the lights shine:

| State | Lights |
|---|---|
| **Off** | Off, as in daylight. |
| **On** | On, with flashing lights held at full brightness, so you can see them all at once. |
| **Flashing** | On and flashing as X-Plane runs them: strobes, beacons, rabbits and wig-wags. |
| **Custom** | Flashing, and **LIGHTS** lists the datarefs the object reads, so you can set them by hand. This is how you see lights that an animation hides or shows. |

These settings belong to the workspace: when you leave, the scene's own lighting comes back.

## Adding lights

The **LIGHT LIBRARY** lists every light in your X-Plane 12 `lights.txt`, grouped by the start of their names (`airplane`, `apron`, `taxi`…). Each one shows its sprite from X-Plane's lights texture, and icons for what it does: a sun when it lights its surroundings, crosshairs when it points one way, a lightning bolt when it flashes. Hover a light for the full list, and for the parameters a `LIGHT_PARAM` light takes.

To add a light:

- **Drag it onto the object.** It lands on the surface under the cursor: the object's own triangles, or the ground if you miss the object.
- **Double-click it.** It goes half a meter above the selected light, or on top of the object.

Lights that take parameters are added as `LIGHT_PARAM` with sensible values: white, full size, pointing south (a light's front faces south in X-Plane), and 1000 candela for X-Plane 12 lights.

For a light of your own, use **Custom** in **LIGHTS**: a custom sprite (`LIGHT_CUSTOM`, cut from the object's own texture) or a custom spill (`LIGHT_SPILL_CUSTOM`).

> [!NOTE]
> The library comes from your X-Plane installation. If it's empty, set the X-Plane 12 folder in the **X-Plane** menu.

## Selecting, moving and deleting

| To | Do this |
|---|---|
| Select a light | Click its icon, or its row in **LIGHTS**. |
| Clear the selection | Click an empty part of the viewport, or press <kbd>Esc</kbd>. |
| Move it | Drag the gizmo's arrows, planes or center. |
| Delete it | <kbd>Del</kbd>, or **Delete** in **LIGHTS**. |
| Copy it | **Duplicate** in **LIGHTS**: the copy goes half a meter east, selected. |
| Frame the object | <kbd>F</kbd>, or the frame button on the toolbar. |

A light inside an animation group moves with the group. Its position is stored in the group's own space, so moving it with the gizmo moves it where you drag it, and the Lighting Editor works out its position in the group. New lights, including copies, are never put in an animation group.

Old-style lights (`LIGHTS` rows that point into the object's light table) are shown greyed out. They can't be moved, edited or deleted here.

### Lights in several LODs

Laminar asks for the same lights in every level of detail. X-Plane may draw a light further away than its LOD reaches, and it doesn't draw a repeated light twice. So the Lighting Editor treats a light written identically into several LODs as one light: moving, editing or deleting it changes every copy. A new light is written into every LOD of the object.

## Light properties

**LIGHT PROPERTIES** shows the selected light:

| Row | What it is |
|---|---|
| **Command** | `LIGHT_NAMED`, `LIGHT_PARAM`, `LIGHT_CUSTOM` or `LIGHT_SPILL_CUSTOM`. |
| **Name** | The `lights.txt` light. Choosing another one switches between `LIGHT_NAMED` and `LIGHT_PARAM` as that light needs, with its own default parameters. |
| **Position** | Meters in the object: +X east, +Y up, +Z south (in the animation group's space for a light inside one). |
| **Color** | `R G B` (and `A`, a dimmer), as one color. Values above 1 brighten the light. |
| **Direction** | `DX DY DZ`. **Normalize** makes it one meter long. Older lights use a longer direction to sharpen their beam. |
| **WIDTH** | For an X-Plane 12 light, the beam's width; the tooltip gives the cone's angle. |
| **INTENSITY** | Candela. The `cd` stays in the file. |
| Other parameters | By the names `lights.txt` gives them. |

Under **WHAT IT DRAWS** you see the light's sprite from the lights texture, how many sprites and spill lights it makes, how far its spill reaches, its cone, and its intensity. *Nothing* means the name isn't in your `lights.txt`, or its parameters don't add up.

## Undo

<kbd>Ctrl+Z</kbd> and <kbd>Ctrl+Y</kbd>, and **Edit › Undo** and **Redo**, undo and redo light edits while the Lighting Editor is open. A slider drag is one step. This history is separate from your project's. On very large objects the oldest steps are dropped first, so that the history stays within about 256 MB.

## Saving

| Button | What it does |
|---|---|
| **Save** (<kbd>Ctrl+S</kbd>) | Writes the edits into the object. Only for objects in the open project's folder. |
| **Save as Variant** | Writes the object with these lights under a new name. The original stays as it was. |

Saving changes only the object's light lines. Every other line, its spacing and its line endings stay exactly as they were. If the file has changed on disk since you opened it, Save refuses rather than overwrite those changes: open it again.

After a **Save**, every placement of the object in your project shows the new lights when you leave the Lighting Editor.

### Variants

Where a variant goes depends on whose object it is:

| Object | Variant |
|---|---|
| One of your project's own | Next to it. It uses the same textures. |
| Anyone else's: X-Plane's library, Global Scenery, another pack, a third-party library | Into your project's `objects` folder, with every texture it uses copied beside it. That way the variant ships with your scenery. |
| No project open | Into a folder you choose, with its textures copied there. |

If you opened the object with **Edit Lights**, the dialog offers **Use the variant for this placement**, ticked. When you leave the Lighting Editor, that object in your project switches to the variant. It's one step you can undo.

After saving a variant, you go on editing the variant.

## Leaving

If there are edits you haven't saved, the Lighting Editor asks first: **Save and leave**, **Save as Variant…**, **Discard and leave** or **Cancel**.

It also asks before your unsaved edits would be lost another way:

- Opening another object (**Open Object…**, dropping one from the library, **Edit Lights**): **Save and open**, **Save as Variant…**, **Discard and open** or **Cancel**.
- Quitting the editor (**File › Exit**, the window's close button, <kbd>Alt+F4</kbd>): **Save and quit**, **Save as Variant…**, **Discard and quit** or **Cancel**. After that, **File › Exit** asks about your project's unsaved changes too, as it always does.
- **Download and Install** (a new version) waits until the light edits are saved or discarded.

**Save as Variant…** saves the variant and keeps you in the Lighting Editor. Then do what you were doing again.

## Preferences

**Edit › Preferences › Interface › Lighting Editor**:

| Setting | Effect |
|---|---|
| **Light icons** | **Scale with zoom**: the icon is a size in meters, small from far away. **Fixed size on screen**: it keeps its size in pixels. |
| **Icon size** | The icon's radius, in meters or pixels. |
