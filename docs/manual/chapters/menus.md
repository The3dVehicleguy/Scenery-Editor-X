# Menu reference

Every item in the menu bar, in order. Items that need something (an open project, a selection) are greyed out until it's there. The same menus open at the cursor when you hold <kbd>Space</kbd> over the viewport.

## File

| Item | Shortcut | What it does |
|---|---|---|
| Project Hub… | <kbd>Ctrl+Shift+O</kbd> | Recent projects, a new project, or a Scenery Gateway airport cloned into a folder of your own. [The Project Hub](projects.md#the-project-hub) |
| Clone Gateway Airport… | | Opens the Project Hub on **Clone from Gateway**. [Cloning](projects.md#cloning-an-airport-from-the-scenery-gateway) |
| New Project… | <kbd>Ctrl+N</kbd> | A new scenery, airport or library project, created in Custom Scenery or a folder you choose. [Projects](projects.md#kinds-of-project) |
| New Airport in Project… | | Adds a new airport (ICAO code, name, reference point) to the open project. |
| Open Project… | <kbd>Ctrl+O</kbd> | Opens a `.edX`, `.sex` or `earth.wed.xml` project. |
| Open Recent › | | The projects you opened last. |
| Save Project | <kbd>Ctrl+S</kbd> | Saves the project, its airport edits included. |
| Save Project As… | <kbd>Ctrl+Shift+S</kbd> | Saves a copy as `.edX`, `.sex` or `earth.wed.xml` and continues with it. |
| Close Project | | Closes the project, asking about unsaved changes. |
| Export Scenery Pack… | <kbd>Ctrl+E</kbd> | Writes `Earth nav data/apt.dat`, the DSF tiles and the pack's art. [Exporting](import-export.md#exporting-a-scenery-pack) |
| Export Again | <kbd>Ctrl+Shift+E</kbd> | Exports with the last settings, without the dialog. |
| Import › WorldEditor Project (earth.wed.xml)… | | Imports a WorldEditor project as a new project. |
| Import › Airports (apt.dat)… | | Adds an `apt.dat` file's airports to the project. |
| Import › Library (library.txt)… | | Reads a `library.txt` into the project's library. |
| Export › X-Plane Scenery Pack… | <kbd>Ctrl+E</kbd> | Same as Export Scenery Pack…. |
| Export › WorldEditor Project (earth.wed.xml)… | | Writes the project for WorldEditor. |
| Export › Airports (apt.dat)… | | Writes the project's airports to an `apt.dat`. |
| Export › Library (library.txt)… | | Writes the project's `library.txt`. |
| Export › Binary Copy (.sex)… | | Writes a binary copy of the project. |
| Show Project Folder | | Opens the project's folder in Explorer. |
| Exit | <kbd>Alt+F4</kbd> | Quits, asking about unsaved changes. |

## Edit

| Item | Shortcut | What it does |
|---|---|---|
| Undo *step* | <kbd>Ctrl+Z</kbd> | Undoes the named step. |
| Redo *step* | <kbd>Ctrl+Y</kbd> | Redoes the named step. |
| Delete | <kbd>Del</kbd> | Removes the selection. |
| Duplicate | <kbd>Ctrl+D</kbd> | Copies the selected project items 3 m south-east. |
| Deselect | <kbd>Esc</kbd> | Clears the selection. |
| Frame Selection | <kbd>F</kbd> | Moves the camera so the whole selection fills the view. |
| Hide Selected | <kbd>H</kbd> (Maya: <kbd>Ctrl+H</kbd>) | Hides the selection in the view; it is still exported. |
| Hide Unselected | <kbd>Shift+H</kbd> (Maya: <kbd>Alt+H</kbd>) | Hides everything but the selection, the ground under it and the lights. |
| Show All | <kbd>Alt+H</kbd> (Maya: <kbd>Ctrl+Shift+H</kbd>) | Shows everything hidden in the view. |
| Isolate Selection | <kbd>Numpad /</kbd> or <kbd>Alt+Q</kbd> (Maya: also <kbd>Shift+I</kbd>) | Shows only the selection over the ground, until you press it again. |
| Lock / Unlock | | Locked things are drawn but can't be picked in the viewport, moved or edited. |
| Unlock All | | Unlocks everything locked. |
| Exclude from Export | | The selected project items stay in the project but aren't drawn or exported (WorldEditor's hidden items). |
| Include All in Export | | Draws and exports every project item excluded from export. |
| Select, Move, Rotate, Scale, Nodes, Facade | <kbd>Q</kbd> <kbd>W</kbd> <kbd>E</kbd> <kbd>R</kbd> <kbd>V</kbd> <kbd>B</kbd> | Picks the tool. |
| Preferences… | | Navigation keymap and camera options; the tool shortcuts. |

## Scene

| Item | What it does |
|---|---|
| Add Empty Entity | Adds an empty entity to the scene (shown in the OUTLINER). |
| Hide Selected, Hide Unselected, Show All, Isolate Selection, Lock / Unlock, Unlock All | As in the Edit menu. See [Hiding, isolating and locking](selecting-and-editing.md#hiding-isolating-and-locking). |

## X-Plane

| Item | Shortcut | What it does |
|---|---|---|
| Import Object (.obj)… | | Places X-Plane object files from disk in the scene. |
| Airports | | Shows the AIRPORTS panel. |
| Open Airport (apt.dat)… | | Opens an airport file from anywhere. |
| Save Airport | <kbd>Ctrl+S</kbd> | Saves the open airport's `apt.dat` (when no project is open). |
| Save Airport As… | <kbd>Ctrl+Shift+S</kbd> | Saves the airport into another scenery pack. |
| Frame Airport | | Frames the open airport. |
| Close Airport | | Unloads the open airport. |
| Rescan Airports | | Indexes the install's `apt.dat` files again. |
| Library Browser | | Shows the X-PLANE LIBRARY panel. |
| Set X-Plane 12 Folder… | | Chooses the X-Plane folder. |
| Track Library Folder… | | Adds a library folder outside X-Plane to the scan. |
| Rescan Libraries | | Reads every library again. |

The menu ends with the X-Plane folder in use, or what's wrong with it.

## Facade

| Item | Shortcut | What it does |
|---|---|---|
| New Building Facade… | | A type 1 facade from a texture, in the FACADE EDITOR. |
| New Sidewalk / Curb Facade | | A type 2 ground facade from a cross-section. |
| Edit Facade | | The selected facade in the FACADE EDITOR (a copy, for library facades). |
| Facade Editor | | Shows the FACADE EDITOR. |
| Facade Tool | <kbd>B</kbd> | Draw facades and edit their walls. |
| Draw Polygon / Rectangle / Circle / Line | <kbd>1</kbd> – <kbd>4</kbd> | Draw a new facade in that mode with the armed facade. |
| Library › | | Arm a facade from the library, grouped by folder (`airport`, `g10`…). |
| Recent › | | Arm a facade you used recently. |
| Wall Type › | | Set the wall type of the picked walls (or every wall) of the selected facades. |
| Height › | | Set the selected facades' height. |
| Replace With › | | Another facade from the same library folder; walls keep their types by name. |
| Pick Walls | | On: walls are built with the types set here. Off: X-Plane picks them by its rules. |
| Make Picked Wall the Front | | The picked wall becomes wall 1. |
| Subdivide Curved Walls | | Cuts curved walls into straight 0.5–0.8 m pieces (the 3D sidewalk recipe). |
| Square Corners | | Turns nearly square corners into right angles. |
| Reverse Direction | | Walls face the other way. |
| Draw With This Facade | | Arms the selected facade in the facade tool. |
| Inspect Facade | | Opens it in the FACADES inspector. |
| Wall Labels | | Numbers, types and lengths of the selected facades' walls, in the viewport. |
| Reload Facades | | Reads the project's facades and other art again after editing them on disk. |

## Plugins

| Item | What it does |
|---|---|
| Lighting Editor | Enters (or leaves) the Lighting Editor workspace. See [Editing an object's lights](lighting-editor.md). |
| Open Object… | Opens an `.obj` in the Lighting Editor. |
| Edit Lights | Opens the selected X-Plane object in the Lighting Editor. |

## Window

| Item | What it does |
|---|---|
| New Viewport | Opens VIEWPORT 2: its own camera, a top view to start with. |
| *each panel* | Shows or hides it. |
| Reset Layout | Puts every panel back in the default layout, with one viewport (VIEWPORT 2 closes). |
| Dear ImGui › Metrics / Debugger, Style Editor, Demo Window | The interface library's own tools (for developers). |

## Viewport

| Item | Shortcut | What it does |
|---|---|---|
| Orbit Navigation | | The camera turns around a pivot. |
| Fly Navigation | | The camera turns in place and flies. |
| Perspective / Orthographic | <kbd>Numpad 5</kbd> | Projection. |
| Top, Bottom | <kbd>Numpad 7</kbd>, <kbd>Ctrl+Numpad 7</kbd> | View presets. |
| Front, Back | <kbd>Numpad 1</kbd>, <kbd>Ctrl+Numpad 1</kbd> | |
| Right, Left | <kbd>Numpad 3</kbd>, <kbd>Ctrl+Numpad 3</kbd> | |
| Frame Selection | <kbd>F</kbd>, <kbd>Numpad .</kbd> | |
| Frame All | <kbd>Home</kbd> | |
| Reset Camera | | Back to the startup view. |
| Navigation Keymap… | | Opens the preferences' Navigation tab. |

## Help

| Item | What it does |
|---|---|
| About Scenery Editor X | The version and build configuration, the license, and the Dear ImGui version. Quote the version when you report a problem. **Check for Updates…** in it does the same as the menu item. |
| Update *version* Available… | Only when a newer release was found: opens **Software Update** on it. |
| Check for Updates… | Asks GitHub for the newest release now and shows the answer in **Software Update**, a version you skipped included. See [Updating from the editor](installing.md#updating-from-the-editor). |
| Choose a Navigation Keymap… | The first-launch keymap window. |
| Controls & Shortcuts… | The preferences, with the bindings for your keymap and the tool shortcuts. |
