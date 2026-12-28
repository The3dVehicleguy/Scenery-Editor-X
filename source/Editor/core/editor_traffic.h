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
 * editor_traffic.h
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
#include <SceneryEditorX/xplane/xp_taxi_graph.h>
#include <SceneryEditorX/xplane/xp_traffic_checks.h>
#include <SceneryEditorX/xplane/xp_traffic_flow.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;
}

namespace SceneryEditorX::EditorTraffic
{
	/**
	 * The open airport's traffic setup (issue #145), shared by the TRAFFIC panel and the viewport's traffic overlay: its
	 * taxi and truck networks, what the traffic checks found, a taxi route to try out and the traffic flow some weather
	 * picks. Follows edits to the airport. Main thread only.
	 */

	/** @brief What the overlay draws over the viewport. */
	struct Overlays
	{
		bool show = false;			// The whole overlay
		bool taxiLines = true;		// Taxi lines colored by the aircraft size they take, one-way arrows
		bool zones = true;			// Active zones
		bool trucks = true;			// Truck routes
		bool problems = true;		// Markers of what the checks found
	};

	/** @brief A network's edge on the ground, for drawing: from its from node to its to node. */
	struct GroundLine
	{
		std::vector<Point3> points;
	};

	/** @brief A taxi route to try out. */
	struct RouteTest
	{
		int rampStart = -1;			// AptAirport::startups, -1 for none
		std::string runway;			// The runway end, "" for none
		bool departure = true;
		int widthClass = -1;		// XPlane::GetWidthClass, -1 for the size the ramp start takes
	};

	/**
	 * @brief Reads the command line (capture aids): --traffic-overlay <0|1> shows the overlay; once the airport is open,
	 * --traffic-problem <n> picks a problem and --traffic-route <ramp start>,<runway end>[,in] tries a route.
	 */
	void Init();

	/** @brief Catches up with the open airport and its edits, once a drag is over. Cheap when nothing changed. */
	void Update();

	/** @brief Once per frame: does what the command line asked for when the airport is open, and lets go of a closed one. */
	void Tick(EditorContext *context);

	Overlays &GetOverlays();

	/** @brief A number that changes with the airport the rest is made from: an edit counts once its drag is over. */
	uint64_t GetAirportRevision();

	/** @brief A line through places that follows the ground. */
	std::vector<Point3> GetGroundLine(const std::vector<XPlane::Point2> &places);

	/** @brief The networks of the open airport, empty without one. */
	const XPlane::TaxiGraph &GetGraph(XPlane::TrafficNetwork network);
	const std::vector<GroundLine> &GetGroundLines(XPlane::TrafficNetwork network);

	const std::vector<XPlane::TrafficProblem> &GetProblems();

	/** @brief The problem picked in the list, -1 for none. */
	int GetSelectedProblem();

	/** @brief Picks a problem: shows the overlay, selects what it is about in the scene and moves the camera there. */
	void SelectProblem(EditorContext *context, int problem);

	/** @brief The picked problem's place, for Frame Selection (F), until something else is selected in the scene. */
	bool GetFrameBox(ViewFraming::Box &box);

	const RouteTest &GetRouteTest();
	void SetRouteTest(const RouteTest &test);

	/** @brief The size the tested aircraft has: the one asked for, or the ramp start's. */
	int GetRouteWidthClass();

	/** @brief The tested route, found false without one. */
	const XPlane::TaxiRoute &GetRoute();
	const std::vector<Point3> &GetRouteLine();

	/** @brief The largest smaller size that finds a route when the tested one doesn't, -1 for none. */
	int GetWidestRouteClass();

	/** @brief Moves the camera to the whole tested route. */
	void FrameRoute();

	/** @brief The weather the flow is picked for. */
	XPlane::TrafficWeather &GetWeather();

	/** @brief The flow in use in that weather, XPlane::NO_TRAFFIC_FLOW for none. */
	int GetFlow();
}

// -------------------------------------------------------
