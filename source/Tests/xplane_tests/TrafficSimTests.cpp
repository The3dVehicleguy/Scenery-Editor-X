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
 * TrafficSimTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "TrafficTestAirport.h"
#include <SceneryEditorX/xplane/xp_traffic_sim.h>
#include <SceneryEditorX/xplane/xp_traffic_timeline.h>
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;
using Catch::Approx;
using TrafficTest::CompleteField;

namespace Catch
{
	template<>
	struct StringMaker<TrafficPhase>
	{
		static std::string convert(const TrafficPhase phase) { return GetTrafficPhaseName(phase).text; }
	};
}

namespace
{
	using Phase = TrafficPhase;

	TrafficScenario Only(const int arrivals, const int departures)
	{
		TrafficScenario scenario;
		scenario.weather.windDirection = 270;	// "West": runway 27
		scenario.weather.windSpeedKnots = 10;
		scenario.arrivalsPerHour = arrivals;
		scenario.departuresPerHour = departures;
		scenario.parkedShare = 0;				// Nobody but those these tests ask for
		return scenario;
	}

	/** @brief One aircraft's trip, from the step it showed up at to the one it was last around. */
	struct Trip
	{
		std::vector<Phase> phases;				// In order, repeats left out
		std::vector<TrafficAircraft> states;	// One per step
		std::vector<TrafficPose> poses;
	};

	/** @brief Runs for some seconds and keeps every aircraft's trip. */
	std::map<uint32_t, Trip> Run(TrafficSimulation &simulation, const int seconds)
	{
		std::map<uint32_t, Trip> trips;
		for (uint32_t i = 0; i < static_cast<uint32_t>(seconds) * TrafficSimulation::STEPS_PER_SECOND; ++i)
		{
			simulation.Step();
			for (const TrafficAircraft &aircraft : simulation.GetAircraft())
			{
				Trip &trip = trips[aircraft.id];
				if (trip.phases.empty() || trip.phases.back() != aircraft.phase)
					trip.phases.push_back(aircraft.phase);
				trip.states.push_back(aircraft);
				trip.poses.push_back(simulation.GetPose(aircraft));
			}
		}
		return trips;
	}

	double Distance(const Point2 &a, const Point2 &b)
	{
		return std::hypot(a.x - b.x, a.z - b.z);
	}

	/** @brief How far a point is from the nearest taxi line, runways' included. */
	double FromNetwork(const TaxiGraph &graph, const Point2 &point)
	{
		return graph.FindNearest(point, 0, true).distance;
	}

	/** @brief The airport of these tests with more gates: a row along the apron lane. */
	struct BusyField : CompleteField
	{
		BusyField()
		{
			airport.startups.clear();
			for (int i = 0; i < 5; ++i)
				Ramp("Gate " + std::to_string(i + 1), 1050.0 + 50.0 * i, 420, 0.0f);
		}
	};
}

// -------------------------------------------------------

TEST_CASE("Aircraft types fit their size", "[xplane][traffic]")
{
	REQUIRE_FALSE(GetTrafficAircraftTypes().empty());
	for (const AircraftType &type : GetTrafficAircraftTypes())
	{
		CAPTURE(static_cast<int>(type.kind), type.widthClass);
		const AircraftShape shape = GetAircraftShape(type);
		CHECK(shape.wingspan <= GetWidthClassWingspan(type.widthClass));
		CHECK(shape.wingspan > (type.widthClass > 0 ? GetWidthClassWingspan(type.widthClass - 1) : 5.0));
		CHECK(shape.length > shape.nose + shape.wheelbase);
		CHECK(shape.nose > 0.0);
		CHECK(shape.wheelbase > 1.0);
		CHECK_FALSE(GetAircraftObjects(type, "airline").empty());
		CHECK(std::string(GetAircraftKindName(type.kind).text) != "");
	}
}

TEST_CASE("Aircraft are shown by the library objects of their size and operation", "[xplane][traffic]")
{
	CHECK(GetAircraftObjects({ AircraftKind::Jet, 2 }, "airline").front() == "lib/airport/aircraft/airliners/jet_c.obj");
	CHECK(GetAircraftObjects({ AircraftKind::Heavy, 4 }, "cargo").front() == "lib/airport/aircraft/cargo/heavy_e.obj");
	CHECK(GetAircraftObjects({ AircraftKind::Prop, 0 }, "general_aviation").front() == "lib/airport/aircraft/general_aviation/prop_a.obj");
	CHECK(GetAircraftObjects({ AircraftKind::Fighter, 0 }, "military").front() == "lib/airport/aircraft/military/fighter_a.obj");
	// Without an operation, the small ones are private
	CHECK(GetAircraftObjects({ AircraftKind::Turboprop, 1 }, "none").front() == "lib/airport/aircraft/general_aviation/turboprop_b.obj");
	CHECK(GetAircraftObjects({ AircraftKind::Jet, 2 }, "none").front() == "lib/airport/aircraft/airliners/jet_c.obj");
	// An airline's livery first, whatever it flies there, then any of the size
	const std::vector<std::string> united = GetAircraftObjects({ AircraftKind::Jet, 2 }, "cargo", "ual");
	REQUIRE(united.size() > 3);
	CHECK(united[0] == "lib/airport/aircraft/cargo/jet_c_ual.obj");
	CHECK(std::ranges::find(united, "lib/airport/aircraft/airliners/jet_c_ual.obj") < std::ranges::find(united, "lib/airport/aircraft/cargo/jet_c.obj"));
	CHECK(std::ranges::find(united, "lib/airport/aircraft/airliners/jet_c.obj") != united.end());
	// Any operation's will do before none
	const std::vector<std::string> props = GetAircraftObjects({ AircraftKind::Prop, 0 }, "airline");
	CHECK(std::ranges::find(props, "lib/airport/aircraft/general_aviation/prop_a.obj") != props.end());
}

TEST_CASE("Every traffic phase has a name", "[xplane][traffic]")
{
	std::set<std::string> names;
	for (int phase = 0; phase < TRAFFIC_PHASE_COUNT; ++phase)
		names.insert(GetTrafficPhaseName(static_cast<TrafficPhase>(phase)).text);
	CHECK(names.size() == static_cast<size_t>(TRAFFIC_PHASE_COUNT));
	CHECK_FALSE(names.contains(""));
}

TEST_CASE("A departure is pushed back, taxis to the runway in use and takes off", "[xplane][traffic]")
{
	const CompleteField field;
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	TrafficSimulation simulation(field.airport, field.projection, Only(0, 4));
	REQUIRE(simulation.CanRun());
	CHECK(simulation.GetFlow() == 1);
	const std::map<uint32_t, Trip> trips = Run(simulation, 1200);
	REQUIRE_FALSE(trips.empty());
	const Trip &trip = trips.begin()->second;
	CHECK(trip.phases == std::vector<Phase>{ Phase::Parked, Phase::Pushback, Phase::EngineStart, Phase::TaxiOut, Phase::LineUp, Phase::Takeoff, Phase::Climb });
	CHECK(simulation.GetCounts().departed >= 1);
	CHECK(simulation.GetCounts().arrived == 0);
	CHECK(simulation.Find(trips.begin()->first) == nullptr);		// Gone

	const TrafficAircraft &first = trip.states.front();
	CHECK(first.departing);
	CHECK(first.runway == "27");
	CHECK(first.type == AircraftType{ AircraftKind::Jet, 2 });
	REQUIRE(first.rampStart >= 0);
	const AptStartup &gate = field.airport.startups[static_cast<size_t>(first.rampStart)];
	const Point2 stand = field.projection.ToLocal(gate.latitude, gate.longitude);

	SECTION("starting at its ramp start")
	{
		CHECK(Distance(trip.poses.front().position, stand) < 0.01);
		CHECK(trip.poses.front().heading == Approx(gate.heading).margin(0.1));
		CHECK(trip.poses.front().height == 0.0);
	}
	SECTION("moving without jumps")
	{
		for (size_t i = 1; i < trip.poses.size(); ++i)
		{
			CAPTURE(i, trip.states[i].phase);
			REQUIRE(Distance(trip.poses[i - 1].position, trip.poses[i].position) < 30.0);
			if (trip.poses[i].height == 0.0 && trip.states[i].phase != Phase::Takeoff)
				REQUIRE(Distance(trip.poses[i - 1].position, trip.poses[i].position) < 3.0);
			const double turned = std::abs(std::remainder(trip.poses[i].heading - trip.poses[i - 1].heading, 360.0));
			REQUIRE(turned < 8.0);
		}
	}
	SECTION("tail first off the gate, and nose first from then on")
	{
		for (size_t i = 1; i < trip.poses.size(); ++i)
		{
			const Point2 &a = trip.poses[i - 1].position, &b = trip.poses[i].position;
			if (Distance(a, b) < 0.05)
				continue;
			const double heading = trip.poses[i].heading / 57.29577951308232;
			const double ahead = (b.x - a.x) * std::sin(heading) - (b.z - a.z) * std::cos(heading);
			CAPTURE(i, trip.states[i].phase);
			REQUIRE((trip.states[i].phase == Phase::Pushback ? ahead < 0.0 : ahead > 0.0));
		}
	}
	SECTION("on the taxi lines")
	{
		for (size_t i = 0; i < trip.poses.size(); ++i)
		{
			CAPTURE(i);
			if (trip.states[i].phase == Phase::TaxiOut)
				REQUIRE(FromNetwork(graph, trip.poses[i].position) < 12.0);		// Corners are cut a little
		}
	}
	SECTION("down the runway and up")
	{
		double before = 0.0;
		for (size_t i = 0; i < trip.poses.size(); ++i)
		{
			const TrafficPose &pose = trip.poses[i];
			if (trip.states[i].phase == Phase::Takeoff)
			{
				CHECK(pose.heading == Approx(270.0).margin(0.5));
				CHECK(std::abs(pose.position.z) < 0.5);
			}
			if (trip.states[i].phase == Phase::Climb)
				CHECK(pose.height > 0.0);
			else
				CHECK(pose.height == 0.0);
			CHECK(pose.height >= before);
			before = pose.height;
		}
		CHECK(before > 300.0);
	}
}

TEST_CASE("An arrival lands, taxis in and parks", "[xplane][traffic]")
{
	const CompleteField field;
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	TrafficSimulation simulation(field.airport, field.projection, Only(4, 0));
	const std::map<uint32_t, Trip> trips = Run(simulation, 1200);
	REQUIRE_FALSE(trips.empty());
	const Trip &trip = trips.begin()->second;
	std::vector<Phase> phases = trip.phases;
	std::erase(phases, Phase::Holding);
	CHECK(phases == std::vector<Phase>{ Phase::Approach, Phase::Landing, Phase::TaxiIn, Phase::Parked });
	CHECK(simulation.GetCounts().arrived >= 1);
	CHECK(simulation.GetCounts().departed == 0);

	const TrafficAircraft &last = trip.states.back();
	CHECK(last.runway == "27");
	REQUIRE(last.rampStart >= 0);
	const AptStartup &gate = field.airport.startups[static_cast<size_t>(last.rampStart)];
	CHECK(Distance(trip.poses.back().position, field.projection.ToLocal(gate.latitude, gate.longitude)) < 0.05);
	CHECK(trip.poses.back().heading == Approx(gate.heading).margin(0.1));

	double touchdown = 0.0;
	double previousHeight = 1e9;
	for (size_t i = 0; i < trip.poses.size(); ++i)
	{
		const TrafficPose &pose = trip.poses[i];
		CAPTURE(i, trip.states[i].phase);
		if (trip.states[i].phase == Phase::Holding)
			continue;
		REQUIRE(pose.height <= previousHeight);
		if (pose.height == 0.0 && previousHeight > 0.0)
			touchdown = pose.position.x;
		previousHeight = pose.height;
		if (trip.states[i].phase == Phase::Approach)
		{
			REQUIRE(pose.height > 0.0);
			REQUIRE(pose.heading == Approx(270.0).margin(0.5));
		}
		if (trip.states[i].phase == Phase::TaxiIn && FromNetwork(graph, pose.position) > 12.0)
			REQUIRE(Distance(pose.position, trip.poses.back().position) < 101.0);	// From the lane to the gate
		if (i > 0 && trip.states[i - 1].phase != Phase::Holding)
			REQUIRE(Distance(trip.poses[i - 1].position, pose.position) < 20.0);
	}
	CHECK(touchdown < 1900.0);		// Past the threshold of 27, at 2000 m east
	CHECK(touchdown > 1500.0);
}

TEST_CASE("The same airport, scenario and seed give the same run", "[xplane][traffic]")
{
	const BusyField field;
	TrafficScenario scenario = Only(12, 12);
	const auto run = [&]
	{
		TrafficSimulation simulation(field.airport, field.projection, scenario);
		for (int i = 0; i < 6000; ++i)
			simulation.Step();
		return simulation.GetFingerprint();
	};
	const uint64_t first = run();
	CHECK(run() == first);

	SECTION("A copy goes on the same way")
	{
		TrafficSimulation simulation(field.airport, field.projection, scenario);
		for (int i = 0; i < 2500; ++i)
			simulation.Step();
		TrafficSimulation copy = simulation;
		for (int i = 0; i < 500; ++i)
			simulation.Step();
		for (int i = 0; i < 3500; ++i)
			copy.Step();
		CHECK(copy.GetFingerprint() == first);
	}
	SECTION("Another seed doesn't")
	{
		scenario.seed = 43;
		CHECK(run() != first);
	}
}

TEST_CASE("Aircraft keep off each other and off a runway in use", "[xplane][traffic]")
{
	const BusyField field;
	const uint32_t seed = GENERATE(1u, 2u, 3u, 4u);
	CAPTURE(seed);
	TrafficScenario scenario = Only(14, 14);
	scenario.seed = seed;
	TrafficSimulation simulation(field.airport, field.projection, scenario);
	for (int i = 0; i < 3600 * 4; ++i)
	{
		simulation.Step();
		std::vector<const TrafficAircraft *> users;		// Taking off or landing
		int onRunway = 0;
		const std::vector<TrafficAircraft> &aircraft = simulation.GetAircraft();
		for (const TrafficAircraft &one : aircraft)
		{
			const TrafficPose pose = simulation.GetPose(one);
			const bool above = pose.position.x > -20.0 && pose.position.x < 2020.0 && std::abs(pose.position.z) < 25.0 && pose.height < 15.0;
			if (one.phase == Phase::Holding || !above)
				continue;
			++onRunway;
			if (one.phase == Phase::Takeoff || one.phase == Phase::Landing)
				users.push_back(&one);
		}
		CAPTURE(i, onRunway);
		REQUIRE((users.empty() || onRunway == 1));

		for (size_t a = 0; a < aircraft.size(); ++a)
		{
			for (size_t b = a + 1; b < aircraft.size(); ++b)
			{
				if (!TrafficSimulation::IsVisible(aircraft[a]) || !TrafficSimulation::IsVisible(aircraft[b]))
					continue;
				const TrafficPose one = simulation.GetPose(aircraft[a]), other = simulation.GetPose(aircraft[b]);
				if (one.height > 0.0 || other.height > 0.0)
					continue;
				CAPTURE(aircraft[a].id, aircraft[b].id, aircraft[a].phase, aircraft[b].phase);
				REQUIRE(Distance(one.position, other.position) > 25.0);
			}
		}
	}
	// Traffic keeps moving: most of what was asked for got there
	CHECK(simulation.GetCounts().arrived >= 10);
	CHECK(simulation.GetCounts().departed >= 10);
}

TEST_CASE("An arrival waits away from the airport until a ramp start is free", "[xplane][traffic]")
{
	CompleteField field;
	field.airport.startups.resize(1);
	TrafficSimulation simulation(field.airport, field.projection, Only(30, 0));
	Run(simulation, 1800);
	CHECK(simulation.GetCounts().arrived == 1);
	const auto waiting = std::ranges::find_if(simulation.GetAircraft(), [](const TrafficAircraft &aircraft) { return aircraft.phase == Phase::Holding; });
	REQUIRE(waiting != simulation.GetAircraft().end());
	CHECK(waiting->wait == TrafficWait::RampStart);
	CHECK(waiting->waitedSteps > 0);
	CHECK_FALSE(TrafficSimulation::IsVisible(*waiting));
}

TEST_CASE("A run uses the runways of its flow", "[xplane][traffic]")
{
	CompleteField field;
	TrafficScenario scenario = Only(0, 20);
	const auto runways = [&]
	{
		TrafficSimulation simulation(field.airport, field.projection, scenario);
		std::set<std::string> used;
		for (const auto &[id, trip] : Run(simulation, 600))
			used.insert(trip.states.back().runway);
		return used;
	};
	using Names = std::set<std::string>;
	CHECK(runways() == Names{ "27" });

	SECTION("the one the wind picks")
	{
		scenario.weather.windDirection = 90;
		CHECK(runways() == Names{ "09" });
	}
	SECTION("or the one asked for")
	{
		scenario.flow = 0;
		CHECK(runways() == Names{ "09" });
	}
	SECTION("with rules for some aircraft and headings first")
	{
		field.airport.flows[1].runwayUses.insert(field.airport.flows[1].runwayUses.begin(), 3, AptRunwayUse{});
		std::vector<AptRunwayUse> &uses = field.airport.flows[1].runwayUses;
		uses[0].runway = uses[1].runway = uses[2].runway = "09";
		uses[0].aircraftTypes = "props";
		uses[1].departures = false;
		uses[2].onCourseFrom = 90;
		uses[2].onCourseTo = 89;		// Every course but 90: some of this run's
		CHECK(runways().contains("09"));
		uses[2].aircraftTypes = "heavy";
		CHECK(runways() == Names{ "27" });
	}
	SECTION("without a flow, the one into the wind")
	{
		field.airport.flows.clear();
		CHECK(runways() == Names{ "27" });
		scenario.weather.windDirection = 60;
		CHECK(runways() == Names{ "09" });
	}
}

TEST_CASE("A run's aircraft come in the sizes asked for", "[xplane][traffic]")
{
	CompleteField field;
	field.airport.startups.clear();
	field.Ramp("C1", 1050, 450, 0.0f, "C");
	field.Ramp("C2", 1120, 450, 0.0f, "C");
	field.Ramp("A1", 1200, 380, 0.0f, "A", "tie_down").aircraftTypes = "props";
	field.Ramp("A2", 1240, 380, 0.0f, "A", "tie_down").aircraftTypes = "props";
	TrafficScenario scenario = Only(0, 20);
	const auto sizes = [&]
	{
		TrafficSimulation simulation(field.airport, field.projection, scenario);
		std::set<int> found;
		for (const auto &[id, trip] : Run(simulation, 1800))
			found.insert(trip.states.back().type.widthClass);
		return found;
	};
	CHECK(sizes() == std::set<int>{ 0, 2 });
	scenario.sizeShares[2] = 0;
	CHECK(sizes() == std::set<int>{ 0 });
	scenario.sizeShares.fill(0);
	CHECK(sizes().empty());
	CHECK_FALSE(TrafficSimulation(field.airport, field.projection, scenario).CanRun());
}

TEST_CASE("A run knows which aircraft it can bring", "[xplane][traffic]")
{
	CompleteField field;
	field.Ramp("A1", 1200, 380, 0.0f, "A", "tie_down").aircraftTypes = "props";
	field.Ramp("A2", 1240, 380, 0.0f, "A", "tie_down").aircraftTypes = "props";
	TrafficScenario scenario = Only(0, 20);
	TrafficSimulation simulation(field.airport, field.projection, scenario);
	const std::vector<AircraftUse> uses = simulation.GetPossibleAircraft();
	for (size_t i = 0; i < uses.size(); ++i)
		CHECK(std::count(uses.begin(), uses.end(), uses[i]) == 1);
	for (const auto &[id, trip] : Run(simulation, 1800))
	{
		const TrafficAircraft &aircraft = trip.states.back();
		CHECK(std::count(uses.begin(), uses.end(), AircraftUse{ aircraft.type, aircraft.operation }) == 1);
	}
	const auto has = [](const std::vector<AircraftUse> &list, const int size)
	{
		return std::any_of(list.begin(), list.end(), [&](const AircraftUse &use) { return use.type.widthClass == size; });
	};
	CHECK(has(uses, 0));
	CHECK(has(uses, 2));
	CHECK_FALSE(has(uses, 5));

	scenario.sizeShares[2] = 0;		// Sizes that aren't asked for don't come
	CHECK_FALSE(has(TrafficSimulation(field.airport, field.projection, scenario).GetPossibleAircraft(), 2));
	CHECK(TrafficSimulation(field.airport, field.projection, Only(0, 0)).GetPossibleAircraft().empty());
	CHECK(TrafficSimulation().GetPossibleAircraft().empty());
}

TEST_CASE("There is nothing to run without taxi routes, ramp starts or traffic", "[xplane][traffic]")
{
	CompleteField field;
	CHECK(TrafficSimulation(field.airport, field.projection, Only(5, 5)).CanRun());
	CHECK_FALSE(TrafficSimulation(field.airport, field.projection, Only(0, 0)).CanRun());
	CHECK_FALSE(TrafficSimulation().CanRun());
	SECTION("no ramp starts")
	{
		field.airport.startups.clear();
	}
	SECTION("only helicopters'")
	{
		for (AptStartup &startup : field.airport.startups)
			startup.aircraftTypes = "helos";
	}
	SECTION("no taxi routes")
	{
		field.airport.taxiNetwork.reset();
	}
	TrafficSimulation simulation(field.airport, field.projection, Only(5, 5));
	CHECK_FALSE(simulation.CanRun());
	CHECK(Run(simulation, 60).empty());
}

TEST_CASE("A pose between two steps is between their places", "[xplane][traffic]")
{
	const CompleteField field;
	TrafficSimulation simulation(field.airport, field.projection, Only(0, 20));
	const TrafficAircraft *moving = nullptr;
	for (int i = 0; i < 4000 && !moving; ++i)
	{
		simulation.Step();
		for (const TrafficAircraft &aircraft : simulation.GetAircraft())
		{
			if (aircraft.phase == Phase::TaxiOut && aircraft.speed > 5000)
				moving = &aircraft;
		}
	}
	REQUIRE(moving);
	const Point2 before = simulation.GetPose(*moving, 0.0).position, after = simulation.GetPose(*moving).position;
	const Point2 between = simulation.GetPose(*moving, 0.5).position;
	CHECK(Distance(before, after) > 1.0);
	CHECK(Distance(before, between) == Approx(Distance(before, after) / 2.0).margin(0.02));
	CHECK(simulation.GetWayAhead(*moving).size() > 1);
	CHECK(Distance(simulation.GetWayAhead(*moving).front(), after) < 0.01);
}

TEST_CASE("A run goes on where it was when its airport is edited", "[xplane][traffic]")
{
	BusyField field;
	TrafficSimulation simulation(field.airport, field.projection, Only(12, 12));
	// Until aircraft are in all kinds of places
	std::set<Phase> phases;
	for (int i = 0; i < 20000 && !(phases.contains(Phase::TaxiOut) && phases.contains(Phase::TaxiIn) && phases.contains(Phase::Parked)); ++i)
	{
		simulation.Step();
		phases.clear();
		for (const TrafficAircraft &aircraft : simulation.GetAircraft())
			phases.insert(aircraft.phase);
	}
	REQUIRE(phases.contains(Phase::TaxiOut));
	const auto find = [&](const Phase phase)
	{
		return *std::ranges::find_if(simulation.GetAircraft(), [&](const TrafficAircraft &aircraft) { return aircraft.phase == phase; });
	};

	SECTION("nothing jumps")
	{
		for (int change = 0; change < 60; ++change)
		{
			const TrafficSimulation before = simulation;
			simulation.ChangeAirport(field.airport, field.projection);
			CHECK_FALSE(simulation.IsAtSameAirport(before));
			REQUIRE(simulation.GetAircraft().size() == before.GetAircraft().size());
			for (size_t i = 0; i < before.GetAircraft().size(); ++i)
			{
				const TrafficAircraft &was = before.GetAircraft()[i], &is = simulation.GetAircraft()[i];
				if (!TrafficSimulation::IsVisible(was) || !TrafficSimulation::IsVisible(is))
					continue;
				CAPTURE(change, was.id, was.phase, is.phase);
				const TrafficPose a = before.GetPose(was), b = simulation.GetPose(is);
				CHECK(Distance(a.position, b.position) < 1.0);
				CHECK(a.height == Approx(b.height).margin(1.0));
				CHECK(std::abs(std::remainder(a.heading - b.heading, 360.0)) < 12.0);
			}
			for (int i = 0; i < 97; ++i)
				simulation.Step();
		}
		// And it all still works
		const TrafficCounts counts = simulation.GetCounts();
		Run(simulation, 1800);
		CHECK(simulation.GetCounts().arrived >= counts.arrived + 3);
		CHECK(simulation.GetCounts().departed >= counts.departed + 3);
	}
	SECTION("without its taxiways, an aircraft waits where it is until there is a way again")
	{
		const TrafficAircraft was = find(Phase::TaxiOut);
		const Point2 place = simulation.GetPose(was).position;
		const AptAirport complete = field.airport;
		field.airport.taxiNetwork->edges.clear();
		simulation.ChangeAirport(field.airport, field.projection);
		Run(simulation, 60);
		const TrafficAircraft *waiting = simulation.Find(was.id);
		REQUIRE(waiting);
		CHECK(waiting->wait == TrafficWait::Route);
		CHECK(Distance(simulation.GetPose(*waiting).position, place) < 30.0);		// It takes that to stop

		simulation.ChangeAirport(complete, field.projection);
		Run(simulation, 900);
		CHECK_FALSE(simulation.Find(was.id));		// Gone, into the sky
	}
	SECTION("around a taxiway that is gone")
	{
		// Gate -> B -> A2 -> 27's end; with lane B's way in gone, everybody goes the other way
		field.Remove(field.laneIn);
		simulation.ChangeAirport(field.airport, field.projection);
		const TrafficCounts counts = simulation.GetCounts();
		Run(simulation, 2400);
		CHECK(simulation.GetCounts().departed > counts.departed);
	}
	SECTION("onto a taxiway that was moved")
	{
		// Taxiway A 80 ft farther north, with everybody on it
		for (const int node : { field.a0, field.a1, field.a2 })
		{
			AptTaxiNode &moved = field.airport.taxiNetwork->nodes[static_cast<size_t>(node)];
			field.Place(1000.0 * (node == field.a0 ? 0 : node == field.a1 ? 1 : 2), 225.0, moved.latitude, moved.longitude);
		}
		const TrafficSimulation before = simulation;
		simulation.ChangeAirport(field.airport, field.projection);
		for (const TrafficAircraft &was : before.GetAircraft())
		{
			const TrafficAircraft *is = simulation.Find(was.id);
			REQUIRE(is);
			if (TrafficSimulation::IsVisible(was) && TrafficSimulation::IsVisible(*is))
				CHECK(Distance(before.GetPose(was).position, simulation.GetPose(*is).position) < 1.0);
		}
		const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
		Run(simulation, 120);
		for (const TrafficAircraft &aircraft : simulation.GetAircraft())
		{
			CAPTURE(aircraft.id);
			if (aircraft.phase == Phase::TaxiOut && aircraft.speed > 0)
				CHECK(FromNetwork(graph, simulation.GetPose(aircraft).position) < 20.0);
		}
		const TrafficCounts counts = simulation.GetCounts();
		Run(simulation, 2400);
		CHECK(simulation.GetCounts().departed > counts.departed);
		CHECK(simulation.GetCounts().arrived > counts.arrived);
	}
	SECTION("over a shorter way that wasn't there before")
	{
		const TrafficAircraft was = find(Phase::TaxiOut);
		const auto wayLeft = [&](const TrafficAircraft &aircraft)
		{
			const std::vector<Point2> way = simulation.GetWayAhead(aircraft);
			double length = 0.0;
			for (size_t i = 1; i < way.size(); ++i)
				length += Distance(way[i - 1], way[i]);
			return length;
		};
		const double before = wayLeft(was);
		// Straight from where it is to the runway's end it takes off from
		const Point2 here = simulation.GetPose(was).position;
		const int start = field.Node(here.x, -here.z), end = was.runway == "27" ? field.h2 : field.h0;
		field.Edge(start, end, "Z");
		simulation.ChangeAirport(field.airport, field.projection);
		CHECK(wayLeft(*simulation.Find(was.id)) <= before + 1.0);
	}
	SECTION("to the runway the flow now takes off from")
	{
		const TrafficAircraft was = find(Phase::TaxiOut);
		REQUIRE((was.runway == "09" || was.runway == "27"));
		const std::string other = was.runway == "09" ? "27" : "09";
		for (AptFlow &flow : field.airport.flows)
			flow.runwayUses.front().runway = other;
		simulation.ChangeAirport(field.airport, field.projection);
		CHECK(simulation.Find(was.id)->runway == other);
		Run(simulation, 1200);
		CHECK_FALSE(simulation.Find(was.id));
	}
	SECTION("aircraft on a ramp start that is gone are too")
	{
		const TrafficAircraft parked = find(Phase::Parked);
		field.airport.startups.erase(field.airport.startups.begin() + parked.rampStart);
		simulation.ChangeAirport(field.airport, field.projection);
		CHECK_FALSE(simulation.Find(parked.id));
		for (const TrafficAircraft &aircraft : simulation.GetAircraft())
		{
			if (aircraft.phase == Phase::Parked)
				CHECK(aircraft.rampStart < static_cast<int>(field.airport.startups.size()));
		}
	}
	SECTION("ramp starts keep their aircraft when others come before them")
	{
		const TrafficAircraft parked = find(Phase::Parked);
		const Point2 place = simulation.GetPose(parked).position;
		AptStartup other = field.airport.startups.front();
		other.name = "New";
		field.airport.startups.insert(field.airport.startups.begin(), other);
		simulation.ChangeAirport(field.airport, field.projection);
		REQUIRE(simulation.Find(parked.id));
		CHECK(Distance(simulation.GetPose(*simulation.Find(parked.id)).position, place) < 0.1);
	}
	SECTION("without its runway, nothing comes or goes")
	{
		field.airport.runways.clear();
		simulation.ChangeAirport(field.airport, field.projection);
		const TrafficCounts counts = simulation.GetCounts();
		Run(simulation, 600);
		CHECK(simulation.GetCounts().arrived == counts.arrived);
	}
}

TEST_CASE("A run copes with any edits of its airport", "[xplane][traffic]")
{
	const BusyField complete;
	uint32_t random = GENERATE(1u, 2u, 3u, 4u);
	CAPTURE(random);
	const auto pick = [&](const size_t count)
	{
		random = random * 1664525u + 1013904223u;
		return static_cast<size_t>(random >> 8) % count;
	};
	TrafficSimulation simulation(complete.airport, complete.projection, Only(20, 20));
	for (int change = 0; change < 150; ++change)
	{
		for (size_t i = 0; i < 60 + pick(240); ++i)
			simulation.Step();
		BusyField field;
		for (size_t edits = pick(4); edits-- > 0;)
		{
			std::vector<AptTaxiEdge> &edges = field.airport.taxiNetwork->edges;
			AptTaxiNode &node = field.airport.taxiNetwork->nodes[pick(field.airport.taxiNetwork->nodes.size())];
			switch (pick(8))
			{
				case 0:
				case 1: field.Remove(pick(edges.size())); break;
				case 2: node.latitude += 0.0003; break;
				case 3: node.longitude -= 0.0005; break;
				case 4: field.airport.startups.erase(field.airport.startups.begin() + static_cast<std::ptrdiff_t>(pick(field.airport.startups.size()))); break;
				case 5: field.airport.startups[pick(field.airport.startups.size())].latitude += 0.0002; break;
				case 6: std::reverse(field.airport.startups.begin(), field.airport.startups.end()); break;
				default:
					if (pick(3) == 0)
						field.airport.runways.clear();
					else
						field.airport.flows.clear();
			}
		}
		const TrafficSimulation before = simulation;
		simulation.ChangeAirport(field.airport, field.projection);
		CAPTURE(change);
		for (const TrafficAircraft &is : simulation.GetAircraft())
		{
			const TrafficAircraft *was = before.Find(is.id);
			REQUIRE(was);
			if (!TrafficSimulation::IsVisible(is) || is.phase == Phase::Parked)
				continue;
			CAPTURE(is.id, was->phase, is.phase);
			CHECK(Distance(before.GetPose(*was).position, simulation.GetPose(is).position) < 1.0);
		}
	}
	// Whatever happened, at the complete airport it all goes on
	simulation.ChangeAirport(complete.airport, complete.projection);
	Run(simulation, 2400);
	const TrafficCounts counts = simulation.GetCounts();
	Run(simulation, 1800);
	CHECK(simulation.GetCounts().arrived >= counts.arrived + 3);
	CHECK(simulation.GetCounts().departed >= counts.departed + 3);
}

TEST_CASE("Aircraft raise and lower their nose smoothly", "[xplane][traffic]")
{
	BusyField field;
	TrafficSimulation simulation(field.airport, field.projection, Only(12, 12));
	std::map<uint32_t, double> last;
	double highest = 0.0, sharpest = 0.0, lowest = 0.0, onGround = 0.0;
	for (int step = 0; step < 45 * 60 * 4; ++step)
	{
		simulation.Step();
		for (const TrafficAircraft &aircraft : simulation.GetAircraft())
		{
			if (!TrafficSimulation::IsVisible(aircraft))
				continue;
			const TrafficPose pose = simulation.GetPose(aircraft);
			highest = std::max(highest, pose.pitch);
			lowest = std::min(lowest, pose.pitch);
			if (aircraft.phase == TrafficPhase::TaxiIn || aircraft.phase == TrafficPhase::TaxiOut || aircraft.phase == TrafficPhase::Parked)
				onGround = std::max(onGround, std::abs(pose.pitch));
			if (const auto before = last.find(aircraft.id); before != last.end())
				sharpest = std::max(sharpest, std::abs(pose.pitch - before->second));
			last[aircraft.id] = pose.pitch;
		}
	}
	CHECK(simulation.GetCounts().arrived > 0);
	CHECK(simulation.GetCounts().departed > 0);
	CHECK(highest > 5.0);
	CHECK(highest < 20.0);
	CHECK(lowest == 0.0);			// An airliner comes in nose up too
	CHECK(onGround == 0.0);
	CHECK(sharpest < 2.0);			// Degrees in a quarter of a second
}

TEST_CASE("Aircraft in the air are as high as over the runway they come from or go to", "[xplane][traffic]")
{
	// Hills on the way in don't lift an aircraft: its height is over the place it lands on or took off from
	BusyField field;
	TrafficSimulation simulation(field.airport, field.projection, Only(12, 12));
	std::map<uint32_t, Point2> places;
	int landed = 0, left = 0;
	for (int step = 0; step < 45 * 60 * 4; ++step)
	{
		simulation.Step();
		for (const TrafficAircraft &aircraft : simulation.GetAircraft())
		{
			if (!TrafficSimulation::IsVisible(aircraft))
				continue;
			const TrafficPose pose = simulation.GetPose(aircraft);
			const auto known = places.find(aircraft.id);
			if (pose.height > 0.0)
			{
				if (known == places.end())
				{
					// Taking off it is right behind, coming in still ahead
					if (aircraft.departing)
						CHECK(Distance(pose.position, pose.heightFrom) < 100.0);
					places[aircraft.id] = pose.heightFrom;
					left += aircraft.departing ? 1 : 0;
				}
				else if (Distance(known->second, pose.heightFrom) > 0.01)
					FAIL_CHECK("The place its height is from moved, #" << aircraft.id);
			}
			else
			{
				if (Distance(pose.heightFrom, pose.position) > 0.001)
					FAIL_CHECK("On the ground its height is from elsewhere, #" << aircraft.id);
				if (known != places.end())
				{
					CHECK(Distance(known->second, pose.position) < 100.0);	// Where it touches down
					places.erase(known);
					++landed;
				}
			}
		}
	}
	CHECK(landed > 0);
	CHECK(left > 0);
}

TEST_CASE("A runway end is found by its name, with or without a number", "[xplane][traffic]")
{
	const auto runwayOf = [](const std::string &first, const std::string &second, const std::string &used)
	{
		CompleteField field;
		field.airport.runways[0].ends[0].designator = first;
		field.airport.runways[0].ends[1].designator = second;
		for (AptTaxiEdge &edge : field.airport.taxiNetwork->edges)
		{
			for (auto &zone : edge.activeZones)
				zone.runways = first + "," + second;
			if (edge.restriction == "runway")
				edge.name = first + "/" + second;
		}
		field.airport.flows.clear();
		field.Wind("Any", 0, 359, used);
		TrafficSimulation simulation(field.airport, field.projection, Only(0, 60));
		const std::map<uint32_t, Trip> trips = Run(simulation, 240);
		return trips.empty() ? std::string("none") : trips.begin()->second.states.front().runway;
	};
	CHECK(runwayOf("09", "27", "27") == "27");
	CHECK(runwayOf("09", "27", "9") == "09");		// As the taxi graph takes them
	CHECK(runwayOf("E", "W", "E") == "E");
	CHECK(runwayOf("E", "W", "W") == "W");
}

TEST_CASE("An aircraft exactly beside its taxi line is always pushed back", "[xplane][traffic]")
{
	// Not at gates, where all are: whether the line is ahead or behind mustn't come down to the last bit
	for (const double north : { 335.0, 365.0 })
	{
		for (int east = 1020; east <= 1280; east += 20)
		{
			CAPTURE(east, north);
			CompleteField field;
			field.airport.startups.clear();
			field.Ramp("A1", east, north, 90.0f, "A", "tie_down").aircraftTypes = "props";
			TrafficSimulation simulation(field.airport, field.projection, Only(0, 60));
			const std::map<uint32_t, Trip> trips = Run(simulation, 240);
			REQUIRE_FALSE(trips.empty());
			const std::vector<Phase> &phases = trips.begin()->second.phases;
			REQUIRE(phases.size() > 1);
			CHECK(phases[1] == Phase::Pushback);
		}
	}
}

TEST_CASE("Every platform runs the same traffic", "[xplane][traffic]")
{
	// The number of this run on Windows: Linux and macOS have to get it too. It changes with every change to how traffic moves
	const BusyField field;
	TrafficSimulation simulation(field.airport, field.projection, Only(12, 12));
	for (int i = 0; i < 3600 * 4; ++i)
		simulation.Step();
	CHECK(simulation.GetCounts().arrived + simulation.GetCounts().departed > 15);
	CHECK(simulation.GetFingerprint() == 12278400982001674708ull);
}

TEST_CASE("A timeline shows a run at any time", "[xplane][traffic]")
{
	BusyField field;
	const TrafficSimulation start(field.airport, field.projection, Only(12, 12));
	const auto runTo = [&](const uint64_t step)
	{
		TrafficSimulation simulation = start;
		while (simulation.GetSteps() < step)
			simulation.Step();
		return simulation.GetFingerprint();
	};
	constexpr uint32_t ALL = 1000000;

	TrafficTimeline timeline(start);
	CHECK(timeline.GetEnd() == 0);
	REQUIRE(timeline.MoveTo(5000, ALL));
	CHECK(timeline.GetRun().GetSteps() == 5000);
	CHECK(timeline.GetEnd() == 5000);
	CHECK(timeline.GetRun().GetFingerprint() == runTo(5000));

	SECTION("back and on again")
	{
		for (const uint64_t step : { uint64_t(4999), uint64_t(1234), uint64_t(240), uint64_t(0), uint64_t(3000), uint64_t(5200) })
		{
			CAPTURE(step);
			REQUIRE(timeline.MoveTo(step, ALL));
			CHECK(timeline.GetRun().GetFingerprint() == runTo(step));
		}
		CHECK(timeline.GetEnd() == 5200);
	}
	SECTION("a bit at a time")
	{
		CHECK_FALSE(timeline.MoveTo(5100, 40));
		CHECK(timeline.GetRun().GetSteps() == 5040);
		CHECK_FALSE(timeline.MoveTo(5100, 40));
		CHECK(timeline.MoveTo(5100, 40));
		CHECK(timeline.GetRun().GetFingerprint() == runTo(5100));
		// Back: from the minute before
		CHECK_FALSE(timeline.MoveTo(1000, 30));
		CHECK(timeline.GetRun().GetSteps() == 990);
		CHECK(timeline.MoveTo(1000, 30));
		CHECK(timeline.GetRun().GetFingerprint() == runTo(1000));
	}
	SECTION("jumping over what it knows takes no work")
	{
		REQUIRE(timeline.MoveTo(0, ALL));
		CHECK(timeline.MoveTo(4801, 1));
		CHECK(timeline.GetRun().GetFingerprint() == runTo(4801));
	}
	SECTION("with an airport that is edited on the way")
	{
		TrafficSimulation edited = timeline.GetRun();
		field.Remove(field.laneIn);
		edited.ChangeAirport(field.airport, field.projection);
		timeline.ChangeAirport(field.airport, field.projection);
		CHECK(timeline.GetRun().GetFingerprint() == edited.GetFingerprint());
		CHECK(timeline.GetEnd() == 5000);
		// What was before is as it was...
		REQUIRE(timeline.MoveTo(2400, ALL));
		TrafficSimulation earlier = start;
		while (earlier.GetSteps() < 2400)
			earlier.Step();
		REQUIRE(earlier.GetAircraft().size() == timeline.GetRun().GetAircraft().size());
		for (size_t i = 0; i < earlier.GetAircraft().size(); ++i)
		{
			if (TrafficSimulation::IsVisible(earlier.GetAircraft()[i]) && TrafficSimulation::IsVisible(timeline.GetRun().GetAircraft()[i]))
				CHECK(Distance(earlier.GetPose(earlier.GetAircraft()[i]).position, timeline.GetRun().GetPose(timeline.GetRun().GetAircraft()[i]).position) < 1.0);
		}
		// ...and goes on at the airport as it is now
		earlier.ChangeAirport(field.airport, field.projection);
		while (earlier.GetSteps() < 6000)
			earlier.Step();
		CHECK(timeline.GetEnd() == 5000);		// Moving back and going on from there doesn't change it either
		REQUIRE(timeline.MoveTo(6000, ALL));
		CHECK(timeline.GetRun().GetFingerprint() == earlier.GetFingerprint());
		CHECK(timeline.GetEnd() == 6000);
	}
	SECTION("with an airport that is edited again and again, and moved back in between")
	{
		const AptAirport first = field.airport;
		field.Remove(field.laneIn);
		const AptAirport second = field.airport;
		// What it shows is always the run as it was up to there, going on at the airport of the moment
		const auto expect = [&](const std::vector<std::pair<uint64_t, const AptAirport *>> &edits, const uint64_t step)
		{
			TrafficSimulation simulation = start;
			for (const auto &[at, airport] : edits)
			{
				while (simulation.GetSteps() < at)
					simulation.Step();
				simulation.ChangeAirport(*airport, field.projection);
			}
			while (simulation.GetSteps() < step)
				simulation.Step();
			return simulation.GetFingerprint();
		};
		timeline.ChangeAirport(second, field.projection);
		REQUIRE(timeline.MoveTo(5300, ALL));
		CHECK(timeline.GetRun().GetFingerprint() == expect({ { 5000, &second } }, 5300));
		timeline.ChangeAirport(first, field.projection);
		REQUIRE(timeline.MoveTo(5500, ALL));
		CHECK(timeline.GetRun().GetFingerprint() == expect({ { 5000, &second }, { 5300, &first } }, 5500));
		// Back to before both edits: from a copy that is two airports behind
		REQUIRE(timeline.MoveTo(3600, ALL));
		CHECK(timeline.GetRun().GetFingerprint() == expect({ { 3600, &first } }, 3600));
		timeline.ChangeAirport(second, field.projection);
		REQUIRE(timeline.MoveTo(4000, ALL));
		CHECK(timeline.GetRun().GetFingerprint() == expect({ { 3600, &first }, { 3600, &second } }, 4000));
		// Further back, on past where it was edited, and back once more
		REQUIRE(timeline.MoveTo(1200, ALL));
		REQUIRE(timeline.MoveTo(5000, ALL));
		CHECK(timeline.GetRun().GetFingerprint() == expect({ { 1200, &second } }, 5000));
		REQUIRE(timeline.MoveTo(2400, ALL));
		CHECK(timeline.GetRun().GetFingerprint() == expect({ { 1200, &second } }, 2400));
	}
}

TEST_CASE("A timeline keeps a limited number of copies, however long the run", "[xplane][traffic]")
{
	BusyField field;
	const TrafficSimulation start(field.airport, field.projection, Only(12, 12));
	constexpr uint32_t ALL = 1000000;
	constexpr uint64_t END = 3 * TrafficTimeline::MOST_KEPT * TrafficTimeline::KEPT_EVERY + 100;
	TrafficTimeline timeline(start);
	REQUIRE(timeline.MoveTo(END, ALL));

	// Without steps to work out it goes no further than the copy before
	std::vector<uint64_t> kept;
	for (uint64_t step = 0; step < END; step += TrafficTimeline::KEPT_EVERY)
	{
		(void)timeline.MoveTo(step, 0);
		CHECK(timeline.GetRun().GetSteps() <= step);
		if (kept.empty() || kept.back() != timeline.GetRun().GetSteps())
			kept.push_back(timeline.GetRun().GetSteps());
	}
	CHECK(kept.size() <= TrafficTimeline::MOST_KEPT);
	CHECK(kept.size() > TrafficTimeline::MOST_KEPT / 2);
	CHECK(kept.front() == 0);
	for (size_t i = 1; i < kept.size(); ++i)
		REQUIRE(kept[i] - kept[i - 1] == kept[1]);		// Evenly over all of it
	CHECK(timeline.GetEnd() == END);

	// Everywhere it is still the same run
	TrafficSimulation simulation = start;
	for (const uint64_t step : { uint64_t(100), 2 * kept[1] + 7, END / 2, END })
	{
		CAPTURE(step);
		while (simulation.GetSteps() < step)
			simulation.Step();
		REQUIRE(timeline.MoveTo(step, ALL));
		CHECK(timeline.GetRun().GetFingerprint() == simulation.GetFingerprint());
	}
	REQUIRE(timeline.MoveTo(1000, ALL));
	REQUIRE(timeline.MoveTo(END + 500, ALL));
	while (simulation.GetSteps() < END + 500)
		simulation.Step();
	CHECK(timeline.GetRun().GetFingerprint() == simulation.GetFingerprint());
}

TEST_CASE("An aircraft that waits keeps its way while that stays the same", "[xplane][traffic]")
{
	// More than the runway takes, and nobody comes the other way: all that changes is whose turn it is
	BusyField field;
	TrafficSimulation simulation(field.airport, field.projection, Only(0, 60));
	struct Seen
	{
		std::shared_ptr<const TrafficPlan> plan;
		std::string runway;
		uint32_t longest = 0;
	};
	std::map<uint32_t, Seen> seen;
	uint32_t longest = 0;
	for (int i = 0; i < 2 * 14400; ++i)
	{
		simulation.Step();
		for (const TrafficAircraft &aircraft : simulation.GetAircraft())
		{
			if (aircraft.phase != TrafficPhase::Parked || !aircraft.departing || !aircraft.plan)
				continue;
			Seen &last = seen[aircraft.id];
			if (last.plan && last.runway == aircraft.runway)
				REQUIRE(last.plan == aircraft.plan);
			last = { aircraft.plan, aircraft.runway, 0 };
			longest = std::max(longest, aircraft.waitedSteps);
		}
	}
	CHECK(longest > 2 * 60 * TrafficSimulation::STEPS_PER_SECOND);		// It looked for a way more than once
}

TEST_CASE("A run plays at any speed", "[xplane][traffic]")
{
	BusyField field;
	const TrafficSimulation start(field.airport, field.projection, Only(12, 12));
	const auto runTo = [&](const uint64_t step)
	{
		TrafficSimulation simulation = start;
		while (simulation.GetSteps() < step)
			simulation.Step();
		return simulation.GetFingerprint();
	};
	const auto always = [] { return true; };
	// Time for a number of turns, then none is left
	const auto turns = [](int count) { return [count]() mutable { return count-- > 0; }; };

	TrafficPlayback playback(start);
	CHECK_FALSE(playback.IsPlaying());
	CHECK(playback.GetSeconds() == 0.0);

	SECTION("nothing goes on while it is paused")
	{
		bool asked = false;
		CHECK_FALSE(playback.Update(10.0, [&] { return asked = true; }));
		CHECK_FALSE(asked);
		CHECK(playback.GetRun().GetSteps() == 0);
	}
	SECTION("in time with the clock, between two steps too")
	{
		playback.SetPlaying(true);
		CHECK(playback.Update(1.0, always));
		CHECK(playback.GetRun().GetSteps() == 4);
		CHECK(playback.GetPart() == 1.0);
		CHECK(playback.Update(0.0625, always));
		CHECK(playback.GetSeconds() == 1.0625);
		CHECK(playback.GetRun().GetSteps() == 5);		// A quarter of the way from step 4 to it
		CHECK(playback.GetPart() == 0.25);
		playback.SetSpeed(60.0);
		CHECK(playback.Update(0.5, always));
		CHECK(playback.GetSeconds() == 31.0625);
		CHECK(playback.GetRun().GetSteps() == 125);
		playback.SetPlaying(false);
		CHECK_FALSE(playback.Update(0.5, always));
		CHECK(playback.GetSeconds() == 31.0625);
	}
	SECTION("slower than asked when there is no time to work it out")
	{
		playback.SetPlaying(true);
		playback.SetSpeed(60.0);
		CHECK(playback.Update(10.0, turns(2)));
		const uint64_t reached = playback.GetRun().GetSteps();
		CHECK(reached > 0);
		CHECK(reached < 2400);
		CHECK(playback.GetSeconds() == static_cast<double>(reached) / 4.0);		// It doesn't catch up later
		CHECK_FALSE(playback.IsWorking());
		CHECK(playback.GetRun().GetFingerprint() == runTo(reached));
	}
	SECTION("it always gets on, however little time there is")
	{
		playback.SetPlaying(true);
		CHECK(playback.Update(1.0, turns(0)));
		CHECK(playback.GetRun().GetSteps() > 0);
	}
	SECTION("moved to another time")
	{
		playback.SeekTo(600.1);
		CHECK(playback.IsWorking());
		CHECK(playback.Update(0.0, turns(1)));
		CHECK(playback.IsWorking());
		CHECK(playback.GetSeconds() == 600.1);			// Where it is going
		while (playback.IsWorking())
			REQUIRE(playback.Update(0.0, turns(20)));
		CHECK(playback.GetRun().GetSteps() == 2401);
		CHECK(playback.GetPart() == Approx(0.4));
		CHECK_FALSE(playback.Update(0.0, always));
		CHECK(playback.GetEndSeconds() == 600.25);

		// Back takes it from there again
		playback.SeekTo(12.0);
		CHECK(playback.Update(0.0, always));
		CHECK(playback.GetRun().GetFingerprint() == runTo(48));
		CHECK(playback.GetEndSeconds() == 600.25);
		playback.SeekTo(-5.0);
		CHECK(playback.Update(0.0, always));
		CHECK(playback.GetSeconds() == 0.0);
	}
	SECTION("while playing, it plays on from there once it got there")
	{
		playback.SetPlaying(true);
		playback.SeekTo(300.0);
		CHECK(playback.Update(1.0, turns(1)));
		CHECK(playback.GetSeconds() == 300.0);
		while (playback.IsWorking())
			REQUIRE(playback.Update(1.0, turns(20)));
		CHECK(playback.GetSeconds() == 300.0);
		CHECK(playback.Update(1.0, always));
		CHECK(playback.GetSeconds() == 301.0);
	}
	SECTION("until a day is over")
	{
		playback = TrafficPlayback(TrafficSimulation(field.airport, field.projection, Only(0, 0)));
		playback.SeekTo(TrafficPlayback::MOST_SECONDS - 1.0);
		playback.SetPlaying(true);
		CHECK(playback.Update(0.0, always));
		CHECK(playback.Update(5.0, always));
		CHECK(playback.GetSeconds() == TrafficPlayback::MOST_SECONDS);
		CHECK_FALSE(playback.IsPlaying());
	}
	SECTION("at an airport that is edited")
	{
		playback.SeekTo(600.0);
		CHECK(playback.Update(0.0, always));
		TrafficSimulation edited = playback.GetRun();
		field.Remove(field.laneIn);
		edited.ChangeAirport(field.airport, field.projection);
		playback.ChangeAirport(field.airport, field.projection);
		CHECK(playback.GetRun().GetFingerprint() == edited.GetFingerprint());
		CHECK(playback.Update(0.0, always));			// It has to be drawn again
		CHECK_FALSE(playback.Update(0.0, always));
	}
}

// -------------------------------------------------------
