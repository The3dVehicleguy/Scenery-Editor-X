# Time, weather and the X-Plane 12 look

The viewport doesn't just show your scenery: it lights it the way X-Plane 12 does, for any date, time and place. Textures, normal maps, lights and shadows look as they will in the sim, so you can judge a scene without exporting and loading X-Plane. This chapter explains what the renderer emulates, how to set the time and weather, and how to tune or compare the result.

![Portland International from the same camera at 13:00 and at sunset: the sky warms to orange at the horizon and the scenery darkens.](../images/environment-times.png "The same view of KPDX on a July day at 13:00 and at 20:40, set in the ENVIRONMENT panel.")

## What the viewport emulates

The renderer follows X-Plane 12's frame step by step and is calibrated against X-Plane 12.4.4:

- **Physically based materials** from X-Plane's own data: albedo, normal and gloss maps, metalness, lit textures, and X-Plane's BRDF table.
- **The sun and moon** at their true positions for the date, time and place, with the moon's phase.
- **Photometric lighting:** the sun, sky and lights in real units, with an **exposure** like a camera's, metered automatically as X-Plane does.
- **The atmosphere:** the sky's color, haze near the ground, and **aerial perspective** (distant scenery fading into the air).
- **Environment probes:** reflections and ambient light taken from the sky and surroundings.
- **Sun shadows** in cascades, and **cloud shadows** moving over the ground.
- **Ambient occlusion** with the same technique as X-Plane 12 (FidelityFX CACAO), contact darkening where objects meet the ground.
- **Exposure fusion**, **bloom** and the **AgX** tone curve X-Plane 12.2 and later use, and **FXAA**.

> [!NOTE]
> The X-Plane 12 emulation is being built in stages. In this build, weather changes the light (sky condition, visibility, haze and cloud shadows), but **wet surfaces, puddles, snow on the ground and volumetric clouds** aren't drawn yet. They're listed, greyed out, in the RENDERER panel until they arrive.

## Date, time and place

### When the editor starts

Every launch starts in the same scene, whatever is in your settings files: a clear summer morning, **10:00 on July 15**. There are no clouds or rain, the runways are dry, visibility is 40 km and the season is on automatic.

- **Before an airport or project opens**, the place is Greenwich, London (51.4779° N, 0.0015° W), with a UTC offset of 0. The local time is 10:00 UTC.
- **When the first airport or project opens**, the place moves there, and so does the UTC offset (see the table below). The airport still opens at 10:00 local time, in daylight, with that place's season for July. Opening KSEA, for example, sets the offset to −8, so 10:00 local is 18:00 UTC.

The offset used is the airport's *solar* offset: its longitude divided by 15, rounded to a whole hour. It follows the sun, not the local time zone, so there's no daylight saving time and no time-zone borders.

The offset stops following airports once anything sets the clock:

| Sets the clock | What happens after |
|---|---|
| Changing the date, local time or UTC offset in ENVIRONMENT (or the time of day in SCENE SETTINGS) | Your time stays when another airport opens. |
| Opening a project saved with its own time and weather | The project's time stays, as saved. |
| `--env-date`, `--env-time`, `--xp-time`, `--env-utc-offset` or `--env-scenario` on the command line | The time given stays, with a UTC offset of 0 unless one is given. |

Changing the weather, the season or the place doesn't count.

### The ENVIRONMENT panel

Open the **ENVIRONMENT** panel.

### PRESETS

One click sets the weather: **Clear**, **Hazy**, **Foggy**, **Overcast**, **Rain** or **Snow**. A second row offers the weather of the editor's X-Plane 12 comparison scenarios.

### DATE & TIME

- **Date** (year, month, day) and **Local time**: these drive the sun and moon, X-Plane's `sim/time` datarefs, and when lights come on.
- **UTC offset** of the local time.
- **Place:** tick **Use the airport's location** to take the latitude, longitude and elevation from the open airport's reference point, or type a **Latitude**, **Longitude** and **Elevation**.

> [!TIP]
> The UTC offset follows the airport only until something sets the clock (see [When the editor starts](#when-the-editor-starts)), and it's a solar offset, not the time zone. To match an X-Plane screenshot or a real time zone, set the offset yourself (for example −7 for Portland in summer, +1 for Paris in winter). The **UTC** read-out under SUN & MOON shows what the editor is using.

### SUN & MOON

Read-outs of where the **Sun** and **Moon** are, the **Moon phase**, the **UTC** time, and **Daylight**.

## Weather

The **WEATHER** section follows X-Plane's weather model:

- **Visibility** at the surface.
- **Cloud layers:** for each, the coverage in eighths, the **base and tops**, and the **type** (cirrus, stratus, cumulus, cumulonimbus).
- **Rain**, which falls as snow below 0 °C, and the **Temperature**.
- **Wind from** and **Wind speed** (they also drive animated windsocks), **Waves** and **Waves from**.

The **SKY CONDITION** section shows how the weather changes the light: the multipliers it applies to ambient light, direct sunlight and tone.

### Surface

The **SURFACE** section sets how wet, snowy or icy the ground is:

- **Runway state:** X-Plane's 16 runway friction states: dry; wet, puddly, snowy, icy, and snowy and icy, each light, medium or heavy.
- **Snow cover.**
- **Over time: Rain soaks and the sun dries.** Instead of following the runway state, wetness builds while it rains and dries out afterwards, as in the sim.
- **Result:** how wet, puddled, snowy and icy the surface is now, in percent.

### Season

X-Plane 12 changes vegetation and some textures with the seasons. The **SEASON** section picks **Spring**, **Summer**, **Fall** or **Winter**, or works it out from the date and latitude, and how far the season has moved **toward the next** (automatically, or by hand). **Result** shows the season the scenery is drawn in.

## Lights at night

Lit textures (`_LIT`) and lights switch on at dusk, as they do in X-Plane. To check night lighting in daylight, tick **Force lights on** in the X-PLANE LIBRARY's **Simulation** tab (see [The X-Plane library](library.md#simulation)).

Light *spill* (lights brightening the pavement and walls around them) reaches as far across the airport as it does in X-Plane 12: every spill light of the airport's art lights the scene, up to 8,192 at a time, those whose pools cover the most of the view first. As in X-Plane, lights stay on past their object's farthest level of detail, so the airport's fixtures still shine from the air. To keep that fast, the frame is cut into 16 x 16 pixel tiles and each pixel adds only the lights that reach its tile, up to 512 a tile. The **Lights per tile** debug view shows how many reach each tile (white where a tile has more than 512). Turning off **Tiled lights** in the RENDERER panel (or `--no-tiled-lights`) goes back to the 48 spill lights that cover the most of the view.

The glow of a light seen from a distance is drawn as X-Plane 12 draws it: a small bright core, a wider glow and a faint halo, each a fixed size on screen, dimming with distance and fading out when the light is too faint for the exposure. Runway guard lights (the yellow in-pavement lights across a hold line and the elevated wig-wags) flash in alternating pairs.

## Exposure

Like X-Plane, the editor exposes the scene like a camera. The **EXPOSURE** section of the RENDERER panel sets:

- **Mode:** **Auto (metered)**, as X-Plane does it, or **Manual**, at the **Manual EV100** you set (or from the aperture, shutter and ISO in the CAMERA panel).
- **Compensation** on top of the automatic exposure (positive brightens).
- **Adaptation:** how quickly the exposure follows a change in brightness, or jump straight to the metered value.
- **Bloom** strength, and the **exposure fusion** settings that lift dark interiors and tame bright skies.

Its read-outs show the exposure in use, what was metered, and the target.

## Renderer quality and features

The **RENDERER** panel shows frame timings and GPU memory, and controls what the renderer draws.

### QUALITY

The same quality levels as X-Plane 12's graphics settings: **Shadows**, **Ambient occlusion**, **Clouds**, **FSR**, **Draw distance** and **Anisotropic filtering**, plus **FXAA**. **X-Plane defaults** sets X-Plane 12's own defaults. Read-outs show what the levels mean (shadow cascades, distance and resolution; the ambient occlusion quality; the texture filtering).

**Anisotropic filtering** (1x to 16x, 16x by default) keeps textures sharp on surfaces seen at a low angle, such as pavement and markings into the distance. 1x is plain trilinear filtering. A GPU that can't filter at the chosen level gets its own highest, and **Texture filtering** says so. A change shows at once. The editor keeps the level for the next launch.

On a slower GPU, lower **Shadows** and **Ambient occlusion** first.

### XP12 EMULATION

A switch for each step of the X-Plane 12 frame, so you can see what each contributes or turn off the expensive ones:

| Switch | What it does |
|---|---|
| Atmosphere | The sky, and the light tables the atmosphere uses |
| Aerial perspective | Haze between the camera and what it sees |
| Environment probes | Reflections and ambient light from the surroundings |
| Sun shadows | Cascaded shadow maps from the sun |
| Cloud shadows | Shadows of the cloud layers on the ground |
| Ambient occlusion | Contact darkening (CACAO) |
| Screen-space shadows | Fine contact shadows (X-Plane 12.4 has none; off by default) |
| Auto exposure | Metering the exposure |
| Exposure fusion | Local tone mapping |
| Bloom | Glow around bright lights |
| Tone mapping | The exposure and output curve; off shows the frame as rendered |
| FXAA | Anti-aliasing |

Switches for passes not in this build yet are greyed out. **Tone curve** picks **AgX** (X-Plane 12.2 and later), an ACES fit or Reinhard. **All off** and **Defaults** set every switch at once.

Every switch also has a command-line option, `--no-<name>` or `--with-<name>`, listed in [Command-line options](command-line.md#renderer-and-environment).

### Other sections

- **GPU SCENE:** scenery is culled, given its level of detail and drawn on the GPU (**GPU-driven**), with **Cull below** (objects smaller than this many pixels aren't drawn), **LOD scale**, and frustum and occlusion culling.
- **ATMOSPHERE, SHADOWS, AMBIENT OCCLUSION:** fine controls, named after the X-Plane settings they match.
- **DEBUG VIEW:** shows one ingredient of the frame instead of the result, for tracking down why something looks wrong: **Albedo**, **Roughness**, **Metalness**, **Normals**, **Emissive**, **Ambient occlusion**, **Shadow cascades**, **Cloud shadow**, **Lights per tile**, **Exposure** (EV in false colour), **Luminance** and **Depth**, plus views for passes still to come.
- **GPU TIMINGS** and **GPU MEMORY:** where the frame's time and the GPU's memory go.

## Comparing with an X-Plane screenshot

To check a scene against the sim:

<!-- class: steps -->
1. In X-Plane 12, take a screenshot of the scene from a known spot, and note the date, time and weather.
2. In the editor, set the same date, time, place and weather in ENVIRONMENT, and frame the same view.
3. In the viewport toolbar, open the **Reference image** menu and **Load reference image…** (a PNG).
4. Choose how to compare: **Split** (half of each), **Difference** (bright where they differ; raise the **Difference gain** to see small differences), or **Flicker** (switching once a second).
5. **Clear** removes the image.

For exact, repeatable comparisons, the editor reads *parity scenario* files that describe a view, a time and the weather; see `--env-scenario` in [Command-line options](command-line.md#renderer-and-environment).
