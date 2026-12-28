# Checking airport traffic

X-Plane 12's AI aircraft and ground trucks follow what your `apt.dat` gives them: taxi routes, ramp starts, truck routes, truck parking and traffic flows. When something is missing there, nothing looks wrong in the editor. In the sim, aircraft stay at the gate, taxi across the grass or never land. The **TRAFFIC** panel finds these problems before you export: it checks the open airport's setup, tests taxi routes, draws the whole setup over the viewport, and plays aircraft landing, taxiing, parking and leaving.

![The viewport over an airport with colored taxi lines, bands along the runways, a yellow taxi route with a hold-short bar, and warning markers; below it the TRAFFIC panel lists four problems beside a taxi route test.](../images/traffic-panel.png "The TRAFFIC panel and its overlay at KGON: a picked problem ringed, and the tested route in yellow.")

## Opening it

Open an airport (see [Airports](airports.md)), then the **TRAFFIC** tab at the bottom, next to AIRPORTS. The panel follows your edits: move a ramp start, undo, and its results change with it. Its **Setup** tab checks the airport, its **Simulation** tab [plays traffic](#watching-traffic-move), and its **Airlines** tab shows [whose gates are whose](#airlines).

## Seeing the setup in the viewport

Turn on **Show in viewport**. The boxes beside it choose what is drawn, and are the legend too:

| Box | What it draws |
|---|---|
| **Taxi lines** | Taxi routes, colored by the largest aircraft size each takes (A to F). Arrows point along one-way lines. Lines along runways are white. |
| **Active zones** | Bands beside the taxi lines where aircraft need a clearance because a runway is in use: arrivals, departures, or the ILS |
| **Truck routes** | The routes ground trucks drive on |
| **Problems** | A marker at each place a problem was found: red for errors, amber for warnings. Point at one to read it. |

A tested taxi route is drawn over them in yellow.

## Finding problems

**PROBLEMS** lists what the checks found, grouped by kind. Point at a row that is cut off to read all of it. **Errors** are setups X-Plane can't use as they stand. **Warnings** are setups that work, but probably not the way you meant. Uncheck the warnings to see only the errors, or type in the search box to narrow the list, for example to one gate.

Click a problem to go to it in the viewport: its lines are highlighted and its places are ringed. A ramp start, runway or truck is selected too, ready to edit. <kbd>F</kbd> frames the problem again.

A problem that repeats along one taxiway or runway is one row, with the number of places at its end.

### Taxi routes

| Problem | What it means |
|---|---|
| **Taxi nodes on no taxi line** | A node was left behind. Delete it. |
| **Taxi lines not connected to the rest** | Aircraft can't get from these lines to the other ones. Join them at a shared node. |
| **Taxi lines that cross without a node** | Aircraft can't turn from one line to the other. Split both where they cross. |
| **One-way taxi lines with no way out** | The one-way directions lead aircraft somewhere they can't leave, or away from somewhere they can't reach. |
| **Taxi lines that end away from ramp starts** | A line stops more than 656 ft (200 m) from any ramp start. |
| **Taxiways too narrow for a ramp start's aircraft** | There is a route to a runway, but only for smaller aircraft than the ramp start takes. |

### Runways

| Problem | What it means |
|---|---|
| **Runways without a taxi line** | A runway the flows use has no taxi line along it, so nothing can take off or land there. |
| **Runway taxi lines off the runway** | The runway's line leaves the pavement. |
| **Runway taxi lines that are too short** | The line covers less than three quarters of the runway. |
| **Runways with no taxi route to the ramp** | The runway has a line, but no ramp start can be reached from it. |
| **Names of runways that don't exist** | A taxi line, active zone or flow names a runway end the airport doesn't have, often after the runway was renumbered. |
| **Missing active zones** | A taxi line is on a runway without an active zone for it, so aircraft enter without waiting. |
| **Active zones far from their runway** | A zone names a runway more than 1,312 ft (400 m) away: aircraft wait there for no reason. |

### Ramp starts

| Problem | What it means |
|---|---|
| **Ramp starts with no taxi route to a runway** | An aircraft parked there never leaves, or none arrives. |
| **Ramp starts far from the taxi lines** | The nearest line is more than 656 ft (200 m) away; aircraft cross whatever is in between. |
| **Ramp starts that block a taxi line** | A parked aircraft of that size covers a taxi line others use. |
| **Gates with no room to push back** | There is no taxi line behind the gate, or another ramp start is in the way. |

### Airlines

These look at the airline codes of ramp starts (**Airlines** in PROPERTIES), and at the aircraft you have an airline fly in the [Airlines](#airlines) tab.

| Problem | What it means |
|---|---|
| **Airline codes that aren't three lowercase letters** | X-Plane's own airports write three-letter ICAO codes in lowercase, such as `ual`. A two-letter code such as `ua` is an error; capitals are a warning. |
| **Airline codes X-Plane's own airports don't use** | No airport that comes with X-Plane 12 uses the code, and its library has no aircraft for it. It may be a typo: the panel suggests a code when one comes close. |
| **Airlines listed twice on a ramp start** | A ramp start names the same airline more than once. |
| **Airlines on ramp starts that aren't for airlines** | A ramp start lists airlines, but its operation type is `none`. |
| **Airlines with no taxi route to their ramp starts** | None of an airline's ramp starts has a taxi route to and from a runway: an error, or a warning when they are all just too far from a taxi line. |
| **Airlines without a ramp start for their aircraft** | You have an airline fly an aircraft that none of its ramp starts take. |

### Traffic flows

| Problem | What it means |
|---|---|
| **Winds without a traffic flow** | No flow accepts some wind directions. Give the last flow no wind rule, or widen the rules. |
| **Weather without a traffic flow** | No flow accepts low clouds or poor visibility. |
| **Traffic flows without arrivals or departures** | A flow has no runway for one of the two. |

### Ground trucks

| Problem | What it means |
|---|---|
| **Truck parking with no route to the ramp** | Trucks parked there can't get to any ramp start. |
| **Truck parking far from the truck routes** | The nearest truck route is more than 656 ft (200 m) away. |
| **Truck routes across a runway** | Trucks would drive over a runway. |
| **Truck destinations without trucks** | A destination is for a kind of truck the airport has no parking for. |

> [!NOTE]
> The `apt.dat` specification doesn't say which taxi line X-Plane sends an aircraft to from its ramp start, or how it chooses between routes. The panel looks at every line within 656 ft (200 m) and takes the shortest way, so X-Plane may choose another route. The distances in the tables are the editor's, not X-Plane's.

## Testing a taxi route

**TAXI ROUTE TEST** finds the way between a ramp start and a runway:

1. Choose **Departure** (out to the runway) or **Arrival** (in from it).
2. Choose the **Ramp start**, or select one in the viewport and click the crosshairs button.
3. Choose the **Runway**. The ones the flow below uses are marked *in use*.
4. Leave **Aircraft size** at the ramp start's, or try another.

The panel shows the route's length, the taxiways it follows and the runways it **holds short of**. The viewport draws it in yellow, with a red bar where the aircraft waits; **Show** frames it. When there is no route, the panel says which size would get there: a taxiway on the way is too narrow for this one.

## Checking which flow is used

**TRAFFIC FLOW** shows the flow X-Plane picks for a wind, ceiling, visibility and time, with its arrival and departure runways. X-Plane takes the first flow in the list whose rules all fit, so a flow without rules hides every flow below it. The wind is magnetic and the time is UTC, as in the flows' rules.

## Watching traffic move

On the **Simulation** tab, press **Play**. Aircraft come in on the runways the flow uses, turn off, taxi to a ramp start that takes them and park. Others push back, taxi out, hold short, line up and take off. They follow your taxi routes, one-way lines, size limits, active zones and ramp starts, so a gate that never gets an aircraft, or a queue that never moves, shows here before you load the airport in X-Plane.

![Airliners queue on a taxiway toward a runway, each with its callsign or number; a yellow line with arrows leads from a ringed one onto the runway. Below, the Simulation tab with its timeline, the list of aircraft and the traffic settings.](../images/traffic-playing.png "Aircraft queue for runway 33 at KBTV: UAL373 is picked, and its way ahead is in yellow.")

### Playing

| Control | What it does |
|---|---|
| **Play / Pause** | Starts the run, and stops it where it is |
| **Step** | One second on, then paused. With <kbd>Shift</kbd>, one second back |
| **Reset** | Back to the start. The aircraft leave the viewport until you play again |
| **Speed** | 1x to 60x |
| **Timeline** | Drag to any time. A time the run hasn't been to yet is worked out first, and the timeline shows how far it is |

The clock is the simulation's own: it doesn't change the time of day in [ENVIRONMENT](environment.md).

### Aircraft

The **AIRCRAFT** list shows every aircraft that moves, what it is doing, its runway and ramp start, and what it **waits for** now, with how long it has waited in all: another aircraft, a runway in use, an arrival, or a free ramp start. A wait of five minutes or more turns red. **Parked** adds the ones standing at a ramp start.

An aircraft that flies for an airline has a callsign with its code, such as UAL184. The others have a number, such as #12. A ramp start in amber isn't one of the airline's own.

Click an aircraft in the list or in the viewport to pick it. The viewport draws the way it still has to go in yellow, and <kbd>F</kbd> frames it. **Follow**, or a double-click in the list, moves the camera along with it; you can still turn and zoom. Framing anything else (<kbd>F</kbd> on a selection, <kbd>Home</kbd>, a problem or a route) stops following.

Aircraft are drawn as X-Plane library models of their kind and size, in their airline's livery where the library has one. Where the library has none, or with **Models** off, they are flat shapes of the right size: blue when they come in, green when they leave, gray when parked. Zoomed out, every aircraft shows as a small shape so you can still find it. **Names** shows their callsigns. The models are only for looking at. They aren't part of your scenery, so they aren't in the OUTLINER, can't be edited and are never saved or exported.

### Traffic

**TRAFFIC** sets how many aircraft arrive and depart an hour, and which sizes. Aircraft only come in sizes your ramp starts take. **Parked** is how many of the ramp starts have an aircraft on them at the start. **Gates full** is what an arrival does when its airline's own ramp starts are taken: wait for one, take one that is for any airline, or take any ramp start that fits. **TRAFFIC FLOW** sets the weather, or a flow to use whatever the weather. The same airport, traffic, weather and **Seed** always run the same way, on every computer, so you can change the airport and compare. Another seed brings other aircraft at other times. A change to any of these starts the run over.

### Editing while it plays

Move a taxi line, close one, or change a ramp start or its airlines while aircraft are moving: they carry on from where they are and find another way. Undo works the same. An aircraft left without a way stops, and its row says so. Earlier times on the timeline still show what happened before the edit.

### Stuck aircraft

When aircraft block each other for minutes, such as nose to nose on a taxiway with no way around, the run lets one go by so the rest can carry on, and lists the place under **STUCK AIRCRAFT**. Click it to go to that time and place. A red cross marks it in the viewport. In X-Plane these aircraft may stay stuck, so look for a missing one-way direction or a second way out.

> [!NOTE]
> Some of this is estimated. The `apt.dat` specification says which runways a flow uses, and which aircraft a taxi line and a ramp start take. It doesn't say which exit an aircraft takes, which way it is pushed back, how fast and how close together aircraft move, or who goes first. Nor does it say how many aircraft are parked when an airport loads, how many flights each airline has, or where an aircraft goes when its airline's gates are full. X-Plane may do those differently.

## Airlines

Ramp starts can list the airlines they are for. The **Airlines** tab shows whether each airline has the gates its aircraft need. In a run, every aircraft comes from an airline on your ramp starts and parks at one that lists it, takes its size and kind, and is free. Ramp starts without airlines take any aircraft that fits.

![The viewport over an airport's gates, each marked in its airline's color and labeled with its code; below, the Airlines tab lists each airline's ramp starts, share of the traffic and gates taken.](../images/traffic-airlines.png "The airlines of KDEN: gates and aircraft in their airline's color.")

### In the viewport

**Show in viewport** marks every ramp start in its airline's color and writes the codes beside it when you are close enough. A ramp start for several airlines has a slice of each color; one for any airline is gray. Aircraft are tinted in their airline's color too, until you are close enough to see their livery. The list has the same colors, so it is the legend. Point at a ramp start to read its name, all of its airlines, its size and its operation type.

**Only the picked one** hides every other airline's ramp starts and aircraft, and draws the way ahead of all the aircraft that are left.

### The list

The airline with the most ramp starts is first. Click one to pick it, or double-click to see all of its ramp starts. All columns but the first two need a run: press **Play** on the Simulation tab.

| Column | What it shows |
|---|---|
| **Ramp starts** | How many list the airline |
| **Traffic** | Its share of all arrivals |
| **Taken** | How many of its ramp starts have an aircraft on them or on its way there, any airline's |
| **In**, **Out** | Its aircraft that arrived, and that left |
| **Wait** | How long its arrivals waited for a ramp start, on average |
| **Elsewhere** | Its arrivals that parked at a ramp start that doesn't list it |

### What an airline flies

**AIRLINE** shows the picked airline's ramp starts by aircraft size and by operation type, and how often its arrivals found all of them taken. Two settings change its part of the traffic:

- **Traffic:** 100% is what its number of ramp starts gives it, 200% is twice as much, and 0% is none.
- **Fleet:** by default, what its ramp starts take. Turn that off to set how many of each type it flies, compared with each other. If none of its ramp starts takes a type, PROBLEMS says so.

A change starts the run over. The settings last until you open another airport, and aren't saved.

### Parked elsewhere

**PARKED ELSEWHERE** lists each arrival that didn't get a ramp start of its own airline: when, where it parked instead, and why. Either all of its airline's ramp starts that fit were taken, or none takes that aircraft. Click a row to go to that time and place.

## What isn't here yet

- **Ground trucks** that drive to the aircraft.
- **Helicopters**, and light aircraft that fly circuits around the airport.
- **Roads and railways** outside the airport: see [Road networks](roads.md) for drawing and editing them.
