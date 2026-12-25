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
 * traffic_player.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "traffic_player.h"
#include "editor_airports.h"
#include "editor_camera.h"
#include "editor_selection.h"
#include "editor_traffic.h"
#include "option_values.h"
#include "traffic_models.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <utility>
#include <SceneryEditorX/core/application/application.h>
#include <SceneryEditorX/core/frame_profiler.h>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>
#include <SceneryEditorX/xplane/xp_terrain_scene.h>

// -------------------------------------------------------

namespace SceneryEditorX::TrafficPlayer
{
	using namespace XPlane;

	namespace
	{
		constexpr const char *LOG_TAG = "Traffic";
		constexpr double WORK_MILLISECONDS = 6.0;	// Of a frame, for working out a run
		constexpr double MOST_FRAME = 0.25;			// Seconds a frame counts for at most: a hitch doesn't make aircraft jump
		constexpr double RADIANS = 0.017453292519943295;

		struct State
		{
			Options options;
			TrafficScenario scenario;
			std::string scenarioAirport;			// Whose flows scenario.flow counts

			bool started = false;
			TrafficPlayback playback;
			double speed = 1.0;

			// What the run is at
			const AirportDocument *document = nullptr;
			std::string airportId;
			uint64_t revision = 0;

			std::vector<AircraftUse> possible;		// What it may bring

			// What the aircraft of this frame were made from
			std::vector<Shown> shown;
			uint64_t terrain = 0;
			uint64_t library = 0;
			bool models = true;
			std::string airline;					// EditorTraffic::GetShownAirline()

			uint32_t selected = 0;
			uint64_t selectionRevision = 0;			// EditorSelection's when it was picked
			std::vector<Way> ways;
			bool following = false;
			bool centered = false;					// The camera is at the aircraft it follows
			Point3 followed;						// Where that was last frame

			// The command line's
			double startupTime = -1.0;
			double startupSpeed = 0.0;
			uint32_t startupAircraft = 0;
		};

		State &S()
		{
			static State state;
			return state;
		}

		Point3 Ahead(const Point3 &from, const double heading, const double meters)
		{
			return { from.x + std::sin(heading * RADIANS) * meters, from.y, from.z - std::cos(heading * RADIANS) * meters };
		}

		/** @brief Where an aircraft is drawn: on the ground's slope, or above the runway it comes from or goes to. */
		Shown Place(const TrafficSimulation &run, const TrafficAircraft &aircraft, const double part)
		{
			const TrafficPose pose = run.GetPose(aircraft, part);
			const double wheelbase = GetAircraftShape(aircraft.type).wheelbase;
			Shown shown;
			shown.id = aircraft.id;
			shown.type = aircraft.type;
			shown.operation = aircraft.operation;
			shown.airline = aircraft.airline;
			shown.phase = aircraft.phase;
			shown.departing = aircraft.departing;
			shown.waiting = aircraft.wait != TrafficWait::None;
			shown.heading = pose.heading;
			shown.pitch = pose.pitch;
			shown.position = { pose.position.x, 0.0, pose.position.z };
			shown.ground = ViewportView::GroundHeight(pose.position.x, pose.position.z);
			// The main wheels stay on the path when the nose comes up
			const double raised = std::sin(pose.pitch * RADIANS) * wheelbase;
			if (pose.height > 0.0)
				shown.position.y = std::max(shown.ground, ViewportView::GroundHeight(pose.heightFrom.x, pose.heightFrom.z) + pose.height) + raised;
			else
			{
				const Point3 wheels = Ahead(shown.position, pose.heading, -wheelbase);
				shown.position.y = shown.ground + raised;
				shown.pitch += std::atan2(shown.ground - ViewportView::GroundHeight(wheels.x, wheels.z), wheelbase) / RADIANS;
			}
			return shown;
		}

		void PlaceAircraft(State &s)
		{
			const TrafficSimulation &run = s.playback.GetRun();
			const double part = s.playback.GetPart();
			s.shown.clear();
			for (const TrafficAircraft &aircraft : run.GetAircraft())
			{
				if (TrafficSimulation::IsVisible(aircraft) && (s.airline.empty() || aircraft.airline == s.airline))
					s.shown.push_back(Place(run, aircraft, part));
			}
			std::vector<TrafficModels::Aircraft> models;
			if (s.options.models)
			{
				models.reserve(s.shown.size());
				for (const Shown &shown : s.shown)
					models.push_back({ shown.id, shown.type, shown.operation, shown.airline, shown.position, shown.heading, shown.pitch });
			}
			TrafficModels::Show(models, s.options.models ? s.possible : std::vector<AircraftUse>());
		}

		void FindWaysAhead(State &s)
		{
			s.ways.clear();
			const TrafficSimulation &run = s.playback.GetRun();
			for (const TrafficAircraft &aircraft : run.GetAircraft())
			{
				if (s.airline.empty() ? aircraft.id != s.selected : aircraft.airline != s.airline)
					continue;
				if (Way way{ aircraft.id, EditorTraffic::GetGroundLine(run.GetWayAhead(aircraft)) }; !way.points.empty())
					s.ways.push_back(std::move(way));
			}
		}

		const Shown *FindShown(const State &s, const uint32_t id)
		{
			const auto shown = std::find_if(s.shown.begin(), s.shown.end(), [&](const Shown &other) { return other.id == id; });
			return id == 0 || shown == s.shown.end() ? nullptr : &*shown;
		}

		/** @brief The middle of an aircraft, which the camera looks at. */
		Point3 GetCenter(const Shown &shown)
		{
			const AircraftShape shape = GetAircraftShape(shown.type);
			Point3 center = Ahead(shown.position, shown.heading, shape.nose - shape.length * 0.5);
			center.y += shape.length * 0.08;
			return center;
		}

		void MoveCamera(State &s)
		{
			const Shown *shown = s.following ? FindShown(s, s.selected) : nullptr;
			ViewportCamera::Rig rig;
			if (!shown || !EditorCamera::GetRig(rig))
			{
				s.centered = false;		// It is moved there once it comes
				return;
			}
			const Point3 center = GetCenter(*shown);
			if (!s.centered)
			{
				const AircraftShape shape = GetAircraftShape(shown->type);
				rig.pivot = center;
				rig.distance = std::max(shape.length, shape.wingspan) * 1.8;
				rig.pitch = std::clamp(rig.pitch, -0.9, -0.25);
				s.centered = true;
			}
			else if (center.x == s.followed.x && center.y == s.followed.y && center.z == s.followed.z)
				return;
			else
				rig.pivot = { rig.pivot.x + center.x - s.followed.x, rig.pivot.y + center.y - s.followed.y, rig.pivot.z + center.z - s.followed.z };
			s.followed = center;
			EditorCamera::SetRig(rig);
		}

		TrafficScenario GetWanted(const State &s)
		{
			TrafficScenario wanted = s.scenario;
			wanted.weather = EditorTraffic::GetWeather();
			wanted.airlines = EditorTraffic::GetAirlineTraffic();
			return wanted;
		}

		/** @brief Starts the run over at the open airport, false without one. */
		bool Start(State &s)
		{
			const AirportDocument *document = EditorAirports::GetDocument();
			if (!document || !SceneAirports::GetRootId())
				return false;
			EditorTraffic::Update();
			const bool playing = s.playback.IsPlaying();
			const auto start = std::chrono::steady_clock::now();
			s.playback = TrafficPlayback(TrafficSimulation(document->airport, SceneAirports::GetProjection(), GetWanted(s)));
			s.playback.SetSpeed(s.speed);
			s.playback.SetPlaying(playing);
			s.playback.SeekTo(0.0);
			s.possible = s.playback.GetRun().GetPossibleAircraft();
			s.started = true;
			s.document = document;
			s.airportId = document->airport.id;
			s.revision = EditorTraffic::GetAirportRevision();
			s.selected = 0;
			s.following = false;
			s.ways.clear();
			const TrafficSimulation &run = s.playback.GetRun();
			EDITOR_INFO_TAG(LOG_TAG, "{}: traffic run with {} arrivals and {} departures an hour, seed {}, {} aircraft at the start ({:.0f} ms){}", s.airportId,
				s.scenario.arrivalsPerHour, s.scenario.departuresPerHour, s.scenario.seed, run.GetAircraft().size(),
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), run.CanRun() ? "" : ": nothing to run");
			return true;
		}

		/** @brief True when there is a run, started if need be. */
		bool Ensure(State &s)
		{
			return s.started || Start(s);
		}

		void DoStartup(State &s)
		{
			if (s.startupTime < 0.0 && s.startupSpeed <= 0.0)
				return;
			if (Ensure(s))
			{
				SeekTo(std::max(0.0, s.startupTime));
				if (s.startupSpeed > 0.0)
				{
					SetSpeed(s.startupSpeed);
					Play();
				}
				if (s.startupAircraft != 0)
				{
					Select(s.startupAircraft);
					Follow(true);
				}
			}
			s.startupTime = -1.0;
			s.startupSpeed = 0.0;
		}
	}

	void Init()
	{
		const PlatformContext *platform = Application::Get().GetPlatformContext();
		if (!platform)
			return;
		State &s = S();
		const std::vector<std::string> &args = platform->GetCommandLineArgs();
		for (size_t i = 0; i < args.size(); ++i)
		{
			// The numbers after an option. Without all of them it changes nothing, and the log says so
			const auto read = [&](const char *takes, auto &...numbers)
			{
				const std::string &option = args[i];
				const bool given = i + 1 < args.size() && !args[i + 1].starts_with("--");
				if (given && OptionValues::ReadNumbers(args[++i], numbers...))
					return true;
				EDITOR_WARN_TAG(LOG_TAG, "{} takes {}, not {}: it is ignored", option, takes, given ? "'" + args[i] + "'" : std::string("nothing"));
				return false;
			};
			int first = 0, second = 0;
			uint32_t number = 0;
			if (args[i] == "--traffic-scenario")
			{
				if (read("<arrivals>,<departures>,<seed>", first, second, number))
				{
					s.scenario.arrivalsPerHour = std::clamp(first, 0, 120);
					s.scenario.departuresPerHour = std::clamp(second, 0, 120);
					s.scenario.seed = number;
				}
			}
			else if (args[i] == "--traffic-wind")
			{
				if (read("<degrees>,<knots>", first, second))
				{
					TrafficWeather &weather = EditorTraffic::GetWeather();
					weather.windDirection = WrapAround(first, 360);
					weather.windSpeedKnots = std::clamp(second, 0, 60);
				}
			}
			else if (args[i] == "--traffic-time")
			{
				if (read("a whole number of seconds", number))
					s.startupTime = number;
			}
			else if (args[i] == "--traffic-speed")
			{
				if (read("a speed from 1 to 60", number))
					s.startupSpeed = std::clamp(static_cast<double>(number), 1.0, 60.0);
			}
			else if (args[i] == "--traffic-aircraft")
			{
				if (read("the number of an aircraft", number))
					s.startupAircraft = number;
			}
			else if (args[i] == "--traffic-parked")
			{
				if (read("a percentage", number))
					s.scenario.parkedShare = static_cast<int>(std::min(number, 100u));
			}
			else if (args[i] == "--traffic-overflow")
			{
				const std::string overflow = i + 1 < args.size() && !args[i + 1].starts_with("--") ? args[++i] : std::string();
				if (overflow == "wait")
					s.scenario.overflow = RampOverflow::Wait;
				else if (overflow == "unlisted")
					s.scenario.overflow = RampOverflow::Unlisted;
				else if (overflow == "any")
					s.scenario.overflow = RampOverflow::Any;
				else
					EDITOR_WARN_TAG(LOG_TAG, "--traffic-overflow takes wait, unlisted or any, not {}: it is ignored", overflow.empty() ? std::string("nothing") : "'" + overflow + "'");
			}
		}
	}

	void Tick()
	{
		State &s = S();
		const AirportDocument *document = EditorAirports::GetDocument();
		if (!document || !SceneAirports::GetRootId())
		{
			if (s.started)
				Reset();
			return;
		}
		if (s.scenarioAirport != document->airport.id)
		{
			s.scenarioAirport = document->airport.id;
			s.scenario.flow = AUTOMATIC_FLOW;
		}
		DoStartup(s);
		if (!s.started)
			return;
		if (s.document != document || s.airportId != document->airport.id)
		{
			Reset();	// Another airport was opened
			return;
		}

		SEDX_PERF_SCOPE("Main: traffic run");
		EditorTraffic::Update();
		if (!(GetWanted(s) == s.playback.GetRun().GetScenario()) && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
			Start(s);
		else if (s.revision != EditorTraffic::GetAirportRevision())
		{
			s.revision = EditorTraffic::GetAirportRevision();
			s.playback.ChangeAirport(document->airport, SceneAirports::GetProjection());
			s.possible = s.playback.GetRun().GetPossibleAircraft();
		}

		const auto start = std::chrono::steady_clock::now();
		const uint64_t step = s.playback.GetRun().GetSteps();
		const bool changed = s.playback.Update(std::min(static_cast<double>(ImGui::GetIO().DeltaTime), MOST_FRAME), [&]
		{
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() < WORK_MILLISECONDS;
		});
		const bool otherAirline = s.airline != EditorTraffic::GetShownAirline();
		if (changed || otherAirline || s.terrain != SceneTerrain::GetGeneration() || s.library != LibraryManager::GetGeneration() || s.models != s.options.models)
		{
			s.airline = EditorTraffic::GetShownAirline();
			s.terrain = SceneTerrain::GetGeneration();
			s.library = LibraryManager::GetGeneration();
			s.models = s.options.models;
			PlaceAircraft(s);
			if ((s.selected != 0 || otherAirline || !s.airline.empty()) && (otherAirline || step != s.playback.GetRun().GetSteps() || !s.playback.IsPlaying()))
				FindWaysAhead(s);
		}
		MoveCamera(s);
		Perf::SetCounter("traffic aircraft", static_cast<double>(s.shown.size()));
	}

	Options &GetOptions()
	{
		return S().options;
	}

	TrafficScenario &GetScenario()
	{
		return S().scenario;
	}

	bool HasRun()
	{
		return S().started;
	}

	const TrafficPlayback &GetPlayback()
	{
		return S().playback;
	}

	const Msg *GetNothingToRun()
	{
		static constexpr Msg NO_TRAFFIC = TrNoop("No arrivals or departures are asked for");
		static constexpr Msg NO_ROUTES = TrNoop("No aircraft can run: this takes ramp starts for airplanes with a taxi route to a runway in use");
		const State &s = S();
		if (!s.started || s.playback.GetRun().CanRun())
			return nullptr;
		return s.scenario.arrivalsPerHour <= 0 && s.scenario.departuresPerHour <= 0 ? &NO_TRAFFIC : &NO_ROUTES;
	}

	void Play()
	{
		State &s = S();
		if (Ensure(s))
			s.playback.SetPlaying(true);
	}

	void Pause()
	{
		S().playback.SetPlaying(false);
	}

	void SetSpeed(const double speed)
	{
		State &s = S();
		s.speed = speed;
		s.playback.SetSpeed(speed);
	}

	void SeekTo(const double seconds)
	{
		State &s = S();
		if (Ensure(s))
			s.playback.SeekTo(seconds);
	}

	void StepBy(const double seconds)
	{
		State &s = S();
		if (!Ensure(s))
			return;
		s.playback.SetPlaying(false);
		s.playback.SeekTo(s.playback.GetSeconds() + seconds);
	}

	void Reset()
	{
		State &s = S();
		s.playback = {};
		s.playback.SetSpeed(s.speed);
		s.started = false;
		s.document = nullptr;
		s.airportId.clear();
		s.shown.clear();
		s.possible.clear();
		s.selected = 0;
		s.following = false;
		s.centered = false;
		s.ways.clear();
		TrafficModels::Clear();
	}

	const std::vector<Shown> &GetAircraft()
	{
		return S().shown;
	}

	uint32_t GetSelected()
	{
		return S().selected;
	}

	void Select(const uint32_t id)
	{
		State &s = S();
		s.centered = s.centered && s.selected == id;
		s.selected = id;
		s.following = s.following && id != 0;
		s.selectionRevision = EditorSelection::GetRevision();
		FindWaysAhead(s);
	}

	void Follow(const bool follow)
	{
		State &s = S();
		s.following = follow && s.selected != 0;
		s.centered = false;
	}

	bool IsFollowing()
	{
		return S().following;
	}

	void Frame(const Point2 &place)
	{
		Follow(false);
		EditorCamera::Frame({ place.x, ViewportView::GroundHeight(place.x, place.z), place.z }, 120.0);
	}

	bool GetFrameBox(ViewFraming::Box &box)
	{
		const State &s = S();
		const Shown *shown = FindShown(s, s.selected);
		if (!shown || s.selectionRevision != EditorSelection::GetRevision())
			return false;
		const AircraftShape shape = GetAircraftShape(shown->type);
		const Point3 center = GetCenter(*shown);
		box.Add(ViewFraming::Point{ center.x, center.y, center.z });
		box.Inflate(std::max(shape.length, shape.wingspan));
		return true;
	}

	std::string GetShortName(const uint32_t id, const std::string &airline)
	{
		return airline.empty() ? "#" + std::to_string(id) : GetCallsign(airline, id);
	}

	std::string GetName(const uint32_t id, const std::string &airline, const AircraftType &type)
	{
		// TRANSLATORS: A simulated aircraft: its callsign ("UAL184", "#12"), its kind ("Jet") and its size letter
		return TrF("{} {} {}", GetShortName(id, airline), Tr(GetAircraftKindName(type.kind)), GetWidthClassLetter(type.widthClass));
	}

	std::string GetWaitText(const TrafficAircraft &aircraft)
	{
		if (aircraft.waitedSteps < TrafficSimulation::STEPS_PER_SECOND)
			return {};		// It only slows down
		const std::vector<TaxiGraphRunway> &runways = EditorTraffic::GetGraph(TrafficNetwork::Aircraft).GetRunways();
		const std::string runway = aircraft.waitRunway < runways.size() ? runways[aircraft.waitRunway].ends[0] + "/" + runways[aircraft.waitRunway].ends[1] : aircraft.runway;
		const TrafficAircraft *cause = S().playback.GetRun().Find(aircraft.waitsFor);
		const std::string other = cause ? GetShortName(cause->id, cause->airline) : std::string();
		switch (aircraft.wait)
		{
			case TrafficWait::None:			break;
			// TRANSLATORS: What a simulated aircraft waits for: the first {} is another aircraft's callsign ("UAL184", "#12")
			case TrafficWait::Aircraft:		return other.empty() ? Tr("Another aircraft") : TrF("{} ahead", other);
			case TrafficWait::Oncoming:		return other.empty() ? Tr("Another aircraft") : TrF("{} coming the other way", other);
			case TrafficWait::Runway:		return !other.empty() ? TrF("{} on runway {}", other, runway) : TrF("Runway {} in use", runway);
			case TrafficWait::Arrival:		return !other.empty() ? TrF("{} landing on runway {}", other, runway) : TrF("An arrival on runway {}", runway);
			case TrafficWait::Spacing:		return !other.empty() ? TrF("Distance to {} on runway {}", other, runway) : TrF("Distance to the one before on runway {}", runway);
			// TRANSLATORS: What a simulated aircraft waits for: {} is its airline's code ("UAL")
			case TrafficWait::RampStart:	return aircraft.airline.empty() ? Tr("A free ramp start that fits") : TrF("A free ramp start for {} that fits", CapitalizeAirline(aircraft.airline));
			case TrafficWait::Route:		return Tr("No taxi route gets it there");
		}
		return {};
	}

	const std::vector<Way> &GetWaysAhead()
	{
		return S().ways;
	}
}

// -------------------------------------------------------
