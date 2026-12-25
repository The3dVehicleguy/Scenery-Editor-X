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
 * editor_traffic.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "editor_traffic.h"
#include "editor_airports.h"
#include "editor_camera.h"
#include "editor_selection.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <SceneryEditorX/core/application/application.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_terrain_scene.h>
#include <SceneryEditorX/xplane/xp_traffic_sim.h>

// -------------------------------------------------------

namespace SceneryEditorX::EditorTraffic
{
	using namespace XPlane;

	namespace
	{
		constexpr const char *LOG_TAG = "Traffic";
		constexpr double GROUND_STEP = 60.0;		// Meters between the points a line follows the ground with
		constexpr double MIN_FRAME = 150.0;			// Meters framed around a problem: the gate and what is around it

		struct State
		{
			Overlays overlays;

			// What the rest was made from
			const AirportDocument *document = nullptr;
			std::string airportId;
			uint64_t revision = ~0ull;
			bool terrain = false;
			float groundCheck = 0.0f;				// The ground's height at the first node: moves when terrain loads

			TaxiGraph graphs[2];					// TrafficNetwork
			std::vector<GroundLine> lines[2];
			std::vector<TrafficProblem> problems;
			int selectedProblem = -1;
			uint64_t selectionRevision = 0;			// EditorSelection's when the problem was picked

			std::vector<AirportAirline> airlines;
			std::map<std::string, size_t> airlineNumbers;
			std::vector<RampMark> ramps;
			std::string selectedAirline;
			std::vector<AirlineTraffic> airlineTraffic;			// By code
			std::vector<AirlineTraffic> checkedTraffic;			// What the problems were found with

			RouteTest test;
			std::string testRamp;					// The name of the test's ramp start: edits renumber them
			TaxiRoute route;
			std::vector<Point3> routeLine;
			int widestRouteClass = -1;

			TrafficWeather weather;

			std::string startupRamp, startupRunway;	// --traffic-route
			bool startupArrival = false;
			int startupProblem = 0;					// --traffic-problem, from 1
			std::string startupAirline;				// --traffic-airline
			bool showAirlines = false;				// It was applied, and the panel hasn't shown its tab yet
		};

		State &S()
		{
			static State state;
			return state;
		}

		Point3 OnGround(const Point2 &point)
		{
			return { point.x, ViewportView::GroundHeight(point.x, point.z), point.z };
		}

		/** @brief Adds the points from one place to another that follow the ground, the first one only when nothing is there yet. */
		void AddGroundLine(std::vector<Point3> &line, const Point2 &from, const Point2 &to)
		{
			if (line.empty())
				line.push_back(OnGround(from));
			const double length = std::hypot(to.x - from.x, to.z - from.z);
			const int steps = std::max(1, static_cast<int>(std::ceil(length / GROUND_STEP)));
			for (int i = 1; i <= steps; ++i)
			{
				const double t = static_cast<double>(i) / steps;
				line.push_back(OnGround({ from.x + (to.x - from.x) * t, from.z + (to.z - from.z) * t }));
			}
		}

		void BuildLines(State &s)
		{
			for (int network = 0; network < 2; ++network)
			{
				const TaxiGraph &graph = s.graphs[network];
				s.lines[network].assign(graph.GetEdges().size(), {});
				for (size_t i = 0; i < graph.GetEdges().size(); ++i)
					AddGroundLine(s.lines[network][i].points, graph.GetNodes()[graph.GetEdges()[i].from].position, graph.GetNodes()[graph.GetEdges()[i].to].position);
			}
			for (RampMark &ramp : s.ramps)
				ramp.position = OnGround({ ramp.position.x, ramp.position.z });
			s.routeLine = GetGroundLine(s.route.points);
		}

		/** @brief Its airlines and its ramp starts for airplanes. */
		void FindAirlines(State &s, const AptAirport &airport, const GeoProjection &projection)
		{
			s.airlines = XPlane::GetAirlines(airport);
			for (const AirportAirline &airline : s.airlines)
				s.airlineNumbers.try_emplace(airline.code, s.airlineNumbers.size());
			SelectAirline(s.selectedAirline);	// None once an edit took its last ramp start
			s.ramps.clear();
			const std::vector<AircraftType> &types = GetTrafficAircraftTypes();
			for (uint32_t i = 0; i < airport.startups.size(); ++i)
			{
				const AptStartup &startup = airport.startups[i];
				if (std::none_of(types.begin(), types.end(), [&](const AircraftType &type) { return TakesAircraft(startup, type); }))
					continue;
				RampMark &ramp = s.ramps.emplace_back();
				const Point2 place = projection.ToLocal(startup.latitude, startup.longitude);
				ramp.startup = i;
				ramp.position = { place.x, 0.0, place.z };
				ramp.airlines = GetAirlineCodes(startup.airlines);
				constexpr size_t MOST = 4;
				for (size_t code = 0; code < std::min(ramp.airlines.size(), MOST); ++code)
					ramp.label += (code > 0 ? " " : "") + CapitalizeAirline(ramp.airlines[code]);
				if (ramp.airlines.size() > MOST)
					ramp.label += " +" + std::to_string(ramp.airlines.size() - MOST);
			}
		}

		void FindProblems(State &s, const AptAirport &airport, const bool keepSelected)
		{
			const std::optional<TrafficProblem> selected = keepSelected && s.selectedProblem >= 0 ? std::optional(s.problems[static_cast<size_t>(s.selectedProblem)]) : std::nullopt;
			s.checkedTraffic = s.airlineTraffic;
			s.problems = CheckTraffic(airport, SceneAirports::GetProjection(), {}, s.airlineTraffic);
			s.selectedProblem = selected ? FindSameProblem(s.problems, *selected) : -1;
		}

		void FindRoute(State &s)
		{
			s.route = {};
			s.routeLine.clear();
			s.widestRouteClass = -1;
			const AirportDocument *document = EditorAirports::GetDocument();
			if (!document || s.test.runway.empty() || s.test.rampStart < 0 || s.test.rampStart >= static_cast<int>(document->airport.startups.size()))
				return;
			const AptStartup &startup = document->airport.startups[static_cast<size_t>(s.test.rampStart)];
			RampRouteRequest request;
			request.ramp = SceneAirports::GetProjection().ToLocal(startup.latitude, startup.longitude);
			request.runway = s.test.runway;
			request.departure = s.test.departure;
			request.widthClass = GetRouteWidthClass();
			const TaxiGraph &graph = s.graphs[static_cast<int>(TrafficNetwork::Aircraft)];
			s.route = graph.FindRampRoute(request);
			while (!s.route.found && request.widthClass > 0)
			{
				--request.widthClass;
				if (graph.FindRampRoute(request).found)
				{
					s.widestRouteClass = request.widthClass;
					break;
				}
			}
			s.routeLine = GetGroundLine(s.route.points);
		}

		std::optional<EditorSelection::Target> GetTarget(const TrafficElement &element)
		{
			AirportElementKind kind = AirportElementKind::Airport;
			switch (element.kind)
			{
				case TrafficElement::Kind::RampStart:			kind = AirportElementKind::Startup; break;
				case TrafficElement::Kind::TruckParking:		kind = AirportElementKind::TruckParking; break;
				case TrafficElement::Kind::TruckDestination:	kind = AirportElementKind::TruckDestination; break;
				case TrafficElement::Kind::Runway:				kind = AirportElementKind::Runway; break;
				case TrafficElement::Kind::Node:				// Every taxi line is one row in the scene: the overlay marks the place
				case TrafficElement::Kind::Edge:
				case TrafficElement::Kind::Flow:				return std::nullopt;
			}
			const uint64_t entity = SceneAirports::FindEntity(kind, element.index);
			return entity ? std::optional(EditorSelection::Target::ForElement(kind, element.index, entity)) : std::nullopt;
		}

		void AddPoint(ViewFraming::Box &box, const Point3 &point)
		{
			box.Add(ViewFraming::Point{ point.x, point.y, point.z });
		}
	}

	void Init()
	{
		const PlatformContext *platform = Application::Get().GetPlatformContext();
		if (!platform)
			return;
		State &s = S();
		const std::vector<std::string> &args = platform->GetCommandLineArgs();
		static constexpr std::string_view OPTIONS[] = { "--traffic-overlay", "--traffic-problem", "--traffic-airline", "--traffic-route" };
		for (size_t i = 0; i < args.size(); ++i)
		{
			if (std::ranges::find(OPTIONS, args[i]) == std::end(OPTIONS))
				continue;
			if (i + 1 == args.size() || args[i + 1].starts_with("--"))
			{
				EDITOR_WARN_TAG(LOG_TAG, "{} takes a value: without one it is ignored", args[i]);
				continue;
			}
			if (args[i] == "--traffic-overlay")
				s.overlays.show = std::atoi(args[++i].c_str()) != 0;
			else if (args[i] == "--traffic-problem")
				s.startupProblem = std::atoi(args[++i].c_str());
			else if (args[i] == "--traffic-airline")
				s.startupAirline = args[++i];
			else if (args[i] == "--traffic-route")
			{
				// The ramp start's name may hold commas itself: the runway is after the last one
				std::string text = args[++i];
				if (text.ends_with(",in"))
				{
					s.startupArrival = true;
					text.resize(text.size() - 3);
				}
				if (const size_t comma = text.rfind(','); comma != std::string::npos)
				{
					s.startupRamp = text.substr(0, comma);
					s.startupRunway = text.substr(comma + 1);
				}
			}
		}
	}

	void Tick(EditorContext *context)
	{
		State &s = S();
		if (!EditorAirports::GetDocument())
			Update();		// Lets go of a closed airport at once: the next one may be opened at the same address
		if ((s.startupRunway.empty() && s.startupProblem <= 0 && s.startupAirline.empty()) || !EditorAirports::GetDocument() || !SceneAirports::GetRootId())
			return;
		Update();
		if (!s.startupAirline.empty())
		{
			s.overlays.airlines = true;
			if (const std::vector<std::string> codes = GetAirlineCodes(s.startupAirline); !codes.empty() && codes.front() != "all")
			{
				SelectAirline(codes.front());
				s.overlays.oneAirline = true;
				if (s.selectedAirline.empty())
					EDITOR_WARN_TAG(LOG_TAG, "--traffic-airline: no ramp start of {} lists {}", s.airportId, codes.front());
			}
			s.startupAirline.clear();
			s.showAirlines = true;
		}
		if (s.startupProblem > static_cast<int>(s.problems.size()))
			EDITOR_WARN_TAG(LOG_TAG, "--traffic-problem: {} has {} problems", s.airportId, s.problems.size());
		else if (s.startupProblem > 0)
		{
			SelectProblem(context, s.startupProblem - 1);
			EDITOR_INFO_TAG(LOG_TAG, "--traffic-problem: {}", s.problems[static_cast<size_t>(s.selectedProblem)].message);
		}
		s.startupProblem = 0;
		if (s.startupRunway.empty())
			return;
		const std::vector<AptStartup> &startups = EditorAirports::GetDocument()->airport.startups;
		const auto startup = std::find_if(startups.begin(), startups.end(), [&](const AptStartup &other) { return other.name == s.startupRamp; });
		if (startup == startups.end())
			EDITOR_WARN_TAG(LOG_TAG, "--traffic-route: {} has no ramp start named {}", s.airportId, s.startupRamp);
		else
		{
			SetRouteTest({ static_cast<int>(startup - startups.begin()), s.startupRunway, !s.startupArrival, -1 });
			s.overlays.show = true;
			EDITOR_INFO_TAG(LOG_TAG, "--traffic-route: {} {} {}: {}", s.startupRamp, s.startupArrival ? "from" : "to", s.startupRunway,
				s.route.found ? std::to_string(std::lround(s.route.length)) + " m, " + std::to_string(s.route.holds.size()) + " places to hold short" : std::string("no route"));
		}
		s.startupRunway.clear();
	}

	void Update()
	{
		State &s = S();
		const AirportDocument *document = EditorAirports::GetDocument();
		if (!document)
		{
			if (s.document || !s.airportId.empty())
			{
				const Overlays overlays = s.overlays;
				const TrafficWeather weather = s.weather;
				s = {};
				s.overlays = overlays;
				s.weather = weather;
			}
			return;
		}

		const bool opened = s.document != document || s.airportId != document->airport.id;
		if (opened || s.revision != document->GetRevision())
		{
			if (!opened && ImGui::IsMouseDown(ImGuiMouseButton_Left))
				return;		// A drag edits every frame
			if (opened)
			{
				s.test = {};
				s.airlineNumbers.clear();
				s.airlineTraffic.clear();
				s.selectedAirline.clear();
			}
			const GeoProjection &projection = SceneAirports::GetProjection();
			s.document = document;
			s.airportId = document->airport.id;
			s.revision = document->GetRevision();
			s.graphs[static_cast<int>(TrafficNetwork::Aircraft)] = TaxiGraph(document->airport, projection, TrafficNetwork::Aircraft);
			s.graphs[static_cast<int>(TrafficNetwork::GroundTrucks)] = TaxiGraph(document->airport, projection, TrafficNetwork::GroundTrucks);
			FindAirlines(s, document->airport, projection);
			FindProblems(s, document->airport, !opened);
			if (opened)
			{
				const auto errors = std::count_if(s.problems.begin(), s.problems.end(), [](const TrafficProblem &problem) { return problem.severity == TrafficSeverity::Error; });
				EDITOR_INFO_TAG(LOG_TAG, "{}: {} taxi lines, {} truck routes, {} airlines, {} errors and {} warnings in the traffic setup", s.airportId,
					s.graphs[0].GetEdges().size(), s.graphs[1].GetEdges().size(), s.airlines.size(), errors, static_cast<std::ptrdiff_t>(s.problems.size()) - errors);
			}
			const std::vector<AptStartup> &startups = document->airport.startups;
			if (s.test.rampStart >= 0 && (s.test.rampStart >= static_cast<int>(startups.size()) || startups[static_cast<size_t>(s.test.rampStart)].name != s.testRamp))
			{
				const auto moved = std::find_if(startups.begin(), startups.end(), [&](const AptStartup &startup) { return startup.name == s.testRamp; });
				s.test.rampStart = moved == startups.end() ? -1 : static_cast<int>(moved - startups.begin());
			}
			FindRoute(s);
			s.terrain = !SceneTerrain::IsLoaded();	// Below
		}
		else if (s.checkedTraffic != s.airlineTraffic && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
			FindProblems(s, document->airport, true);

		const std::vector<TaxiGraphNode> &nodes = s.graphs[0].GetNodes();
		const float ground = nodes.empty() ? 0.0f : SceneTerrain::GetHeight(nodes.front().position.x, nodes.front().position.z);
		if (s.terrain != SceneTerrain::IsLoaded() || s.groundCheck != ground)
		{
			s.terrain = SceneTerrain::IsLoaded();
			s.groundCheck = ground;
			BuildLines(s);
		}
	}

	Overlays &GetOverlays()
	{
		return S().overlays;
	}

	uint64_t GetAirportRevision()
	{
		return S().revision;
	}

	std::vector<Point3> GetGroundLine(const std::vector<Point2> &places)
	{
		std::vector<Point3> line;
		for (size_t i = 0; i + 1 < places.size(); ++i)
			AddGroundLine(line, places[i], places[i + 1]);
		return line;
	}

	const TaxiGraph &GetGraph(const TrafficNetwork network)
	{
		return S().graphs[static_cast<int>(network)];
	}

	const std::vector<GroundLine> &GetGroundLines(const TrafficNetwork network)
	{
		return S().lines[static_cast<int>(network)];
	}

	const std::vector<TrafficProblem> &GetProblems()
	{
		return S().problems;
	}

	int GetSelectedProblem()
	{
		return S().selectedProblem;
	}

	void SelectProblem(EditorContext *context, const int problem)
	{
		State &s = S();
		if (problem < 0 || problem >= static_cast<int>(s.problems.size()))
		{
			s.selectedProblem = -1;
			return;
		}
		s.selectedProblem = problem;
		s.overlays.show = true;
		s.overlays.problems = true;
		const TrafficProblem &picked = s.problems[static_cast<size_t>(problem)];
		if (!picked.elements.empty())
		{
			if (const std::optional<EditorSelection::Target> target = GetTarget(picked.elements.front()))
				EditorSelection::Select(context, *target);
		}
		s.selectionRevision = EditorSelection::GetRevision();
		if (ViewFraming::Box box; GetFrameBox(box) && EditorCamera::Get())
			EditorCamera::Frame(box);
	}

	bool GetFrameBox(ViewFraming::Box &box)
	{
		const State &s = S();
		if (s.selectedProblem < 0 || s.selectionRevision != EditorSelection::GetRevision())
			return false;
		ViewFraming::Box found;
		for (const Point2 &point : s.problems[static_cast<size_t>(s.selectedProblem)].points)
			AddPoint(found, OnGround(point));
		if (!found.IsValid())
			return false;
		found.Inflate(MIN_FRAME);
		box = found;
		return true;
	}

	const std::vector<AirportAirline> &GetAirlines()
	{
		return S().airlines;
	}

	size_t GetAirlineNumber(const std::string &code)
	{
		const std::map<std::string, size_t> &numbers = S().airlineNumbers;
		const auto number = numbers.find(code);
		return number == numbers.end() ? numbers.size() : number->second;
	}

	const std::vector<RampMark> &GetRampMarks()
	{
		return S().ramps;
	}

	const std::string &GetSelectedAirline()
	{
		return S().selectedAirline;
	}

	void SelectAirline(const std::string &code)
	{
		State &s = S();
		const bool listed = std::any_of(s.airlines.begin(), s.airlines.end(), [&](const AirportAirline &airline) { return airline.code == code; });
		s.selectedAirline = listed ? code : std::string();
	}

	const std::string &GetShownAirline()
	{
		static const std::string ALL;
		const State &s = S();
		return s.overlays.airlines && s.overlays.oneAirline ? s.selectedAirline : ALL;
	}

	bool TakeStartupAirlines()
	{
		return std::exchange(S().showAirlines, false);
	}

	void FrameAirline()
	{
		const State &s = S();
		ViewFraming::Box box;
		for (const RampMark &ramp : s.ramps)
		{
			if (std::find(ramp.airlines.begin(), ramp.airlines.end(), s.selectedAirline) != ramp.airlines.end())
				AddPoint(box, ramp.position);
		}
		if (!box.IsValid() || !EditorCamera::Get())
			return;
		box.Inflate(MIN_FRAME);
		EditorCamera::Frame(box);
	}

	const std::vector<AirlineTraffic> &GetAirlineTraffic()
	{
		return S().airlineTraffic;
	}

	AirlineTraffic GetAirlineTraffic(const std::string &code)
	{
		const std::vector<AirlineTraffic> &traffic = S().airlineTraffic;
		const auto found = std::find_if(traffic.begin(), traffic.end(), [&](const AirlineTraffic &other) { return other.code == code; });
		return found == traffic.end() ? AirlineTraffic{ code, 100, {} } : *found;
	}

	void SetAirlineTraffic(const AirlineTraffic &traffic)
	{
		std::vector<AirlineTraffic> &all = S().airlineTraffic;
		std::erase_if(all, [&](const AirlineTraffic &other) { return other.code == traffic.code; });
		if (!(traffic == AirlineTraffic{ traffic.code, 100, {} }))		// Else its ramp starts say it all
			all.insert(std::find_if(all.begin(), all.end(), [&](const AirlineTraffic &other) { return other.code > traffic.code; }), traffic);
	}

	const RouteTest &GetRouteTest()
	{
		return S().test;
	}

	void SetRouteTest(const RouteTest &test)
	{
		State &s = S();
		s.test = test;
		const AirportDocument *document = EditorAirports::GetDocument();
		const bool valid = document && test.rampStart >= 0 && test.rampStart < static_cast<int>(document->airport.startups.size());
		s.testRamp = valid ? document->airport.startups[static_cast<size_t>(test.rampStart)].name : std::string();
		FindRoute(s);
	}

	int GetRouteWidthClass()
	{
		const State &s = S();
		if (s.test.widthClass >= 0)
			return s.test.widthClass;
		const AirportDocument *document = EditorAirports::GetDocument();
		if (!document || s.test.rampStart < 0 || s.test.rampStart >= static_cast<int>(document->airport.startups.size()))
			return 0;
		const AptStartup &startup = document->airport.startups[static_cast<size_t>(s.test.rampStart)];
		return startup.hasMetadata ? std::max(0, GetWidthClass(startup.widthCode)) : 0;
	}

	const TaxiRoute &GetRoute()
	{
		return S().route;
	}

	const std::vector<Point3> &GetRouteLine()
	{
		return S().routeLine;
	}

	int GetWidestRouteClass()
	{
		return S().widestRouteClass;
	}

	void FrameRoute()
	{
		ViewFraming::Box box;
		for (const Point3 &point : S().routeLine)
			AddPoint(box, point);
		if (!box.IsValid() || !EditorCamera::Get())
			return;
		box.Inflate(MIN_FRAME);
		EditorCamera::Frame(box);
	}

	TrafficWeather &GetWeather()
	{
		return S().weather;
	}

	int GetFlow()
	{
		const AirportDocument *document = EditorAirports::GetDocument();
		return document ? PickTrafficFlow(document->airport, S().weather) : NO_TRAFFIC_FLOW;
	}
}

// -------------------------------------------------------
