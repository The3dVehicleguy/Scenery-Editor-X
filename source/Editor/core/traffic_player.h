/**
 * -------------------------------------------------------
 * Scenery Editor X
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 * -------------------------------------------------------
 * traffic_player.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "viewport_view.h"
#include <cstdint>
#include <string>
#include <vector>
#include <SceneryEditorX/scene/view_framing.h>
#include <SceneryEditorX/xplane/xp_traffic_sim.h>
#include <SceneryEditorX/xplane/xp_traffic_timeline.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;
}

namespace SceneryEditorX::TrafficPlayer
{
	/**
	 * The open airport's traffic playing (issue #145), shared by the TRAFFIC panel and the viewport: the run, its scenario,
	 * the aircraft of this frame, the one that is picked and the camera following it. A run goes on where it was when the
	 * airport is edited or an edit is undone. Its clock is its own, not the ENVIRONMENT panel's. Main thread only.
	 */

	struct Options
	{
		bool models = true;			// X-Plane library aircraft, else flat shapes
		bool labels = true;			// Names beside aircraft that aren't parked
	};

	/** @brief An aircraft that can be seen, where it is this frame. */
	struct Shown
	{
		uint32_t id = 0;
		XPlane::AircraftType type;
		std::string operation;
		std::string airline;		// Lowercase code, "" for none
		XPlane::TrafficPhase phase = XPlane::TrafficPhase::Parked;
		bool departing = false;
		bool waiting = false;
		Point3 position;			// The nose wheel's
		double ground = 0.0;		// The ground's height below it
		double heading = 0.0;		// Degrees, true
		double pitch = 0.0;			// Degrees, nose up
	};

	/** @brief The way an aircraft still has to go, along the ground. */
	struct Way
	{
		uint32_t aircraft = 0;
		std::vector<Point3> points;
	};

	/**
	 * @brief Reads the command line (capture aids), done once the airport is open: --traffic-scenario
	 * <arrivals per hour>,<departures per hour>,<seed>, --traffic-wind <degrees>,<knots>, --traffic-time <seconds> moves
	 * the run there, --traffic-speed <n> plays it on from there, --traffic-aircraft <n> picks an aircraft and follows it,
	 * --traffic-parked <percent> of the ramp starts are taken at the start, --traffic-overflow <wait|unlisted|any> says
	 * where an airline's aircraft park when its own ramp starts are full.
	 */
	void Init();

	/** @brief Once per frame: plays the run on and puts its aircraft into the scene. Does nothing while it is paused. */
	void Tick();

	Options &GetOptions();

	/** @brief The traffic asked for; its weather and airlines are EditorTraffic's. Changing any of it starts the run over. */
	XPlane::TrafficScenario &GetScenario();

	/** @brief True from the first Play(), StepBy() or SeekTo() until Reset(). */
	bool HasRun();

	/** @brief The run, an empty one without HasRun(). */
	const XPlane::TrafficPlayback &GetPlayback();

	/** @brief Why there is no traffic, null when there is some or no run yet. */
	const Msg *GetNothingToRun();

	void Play();
	void Pause();
	void SetSpeed(double speed);
	void SeekTo(double seconds);

	/** @brief Pauses, some seconds on (or back). */
	void StepBy(double seconds);

	/** @brief Back to the start, without aircraft until it plays again. */
	void Reset();

	/** @brief The aircraft that can be seen this frame, only one airline's with EditorTraffic::GetShownAirline(). */
	const std::vector<Shown> &GetAircraft();

	/** @brief The aircraft that is picked, 0 for none. It stays picked while the run is where it isn't there yet. */
	uint32_t GetSelected();
	void Select(uint32_t id);

	/** @brief Moves the camera to the picked aircraft and along with it, until told otherwise. */
	void Follow(bool follow);
	bool IsFollowing();

	/** @brief Moves the camera to a place on the ground. */
	void Frame(const XPlane::Point2 &place);

	/** @brief The picked aircraft, for Frame Selection (F), until something else is selected in the scene. */
	bool GetFrameBox(ViewFraming::Box &box);

	/** @brief "UAL184", "#12" for an aircraft without an airline. */
	std::string GetShortName(uint32_t id, const std::string &airline);

	/** @brief "UAL184 Jet C". */
	std::string GetName(uint32_t id, const std::string &airline, const XPlane::AircraftType &type);

	/** @brief What an aircraft waits for ("DAL149 on runway 09/27"), "" when it doesn't or began to a moment ago. */
	std::string GetWaitText(const XPlane::TrafficAircraft &aircraft);

	/** @brief The way the picked aircraft still has to go, or those of all its aircraft when only one airline is shown. */
	const std::vector<Way> &GetWaysAhead();
}

// -------------------------------------------------------
