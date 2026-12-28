# Changelog

Notable changes to Scenery Editor X, newest first. It starts after 0.2.63.564; earlier changes are in the pull request
descriptions and the git history. Versions are `SEDX_VERSION_STRING` in `source/resource.h`, which goes up with every
change set (so running builds can be told apart), not only at a release: entries in one section can name different
versions.

## Unreleased

### Added

- **Airport traffic flies for the airlines of your gates** (0.2.280.781, the third part of #145). Aircraft in a run come
  from the airlines the ramp starts list, as often as each has ramp starts, with callsigns such as UAL184 and the
  library's liveries. They park at a free ramp start that lists their airline and takes them. When those are full they
  wait, take one for any airline or take any that fits, whichever you choose, and the panel lists who parked elsewhere,
  when and why. Runs start with aircraft parked at half of the ramp starts, a share you can change. The TRAFFIC panel's new
  **Airlines** tab lists each airline's ramp starts, share of the traffic, taken gates, arrivals, departures and average
  wait, and changes how much and what it flies. The viewport can color ramp starts and aircraft by airline, label the
  gates with their codes, and show one airline alone. New checks find airline codes that aren't lowercase ICAO codes,
  aren't known or are listed twice, airlines at ramp starts without an operation type, and airlines that can't get to
  their ramp starts or have none for their aircraft. X-Plane documents neither how it fills gates at the start nor what
  it does when an airline's are full, so those are estimates, and the panel says so. New options `--traffic-parked`,
  `--traffic-overflow` and `--traffic-airline`. For developers: `xplane/xp_airlines.*` (std-only, tag `[airlines]`);
  `--traffic-selftest` covers the airline view, an edited and a deleted gate, and an airline's share.
- **Airport traffic plays: aircraft land, taxi, park, push back and take off** (0.2.279.780, the second part of #145).
  The TRAFFIC panel's new **Simulation** tab has Play, Pause, Step, Reset, speeds from 1x to 60x and a timeline to drag.
  Aircraft use the runways of the flow the weather picks (or one you choose), the taxi routes for their size, one-way
  lines, active zones and the ramp starts that take them, and the list says what each is doing and what it waits for.
  A click in the list or the viewport picks one: its way ahead is drawn, F frames it, and the camera can follow it. They
  are X-Plane library models, or flat shapes where there is none, and never part of the scenery. The same airport,
  traffic, weather and seed run the same way on Windows, Linux and macOS. Edits and undo work while it plays: aircraft
  find their way again from where they are. Aircraft that block each other for minutes are listed under **STUCK
  AIRCRAFT**. What `apt.dat`'s documentation leaves open (runway exits, pushback directions, speeds and spacing) is
  estimated, and the panel says so. New options `--traffic-time`, `--traffic-speed`, `--traffic-scenario`,
  `--traffic-wind` and `--traffic-aircraft`. For developers: `xplane/xp_traffic_path.*`, `xp_traffic_sim.*` and
  `xp_traffic_timeline.*` (std-only, tag `[traffic]`), `Editor/core/traffic_player.*` and `traffic_models.*`; perf scope
  `Main: traffic run`; `--traffic-selftest` plays a run, clicks an aircraft and edits the airport under it.
- **Terrain edit areas, layers and overlays** (0.2.278.779, the second part of #146). The new **TERRAIN** panel changes
  X-Plane 12's ground: draw an edit area in the viewport (or take a square around a place, or a whole tile), and the
  editor loads the terrain there, in scenery projects without an airport too. Inside it the ground can be raised,
  lowered or leveled, with a blend along the outline. The changes are kept in the project as layers on top of the tile
  X-Plane draws, custom meshes included, which can be hidden, locked, renamed, reordered and removed; everything undoes.
  Objects, trees, roads, pavement and lights follow the ground at once, and water and its shore keep their level. The
  project notes the tile the edits were made on: when X-Plane or a scenery pack brings another one, the panel says so
  and applies the layers to it. The viewport can show contour lines, a wireframe, colors for elevation, slope, water
  depth, land classes and the layers' changes, and the terrain before the edits; the panel reads out the elevation,
  slope, land class and tile under the cursor. **MESH PACK** writes the edited tiles as a scenery pack for X-Plane and
  replaces only tiles the same project wrote before and nothing has changed since; a tile the edits are gone from gets
  its own ground back. Neighboring tiles still meet where one of them has the shore. `--export-mesh` does the same for
  one tile with `--project`. New manual chapter,
  *Editing the terrain*. The default panel layout has the new tab, so docked panels go back to their default places
  once. An older editor that saves such a project drops its terrain edits. For developers:
  `xplane/xp_terrain_edit.*`, `xp_terrain_shift.*`, `renderer/terrain_overlay.h`, `Editor/core/editor_terrain.*`,
  `terrain_overlay_view.*`, `Editor/panels/terrain_panel.*`, `--terrain-selftest`; edit areas in `.edX` and `.sex`.
- **A tile's terrain as a custom mesh pack** (0.2.276.777, #146). The first step toward editing X-Plane 12's landscape:
  the editor can now write a base mesh, not only read one. `--export-mesh "<lat>;<lon>;<folder>"` finds the terrain
  X-Plane draws for a 1 x 1 degree tile and writes the whole tile, with its forests, beaches, roads, objects, raster
  layers and properties, as a scenery pack of its own, together with any terrain art the source pack keeps in its own
  folder. An unedited tile comes out the same: 436 tiles (Global Scenery and custom meshes) read back with every
  terrain corner bit for bit where it was. The export reads its own tile back and compares it before anything is
  written, never replaces a file that is there already, and takes back what it wrote when it fails. In Custom Scenery
  the pack is listed in `scenery_packs.ini` below the airports and above the terrain it replaces. The written tile isn't
  compressed, so it is several times the size of a Global Scenery one. For developers: `WriteDsf` writes terrain patches
  and rasters and puts points back on the scales of the file they came from (`DsfFile::poolScales`); new terrain corners
  are kept within about half an inch (13 mm) in place and a quarter inch (6 mm) in height, and corners at one place always stay
  together; a DSF read in part says so (`DsfFile::leftOut`) and isn't written; `FindDsfDifference` compares two DSFs;
  `project/mesh_pack.*`, `project/pack_art.*`, `xplane/xp_base_mesh.*`.
- **Airport traffic checks, taxi route test and overlay** (0.2.255.756, the first part of #145). The new **TRAFFIC**
  panel, docked next to AIRPORTS, finds what keeps X-Plane 12's AI aircraft and ground trucks from using the open
  airport: taxi lines cut off from the rest, ending nowhere or crossing without a node, runways without a taxi line or a
  way to the ramp, missing or misplaced active zones, ramp starts that can't reach a runway, block a taxi line or have
  no room to push back, taxiways too narrow for the aircraft parked on them, winds and weather no flow takes, and truck
  parking without a route. A click on a problem selects it and goes there; F frames it again. **TAXI ROUTE TEST** finds
  the way between a ramp start and a runway for an aircraft size, with its length, taxiways and the runways it holds
  short of. **TRAFFIC FLOW** shows the flow X-Plane picks for a wind, ceiling, visibility and time. The viewport can
  draw it all: taxi lines colored by aircraft size, active zones, truck routes, the tested route and problem markers.
  Nothing moves yet. New options `--traffic-overlay`, `--traffic-route` and `--traffic-problem`, and a manual chapter,
  *Checking airport traffic*. The default panel layout has the new tab, so docked panels go back to their default places
  once. For developers: `xplane/xp_taxi_graph.*`, `xp_traffic_flow.*` and `xp_traffic_checks.*` (std-only,
  `XPlaneFormatTests` tag `[traffic]`), `Editor/core/editor_traffic.*` and `traffic_overlay.*`,
  `Editor/panels/traffic_panel.*`; perf scope `Main: traffic overlay`.

### Changed

- **Edits to a ramp start in PROPERTIES can be undone** (0.2.280.781): its name, place, type, aircraft, size, operation
  type and airlines, one step for each field. So can **Delete** there, for a ramp start and every other airport row.
- **A damaged project file can't end the editor** (0.2.278.779): a number no type holds, or more data than there is
  memory for, is reported like any other error.
- **Running out of memory while scenery loads can't end the editor** (0.2.278.779, #198): a texture or terrain tile
  that doesn't fit is left out, with a line in the log. When the ground itself doesn't fit while it is loaded or edited,
  it is taken out whole and loaded once more; if that fails too, the airport stands on flat ground until another edit,
  **Reload** in the **TERRAIN** panel or less of the tile's scenery (the RENDERER panel's switches) loads it again. Nothing half-loaded stays behind in the scene, in the project
  or in graphics memory.
- **Finding the terrain X-Plane draws for a tile takes milliseconds** (0.2.278.779) instead of up to a second: only the
  start of each candidate file is read. Picking the ground in the viewport is 40 to 1,500 times faster, too.
- **macOS 13.3 is the oldest macOS the editor will run on** (0.2.261.762), instead of 13.0. Apple's standard library
  formats decimal numbers only from 13.3, and the editor's log needs that, so it couldn't be compiled for 13.0.
- **SDL is updated to its latest development version** (0.2.253.754), commit 2bde2bbe of 2026-12-24 (3.5.2 preview),
  372 commits after the one of 2026-11-27 used before. SDL opens the editor's windows and reads the mouse, the keyboard
  and the clipboard; this brings its fixes for Windows, X11, Wayland and macOS.

### Fixed

- **Clicking a position or heading in PROPERTIES no longer rounds it** (0.2.280.781). Leaving the field of an airport row
  without typing set the value to the digits it shows. It now keeps the value it had, and text that isn't a number is
  turned down.
- **Ground, pavement and lines no longer flash white** (0.2.278.779) for a moment after a load or an edit. Each new
  material got its place in the renderer's table after the frame's draws had noted it, so its first frame was drawn with
  another material.
- **Switching Base terrain off in the RENDERER panel removes the terrain** (0.2.278.779, #200). It stayed in the scene,
  and the airport was built on it again.
- **Undoing a move leaves an object's altitude right on other ground** (0.2.278.779, #199). With the terrain switched
  off, or shown without its edits, since the move, undo put the object back at its old height in the scene, which
  the project then took for another altitude. An object moved sideways also stands exactly at its altitude over the new
  place, not up to 0.04 in (1 mm) off.
- **An object lifted off the ground stays there** (0.2.278.779, #201). The project kept it on the ground, so the lift was
  gone after saving and opening it again.
- **A dropped object joins the project with the right altitude** (0.2.278.779, #202). It was given its height in the
  scene, the ground's included, until the next check two seconds later, and was saved with that.
- **A compressed terrain tile that fails its checksum is reported** (0.2.278.779) instead of being shown damaged.
- **Scenery pack exports copy all the art their art names** (0.2.276.777). An export now follows decal libraries
  (`.dcl`), decal, weather mask and runway marking rows, particle systems, `.agp` vegetation and names with spaces
  ("TEXTURE my apron.dds"), all of which it left out without a word. In 27,871 installed art files, that is 9,500
  more files found, and none lost.
- **A damaged terrain tile no longer crashes the editor** (0.2.276.777). Opening an airport on a DSF whose point pool
  has no planes read from address zero, and a pool or road chain with a damaged count could ask for gigabytes of
  memory. The first is skipped and named as left out, the others are refused or cut to what the file holds.
- **`--export-scenery` takes a relative folder from where the command is run** (0.2.276.777), as `--project` does, not
  from the editor's own folder; and a folder with a slash at its end is recognized as being in Custom Scenery, so its
  pack is listed in `scenery_packs.ini`.
- **An exported pack is listed as X-Plane lists it** (0.2.276.777, #196). With the X-Plane folder spelled in other
  letters than the pack's (a small drive letter, say), `scenery_packs.ini` got the pack's full path instead of
  `Custom Scenery/<name>/`.
- **Exports copy art whose names differ only in upper and lower case** (0.2.276.777, #197). On Linux, where both can be
  there, only the first of the two was copied.
- **The editor's sources compile with GCC and Clang, as the Linux and macOS builds need** (0.2.261.762). Only MSVC had been
  building the editor, and it takes code the other compilers refuse; on Linux about half of the sources stopped at
  X11's macros. The Linux build no longer needs X11's headers and asks SDL which Vulkan surface to use (Xcb, Xlib or
  Wayland), the log's header describes the computer on Linux and macOS, the Steam search looks in their usual folders,
  and only Windows builds link Windows' libraries. Nothing changes on Windows. The Linux and macOS editors haven't been
  linked or started yet. For developers: `scripts/ci/editor_syntax_check.sh` and the **Editor syntax** workflow check
  every source with g++ on Linux and Apple clang on macOS; xMath compiles with them too;
  `SEDX_VERSION` now has 16 bits for each part, as patch numbers have passed 255.
- **Minimizing the editor no longer hangs it** (0.2.252.753). Once minimized, the editor stopped reading its window's
  events, so it never learned that it was restored or closed: the window couldn't be brought back, it kept a processor
  core busy, and only ending the process helped. It now reads events all the time and sleeps between them while
  minimized. One frame a second still runs, so autosave, an airport that is loading, Scenery Gateway transfers and the
  update check carry on, more slowly. A panel dragged out into its own window keeps working at full speed while the main
  window is minimized; the 3D view in such a window stands still until the main window is back. Closing the minimized
  editor from the taskbar with unsaved light edits brings the window back, so its question can be seen. For developers:
  `FramePacing::GetEventWait()` (`core/application/frame_pacing.h`, std-only, `EnvironmentTests` tag `[frame-pacing]`),
  `Window::WaitForEvent()`, `Window::BringToFront()`.
- **The render thread's shutdown no longer depends on its caller, and long thread names stay on macOS** (0.2.245.746).
  `RenderThread::Terminate()` now waits for the frame in flight before it sends the last frame: a frame handed over
  while another was still being drawn would have been lost, and the editor would have hung on its way out. The
  editor already waited before stopping the render thread, so this didn't happen; `Terminate()` no longer relies on
  it. macOS leaves a thread unnamed when its name has 64 bytes or more; `Thread` now keeps the first 63 there, cut
  where a UTF-8 character starts, as it keeps 15 on Linux. For developers: `Kick()` must only be called while the
  render thread is Idle (now documented), and `RenderThreadTests.cpp` checks the 63-byte cut.

## 0.2.244.745 - 2026-12-20

### Added

- **Night lighting reaches across the whole airport** (0.2.203.704, #140). At night every spill light of the airport's art now
  lights the pavement and buildings around it, up to 8,192 at a time (those whose pools cover the most of the view
  first), as in X-Plane 12; before, only the 48 nearest the camera did, so a pool of light followed the camera while
  the rest of the apron stayed black under its glowing fixtures. Lights outlive their object's farthest LOD, as the
  OBJ8 specification says X-Plane's do, so runway, taxiway and apron fixtures still shine from the air; a far spill
  whose pool would cover two pixels or less is left out. Each spill light's diffuse light no longer loses the
  Fresnel share of every light drawn before it on the same pixel, which darkened pixels by how many lights they
  looped over. The light pass now works in 16 x 16 pixel tiles: two compute passes find the lights in view and list,
  per tile and per depth slice, the lights that reach it (up to 512 a tile, nearest kept), and each pixel adds only
  its own tile's lights. The RENDERER panel's **Tiled lights** switch (`--no-tiled-lights`) goes back to the 48
  nearest; the **Lights per tile** debug view shows the count per tile. Lights without shadows no longer take shadow
  atlas space, and each new light table goes to the next of four regions of the light buffer
  (`get_light_parameters()`, `light_base` in the frame constants), so a frame still on the GPU never reads a
  table the CPU is rewriting. For developers: `renderer/light_tiles.h` (std-only, `EnvironmentTests` tag `[lights]`),
  `light_tile.slang`, `light_tile_common.slang`; perf counters `spill candidates`, `spill lights lit`,
  `lights global`, `lights tiled`; GPU timing `light tiles`.
- **Light billboards drawn as X-Plane 12 draws them** (0.2.203.704, #140). A photometric light's glow is now three
  sprites of a fixed size on screen (a 3.4 px core, a 96 px glow and a 144 px halo, each fading with its own distance
  exponent and capped against the exposure, measured from X-Plane 12.4.4's `lights/photobb/*` settings), instead of
  one sprite sized in meters that grew into a large blob up close and vanished far away. Lights too faint for the
  exposure shrink and drop out as X-Plane's do (`low_light_cutoff_begin` / `end`). The light atlas is mip-mapped in
  linear light from an sRGB copy, so far sprites no longer darken. For developers: `xp_lights.*`
  `PHOTOMETRIC_BILLBOARD_LAYERS`, `EvaluatePhotometricBillboard`, `GetPhotometricBillboardGain`,
  `BuildLinearLightMips` (`XPlaneFormatTests` `[lights]`).
- **Anisotropic filtering in RENDERER › QUALITY** (0.2.200.701 to 0.2.202.703, #141 part 1). X-Plane 12's Anisotropic Filtering
  setting, 1x to 16x (16x by default, as in X-Plane): pavement and markings stay sharp into the distance at higher
  levels, and 1x is plain trilinear filtering. A change shows at once, with no reload. A GPU that can't filter at the
  chosen level gets its own highest, and the **Texture filtering** read-out says so. The level is kept in
  `editor_settings.cfg` for the next launch. `--aniso <1|2|4|8|16>` and a scenario's `reno/aniso_filter` art control
  set it for one run. A run with a scenario, `--aniso` or `--ao-quality` neither uses nor changes the saved level: it
  starts from X-Plane's 16x and what it asks for. Changing the FSR level
  now also updates the textures' LOD bias at once. Before, the bias was only set at startup.

### Changed

- **The viewport draws faster and uses less graphics memory** (0.2.204.705 to 0.2.227.728, #147). Recording a frame's
  GPU commands took 5 - 16 ms and now takes 1 - 4 ms, so the test views run 14 - 47 % faster in Release (KORD from the
  air by day 48.4 -> 59.9 fps, at night 22.6 -> 31.4; KDEN 29.3 -> 43.1 and 19.2 -> 27.3): a render pass no longer
  ends and reloads its targets when the next pipeline draws into the same ones without clearing them, cull mode and
  index buffer are set only when they change, and each parent's transform is composed once per walk instead of again
  for every draw. The scene-light shadow atlas (256 MiB), which nothing draws into yet, stays 1 x 1, and render targets
  and buffers nothing used are gone: 440 - 535 MiB less VRAM in every view measured. Captures match the previous
  build, except that CPU-instanced 3D trees, drawn up to 4.5 % too narrow depending on their heading, now have their
  true width. The light pass no longer writes past the frame's edge or reads shadows and fog from wrong, unbound or
  stale textures. The **Screen-space shadows** switch now says no pass draws them yet (none ever did). For developers:
  38 dead shader files (about 11,000 lines) and the C++ / Slang code only they used are removed, unused GPU fields kept
  as padding at the same offsets; `CommandList::CanContinueRenderPass`, `Entity::GetMatrix(WorldMatrixCache &)` with
  its slots in `utils/pass_cache.h` (`EnvironmentTests` `[pass-cache]`), `renderer/draw_data_slot.h` (`[draw-data]`);
  the material table is indexed by ordinal (1,820 entries, not 65,536; exact in the g-buffer up to 2,048 materials);
  per-pass `Record: ...` CPU timers, and the GPU timer reports 0 for a pass that didn't run in the frame.

### Fixed

- **The editor no longer hangs now and then as it closes** (0.2.243.744). On the way out the main thread stops
  the render thread and sends it one last frame. If the render thread was between two frames at that moment, it saw
  the stop and left without taking that frame, and the main thread waited for it forever: the editor stopped
  responding and never exited. The render thread now looks for the stop only once it has taken a frame, so it always
  takes the last one. For developers: `Renderer::WaitAndRender` returns whether to keep running, read after the kick, and
  `RenderThreadTests.cpp` holds the render thread between frames while the stop and the last kick arrive.
- **The render thread hand-off builds on Linux and macOS** (0.2.242.743). The lock that keeps the main thread's work
  and the render thread's frames from overlapping (`RenderThread::Wait` / `WaitAndSet` / `Set`) was a Win32 critical
  section and condition variable with no other path, so `core/threading/render_thread.cpp` didn't compile on Linux or
  macOS. It now uses `std::mutex` + `std::condition_variable` on every platform, with the same Idle / Kick / Busy
  states and the same lock release / acquire at every hand-off; on Windows a round trip costs about 0.03 - 0.09
  microseconds more, and frame times don't change. `Thread` names its thread on all three platforms, UTF-8 names
  included (pthread on Linux and macOS; on Windows it is still pinned to logical processor 3, now only where the
  process may run on it), `ThreadSignal` is a standard-library event instead of a Win32 named event, `RenderThread`'s
  running flag and the render thread's id are atomic (the render thread records its id before its first frame), and
  its hand-off state is no longer leaked. For developers: the hand-off is
  `core/threading/render_handoff.h` (standard library only), and `EnvironmentTests` tests it, `Thread` and
  `ThreadSignal` on Linux, macOS and Windows (`RenderThreadTests.cpp`, tag `[render-thread]`).
- **VIEWPORT 2 no longer overwrites what the previous frame is still drawing** (0.2.236.737). With a second viewport
  open, its draw data (each object's position and material) went to the part of the draw-data buffer the frame before,
  still on the GPU, was reading. Whenever the number of objects drawn changed from one frame to the next (the camera
  moving, an edit), either viewport could draw some objects for a frame with another object's position or material.
  Every view now writes its own frame's part of the buffer, VIEWPORT 2 after the main viewport. For developers:
  `Renderer::Tick` chooses the frame's region once, before its first draw call (`DrawDataRegionStart` in
  `renderer/draw_data_slot.h`; std-only, `EnvironmentTests` tag `[draw-data]`).
- **Damaged uncompressed DDS textures no longer crash the editor** (0.2.230.731). A 24- or 32-bit DDS whose header
  gives a color channel all 32 bits of the pixel stopped the editor while its scenery pack loaded (a divide by zero),
  and a channel wider than 24 bits or one whose mask has gaps read the wrong brightness. Such a file now reads each
  channel 0 - 255 like any other, as the asset thumbnails already did. A header claiming more mip levels than the
  image has (more than log2 of its size + 1) is read only down to 1 x 1 pixel. For developers: both DDS readers share
  `xplane/xp_dds_format.h` (`DdsChannelMask`, `ClampDdsMipCount`; std-only, `XPlaneFormatTests` tag `[dds]`).
- **Pavement no longer turns white with the AEP library installed** (0.2.220.721, #156; 0.2.228.729: the texture
  info and the load log now say a converted decal has alpha). With AEP in `Custom Scenery`, KORD's concrete, asphalt
  and unpaved pavement drew almost white. AEP's gray detail decals (`Concrete_Decal` and four others) are one-channel
  PNGs with DXT1 copies beside them; the editor loads the `.dds` in place of the `.png`, as X-Plane does, and DXT1 has
  no alpha, so these decals, which AEP applies only through their alpha, lightened every texel to white. A decal DDS
  without alpha (DXT1 without transparent texels, or uncompressed with every texel opaque) now takes its red as alpha,
  as a one-channel PNG decal's gray already did, and keeps its color. Laminar's default decals that ship as DDS are
  DXT5 with real alpha and draw as before. A converted 4096 x 4096 decal takes 22 MiB instead of 11 (read from its
  PNG it would take 85 MiB, as decals aren't compressed on load). For developers: `TextureLoader::Decode`
  (`GiveDecalRedAsAlpha`) turns DXT1 mips into BC3 with `XPlane::BlockCompress::Bc1ToBc3RedAlpha` (std-only; a
  three-color block's midpoint texels move by 1/6 of the endpoint distance at most), and the BC1 color decoder moves
  from `xp_thumbnail.cpp` to `BlockCompress::DecodeColorBlock` (`XPlaneFormatTests` tag `[texture-compression]`).
- **The X-PLANE LIBRARY fits a narrow side dock** (0.2.222.723, #152). Docked narrow, the Assets tab kept the asset
  list and the details side by side, the list never under 260 px, so the details and preview were squeezed to almost
  nothing, and the install and filter bars ran past the right edge. The details and preview now go under the list
  when the two don't both fit side by side (260 px for the list, 240 px for the details, at 100% UI scale) or the space
  they share is more than 1.5 times taller than wide; drag the border between them to resize, and each layout keeps its
  own split. In either layout the list can no longer squeeze the details out. The preview is at most half the details
  pane's height, so a short pane still shows the asset's name and its action buttons, such as **Place in scene**,
  **Copy path** and **Show file**. Too narrow for one line, the X-Plane folder path and the search box get a line of
  their own, their buttons on the next. Wide panels look as before. `--library-float <width>` floats the panel at that
  width (not saved in the layout) and `--library-select <virtual path>` starts with an asset selected, for captures.
  For developers: the layout rule and the splitter's limits are in `Editor/panels/library_layout.h` (std-only,
  `ProjectFormatTests` tag `[library-layout]`).
- **Orthophoto scenery is drawn in place, not repeated** (0.2.218.719, #149). Terrain whose `.ter` isn't `PROJECTED`
  (Ortho4XP and other orthophoto meshes) had its photo stretched over a kilometer and repeated across the tile, so the
  same piece of photo showed up in a grid. The base texture is now mapped by the DSF patch's own s / t, as X-Plane
  does, clamped at its edges when `BASE_TEX_NOWRAP` so neighboring photos meet without a seam. Water-edge overlay
  patches of such terrain carry two pairs of s / t (the photo's and the `BORDER_TEX` mask's); both are kept now, the
  mask's in a companion vertex the g-buffer's vertex stage reads. Every default X-Plane 12 `.ter` is `PROJECTED`, so
  the default terrain is drawn as before. Those overlay patches also live in DSF point pools of nine planes, which the
  DSF reader refused as corrupt ("Corrupt 16-bit point pool"), so a whole orthophoto tile with water in it was
  dropped and the Global Scenery mesh drawn instead; pools of any plane count are read now.
- **Fly navigation no longer drifts unseen in an orthographic view** (0.2.217.718, #151). In **Fly** navigation W / S
  move the camera along its view, which an orthographic view doesn't show: the picture stood still while the eye kept
  traveling, only the light seemed to move (the sun's shadows follow the eye), and switching back to perspective put
  the camera somewhere else. Fly and orthographic projection now exclude each other: turning on **Fly navigation**
  switches an orthographic view to perspective, and switching to orthographic (menu, toolbar button, Numpad 5, the
  3ds Max keymap's `U`, `--camera-ortho`) returns Fly to **Orbit**; each switch is logged under the `Camera` tag.
  **Orbit** navigation drifted the same way with the right mouse button + W / S or the Up / Down arrows: in an
  orthographic view the part of a key move along the view now zooms instead, and only the rest moves the camera. So
  W / S and Up / Down, which did nothing visible there before, zoom in and out, and Q / E zoom as far as the view
  looks down (fully in a **Top** view, partly in a tilted one). For developers: `ViewportCamera::Controller::SetFly` /
  `SetOrthographic` keep the two flags apart, `Navigate()` treats a rig with both (an older saved one, say) as Orbit,
  and `--tools-selftest` checks both switches and that Up held in an orthographic view zooms without moving the pivot
  along the view.
- **The gizmo-axes button no longer shows an error, and the left tool strip is gone** (0.2.211.712, #150). Clicking
  the viewport toolbar's gizmo-axes button (globe / cube) showed ImGui's "conflicting ID" error every time: a toolbar
  button took its ID from its icon, and with local axes the gizmo button shows the cube, as the projection button
  further along the same toolbar does in perspective. Buttons whose icon changes with their state (gizmo axes and
  projection in the viewport toolbar, VIEWPORT 2's projection, the X-PLANE LIBRARY's grid / list toggle) now keep one
  ID whatever they show. The left tool strip repeated the viewport toolbar's editing tools, orbit / fly, projection and
  framing; the toolbar is now the only place for them, and the docked panels get the strip's column back. Top view is
  still in the toolbar's View menu (and Numpad 7), and the manual now describes these buttons in the viewport toolbar.
  For developers: `EditorUI::StripButton` takes an optional stable `id` (`icon###id`); the `--tools-selftest` step
  `ToolbarIds` moves the mouse along the toolbar with local axes and perspective on and checks ImGui's ID-conflict
  detection at each point (self-test 106 passed, 0 failed; with the stable IDs reverted it fails over the gizmo button).
- **Runway guard lights alternate in pairs** (0.2.203.704, #140). In-pavement hold-short lights and elevated wig-wags
  (`hold_short_y1` / `y2`, `wigwag_y1` / `y2`) flashed all at once; the `wigwag2` lights are now on while the `wigwag`
  ones are off, so neighboring lamps along a hold line take turns, as in X-Plane 12 and at real airports.
- Cloning an airport from the Scenery Gateway no longer warns that the project already exists (0.2.198.699). Once the
  clone was written, the Project Hub checked its folder again, found the one the clone had just made and showed "already
  exists there" until the project opened. The folder a clone made is now its own while its project opens, and the
  Clone button stays off meanwhile.

## 0.2.197.698 - 2026-11-30

### Added

- **Sign kits: your own modular sign art** (0.2.197.698, #116). A project's airport signs can be drawn with a *sign
  kit*, a folder of OBJ pieces and a `signkit.json` manifest, instead of X-Plane's sign atlas (checked against X-Codr's
  AEP taxi signs: the 752 signs AEP-Live generated are laid out and merged piece for piece the same). **PROJECT › SIGN
  KITS** imports a kit (linked where it is or copied into the project), shows the sizes and colours it has, reloads and
  removes it; **PROPERTIES** chooses each airport's default kit and each sign's kit and padding; the SIGN EDITOR
  previews the sign built from the kit's pieces, greys out what the kit can't show and has a **Kit** tab for its own
  glyphs. The viewport draws a kit sign as one merged object on its supports, or as the red invalid-sign marker with the
  reason. **Export Scenery Pack** writes kit signs as generated OBJs in `objects/signs/<kit id>/` placed in the DSF
  tile, not as apt.dat rows; a sign its kit can't show, and every kit sign of an apt.dat written alone, stays X-Plane's
  own sign with a warning, and **VALIDATION** lists them before you export. Projects keep their kits in `.edX` and
  `.sex` (a project without kits saves byte for byte as before); `earth.wed.xml` can't, and the WED export says so.
  `--sign-kit <folder>` previews a kit on any airport. Manual chapter: [Sign kits](docs/manual/chapters/sign-kits.md),
  with the `signkit.json` reference for kit authors. For developers: `xp_sign_kit.*` loads a kit, lays a sign out and
  merges its pieces (std-only, `XPlaneFormatTests`), `xp_obj8_writer.*` writes static OBJ8 objects.
- **SIGN EDITOR** (0.2.189.690, #116). A panel, open by default and docked on the right, that builds an airport sign
  (apt.dat row 20) from X-Plane's own sign art instead of its text syntax. Wide, it has three columns (**SIGN LAYOUT**,
  **GLYPHS** and **SIGN LIBRARY**; the front view; the back view) with the name, size, text and buttons under both
  views; narrow, it stacks one preview (the back as an inset), both face strips and collapsible sections. Each face is a
  flat front elevation labelled with the way it is seen (a sign's heading is that of someone looking at the front).
  Click a face strip and type A-Z, 0-9 and `- . , / * |` (a space types a blank), move with the arrow keys, Home and End,
  switch faces with Tab; click, Shift-click and Ctrl-click glyphs to select them and drag them along the strip
  or onto the other face; click a glyph tile in the **Yellow / Red / Location / Distance / Symbols** tabs (tiles a colour
  can't show are greyed out), or pick a colour to recolour the selection. **SIGN LAYOUT** lists each coloured segment with
  its colour, move left / right and delete, plus **Swap faces** and **Clear face**. A divider X-Plane wouldn't read (at a
  side's end, next to a divider or symbol, between colours) is removed in the same step and the hint line says so. The
  panel has its own undo (Ctrl+Z / Ctrl+Y while it has focus), separate from the scene's, and
  never changes the scene until you press **Place in scene** (click the ground to add the sign, facing the camera; Esc,
  a right click or the button again cancels; one undo step; off while the airport is locked) or **Update selected
  sign** (one undo step; its tooltip names the sign it writes; off for a locked sign and for one that already shows the
  same glyphs and size, so a sign you didn't edit is never respelled). Selecting a sign loads it as one step of the
  panel's undo, so the sign you had is one Ctrl+Z away. The sign being edited is known by what its row holds, so
  deleting or restoring other signs never turns it into another sign. The **SIGN LIBRARY** keeps your signs by name in
  `sign_library.json` in the settings folder, the same in every project: search, kind chips, cards, save or replace by
  name, rename, delete; each change reads the file again first, so editors running side by side keep each other's
  signs; a damaged file is set aside and replaced by an empty library. Without an X-Plane install the glyphs are
  labelled boxes. Custom sign kits come later (**Custom set…** is
  disabled). Manual chapter: [Building airport signs](docs/manual/chapters/sign-editor.md). `--sign-editor "<text>"` opens
  the panel on a sign, `--sign-editor-float <width>` floats it (captures), `--sign-selftest` drives placing, **Update
  selected sign** and undo on the open airport. For developers: `xp_sign.*` gains `WriteSignText`, the edit operations,
  `GetPaletteGlyphs` / `GetGlyphAtlasRect`, `ClassifySign` and `SameSignGlyphs`, `xp_sign_library.*` reads and writes
  the library and applies one change by name (`PutSignLibraryEntry`, `RenameSignLibraryEntry`, `RemoveSignLibraryEntry`),
  and
  `SignPlacement` (`Editor/core/sign_placement.*`) is the viewport side of **Place in scene**; the `xp_sign*` code is std-only
  and covered by `XPlaneFormatTests`.
- **Lighting Editor** (0.2.183.684, #110; review follow-up 0.2.184.685: variant names follow the portable-name rules
  (no `..`, trailing dots or spaces, or Windows device names), and a new light that has no command is refused instead
  of writing blank lines; 0.2.185.686: a new light in a file with no lines is refused instead of being dropped;
  0.2.186.687: a rewritten light line keeps its trailing blanks, and only X-Plane's light commands count as a light's
  line when checking that the file hasn't changed; 0.2.187.688: a variant next to your own object is refused when a
  file of that name exists in any spelling, and the status says when the placement keeps its object). **Plugins › Lighting Editor** opens a workspace for an X-Plane object's
  lights: the scene (your project, airport and terrain) is hidden but stays loaded, and the object stands on a blank
  stage with the grid and a plain lit ground. Every light gets an icon, and the selected one (or every one) shows how far
  its spill reaches and fades, its beam, and its sprite's size. The **LIGHT LIBRARY** lists the lights of your X-Plane 12
  `lights.txt` with their sprites; drag one onto the object to add it where it lands (in every LOD, as Laminar asks). The
  **LIGHTS** and **LIGHT PROPERTIES** panels list and edit them (colors, directions, cone widths, candela intensities by
  their `lights.txt` names), the move gizmo moves them, and the lights can be shown off, on, flashing, or with the
  object's datarefs set by hand. Unsaved edits show through a private copy of the object, drawn exactly as saving would
  write it. **Save** writes only the object's light lines (every other byte, line endings included, stays) and is for the
  open project's own objects; **Save as Variant** writes a copy, into the project's `objects` folder with its textures
  copied for anyone else's art, and can replace the placement it was opened from (one undoable edit). Open it from the
  menu, **Edit Lights** in PROPERTIES, or `--lighting-editor <file.obj>`; the light icon's size is in **Edit ›
  Preferences › Interface**. Leaving puts the panels, scene, camera and lighting back as they were. Before unsaved light
  edits would be lost (leaving, opening another object, **File › Exit**, closing the window, installing an update) it
  asks to save or discard them.
  For developers: `SceneryEditorX/xplane/xp_light_edit.*` (an OBJ's lights as an editable document written back into its
  text) and `xp_light_info.*` (the library and the overlay's shapes) are standard library only and covered by
  `LightEditTests.cpp` in `XPlaneFormatTests`; `ObjectAsset::RequestPrivate` loads an object from text (reusing a donor's
  textures), `SceneObjects::ReplaceAsset` / `ReloadFile` swap and reload placements, `DatarefEnvironment` gains
  `forceLightsOff` / `steadyLights`, and `EditorVisibility::SetStage` hides everything but one root for the session.
  `Application::SetCloseRequestHandler` lets the editor ask before the window closes, and `EditChanges::Publish` draws a
  project object again when an edit (or its undo) gives it another file (`EditorProjects::RefreshObjectItem`).
  `--lighting-selftest` drives the workspace on a temporary object (64 checks; 71 with `--project`).
- **Airport signs** (0.2.149.650; review follow-up 0.2.150.651: validation columns count characters, not bytes, and the
  sign warnings are logged once; 0.2.153.654: merged with dev after the drape lift fix). Taxiway, runway and
  distance-remaining signs (apt.dat row 20) are drawn as real signs instead of a pink arrow: the editor builds each one
  from the sign atlas in your X-Plane 12 install (`Resources/bitmaps/runways/taxi.dds`; nothing of it ships with the
  editor), with its front and back faces, housing and legs, sized by the sign's size code. At dusk and at night the
  glyphs glow from `taxi_LIT.dds`. A sign whose text X-Plane can't read stays a red marker, and the airport's validation
  names the problem and its column (for example `Sign {@Y}A B: Whitespace is not allowed (column 6)`). Without an
  X-Plane 12 install signs keep their markers. Known limit: draped ground art, such as the concrete pads under signs,
  still sits a few centimetres above the terrain (see the drape fix under Fixed) and hides the bottom of a sign's legs.
  For developers: `SceneryEditorX/xplane/xp_sign.*` (standard library only) parses X-Plane's sign text and lays a sign
  out from glyph cells measured in X-Plane 12.4.4's atlas; `SignTests.cpp` in `XPlaneFormatTests` covers the
  specification's examples and errors, and its `[library-sweep]` case parses every sign in the install's Global
  Airports. First part of #116.
- **Jetways** (#120, 0.2.155.656; review follow-up 0.2.157.658: a row with a non-number heading or length parks
  straight and short instead of passing NaN to the object, cached dataref indices are checked against their names,
  and an `[xplane-install]` test checks the 16 objects against X-Plane 12's library; 0.2.161.662: a tunnel length
  outside the size's range is held at its end instead of turning the tunnel inside out; 0.2.164.665: the per-frame
  dataref name check allocates nothing; 0.2.165.666: and runs once per object, not every frame; 0.2.167.668: keyed to a
  generation the object's data gets each time it is filled, not its memory address; 0.2.168.669: the marker and the
  selection bounds use the same held tunnel length as the jetway). At X-Plane 12 airports a jetway was only a flat pink ribbon and arrow on the apron.
  For X-Plane 12, WorldEditor exports a jetway's fixed rotunda as a DSF facade and its moving tunnel and cabin as an
  apt.dat 1500 row, and the editor never drew the row. Each 1500 row now places the library's animated jetway for its
  style and size (`lib/airport/ramp_equipment/jetways/jetway_1s_3t_17-38.obj` and the like), parked as the row says:
  the tunnel stretched to its length, the cabin turned to its heading. Clicking the jetway selects its row. Moving it,
  turning it or editing it in PROPERTIES updates the jetway. Turning a jetway with the Rotate tool now also turns its
  cabin (the cabin heading used to stay where it was). Without X-Plane 12's library the pink marker stays. Custom
  jetway objects (rows 1501 / 1502) aren't drawn yet. For developers: `GetJetwayObjectPath` / `GetJetwayDatarefs` in
  `xplane/xp_apt.*` (tested in `AirportTests.cpp`), `OverlayBuilder::PlaceJetway`, and dataref values a placement holds
  on its own (`SceneObjects::PlaceOptions::datarefs`, as X-Plane gives each jetway its own).
  `SceneAirports::FindLightObjects` / `FindLightSource` are now `FindRowObjects` / `FindRowSource`.

### Fixed

- Runway and blast pad textures run along the runway the whole way (0.2.188.689, #128; 0.2.194.695: merged with
  dev after the SIGN EDITOR). They were turned to `AptRunway::GetHeading()`, the great-circle heading between the
  runway's ends on a spherical earth, while the runway is drawn between its ends as projected with WGS84's arc
  lengths. The two directions differ by a median 0.06 degrees over X-Plane 12's 37,841 land runways of 100 m or
  more (up to ~0.2; ~0.1 on diagonal runways at mid latitudes, as much next to the airport's datum as kilometres
  from it), so the texture's grain wandered across the runway: by the far end of KMSP 4/22 a concrete runway's slab
  joints had moved 6.3 m sideways, 4.7 m on KPVD 5/23, ~1 m on half of all runways. Both textures now take the
  drawn direction, so the joints keep their place from the centerline all along, and the runway light fixtures face
  along it too (a turn of under 0.2 degrees). Nothing else moves: rectangles, blast pads, markings, chevrons, lights
  and rubber are where they were.
  For developers: `GetRunwayAxis` (`xp_apt_geometry.*`, standard library only) gives a land or water runway's axis once:
  both ends projected, the unit direction from end 0 to end 1, its right-hand normal, the length, each end's frame
  (`RunwayEndFrame`) and the drawn heading, with one rule for a zero-length runway (ends under
  `RUNWAY_AXIS_MIN_LENGTH`, 1e-9 m, apart have no direction: north with east on its right, and no blast pads). Every
  runway, blast pad, marking, light and rubber builder lays its geometry along it, and none projects a runway's ends
  itself any more. `GetRunwayCorners`' comment had its sides swapped: corner 0 is end 0's right.
  `XPlaneFormatTests` covers the axis (`AirportTests.cpp`) and the texture alignment on KMSP 4/22 and RJTT 05/23
  (`OverlayTests.cpp`).
- The Lighting Editor refuses a light name or argument that would corrupt the object (0.2.192.693, review of #135).
  `XPlane::ApplyLightEdits` wrote them into the OBJ text unchecked, so a space, a `#`, a line break, a form feed or a
  vertical tab in one (a custom light's dataref typed in LIGHT PROPERTIES, say) split the word, commented out the rest
  of the line or started a command of its own. Every light it writes now needs one word each, or the edit fails with
  the reason in the status line and the object is left as it was.
- The SIGN EDITOR's library keeps what it can't read when it saves (0.2.190.691, review of #135). Editors of every
  version share `sign_library.json`, and a save used to drop entries without a string name and text, fields other
  than name / text / size, the file's other top-level fields and a version above 1, so a newer build's signs could be
  lost the first time an older build saved. `XPlane::SignLibrary` now keeps them as JSON text (`unreadEntries`,
  `other`, `version`, `SignLibraryEntry::other`) and `WriteSignLibrary` writes them back: an entry's own fields
  first, then the others in their order, with unread entries after the signs. 0.2.191.692: a size that isn't a whole
  number from 1 to 5 still shows as 2, but the file's own is written back until the sign is saved with a new size.
  0.2.193.694: a version that isn't a whole number from 1 to `INT_MAX` (a string, a fraction, a huge number) is written
  back as it was instead of as 1.
- Taxiway and runway markings no longer break up into specks where their paint is see-through (0.2.156.657, #122;
  review follow-up 0.2.159.660: the forward pass never reads a drapeless depth not copied this frame, and
  `TerrainTests` checks that draped triangles keep their draw order in their vertex order; 0.2.162.663: a GPU with
  fewer than the g-buffer's 8 colour attachments (`GBUFFER_COLOR_TARGET_COUNT`) is not picked, like one missing a
  required feature, and the drapeless depth is used only by the forward pass of the view that copied it; 0.2.166.667:
  on a PC whose Vulkan 1.3 graphics cards all allow fewer, the editor says so at startup instead of failing, and
  `--check-vulkan` exits 6, which setup now explains; the drapeless depth is copied only when blended drapes are in
  view; 0.2.172.673: merged with dev after the jetways; 0.2.175.676: should a view ever have no fresh drapeless copy,
  its blended drapes fall back to the whole depth with the rank nudge, exactly as before this fix; 0.2.177.678: merged
  with dev after the runway threshold stripes; 0.2.180.681: after the threshold bars and arrows;
  0.2.181.682: after the blast pads).
  At KPVD the yellow lines of a runway hold position (`62_double_hold_wide_b.lin`) and the black-bordered taxiway
  centerlines showed as black with yellow flecks, changing as the camera moved. A blended drape's texels with alpha
  under 0.9 are drawn after lighting, in the forward pass, and were depth-tested against the opaque drapes already
  drawn, so depth decided which showed. A `.lin`'s rows (here the black band and the yellow paint on it) lie in one
  plane in one mesh, so it was a coin toss per pixel, and nudging the blended texels toward the camera would have put
  lines over the taxi routes drawn above them. Drapes now stack in their drape order whatever their depths: the
  g-buffer pass also writes which drape, and which of its triangles, it left on top in each pixel
  (`gbuffer_drape_order`, RG32_UINT: drape rank and the provoking vertex's index, which follows draw order since
  draping gives every triangle vertices of its own), and the forward pass discards a blended drape texel under a
  later one. Blended drapes are depth-tested against the depth before the drapes' (`gbuffer_depth_drapeless`,
  copied before the drape depth pass: terrain and objects), as the g-buffer tests the opaque ones. For developers:
  `renderer_passes.cpp` (`Pass_GBuffer`, `Pass_Drape_Depth`, `Pass_Forward_Transparent`), `gbuffer.slang`,
  `forward_transparent.slang`, `vertex_processing.slang` (`drape_key`, `drape_key_covered`); `CommandList::Copy` now
  copies depth images (it took every image as colour).
- Runway blast pads are drawn like X-Plane 12 draws them (issue #121, 0.2.154.655; review follow-up 0.2.158.659: the
  airport scene's row filter maps the pads' overlay kind to their runway too; 0.2.160.661: a runway's chevron meshes
  share one part; nothing drawn changes in either; 0.2.173.674: merged with dev after the jetways; 0.2.178.679: merged with dev after the runway
  stripe sizes, the chevrons now 1.25 m wide as X-Plane 12 paints them; 0.2.180.681: merged with dev after the
  runway-end markings). A blast pad (the length past a
  runway end in apt.dat's 100 row) used to be a flat light-grey slab with no markings, and the slab ran under the whole
  runway, so hovering it outlined the full runway. Each pad now gets X-Plane 12's own blast pad art for the runway's
  surface (`lib/airport/default_runways/<family>/blastpad*.pol`: the runway's texture, continuing from it) with the
  yellow chevrons on top: 1.25 m stripes (the width X-Plane 12 paints them) at 45 degrees, the point on the centerline toward the runway, the first at the
  runway end and then every 100 ft while it fits. The chevron layout follows FAA AC 150/5340-1 and was checked against
  X-Plane 12 reference shots of KGON, KBTV and KPVD. Like X-Plane's pads they sit in the `shoulders` layer, so taxiway pavement
  that overlaps a pad covers it. Without an X-Plane 12 install a pad is drawn in the runway's flat colour, past its end
  only. For developers: `OverlayKind::BlastPad`, `OverlayBuilder::GetBlastPadLibraryPolygon`, `AppendBlastPadMarkings`
  (`xplane/xp_overlay.*`) and `GetBlastPadCorners` (`xplane/xp_apt_geometry.*`), tested in `OverlayTests.cpp` and
  `AirportTests.cpp`.
- Runway ends with pavement before their threshold now get the markings X-Plane 12 paints there (0.2.170.671; first
  drawn in 0.2.163.664 from far-away reference shots, then matched to X-Plane 12 close-ups; 0.2.171.672: no marking's
  border reaches past the runway end onto the pad; 0.2.174.675: merged with dev after the jetways; 0.2.179.680: and
  after the stripe sizes below, the stripes starting behind the bar). Before, a displaced
  threshold only moved the threshold stripes in, and nothing marked a threshold behind a blast pad. Now:

  - a white **threshold bar** across the full runway width from the threshold on, whenever a blast pad or a displaced
    threshold's area comes before it: 2.45 m deep, less on runways narrower than about 35 m (2.15 m on 30.48 m). The
    threshold stripes then start right behind it, 3.2 m after the threshold instead of 6.1 m, and keep their far end;
  - before a displaced threshold, a narrower white **bar across the runway end** (1.5 m), with or without a blast pad.
    X-Plane draws no yellow demarcation bar there, so neither does the editor;
  - in a displaced threshold's area, white **arrows** along the centerline (30 m long, the nearest tip 19.3 m before
    the threshold, then one every 50 m back toward the runway end while a tip is at least 25 m in; one reaching past
    the runway end is cut off there) and a row of **arrowheads** 1.5 m before the bar (one more per 50 ft of runway
    width: 3 on 30.48 m, 4 on 45 m, 5 on 60 m), spread evenly between the edge stripes.

  All of it comes from X-Plane 12's own marking atlas (`RWY_markings_*.dds`: the two-bar, arrow and arrowhead sprites),
  laid out from X-Plane 12 shots taken straight down at KPVD 16 and 34, KGON 23 and 33 and LSZH 16: the editor's bars,
  stripes and arrowheads land within about 0.3 m of X-Plane's, its arrows within about 1 m (X-Plane's arrowhead on an
  arrow is a little shorter). The stripes themselves have X-Plane's sizes and counts since the entry below. For
  developers: `AppendRunwayMarkings` (`xplane/xp_overlay.*`), tests in `OverlayTests.cpp` ("Runway markings from the
  apt.dat marking codes").
- Runway threshold stripes and edge stripes now have X-Plane 12's sizes and counts (0.2.176.677). They followed FAA
  AC 150/5340-1 (1.75 m stripes a stripe's width apart, 12 on a 45 m runway; 0.91 m edge stripes set in from the edge),
  while X-Plane 12 draws, as measured in its close-ups from straight above (KPVD 16 / 34, KGON 23 / 33, LSZH 16) and its
  runway-level shots (LEBL 24R, KGON 05):

  - **threshold stripes** 2.0 m wide on a 3.5 m pitch out from a 4 m gap at the centerline, as many each side as end at
    least 1.5 m inside the runway edge: 6 on 30.48 m runways, 10 on 45.72 m, 16 on 60 m (at most 8 a side, its atlas's
    block of long bars), for non-precision and precision codes (FAA and EASA) alike;
  - **edge stripes** flush with the runway edge, 1.10 m wide on 30.48 m runways, 1.23 m on 45.72 m and 1.25 m on 60 m,
    linear in between.

  The stripe and edge-stripe sprites are now `RWY_markings_1.dds`'s paint (32 and 20 texels at X-Plane's 16 per meter):
  the old rectangles were the black-bordered `RWY_markings_2.dds`'s narrower paint, so on the default asphalt atlas the
  paint came out 7 % (stripes) and 43 % (edge stripes) wider than asked. On `RWY_markings_2.dds` (concrete) the white
  is now 1.88 m inside a black border to 2.2 m, as at LSZH. Not measured: runways narrower than 30 m or wider than 61 m
  (the same rule carries on: 4 stripes on 23 m, none under 11 m), UK codes 4 / 5 and EASA non-precision 6, the
  stripes' length (still 45.72 m) and where they start. For developers: `AppendRunwayMarkings` in `xplane/xp_overlay.cpp`
  (`GetThresholdBarsPerSide`, `EDGE_STRIPE_WIDTHS`); `OverlayTests.cpp` checks the counts and widths by runway width.
- Ground decals and pavement now sit much closer to the ground, so they hide far less of the objects standing on
  them. At KHVN the concrete base under a taxiway sign (`lib/airport/ground/terrain_FX/taxi_sign_base/...`, an
  `ATTR_draped` OBJ in `LAYER_GROUP markings -5`) was drawn 0.27 m above the grass and cut through the sign; at the
  busiest airports DSF markings reached 0.39 m. Every drape (apt.dat pavement, runways and lines, DSF draped
  polygons, lines and roads, `ATTR_draped` OBJ geometry, the tile's own scenery) was drawn at its place in the drape
  stack, which grows 3 mm per apt.dat pavement row, while objects stand on the terrain. That height still decides
  which drape covers which (the drape order), but a drape is now drawn `GetDrapeLift()` of it above the ground
  (`xplane/xp_overlay.*`): 1 cm, the lift terrain border patches already had, plus a tenth, about 3.7 cm for KHVN's
  sign bases and 6 cm at the top of the stack (was half a meter). Drapes still stand that far above the terrain, so
  the lowest few centimetres of objects on pavement stay hidden. Inset light fixtures stand on the lines where they
  are now drawn, and the tile's own scenery (1 - 6 mm up before) now sits just over the border patches instead of
  under them, so the depth drapes write agrees with their order everywhere. (0.2.151.652; review follow-up
  0.2.152.653: the overlay scene's terrain / no-terrain paths share one code path, no change in what is drawn)
- Hovering the eye or lock icon on an OUTLINER row no longer opens Dear ImGui's red "Programmer error: N visible items
  with conflicting ID!" popup (issues #114 and #115). Every row's eye button had the same ImGui ID, and so did every
  row's lock button, because `OutlinerPanel::DrawToggles` scoped the two buttons by their column only. They now sit
  under the row's entity ID. The tools self-test checks it (`OutlinerIds`): the scripted mouse goes down the eye, lock
  and name columns, and ImGui's ID conflict check must find nothing. (0.2.148.649)

## 0.2.147.648 - 2026-11-28

### Added

- **Signed releases** (0.2.141.642). The editor now installs an update only when the release's `SHA256SUMS.txt` is
  signed with Scenery Editor X's Ed25519 release key: the release workflow signs it (`ssh-keygen -Y sign -n scenery-editor-x-release`, key in the `release` environment's secret `SCENERY_EDITOR_X_RELEASE`) and publishes
  `SHA256SUMS.txt.sig`, and the editor checks that signature against the public keys built into it before it takes the
  setup's SHA-256 from the listing. GitHub's digest must agree but is no longer enough on its own, so someone who can
  change a release's files but doesn't hold the key can't get a setup installed. A missing or bad signature stops the
  download with a message saying why. Releases published before this change carry no signature, so editors with it
  can't install them (only newer releases are offered anyway). The key, the environment and how to rotate the key are in `docs/RELEASING.md`.
  For developers: `SceneryEditorX/update/update_signature.*` (standard library only, SSHSIG parsing and verification,
  covered by `UpdateTests` with fixtures from throwaway `ssh-keygen` keys), Ed25519 and SHA-512 from Monocypher 4.0.2
  vendored in `dependency/monocypher` (CC0 / BSD-2), and `--update-test-key <key.pub>` to trust a throwaway key on a
  local test server.
- **Update check and release pipeline** (0.2.128.629; review follow-up 0.2.129.630: a 404 from GitHub keeps an update found before, the client's thread is joined at exit; 0.2.130.631: setups named with a three-part version are found, the update thread can't start after shutdown, and on Windows the checked setup stays locked against changes until it runs, so it isn't hashed again on the main thread; 0.2.131.632: only a test server on this computer may use plain http or serve its own downloads, older system libcurl versions build, and a draft release for the tag stops the publish; 0.2.132.633: redirects only to https, download URLs exactly `<tag>/<file>`, old setups cleaned up whatever their letter case, and the startup's cached answer never replaces a downloaded update or a check that is running; 0.2.133.634: with unsaved project changes, Install asks before it closes the editor, and small downloads (the release, checksum listings) time out after 30 s; 0.2.134.635: requests are only redirected to GitHub's hosts, and pre-releases are never offered; 0.2.135.636: a local test server may redirect to its own address, and Cancel stops the checksum of a large setup; 0.2.136.637: a checksum listing that can't be used is logged, and the release build checks LunarG's signature on every Vulkan SDK file it ships; 0.2.137.638: redirects to GitHub's user-content hosts (raw, gist, uploaded images) are refused, and Check for Updates pressed while the startup check reads its cache runs once that ends; 0.2.138.639: a setup downloads into a file nothing else may change, which is renamed into place through that same handle, over an older file instead of after deleting it, and the unit-test workflow compiles the update client on Linux, macOS and Windows; 0.2.139.640: a test server must be at the address 127.0.0.1 or [::1], not the name localhost; 0.2.140.641: the startup check goes straight on from its cached answer, the download's progress ignores GitHub's redirect, and where each request ended is checked against the same rule as its redirects; 0.2.147.648: a redirect to a relative address without a leading slash, such as `files/setup.exe`, is followed on the same host instead of refused). Release builds restore prebuilt vcpkg packages from the new `vcpkg-packages.yml` workflow (artifact `vcpkg-x64-windows`, rebuilt when `vcpkg.json` or the vcpkg submodule changes and every week) instead of compiling the ports for every tag; `spec/spec-process-cicd-vcpkg-packages.md` is its contract. A few seconds after it starts, at most once a day, the editor
  asks GitHub whether a newer release of Scenery Editor X is out (**Edit › Preferences… › Updates** turns that off;
  **Help › Check for Updates…** and the About box ask at any time). When one is, the **Software Update** window opens
  once the startup windows are closed, with the release notes: on Windows, **Download and Install** downloads the
  release's setup, checks it against the SHA-256 the release publishes (a download that doesn't match is thrown away),
  and **Install and Close Editor** starts it as the editor closes; elsewhere **Release Page** opens the release.
  **Skip This Version** and **Remind Me Later** are there too, and the status bar shows the update until it's
  installed. Offline, a start offers what the last check found. Only files of this repository's releases are
  downloaded. Command line: `--check-updates`, `--no-update-check`, `--update-url <url>` (a test server).
  Releases are now published only by `.github/workflows/release.yml`, for a pushed tag `v<version>` on the new
  `release` branch: its gate (`scripts/ci/release_gate.sh`) checks that the tag matches `source/resource.h`, is on
  `release`, is newer than every release and has a `## <version>` section here (the release notes); then the unit
  tests run on Linux, macOS and Windows and a Windows runner builds the Release editor and its installer
  (`scripts/ci/build_release_windows.ps1`, which also starts the staged editor to check its files load), before the
  release is created with the setup, its `.sha256` and `SHA256SUMS.txt`. Pull requests that change the pipeline get
  a dry run that publishes nothing. The procedure is in `docs/RELEASING.md`, the workflows are listed in
  `.github/workflows/README.md`. For developers: `SceneryEditorX/update/` (`update_release.*`, standard library only,
  covered by the new `UpdateTests` suite; `update_client.*`, libcurl), `utils/sha256.*`, `Editor/core/editor_updates.*`;
  `unit-tests.yml` can be called by other workflows and runs on `release` as well.
- **Hide, isolate and lock** (0.2.120.621, issue #104; review follow-ups 0.2.121.622, 0.2.122.623, 0.2.123.624, 0.2.124.625, 0.2.125.626, 0.2.126.627, 0.2.127.628). Each OUTLINER row has an eye and a lock toggle on its left;
  a drag down either column sets every row it crosses, as one undo step, and a hidden or locked row covers what is
  below it (shown with a dimmed icon). Hiding is view-only: hidden things aren't drawn, hovered, picked, box-selected
  or framed, and they are still exported. **Hide Selected**, **Hide Unselected** and **Show All** (<kbd>H</kbd> /
  <kbd>Shift+H</kbd> / <kbd>Alt+H</kbd>; in the Maya keymap <kbd>Ctrl+H</kbd> / <kbd>Alt+H</kbd> /
  <kbd>Ctrl+Shift+H</kbd>) and **Isolate Selection** (<kbd>Numpad /</kbd> or <kbd>Alt+Q</kbd> in every keymap, so
  keyboards without a numpad have one too, and <kbd>Shift+I</kbd> in the Maya keymap) are in the **Edit** and **Scene** menus, the quad menu's
  DISPLAY panel and the OUTLINER's row menu. Isolating shows only the selection, the base terrain under it and the
  scene's lights, with a notice at the top of the viewport; ending it brings back what was shown before. Locked things
  are drawn, but the viewport doesn't hover, pick or box-select them, the tools don't move, edit or delete them, and
  PROPERTIES shows them read-only with an **Unlock** button; **Lock / Unlock** and **Unlock All** work on any row now,
  not only project items. The PROJECT panel's old **Hide**, which also leaves an item out of the export (WorldEditor's
  hidden items), is now **Exclude from Export**. What is hidden and locked is saved with the project (a `View`
  section in `.edX`, a `VIEW` chunk in `.sex`; isolation isn't saved), so it opens the way it was left: project items
  by id, apt.dat rows by airport, kind and index, anything else by the names on its path in the scene; another
  airport's rows and entities still loading wait until they are there. A project opened with nothing hidden or locked
  (a new one) keeps what the view hides when it opens; undoing a hide or lock made in another project does nothing.
  For developers: `Entity::SetHidden` / `IsHiddenInTree` / `IsDrawn` (a view-only flag apart from the LOD /
  `ANIM_hide` active flag, kept on each entity and passed down to children, also when one is parented later:
  `Scene::ParentChanged`; the renderer, GPU scene, lights and framing read it; `Entity::SetParent` now also takes the
  entity off its old parent's child list), `ProjectFile::ProjectViewState`
  (covered in `ProjectFormatTests`) and `Editor/core/editor_visibility.*`.
- **Project Hub** (0.2.113.614). The editor starts on a window for choosing what to work on (after the first-launch
  keymap question; **File › Project Hub…** or <kbd>Ctrl+Shift+O</kbd> brings it back, and **Show at startup** turns
  the startup part off): **Recent Projects** (searchable, opened with a double-click, missing files marked and removable,
  **Show in Folder**), **New Project** (the New Project form, set to an airport), **Open Project…**, and **Clone from
  Gateway**, which searches the Scenery Gateway's airports, lists an airport's submissions with the recommended one
  picked, and clones one into a project folder of its own, outside X-Plane's `Custom Scenery` by default
  (`Documents/Scenery Editor X/Projects`): the submission's files as downloaded plus an `.edX` project holding its
  airport and its DSF placements as editable items, with the submission's scenery id recorded as the next upload's
  parent. A clone that fails partway removes what it wrote, so the same name can be tried again (0.2.114.615); once
  downloaded, a clone is unzipped, imported and written on a job thread, so a large airport doesn't stall the editor,
  and it goes into the folder the hub showed (0.2.115.616). A pack holding several airports, none of them the
  submission's, isn't cloned (one airport under another code is, with a warning); folder entries are skipped, and of
  two names differing only in case the first is copied, with a warning (0.2.116.617); names lose line ends around
  them as well as spaces (0.2.117.618); a damaged tile's placements that name no listed definition are reported,
  and a submission file named like the project file isn't copied over it (0.2.118.619).
  Quitting while a clone is written stops it at its next tile or file instead of waiting for it; a clone that fails or
  is stopped removes only the files and folders it made, and a submission with a file named like another's folder is
  refused before anything is written (0.2.119.620).
  The AIRPORTS panel's Gateway tab gains **Clone as Project…**. Command line: `--project-hub [recent|new|gateway]`, `--gateway-clone "<scenery id>[;folder]"`. For developers: `ProjectFile::ImportDsfItems`
  (a DSF's placements as project items, the inverse of `BuildProjectDsf`, polygons top of the hierarchy first),
  `XPlane::AppendDsf` (a pack's tiles read as one DSF), `project/gateway_clone.*` (standard library only) and
  `XPlane::SearchGatewayAirports` (the Gateway search the AIRPORTS panel and the hub share), covered by
  `DsfImportTests.cpp` and `GatewayCloneTests.cpp` in `ProjectFormatTests` and a search case in `AirportTests.cpp`.
- **Interface languages** (0.2.90.591). The editor can show its menus, panels and messages in other languages:
  **Edit › Preferences › Interface** (or **Help › Language...**) switches at once, without a restart, and
  `ui.language = "system"` in `settings.cfg` (the new default) follows the operating system's languages; `--language <tag>` picks one for a run. German and Japanese ship as machine-drafted catalogs for native speakers to review;
  translations are made on Hosted Weblate (`docs/localization-translator-guide.md`). Chinese, Japanese and Korean use
  the system's regional font, merged into the UI fonts when chosen (the first one that has the language's characters,
  checked in its character map, 0.2.91.592). Translated widgets keep their English IDs, so the
  docking layout and window state stay as they are. `--language qps-ploc` (the pseudo-locale) shows which text isn't
  translatable yet, `--i18n-log-missing` lists the strings a language lacks, and a translator's copy in the settings
  folder's `locale` folder replaces the bundled one (**Help › Reload Translations**, which keeps the version in use when
  the file can't be read, 0.2.92.593). For developers: the `Tr`, `TrL`,
  `TrF`, `TrN`, `TrNF`, `Ctx` and `TrNoop` functions and the `Text` parameter type (`source/SceneryEditorX/i18n`,
  standard library only, `I18nTests`), `tools/i18n/sedx_i18n.py` (extract, update, check, lint), and the
  **Localization** workflow, which refreshes `resources/locale` on every pull request into `dev`
  (`docs/localization-system-documentation.md`). The `EditorUI` helpers translate their text, which covers most panel
  labels and tooltips; the remaining direct ImGui literals are listed in `tools/i18n/lint_baseline.txt` and converted
  area by area.
- Windows setup: **Settings › Apps › Installed apps › Scenery Editor X › Modify** (Control Panel's **Change**) opens
  setup's Update / Repair / Uninstall page, so the editor can be repaired without the setup file it was installed from.
  Setup keeps a copy of itself in the install folder for that (`setup\SceneryEditorX-Setup.exe`); Settings offered only
  Uninstall before. A copy whose `SceneryEditorX.exe` was deleted is offered Repair too, where setup took it for a
  first install. (Setup only: the editor itself is unchanged, so the version stays.)
- `--camera-fly <m/s>`: the camera flies 1 km out of its startup point and circles it at that speed, for measuring what
  camera movement costs. `--perf-log` also reports what the GPU deletion queue holds ("deletion queue entries / MB").
  (#69, 0.2.66.567; flying out instead of jumping, and counters kept as running totals, 0.2.67.568)

### Changed

- <kbd>F</kbd> (Frame Selection) frames whatever is selected, so the camera can find anything in a large scene: a model
  or X-Plane object by what it draws (it was framed as a 5 m point, so big buildings filled the screen), an apt.dat row
  with its lights, just the picked nodes when working on nodes (the Nodes tool, or Move / Rotate / Scale after picking
  them), a project item (or where it is when it draws nothing), a PROJECT folder or OUTLINER group with everything in it,
  and the airport itself. The pack's DSF art, locked items and groups frame too (only what the move gizmo could edit did,
  so read-only things and groups didn't frame at all). The camera keeps its direction and backs off until every corner of
  the selection is in view (`scene/view_framing.*`, `ViewFramingTests`): long, flat things such as runways frame tighter
  than their bounding sphere, and wide lenses no longer frame too close. <kbd>F</kbd> works in every keymap (3ds Max's
  front view stays on <kbd>Numpad 1</kbd>; <kbd>Z</kbd> still frames there), from any panel that has the keyboard (the
  OUTLINER, PROJECT, PROPERTIES; it needed the mouse over the viewport) and over VIEWPORT 2, which it frames in its own
  view. Clicking a folder or another item that draws nothing in the PROJECT hierarchy selects it (Ctrl toggles, Shift
  adds), a selected folder outlines its items in the viewport, and a double-click frames it as in the OUTLINER; Del never
  removes an airport selected there (its menu's Remove from project does). Frame All without an airport reads the meshes'
  real bounds (it read bounding boxes nothing kept up to date). The tools self-test frames each kind of target and presses
  <kbd>F</kbd> with the OUTLINER focused. (0.2.86.587; a Ctrl or Shift double-click in the OUTLINER or PROJECT hierarchy
  frames the item instead of selecting it twice, which toggled it back out; one framing measures at most 100,000
  entities and 200,000 instances however many targets are selected, breadth first so a cut-short walk still spans the
  selection, 0.2.87.588; F does nothing while a modal or a menu is open, and Frame All without an airport keeps to the
  same budget, 0.2.88.589)

### Removed

- `Ref(const std::shared_ptr<T>&)` in `utils/pointers.h`, removed in 0.2.52.553 (merged to `master` with PR #65). It shared
  the object with the `shared_ptr` without the `shared_ptr` knowing: unless the `shared_ptr` came from
  `Ref::ToSharedPtr()`, each side deleted the object on its own last release. Keep the object in a `Ref`
  (`CreateRef<T>(...)`) and call `ToSharedPtr()` where an API wants a `std::shared_ptr`. (#66, 0.2.52.553)

### Fixed

- Where runways cross, the more important runway's markings now go on straight through the intersection and the other
  runway's stop at its edges, like real paint (issue #99; ICAO Annex 14 5.2.1.3). They used to blend: at KGON, 15/33's
  centerline and edge stripes ran across 5/23's touchdown markings. Every runway's markings were drawn over every
  runway's surface, because all runway surfaces sat at one height and all markings 8 mm above them. Now the other
  runway's markings are cut away inside the one on top (`CutOutConvex`), and the top runway's surface sits a fraction
  of a millimetre higher so its pavement shows at the crossing. Which one is on top (`GetRunwayRanks`): paved over
  unpaved, then precision approach over non-precision over visual over none (by the more important end's marking code,
  FAA, UK and EASA alike), then the earlier row in apt.dat, the way apt.dat layers pavement. X-Plane doesn't document
  how it layers crossing runways. Editing one runway now rebuilds all of an airport's runways, since they depend on
  each other. (0.2.106.607; markings near another runway but clear of it are left whole instead of being split into
  more triangles, 0.2.108.609; each rank's lift at least 4 µm above the one below, so
  neighbouring runways never share a drape order whatever their number, 0.2.109.610; the cut skips runways that don't
  meet and the runway height's headroom is checked at compile time, 0.2.110.611 and 0.2.111.612; a cut outline with a
  repeated corner cuts too, 0.2.112.613)
- The airport boundary (the orange band the editor draws along an apt.dat `130` boundary) is no longer covered by the
  terrain over parts of its length. It was drawn at the terrain's own height, so whether the terrain or the band won the
  depth test came down to rounding (at KPVD the stretch beside the service road south-west of the tower was hidden from
  far away, and up close too once the terrain was back in the depth buffer within 700 m). It now sits 1 mm above the
  terrain, still the lowest of the airport's drapes (`HEIGHT_BOUNDARY`). (0.2.101.602)
- Painted markings placed as X-Plane objects (`ATTR_draped` geometry: parking bays, stop bars, road markings from DSF
  objects and `.agp` art) now follow the terrain like in X-Plane instead of sinking into sloping ground. They were drawn
  rigid and flat at the terrain's height under the object's origin, so the far end of a long one went under the ground
  where it rose (KPVD's 34 m parking bays: more than 8.5 cm within 10 m at 10 of the 259 placed). Each placement now
  cuts its static draped batches along the terrain's triangles (`TerrainSurface::DrapePlaced`) and draws its own copy;
  a moved object is draped again once it stands still for a few frames, and stays rigid while it is dragged. Animated
  draped geometry, a batch that reaches off the terrain, and one larger than 65,536 indices (some 21,000 triangles,
  0.2.104.605) still draw flat. (0.2.102.603; the terrain's normal kept on objects scaled unevenly, and moved objects
  checked on a steady schedule, 0.2.103.604; that schedule unit-tested, `xp_drape_schedule.h`, 0.2.105.606)
- The ground no longer turns grey within 700 m of the camera: zooming in on an airport showed a flat grey disc where
  the terrain should be (grass, fields, towns), moving with the camera, with only pavements and objects drawn on it. The
  depth passes took the alpha of an X-Plane `.ter` base texture for coverage and cut the terrain out within 700 m (the
  distance up to which cut-out texels are tested), so those pixels were lit as sky. That alpha keys the terrain's detail
  decals; terrain is no longer treated as alpha-tested (`MaterialAsset::IsAlphaTested`, `depth_prepass.slang`,
  `depth_light.slang`) and now also casts its full shadow. (#96, 0.2.100.601)
- The viewport camera (`MainCamera`) is no longer listed in the OUTLINER and can't be deleted: deleting it there, or
  with Del while it was selected, left a camera nothing could move until the editor restarted. `EditorScene::Destroy`
  refuses it and returns whether it destroyed anything. (#80, 0.2.84.585; Del with only the camera selected deletes
  nothing and keeps the selection, 0.2.85.586)
- Changing a dataref in a selected object's PROPERTIES (X-PLANE OBJECT › Animation) moves that object only. The table
  edited the control every object shares, so testing one jetway moved every jetway at the airport, and it did the same
  for any object with datarefs. Each placement now keeps its own controls for the datarefs changed there
  (`XPlaneObjectComponent::datarefOverrides`, laid over the shared values when its inputs are read), as X-Plane gives each
  instance of an object its own values; a button on the row hands it back to the shared value. The Simulation tab still
  sets the values every object shares. The tools self-test checks a placement and a twin of it. (#75, 0.2.83.584)
- Draped polygons with `TEXTURE_TILE` (the tiling shader) keep the size `SCALE` gives their texture: before, `SCALE` was
  taken as one tile, so a 4 x 4 atlas drew 4 times too large (and a 4 x 2 one under `SCALE 10 20` as a 40 m square).
  `TEXTURE_TILE` now works like `RUNWAY_TILE`: each tile-sized cell shows the tile its mapping texture picks, or a random
  one without a map. X-Plane 12's own asphalt taxiway art (`asphalt_*.pol`, `TEXTURE_TILE 4 4`, `SCALE 18 18`) uses it,
  so default airports' asphalt is affected too. (#82, 0.2.82.583)
- **Fly** navigation flies with <kbd>W</kbd> <kbd>A</kbd> <kbd>S</kbd> <kbd>D</kbd> and <kbd>Q</kbd> / <kbd>E</kbd> without
  holding the right mouse button (while the mouse is over the viewport or it has the keyboard; not with Ctrl, Alt or Super
  held), and the keymap's orbit, pan and zoom drags no longer move the camera in it: the right mouse button turns it and
  the wheel moves it forward and back. In Fly navigation those keys pick no tools, set no node types and (Maya keymap)
  don't frame everything. The tools self-test drives it with scripted keys (`UI::SetScriptedKeys`). (#79, 0.2.74.575;
  those keys stay tool keys whenever the camera doesn't fly with them, such as with its input locked, 0.2.78.579; an orbit,
  pan or zoom drag held while switching to Fly ends, 0.2.80.581)
- The self-tests' scripted mouse also reports the main window as the one under the cursor: with the real cursor over
  another program, nothing was hovered and the gizmo checks of `--tools-selftest` / `--gizmo-selftest` failed.
  (0.2.74.575)
- Saving a WorldEditor project (`earth.wed.xml`) never writes a number with an exponent. A bezier handle moved in the
  editor sits a few micro-degrees off its node, and its offset came out as `3.702805202010495e-06`, which WorldEditor reads
  as 3.7 degrees (it stops at the `e`). Such values are now written in full (`0.000003702805202010495`), still exact.
  (#81, 0.2.76.577)
- A `WeakRef` to an object destroyed without its last `Ref` release (deleted by hand, or a stack or member object a `Ref`
  pointed to) now expires. Before, the object's control block stayed registered under its old address, and the next
  object there inherited it: that object's new WeakRefs were expired at once, or the old ones locked it. Both cases are
  misuse; `~RefCounted()` now cleans up after them. (#67, 0.2.64.565)
- A GPU buffer or image released after the device shut down (a static one destroyed with the program) is leaked with one
  warning instead of being freed through an allocator that is gone or a device that is: before, that dereferenced a
  null allocator. (#70, 0.2.66.567)

### Changed

- `MemoryAllocator::Init` takes `const Device&` instead of `const Ref<Device>&`. `Device`'s constructor called it with
  `this`, which made a temporary `Ref` that was only safe because the `QueueManager` already held one. (#68, 0.2.64.565)
- `Device`'s constructor holds a reference of its own while it runs, so a `Ref` made from `this` in there can't delete
  the device, whoever keeps theirs. (#68, 0.2.65.566)
- Documented on `Ref(T*)` and `WeakRef`: a temporary `Ref` made from `this` in a constructor or destructor deletes the
  object unless another `Ref` to it is kept, and an object whose reference count is 0 counts as destroyed, like with
  `std::weak_ptr`. (#68)
