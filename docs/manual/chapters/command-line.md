# Command-line options

`SceneryEditorX.exe` accepts options that open things at startup, set the environment, and help with testing and troubleshooting. Most people never need them; they're useful for shortcuts, scripts, and reporting a problem precisely.

Options start with two dashes. Those that take a value expect it as the next argument; quote values that contain spaces:

```bat
SceneryEditorX.exe --project "D:\Scenery\KSEA Seattle\KSEA Seattle.edX" --env-time 18:30
```

## Opening things

| Option | Effect |
|---|---|
| `--project <file>` | Opens a project (`.edX`, `.sex` or `earth.wed.xml`). This is what double-clicking a project file runs. A relative path is relative to the folder the editor was started from. |
| `--xp-airport <id>` | Opens an airport from the airport index by its ID, for example `--xp-airport KSEA`. |
| `--xp-airport-camera x,y,z,yaw,pitch` | After the airport (or project airport) opens, puts the camera here: meters from the airport's center (+X east, +Y up, +Z south), then heading and pitch in degrees. The center is the middle of the area the camera frames, not the datum that **PROPERTIES** positions are measured from. To look at a known spot, use its latitude and longitude in an `--env-scenario` file instead. |
| `--sign-kit <folder>` | Draws the signs of the airport `--xp-airport` opens with the [sign kit](sign-kits.md) in this folder (the folder holding its `signkit.json`), as if it were the airport's default kit. A preview for checking a kit and for captures: nothing is written to the airport, its pack or a project, and other airports you open draw X-Plane's signs. A relative path is relative to the folder the editor was started from. |
| `--select-sign <n>` | Once the first airport (or project airport) is built, selects its sign *n* (counted from 1, as the PROJECT panel's validation numbers signs), so **PROPERTIES** shows it; `0` selects the airport itself. A capture aid. |
| `--xp-gateway <scenery id>` | Downloads and installs a Scenery Gateway submission by its scenery ID. |
| `--xp-package-root <folder>` | Where `--xp-gateway` installs the pack. |
| `--xp-object <file.obj>` | Places an X-Plane object file in the scene (repeat for several). |
| `--xp-asset <virtual path>` | Places a library asset by its virtual path, for example `--xp-asset lib/airport/Ramp_Equipment/Fuel_Truck.obj`, once the library scan finishes. |
| `--xp-position x,y,z` | Where `--xp-object` / `--xp-asset` place things, in meters (+X east, +Y up, +Z south). |
| `--sign-editor "<text>"` | Opens the [SIGN EDITOR](sign-editor.md) with this sign text (X-Plane's sign syntax, for example `{@Y}A{@L}22{^r}`) as its working sign, and brings its tab to the front unless `--focus-panel` is given. For captures and checks. |
| `--sign-editor-float <width>` | Floats the SIGN EDITOR as a window this many pixels wide, centered in the editor window. A capture aid for looking at the wide and compact layouts. |
| `--project-float <width>` | Floats the **PROJECT** panel this many pixels wide and nearly as tall as the editor window, centered, and brings it to the front. A capture aid for its sections (**SIGN KITS** and the rest) when its dock is short; the floating panel isn't saved in the layout, so the next start finds it docked as before. |
| `--lighting-editor <file.obj>` | Opens the [Lighting Editor](lighting-editor.md) on an object file. |
| `--traffic-overlay <0\|1>` | Draws the open airport's [traffic setup](airport-traffic.md) over the viewport from the start (`1`), or not (`0`). |
| `--traffic-problem <n>` | Picks the *n*th problem (from 1) the [TRAFFIC](airport-traffic.md) panel lists once the airport is open: shows, selects and frames it. |
| `--traffic-route "<ramp start>,<runway end>[,in]"` | Tests the taxi route from a ramp start to a runway end once the airport is open, for example `--traffic-route "Gate A1,22R"`; `,in` tests the way in after landing. The result is logged, and drawn with `--traffic-overlay 1`. |
| `--terrain-overlay <names>` | Switches on [terrain overlays](terrain-editing.md) from the start, separated by commas: `outlines`, `contours`, `wireframe`, `elevation`, `slope`, `water`, `changes`, `classes` and `before` (the terrain before the edits). All of them but the outlines are in the picture `--capture-png` saves, too. |
| `--viewport2` | Opens VIEWPORT 2 at startup. |
| `--traffic-time <seconds>` | Moves the [traffic run](airport-traffic.md#watching-traffic-move) to a time once the airport is open, and leaves it paused there. |
| `--traffic-speed <n>` | Plays the traffic run at a speed (1 to 60), from `--traffic-time` or its start. |
| `--traffic-scenario <arrivals>,<departures>,<seed>` | The traffic an hour (0 to 120 each) and the seed of the run, for example `--traffic-scenario 30,30,7`. |
| `--traffic-wind <degrees>,<knots>` | The magnetic wind the TRAFFIC panel picks a flow for. |
| `--traffic-aircraft <n>` | Picks an aircraft of the run by number, and follows it with the camera. |
| `--traffic-parked <percent>` | How many of the ramp starts have an aircraft on them when the run starts (0 to 100; 50 without it). |
| `--traffic-overflow <wait\|unlisted\|any>` | Where an arrival parks when its [airline's](airport-traffic.md#airlines) ramp starts are full: it waits, takes one for any airline (as without the option), or takes any that fits. |
| `--traffic-airline <code\|all>` | Colors ramp starts and aircraft by airline from the start, and selects the TRAFFIC panel's Airlines tab (add `--focus-panel Traffic` to bring the panel to the front). With a code such as `ual` only that airline's show. |
| `--focus-panel <id>` | Brings a panel's tab to the front: `Properties`, `Outliner`, `Project`, `Airports`, `Traffic`, `Terrain`, `XPlaneLibrary`, `FacadeInspector`, `FacadeEditor`, `SignEditor`, `Environment`, `Assets`, `Console`, `SceneSettings`, `CameraSettings`, `RendererStats`. |
| `--library-search <text>` | Starts the X-PLANE LIBRARY with this search. |
| `--library-grid` | Starts the X-PLANE LIBRARY in thumbnail grid view. |
| `--library-select <virtual path>` | Starts the X-PLANE LIBRARY with this asset selected (for example `lib/airport/Ramp_Equipment/Air_Start_1.obj`), its preview and details showing. |
| `--library-float <width>` | Floats the **X-PLANE LIBRARY** this many pixels wide and nearly as tall as the editor window, centered, and brings it to the front. A capture aid for its narrow, stacked layout; the floating panel isn't saved in the layout, so the next start finds it docked as before. |
| `--welcome` | Shows the first-launch keymap window even if you've already chosen. |
| `--project-hub [recent\|new\|gateway]` | Shows the Project Hub at startup, on the page given (Recent Projects by default), even when other options are given or **Show at startup** is off. |

## Projects and export, without the dialogs

| Option | Effect |
|---|---|
| `--new-airport-project "ICAO;Name;Country;lat;lon;elevation ft[;folder]"` | Creates an airport project (in Custom Scenery unless a folder is given) and opens it. If it already exists, opens it. |
| `--new-scenery-project "Name;lat;lon[;folder]"` | Creates a scenery project. Leave the coordinates empty for a project without a reference point. |
| `--show-dialog new` / `export` | Opens the New Project or Export dialog at startup. |
| `--gateway-clone "<scenery id>[;folder]"` | Downloads a Scenery Gateway submission, clones it into a project folder (in the folder given, else where the last clone went, else `Documents/Scenery Editor X/Projects`) and opens the project. |
| `--export-scenery [folder]` | Exports the opened project as a scenery pack (into its own folder, or the folder given) once it has loaded. A relative folder starts where the command is run. |
| `--export-mesh "<lat>;<lon>;<folder>"` | Writes the terrain X-Plane draws at this place, the whole 1 × 1 degree tile with its forests, roads and beaches, as a custom mesh pack in the folder given (a relative one starts where the command is run). Without a project the tile is a copy of the original, unchanged, that other tools can edit. With one (`--project`), its shown [terrain layers](terrain-editing.md) are applied, and a tile the project wrote there before is replaced, unless another program has changed it since; a project that can't be opened stops the export. When the layers reach into other tiles, the log names them: export each of those to the same folder too. Terrain art the source pack keeps in its own folder is copied along. Files that are there already are never replaced: the export stops if one differs. In a folder directly in Custom Scenery the pack is also listed in `scenery_packs.ini`, below the airports and above the terrain it replaces; X-Plane itself would put a new pack at the top, where a mesh hides the scenery of every airport in the tile. A pack that is listed already stays where it is. The log says what was written, what X-Plane will miss, and which listed pack covers the new one or is hidden by it. |
| `--project-autosave <seconds>` | How often unsaved changes are written to the recovery file (60 by default). |

## Camera

| Option | Effect |
|---|---|
| `--camera-view <view>` | Starts in a view preset: `top`, `bottom`, `front`, `back`, `left` or `right`. |
| `--camera-ortho` | Starts in orthographic projection. |
| `--lock-camera` | Freezes the startup view: the mouse and keys don't move the camera. For captures and comparisons. |
| `--camera-fly <m/s>` | 60 frames after the startup airport or project opens, the camera flies 1 km east of its startup point and then circles it at that radius, at that speed, looking the same way. For measuring what camera movement costs; with `--lock-camera` runs repeat. Combine with `--xp-airport-camera` for a low view. |

## Renderer and environment

### Environment at startup

| Option | Value |
|---|---|
| `--env-date` | `YYYY-MM-DD` (local date) |
| `--env-time` | `HH:MM` local time (`--xp-time <hours>` takes decimal hours) |
| `--env-utc-offset` | Hours, −14 to 14 |
| `--env-latlon` | `lat,lon` in degrees (instead of the airport's location) |
| `--env-visibility` | Meters, 10 to 200000 |
| `--env-rain` | 0 to 1 |
| `--env-snow` | Snow cover, 0 to 1 |
| `--env-friction` | Runway state, 0 (dry) to 15 (heavily snowy and icy) |
| `--env-temperature` | °C, −80 to 60 |
| `--env-season` | `spr`, `sum`, `fal`, `win` or `auto` |
| `--xp-lights-on` | Lights and lit textures on in daylight |

Without these options the editor starts at 10:00 local time on July 15, in clear weather, and an airport it opens keeps 10:00 local time (see [When the editor starts](environment.md#when-the-editor-starts)). `--env-date`, `--env-time`, `--xp-time` or `--env-utc-offset` fixes the clock instead: the time stays as given when an airport opens, and the UTC offset stays 0 unless `--env-utc-offset` sets it.

### Comparison scenarios

| Option | Effect |
|---|---|
| `--env-scenario <file.json>` | Loads a parity scenario: a camera view, a time and the weather, in the format the X-Plane reference probe writes. |
| `--env-scenario-index <n or name>` | Which scenario in the file (the first by default). |
| `--reference-image <file.png>` | Loads a reference screenshot into the viewport's REFERENCE overlay. |
| `--reference-view <mode>` | `split`, `difference`, `flicker` or `off`. |
| `--capture-png <file.png>` | Saves the viewport's image to a PNG once the scene has settled, then quits. |
| `--capture-after-frames <n>` | How many frames to wait before capturing. |

### Renderer switches

| Option | Effect |
|---|---|
| `--no-<feature>` / `--with-<feature>` | Turns one X-Plane 12 emulation pass off or on: `atmosphere`, `aerial-perspective`, `env-probes`, `cloud-shadows`, `csm`, `ao`, `tiled-lights`, `auto-exposure`, `exposure-fusion`, `bloom`, `tonemap`, `fxaa`, `sss`. |
| `--all-features-off` | Every switchable pass off. |
| `--ao-quality <0–4>` | The ambient occlusion quality level (0 off … 4 highest). The saved quality isn't used or changed. |
| `--aniso <1, 2, 4, 8 or 16>` | The anisotropic filtering level (1 off … 16 highest). The saved quality isn't used or changed. |
| `--ao-gtao` | The older GTAO ambient occlusion instead of CACAO, for comparison. |
| `--debug-view <n or name>` | Starts with a RENDERER debug view (albedo, normals…). |
| `--no-gpu-scene` | Draws without the GPU-driven scene (one draw call per object), for comparison. |
| `--no-gpu-occlusion` | GPU-driven scene without occlusion culling. |
| `--full-shaders` | Compiles every shader at startup instead of on first use. |
| `--recompile-shaders` | Ignores the compiled-shader cache. |
| `--clear-cache` | Clears the editor's temporary cache at startup. |

## Diagnostics

| Option | Effect |
|---|---|
| `--check-vulkan` | Checks Vulkan the way the renderer will and exits without opening a window. Exit codes below. |
| `--no-update-check` | No update check at startup (Help › Check for Updates… still works). Runs started with other options don't check either, apart from `--project`. |
| `--check-updates` | Checks for updates a few seconds after startup, even with other options and whatever the preferences say, and opens **Software Update** with the answer. |
| `--update-url <url>` | Reads the newest release from this address instead of GitHub (developers). A test server on this computer (`127.0.0.1` or `[::1]`; not the name `localhost`) may use plain `http` and serve its own downloads; any other address must use `https`, and downloads still come only from the project's GitHub releases. |
| `--update-download` | With `--check-updates`: downloads the update the check finds and checks its SHA-256, as **Download and Install** does, without installing it (developers). |
| `--perf-log` | Writes frame timings to the log every two seconds. |
| `--verbose` | More detail in the log. |
| `--renderdoc` | Loads RenderDoc's capture library at startup (developers; RenderDoc must be installed). |
| `--tools-selftest` | Runs the editor's automated viewport tool tests on the open airport or project and logs PASS / FAIL. For developers: it edits the scene (and undoes its edits). |
| `--sign-selftest` | Runs the SIGN EDITOR's automated tests on the open airport: placing a sign, **Update selected sign** and undo, then signs drawn with a sign kit (the airport's default kit, else a made-up one) and their **Sign kit** and **Padding** edits, with the edits undone afterwards. With a saved project open (`--project`), it also imports a made-up sign kit into the project (linked, then copied into its folder) the way **SIGN KITS** does, and undoes that. Logs PASS / FAIL and a summary. For developers. |
| `--traffic-selftest` | Runs the [traffic simulation](airport-traffic.md#watching-traffic-move)'s automated tests on the open airport: a run is played, an aircraft clicked and followed, a ramp start moved while aircraft move, and the run taken back in time, with the edit undone afterwards; then one airline shown alone, the airlines of one of its ramp starts changed and the ramp start deleted, with both undone, and its traffic turned off. Logs PASS / FAIL and a summary. Part of `--tools-selftest` too. For developers. |
| `--terrain-selftest` | Runs the TERRAIN panel's automated tests on the open project (areas drawn and reshaped, layers, undo, overlays, the readout), and logs PASS / FAIL and a summary. For developers: it undoes its own edits, but a run that fails can leave some of them, so use a new project. With an airport in the project it also checks that the airport follows the ground. |
| `--terrain-showcase` | Adds an edit area with raised ground to the open project and frames it, for pictures. For developers. |
| `--lighting-selftest` | Runs the Lighting Editor's automated tests on an object it writes to a temporary folder, and logs PASS / FAIL and a summary. With `--project`, it also checks that the project comes through untouched. For developers. |

### Vulkan check exit codes

| Code | Meaning |
|---|---|
| `0` | Ready: a Vulkan 1.3 runtime and driver |
| `2` | No Vulkan runtime (`vulkan-1.dll`), or a damaged one |
| `3` | The Vulkan runtime is older than 1.3 |
| `4` | No graphics driver offers Vulkan |
| `5` | The driver offers Vulkan older than 1.3 |
| `6` | The graphics card offers Vulkan 1.3 but draws to fewer than the 8 colour targets at once the editor needs |

```bat
SceneryEditorX.exe --check-vulkan
echo %ERRORLEVEL%
```
