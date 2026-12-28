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
 * TrafficCheckTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "TrafficTestAirport.h"
#include <SceneryEditorX/xplane/xp_traffic_checks.h>
#include <SceneryEditorX/xplane/xp_traffic_flow.h>
#include <SceneryEditorX/xplane/xp_traffic_sim.h>
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <set>
#include <string>
#include <vector>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;
using Catch::Matchers::ContainsSubstring;
using TrafficTest::Field;

namespace Catch
{
	template<>
	struct StringMaker<TrafficCheck>
	{
		static std::string convert(const TrafficCheck check) { return std::to_string(static_cast<int>(check)) + " " + GetTrafficCheckName(check).text; }
	};
}

namespace
{
	/** @brief The small airport with nothing wrong, to break in one place and check. */
	struct CompleteField : TrafficTest::CompleteField
	{
		[[nodiscard]] std::vector<TrafficProblem> Check() const { return CheckTraffic(airport, projection); }
	};

	/** @brief The checks that found something. */
	std::set<TrafficCheck> Found(const std::vector<TrafficProblem> &problems)
	{
		std::set<TrafficCheck> checks;
		for (const TrafficProblem &problem : problems)
			checks.insert(problem.check);
		return checks;
	}

	/** @brief The one problem there is: anything else fails the test. */
	TrafficProblem Only(const std::vector<TrafficProblem> &problems, const TrafficCheck check)
	{
		CAPTURE(problems.size());
		CHECK(Found(problems) == std::set<TrafficCheck>{ check });
		REQUIRE(problems.size() == 1);
		CHECK_FALSE(problems[0].message.empty());
		return problems[0];
	}

	using Kind = TrafficElement::Kind;
}

// -------------------------------------------------------

TEST_CASE("A flow passes when one rule of every kind it has does", "[xplane][traffic]")
{
	AptFlow flow;
	TrafficWeather weather;
	CHECK(FlowPasses(flow, weather));		// No rules

	SECTION("wind")
	{
		flow.windRules = { { "KTST", 90, 179, 20 } };
		weather.windSpeedKnots = 20;
		weather.windDirection = 90;
		CHECK(FlowPasses(flow, weather));
		weather.windDirection = 179;
		CHECK(FlowPasses(flow, weather));
		weather.windDirection = 180;
		CHECK_FALSE(FlowPasses(flow, weather));
		weather.windDirection = 100;
		weather.windSpeedKnots = 21;
		CHECK_FALSE(FlowPasses(flow, weather));
		flow.windRules.push_back({ "KTST", 0, 359, 30 });
		CHECK(FlowPasses(flow, weather));
	}
	SECTION("wind through north")
	{
		flow.windRules = { { "KTST", 270, 90, 999 } };
		weather.windSpeedKnots = 10;
		for (const int direction : { 270, 359, 0, 360, 90 })
		{
			weather.windDirection = direction;
			CHECK(FlowPasses(flow, weather));
		}
		weather.windDirection = 180;
		CHECK_FALSE(FlowPasses(flow, weather));
	}
	SECTION("calm wind has no direction")
	{
		flow.windRules = { { "KTST", 90, 179, 5 } };
		weather.windDirection = 0;
		weather.windSpeedKnots = 0;
		CHECK(FlowPasses(flow, weather));
	}
	SECTION("ceiling and visibility both")
	{
		flow.ceilingRules = { { "KTST", 1000 } };
		flow.visibilityRules = { { "KTST", 3.0f } };
		CHECK(FlowPasses(flow, weather));
		weather.ceilingFt = 999;
		CHECK_FALSE(FlowPasses(flow, weather));
		weather.ceilingFt = 1000;
		weather.visibilitySm = 2.5f;
		CHECK_FALSE(FlowPasses(flow, weather));
	}
	SECTION("time of day, past midnight too")
	{
		flow.timeRules = { { 2200, 600 } };
		weather.timeUtc = 2300;
		CHECK(FlowPasses(flow, weather));
		weather.timeUtc = 559;
		CHECK(FlowPasses(flow, weather));
		weather.timeUtc = 600;
		CHECK_FALSE(FlowPasses(flow, weather));
		flow.timeRules = { { 0, 2400 } };
		CHECK(FlowPasses(flow, weather));
	}
	SECTION("a time under zero is one before midnight, as a direction under zero is one before north")
	{
		flow.timeRules = { { -200, 600 } };		// 2200 to 0600
		weather.timeUtc = 2300;
		CHECK(FlowPasses(flow, weather));
		weather.timeUtc = -100;
		CHECK(FlowPasses(flow, weather));
		weather.timeUtc = 2100;
		CHECK_FALSE(FlowPasses(flow, weather));
		flow.timeRules = { { 2200, 600 } };
		weather.timeUtc = -100;
		CHECK(FlowPasses(flow, weather));
	}
}

TEST_CASE("The first flow that passes is in use", "[xplane][traffic]")
{
	CompleteField field;
	TrafficWeather weather;
	weather.windSpeedKnots = 10;
	weather.windDirection = 90;
	CHECK(PickTrafficFlow(field.airport, weather) == 0);
	weather.windDirection = 270;
	CHECK(PickTrafficFlow(field.airport, weather) == 1);
	field.airport.flows.pop_back();
	CHECK(PickTrafficFlow(field.airport, weather) == NO_TRAFFIC_FLOW);
}

// -------------------------------------------------------

TEST_CASE("Every traffic check has a name", "[xplane][traffic]")
{
	std::set<std::string> names;
	for (int i = 0; i < static_cast<int>(TrafficCheck::Count); ++i)
		names.insert(GetTrafficCheckName(static_cast<TrafficCheck>(i)).text);
	CHECK(names.size() == static_cast<size_t>(TrafficCheck::Count));
	CHECK(names.count("") == 0);
}

TEST_CASE("A complete airport has no traffic problems", "[xplane][traffic]")
{
	const CompleteField field;
	for (const TrafficProblem &problem : field.Check())
		FAIL_CHECK(problem.message);
}

TEST_CASE("Checks find taxi lines that don't join up", "[xplane][traffic]")
{
	CompleteField field;

	SECTION("a node on no line")
	{
		const int loose = field.Node(500, 700);
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::LooseNode);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::Node, static_cast<uint32_t>(loose) } });
		REQUIRE(problem.points.size() == 1);
		CHECK(problem.points[0].z == Catch::Approx(-700.0).margin(0.01));
	}
	SECTION("lines apart from the rest, reported once per piece")
	{
		const int a = field.Node(500, 900), b = field.Node(700, 900), c = field.Node(700, 1000);
		const uint32_t first = static_cast<uint32_t>(field.Next());
		field.Edge(a, b, "Z");
		field.Edge(b, c, "Z");
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::CutOff);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::Edge, first }, { Kind::Edge, first + 1 } });
	}
	SECTION("lines that cross without a node")
	{
		field.Edge(field.h0, field.b0, "X");
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::CrossingLines);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK(problem.elements.size() == 2);
		REQUIRE(problem.points.size() == 1);
		CHECK(problem.points[0].z == Catch::Approx(-200.0).margin(0.01));
	}
	SECTION("a line that ends in the open")
	{
		field.Edge(field.b1, field.Node(1300, 900), "D");
		CHECK(Only(field.Check(), TrafficCheck::DeadEnd).severity == TrafficSeverity::Warning);
	}
	SECTION("but not a runway's line")
	{
		field.Edge(field.r2, field.Node(2004, 0), "09/27", "runway");
		CHECK(field.Check().empty());
	}
	SECTION("but not one that ends at a ramp start")
	{
		field.Ramp("Stand 9", 1300, 900, 0.0f, "C", "tie_down");
		field.Edge(field.b1, field.Node(1300, 890), "D");
		CHECK(field.Check().empty());
	}
	SECTION("one-way lines with no way out")
	{
		const int x = field.Node(1500, 500), y = field.Node(1600, 500), z = field.Node(1550, 600);
		const uint32_t in = static_cast<uint32_t>(field.Next());
		field.Edge(field.b1, x, "T", "taxiway_E", true);
		field.Edge(x, y, "T", "taxiway_E", true);
		field.Edge(y, z, "T", "taxiway_E", true);
		field.Edge(z, x, "T", "taxiway_E", true);
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::OneWayTrap);
		CHECK(problem.severity == TrafficSeverity::Warning);
		REQUIRE_FALSE(problem.elements.empty());
		CHECK(problem.elements[0] == TrafficElement{ Kind::Edge, in });
	}
	SECTION("one-way lines with no way out beside cut-off lines longer than the rest together")
	{
		const int x = field.Node(1500, 500);
		const uint32_t in = static_cast<uint32_t>(field.Next());
		field.Edge(field.b1, x, "T", "taxiway_E", true);
		field.Ramp("Stand 9", 1500, 510, 0.0f, "C", "tie_down");
		field.Edge(field.Node(0, 3000), field.Node(4000, 3000), "Y");
		field.Edge(field.Node(0, 4000), field.Node(4000, 4000), "Z");
		const std::vector<TrafficProblem> problems = field.Check();
		REQUIRE(std::count_if(problems.begin(), problems.end(), [](const TrafficProblem &problem) { return problem.check == TrafficCheck::CutOff; }) == 2);
		const auto trap = std::find_if(problems.begin(), problems.end(), [](const TrafficProblem &problem) { return problem.check == TrafficCheck::OneWayTrap; });
		REQUIRE(trap != problems.end());
		CHECK(trap->elements == std::vector<TrafficElement>{ { Kind::Edge, in } });
	}
}

TEST_CASE("One-way lines that never lead back aren't traps of each other", "[xplane][traffic]")
{
	// No part of this network is one aircraft can keep taxiing in, whichever end the nodes are listed from
	const bool forward = GENERATE(true, false);
	Field field;
	std::vector<int> nodes;
	for (int i = 0; i < 4; ++i)
		nodes.push_back(field.Node(500.0 * i, 0));
	for (size_t i = 0; i + 1 < nodes.size(); ++i)
		field.Edge(forward ? nodes[i] : nodes[i + 1], forward ? nodes[i + 1] : nodes[i], "A", "taxiway_E", true);
	CHECK_FALSE(Found(CheckTraffic(field.airport, field.projection)).contains(TrafficCheck::OneWayTrap));
}

TEST_CASE("Checks find runways traffic can't use", "[xplane][traffic]")
{
	CompleteField field;

	SECTION("a runway in use without a taxi line along it")
	{
		field.Runway("18", "36", 4000, 2000, 4000, 0);
		CHECK(field.Check().empty());			// Not in use
		field.airport.flows[0].runwayUses.emplace_back().runway = "36";
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::NoRunwayLine);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK_THAT(problem.message, ContainsSubstring("18/36"));
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::Runway, 1 } });
		field.airport.flows.clear();			// Without flows X-Plane makes its own, with any runway
		CHECK(Only(field.Check(), TrafficCheck::NoRunwayLine).severity == TrafficSeverity::Warning);
	}
	SECTION("a taxi line that leaves its runway")
	{
		AptTaxiNode &node = field.airport.taxiNetwork->nodes[static_cast<size_t>(field.r1)];
		field.Place(1000, 40, node.latitude, node.longitude);
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::RunwayLineOff);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK(problem.elements[0] == TrafficElement{ Kind::Node, static_cast<uint32_t>(field.r1) });

		AptTaxiNode &end = field.airport.taxiNetwork->nodes[static_cast<size_t>(field.r2)];
		field.Place(2000, 60.4, end.latitude, end.longitude);
		CHECK_THAT(Only(field.Check(), TrafficCheck::RunwayLineOff).message, ContainsSubstring("(38 m)") && ContainsSubstring("(2 places)"));		// The farthest
	}
	SECTION("a taxi line along half the runway")
	{
		field.Remove(field.runwayLine2);
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::RunwayLineShort);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("50%"));
	}
	SECTION("a runway no ramp start can taxi to")
	{
		for (AptTaxiEdge &edge : field.airport.taxiNetwork->edges)
		{
			// Every entry only leads off the runway
			if (!edge.activeZones.empty())
				edge.oneWay = true;
		}
		const std::vector<TrafficProblem> problems = field.Check();
		CHECK(Found(problems) == std::set<TrafficCheck>{ TrafficCheck::RunwayUnreachable, TrafficCheck::RampUnreachable });
		const auto runway = std::find_if(problems.begin(), problems.end(), [](const TrafficProblem &p) { return p.check == TrafficCheck::RunwayUnreachable; });
		REQUIRE(runway != problems.end());
		CHECK(runway->severity == TrafficSeverity::Error);
		CHECK_THAT(runway->message, ContainsSubstring("09/27"));
	}
}

TEST_CASE("Checks find names of runways the airport doesn't have", "[xplane][traffic]")
{
	CompleteField field;

	SECTION("in an active zone")
	{
		field.At(field.entry1).activeZones[0].runways = "09,27,31";
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::UnknownRunway);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK_THAT(problem.message, ContainsSubstring("31"));
		CHECK(problem.elements[0] == TrafficElement{ Kind::Edge, static_cast<uint32_t>(field.entry1) });
	}
	SECTION("in a runway's taxi line")
	{
		field.At(field.runwayLine2).name = "09/28";
		CHECK_THAT(Only(field.Check(), TrafficCheck::UnknownRunway).message, ContainsSubstring("28"));
	}
	SECTION("in a flow")
	{
		field.airport.flows[1].runwayUses.emplace_back().runway = "08";
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::UnknownRunway);
		CHECK_THAT(problem.message, ContainsSubstring("West") && ContainsSubstring("08"));
		CHECK(problem.elements[0] == TrafficElement{ Kind::Flow, 1 });
		CHECK(problem.points.empty());
	}
	SECTION("a helipad in a flow is fine")
	{
		field.airport.helipads.emplace_back().designator = "H1";
		field.airport.flows[1].runwayUses.emplace_back().runway = "H1";
		CHECK(field.Check().empty());
	}
}

TEST_CASE("Checks find active zones that are missing or misplaced", "[xplane][traffic]")
{
	CompleteField field;

	SECTION("a runway entry without one")
	{
		field.At(field.entry1).activeZones.clear();
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::MissingZone);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK_THAT(problem.message, ContainsSubstring("A2") && ContainsSubstring("09/27"));
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::Edge, static_cast<uint32_t>(field.entry1) } });
	}
	SECTION("one end of the runway is enough")
	{
		field.At(field.entry1).activeZones = { { "departure", "27" } };
		CHECK(field.Check().empty());
	}
	SECTION("a runway's line across another runway needs that one's")
	{
		field.Runway("18", "36", 500, 1500, 500, -1500);
		const std::vector<TrafficProblem> problems = field.Check();
		// 09/27's line and taxiway A both cross it
		CHECK(Found(problems) == std::set<TrafficCheck>{ TrafficCheck::MissingZone });
		CHECK(problems.size() == 2);
	}
	SECTION("one row for a taxiway, however many lines it is made of")
	{
		field.Runway("18", "36", 6000, 1500, 6000, -1500);
		field.At(field.laneIn).activeZones = { { "arrival", "18,36" } };
		field.At(field.laneIn + 1).activeZones = { { "arrival", "18,36" } };
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::FarZone);
		CHECK_THAT(problem.message, ContainsSubstring("(2 places)") && ContainsSubstring("4700 m"));		// The nearest
		CHECK(problem.points.size() == 2);
		CHECK(problem.elements.size() == 3);		// Both lines and the runway
	}
	SECTION("all along a runway for one that crosses it")
	{
		// 18/36 crosses 09/27 half a mile from the first part of 09/27's line, which is as much in its way as the rest
		field.Runway("18", "36", 1800, 1500, 1800, -1500);
		for (const size_t edge : { size_t(0), field.runwayLine2, field.laneIn - 1, field.laneOut })
			field.At(edge).activeZones = { { "arrival", "18,36" }, { "departure", "18,36" } };
		CHECK(field.Check().empty());
	}
	SECTION("along a runway for one that only its extended line crosses")
	{
		field.Runway("18", "36", 6000, 1500, 6000, -1500);
		field.At(0).activeZones = { { "arrival", "18,36" } };
		CHECK(Only(field.Check(), TrafficCheck::FarZone).severity == TrafficSeverity::Warning);
	}
	SECTION("one for a runway far away")
	{
		field.Runway("18", "36", 6000, 1500, 6000, -1500);
		field.At(field.laneIn).activeZones = { { "arrival", "18,36" } };
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::FarZone);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("18/36"));
	}
}

TEST_CASE("Checks find ramp starts aircraft can't use", "[xplane][traffic]")
{
	CompleteField field;

	SECTION("one on lines without a way to a runway")
	{
		field.Edge(field.Node(3000, 900), field.Node(3100, 900), "Z");
		field.Ramp("Stand 9", 3050, 950, 0.0f, "C", "tie_down");
		const std::vector<TrafficProblem> problems = field.Check();
		REQUIRE(Found(problems) == std::set<TrafficCheck>{ TrafficCheck::CutOff, TrafficCheck::RampUnreachable });
		CHECK(problems.back().severity == TrafficSeverity::Error);
		CHECK_THAT(problems.back().message, ContainsSubstring("Stand 9"));
		CHECK(problems.back().elements[0] == TrafficElement{ Kind::RampStart, 2 });
	}
	SECTION("but not one with a working line further away")
	{
		// The lead-in only goes in; aircraft leave over B behind it
		const int end = field.Node(1200, 440);
		field.Edge(field.b1, end, "L", "taxiway_E", true);
		field.Ramp("Stand 9", 1200, 445, 0.0f, "C", "tie_down");
		CHECK(Found(field.Check()) == std::set<TrafficCheck>{ TrafficCheck::OneWayTrap });
	}
	SECTION("a big one behind narrow taxiways")
	{
		field.At(field.laneIn).restriction = "taxiway_C";
		field.At(field.laneOut).restriction = "taxiway_D";
		field.airport.startups[0].widthCode = "E";
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::TaxiwayTooNarrow);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("Gate 1") && ContainsSubstring("size E") && ContainsSubstring("size D"));
	}
	SECTION("one far from the taxi lines")
	{
		field.Ramp("Stand 9", 500, 700, 0.0f, "C", "misc");
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::RampFar);
		CHECK(problem.severity == TrafficSeverity::Warning);
	}
	SECTION("one with a taxi line under the wings")
	{
		field.Ramp("Stand 9", 500, 212, 0.0f, "C", "tie_down");
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::RampOnLine);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK(problem.message == "An aircraft at ramp start Stand 9 blocks taxi line A");
	}
	SECTION("a gate with nothing behind it to be pushed back onto")
	{
		field.Ramp("Gate 3", 1250, 450, 180.0f);
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::NoPushback);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("Gate 3"));
	}
	SECTION("only gates push back")
	{
		field.Ramp("Stand 3", 1250, 450, 180.0f, "C", "tie_down");
		CHECK(field.Check().empty());
	}
	SECTION("two ways to use one stand aren't in each other's way")
	{
		field.Ramp("", 1150, 425, 0.0f);
		const auto blocked = [&](const std::string &first, const std::string &second)
		{
			field.airport.startups[1].name = first;
			field.airport.startups[2].name = second;
			return !field.Check().empty();
		};
		CHECK_FALSE(blocked("Gate 2A", "Gate 2B"));
		CHECK_FALSE(blocked("Gate 2", "Gate 2R"));
		CHECK_FALSE(blocked("Gate 2", "Gate 2 X1"));
		CHECK(blocked("Gate 2", "Gate 21"));
		CHECK(blocked("Gate 2", "Gate 3"));
		CHECK(blocked("Apron", "Apron"));
	}
	SECTION("a gate with another ramp start in its way")
	{
		field.Ramp("Stand 9", 1150, 400, 0.0f, "C", "tie_down");
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::NoPushback);
		CHECK_THAT(problem.message, ContainsSubstring("Gate 2") && ContainsSubstring("Stand 9"));
		CHECK(problem.elements.size() == 2);
	}
}

TEST_CASE("Checks find airline codes X-Plane won't take for the airline that was meant", "[xplane][traffic][airlines]")
{
	CompleteField field;
	for (AptStartup &startup : field.airport.startups)
		startup.airlines = "ual dal";
	REQUIRE(field.Check().empty());
	const auto check = [&](const std::string &airlines, const TrafficCheck expected)
	{
		field.airport.startups[1].airlines = airlines;
		TrafficProblem problem = Only(field.Check(), expected);
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::RampStart, 1 } });
		CHECK(problem.points.size() == 1);
		return problem;
	};

	SECTION("two letters")
	{
		const TrafficProblem problem = check("ua dal", TrafficCheck::AirlineCode);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK_THAT(problem.message, ContainsSubstring("\"ua\"") && ContainsSubstring("\"ual\""));
	}
	SECTION("not letters")
	{
		CHECK_THAT(check("ual,dal", TrafficCheck::AirlineCode).message, ContainsSubstring("\"ual,dal\""));
		CHECK(check("u4l", TrafficCheck::AirlineCode).severity == TrafficSeverity::Error);
	}
	SECTION("capitals")
	{
		const TrafficProblem problem = check("UAL dal", TrafficCheck::AirlineCode);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("\"UAL\"") && ContainsSubstring("\"ual\""));
	}
	SECTION("a misspelled one")
	{
		const TrafficProblem problem = check("uai dal", TrafficCheck::AirlineUnknown);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("\"uai\"") && ContainsSubstring("\"ual\""));
	}
	SECTION("one nobody knows")
	{
		const TrafficProblem problem = check("xyz dal", TrafficCheck::AirlineUnknown);
		CHECK_THAT(problem.message, ContainsSubstring("\"xyz\"") && !ContainsSubstring("mean"));
	}
	SECTION("the same one twice")
	{
		CHECK_THAT(check("ual dal ual", TrafficCheck::AirlineTwice).message, ContainsSubstring("ual"));
		CHECK_THAT(check("ual dal ual ual", TrafficCheck::AirlineTwice).message, ContainsSubstring("ual"));
	}
	SECTION("one row for all of its ramp starts")
	{
		field.airport.startups[0].airlines = field.airport.startups[1].airlines = "uai";
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::AirlineUnknown);
		CHECK(problem.elements.size() == 2);
		CHECK(problem.points.size() == 2);
		CHECK_THAT(problem.message, ContainsSubstring("2 ramp starts"));
	}
	SECTION("without taxi routes too")
	{
		field.airport.taxiNetwork.reset();
		field.airport.startups[1].airlines = "ua";
		CHECK(Found(field.Check()).contains(TrafficCheck::AirlineCode));
	}
}

TEST_CASE("Checks find airlines whose aircraft have nowhere to park", "[xplane][traffic][airlines]")
{
	CompleteField field;
	field.airport.startups[0].airlines = "ual";
	field.airport.startups[1].airlines = "dal";
	REQUIRE(field.Check().empty());

	SECTION("a ramp start that isn't for airlines")
	{
		field.airport.startups[1].operationType = "none";
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::AirlineOperation);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::RampStart, 1 } });
		CHECK_THAT(problem.message, ContainsSubstring("Gate 2"));
		field.airport.startups[1].operationType = "cargo";
		CHECK(field.Check().empty());
	}
	SECTION("no taxi route to any of its ramp starts")
	{
		field.Ramp("Far", 6000, 6000, 0.0f).airlines = "swa ual baw";
		std::vector<TrafficProblem> problems = field.Check();
		std::erase_if(problems, [](const TrafficProblem &problem) { return problem.check == TrafficCheck::RampFar; });
		const TrafficProblem problem = Only(problems, TrafficCheck::AirlineUnreachable);
		CHECK(problem.severity == TrafficSeverity::Warning);		// As RampFar: how far is too far is this editor's guess
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::RampStart, 2 } });
		CHECK_THAT(problem.message, ContainsSubstring("baw, swa") && !ContainsSubstring("ual"));	// One row for the same ramp start
	}
	SECTION("ramp starts at a taxi line that leads nowhere")
	{
		field.Edge(field.Node(4000, 350), field.Node(4300, 350), "C");
		field.Ramp("Cut", 4100, 450, 0.0f).airlines = "swa";
		std::vector<TrafficProblem> problems = field.Check();
		CHECK(Found(problems) == std::set<TrafficCheck>{ TrafficCheck::CutOff, TrafficCheck::RampUnreachable, TrafficCheck::AirlineUnreachable });
		std::erase_if(problems, [](const TrafficProblem &problem) { return problem.check != TrafficCheck::AirlineUnreachable; });
		const TrafficProblem problem = Only(problems, TrafficCheck::AirlineUnreachable);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::RampStart, 2 } });
		CHECK_THAT(problem.message, ContainsSubstring("swa"));

		field.Ramp("Far", 6000, 6000, 0.0f).airlines = "swa";		// An error still: one of them is at a taxi line
		problems = field.Check();
		std::erase_if(problems, [](const TrafficProblem &other) { return other.check != TrafficCheck::AirlineUnreachable; });
		CHECK(Only(problems, TrafficCheck::AirlineUnreachable).severity == TrafficSeverity::Error);
	}
	SECTION("aircraft none of its ramp starts take")
	{
		const std::vector<AircraftType> &types = GetTrafficAircraftTypes();
		const auto fleet = [&](const std::string &code, const std::vector<AircraftType> &flown)
		{
			AirlineTraffic airline{ code, 100, std::vector<int>(types.size(), 0) };
			for (const AircraftType &type : flown)
				airline.fleet[static_cast<size_t>(std::find(types.begin(), types.end(), type) - types.begin())] = 50;
			return CheckTraffic(field.airport, field.projection, {}, { airline });
		};
		CHECK(fleet("ual", { { AircraftKind::Jet, 2 } }).empty());
		const TrafficProblem problem = Only(fleet("ual", { { AircraftKind::Heavy, 4 }, { AircraftKind::Jet, 2 } }), TrafficCheck::AirlineFleet);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK(problem.elements == std::vector<TrafficElement>{ { Kind::RampStart, 0 } });
		CHECK_THAT(problem.message, ContainsSubstring("ual") && ContainsSubstring("Heavy E") && !ContainsSubstring("Jet C"));
		CHECK(fleet("baw", { { AircraftKind::Heavy, 4 } }).empty());		// Not here
		CHECK(fleet("ual", {}).empty());

		field.airport.startups[0].widthCode = "E";
		field.airport.startups[0].aircraftTypes = "jets";
		CHECK(Found(fleet("ual", { { AircraftKind::Heavy, 4 } })) == std::set<TrafficCheck>{ TrafficCheck::AirlineFleet });	// It doesn't take heavies
		field.airport.startups[0].aircraftTypes = "heavy|jets";
		CHECK_FALSE(Found(fleet("ual", { { AircraftKind::Heavy, 4 } })).contains(TrafficCheck::AirlineFleet));
	}
}

TEST_CASE("Checks find weather no flow takes", "[xplane][traffic]")
{
	CompleteField field;

	SECTION("a range of wind directions")
	{
		field.airport.flows[0].windRules[0].maxDirection = 90;
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::FlowWindGap);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("091") && ContainsSubstring("179") && !ContainsSubstring("kt"));
	}
	SECTION("a range through north")
	{
		field.airport.flows[0].windRules[0].minDirection = 20;
		field.airport.flows[1].windRules[0].maxDirection = 339;
		CHECK_THAT(Only(field.Check(), TrafficCheck::FlowWindGap).message, ContainsSubstring("340") && ContainsSubstring("019"));
	}
	SECTION("strong wind")
	{
		field.airport.flows[0].windRules[0].maxSpeedKnots = 15;
		CHECK_THAT(Only(field.Check(), TrafficCheck::FlowWindGap).message, ContainsSubstring("000") && ContainsSubstring("179") && ContainsSubstring("16 kt"));
	}
	SECTION("a later flow for any wind closes every gap")
	{
		field.airport.flows[0].windRules[0].maxDirection = 90;
		field.Wind("Calm", 0, 359, "27");
		CHECK(field.Check().empty());
	}
	SECTION("a time of day")
	{
		field.airport.flows[0].timeRules = { { 600, 2200 } };
		const std::string message = Only(field.Check(), TrafficCheck::FlowWindGap).message;
		CHECK_THAT(message, ContainsSubstring("000") && ContainsSubstring("2200") && ContainsSubstring("0600"));
		field.airport.flows[0].timeRules = { { 600, -200 } };		// The same time in a damaged row
		CHECK(Only(field.Check(), TrafficCheck::FlowWindGap).message == message);
	}
	SECTION("low clouds and visibility")
	{
		field.airport.flows[0].ceilingRules = { { "KTST", 1000 } };
		field.airport.flows[0].visibilityRules = { { "KTST", 3.0f } };
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::FlowWeatherGap);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("1000 ft") && ContainsSubstring("3 sm"));
	}
	SECTION("a limit of 0 is none")
	{
		field.airport.flows[0].ceilingRules = { { "KTST", 0 } };
		field.airport.flows[0].visibilityRules = { { "KTST", 0.0f } };
		CHECK(field.Check().empty());
	}
	SECTION("a flow without departures")
	{
		field.airport.flows[1].runwayUses[0].departures = false;
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::FlowIncomplete);
		CHECK_THAT(problem.message, ContainsSubstring("West") && ContainsSubstring("departures"));
		CHECK(problem.elements[0] == TrafficElement{ Kind::Flow, 1 });
	}
	SECTION("flows are checked without a taxi network too")
	{
		field.airport.taxiNetwork.reset();
		field.airport.flows[0].windRules[0].maxDirection = 90;
		Only(field.Check(), TrafficCheck::FlowWindGap);
	}
}

TEST_CASE("Checks find trucks that can't do their work", "[xplane][traffic]")
{
	CompleteField field;

	SECTION("parked where no route leads to a ramp start")
	{
		field.TruckEdge(field.Node(1700, 600), field.Node(1800, 600));
		field.Truck("fuel_jets", "Fuel 1", 1750, 610);
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::TruckCutOff);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK_THAT(problem.message, ContainsSubstring("Fuel 1"));
		CHECK(problem.elements[0] == TrafficElement{ Kind::TruckParking, 1 });
	}
	SECTION("a one-way route is enough when it leads there")
	{
		field.airport.truckParkings.clear();
		field.Truck("fuel_jets", "Fuel 1", 1010, 510);
		field.airport.taxiNetwork->edges.back().oneWay = true;		// Past both gates' places on it
		CHECK(field.Check().empty());
	}
	SECTION("parked far from the routes")
	{
		field.Truck("fuel_jets", "", 1100, 640);
		CHECK(field.Check().empty());
		field.airport.truckParkings.pop_back();
		field.Truck("fuel_jets", "", 1100, 750);
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::TruckFar);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("Truck parking #2 "));
	}
	SECTION("routed across a runway")
	{
		const uint32_t across = static_cast<uint32_t>(field.Next());
		field.TruckEdge(field.t1, field.Node(1400, -300));
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::TruckRouteOnRunway);
		CHECK(problem.severity == TrafficSeverity::Error);
		CHECK(problem.elements[0] == TrafficElement{ Kind::Edge, across });
	}
	SECTION("wanted but parked nowhere")
	{
		AptTruckDestination &destination = field.airport.truckDestinations.emplace_back();
		destination.name = "Kitchen";
		destination.truckTypes = "food|gpu";
		field.Place(1100, 510, destination.latitude, destination.longitude);
		const TrafficProblem problem = Only(field.Check(), TrafficCheck::TruckTypeMissing);
		CHECK(problem.severity == TrafficSeverity::Warning);
		CHECK_THAT(problem.message, ContainsSubstring("Kitchen"));
		field.Truck("gpu", "GPU 1", 1100, 510);
		CHECK(field.Check().empty());
	}
	SECTION("without any route trucks drive as they like")
	{
		field.Remove(field.Next() - 1);
		field.airport.taxiNetwork->nodes.resize(static_cast<size_t>(field.t0));
		CHECK(field.Check().empty());
	}
}

TEST_CASE("Problems come in the order of the checks", "[xplane][traffic]")
{
	CompleteField field;
	field.airport.flows[0].windRules[0].maxDirection = 90;
	field.At(field.entry1).activeZones.clear();
	field.Node(500, 700);
	const std::vector<TrafficProblem> problems = field.Check();
	REQUIRE(problems.size() == 3);
	CHECK(problems[0].check == TrafficCheck::LooseNode);
	CHECK(problems[1].check == TrafficCheck::MissingZone);
	CHECK(problems[2].check == TrafficCheck::FlowWindGap);
}

TEST_CASE("A problem is found again after an edit renumbers the airport", "[xplane][traffic]")
{
	const auto problem = [](const std::string &message, const std::vector<Point2> &points)
	{
		TrafficProblem made;
		made.message = message;
		made.points = points;
		return made;
	};
	const std::vector<TrafficProblem> problems = { problem("Ramp start A1 is far away", { { 0, 0 } }), problem("Ramp start A1 is far away", { { 800, 100 } }), problem("Flow 1 is empty", {}) };

	SECTION("by its place when others say the same")
	{
		CHECK(FindSameProblem(problems, problem("Ramp start A1 is far away", { { 0, 0 } })) == 0);
		CHECK(FindSameProblem(problems, problem("Ramp start A1 is far away", { { 800, 100 } })) == 1);
		CHECK(FindSameProblem(problems, problem("Ramp start A1 is far away", { { 790, 130 } })) == 1);		// Moved a little by the edit
	}
	SECTION("by its words when it has no place, or lost it")
	{
		CHECK(FindSameProblem(problems, problem("Flow 1 is empty", {})) == 2);
		CHECK(FindSameProblem(problems, problem("Ramp start A1 is far away", {})) == 0);
		CHECK(FindSameProblem(problems, problem("Flow 1 is empty", { { 5, 5 } })) == 2);
	}
	SECTION("not when nothing says the same")
	{
		CHECK(FindSameProblem(problems, problem("Ramp start A2 is far away", { { 0, 0 } })) == -1);
		CHECK(FindSameProblem({}, problems[0]) == -1);
	}
	SECTION("at an airport with two gates of one name")
	{
		CompleteField field;
		field.Ramp("Twin", 1000, 3000, 0.0f);
		field.Ramp("Twin", 2000, 3000, 0.0f);
		const auto twins = [](const std::vector<TrafficProblem> &all)
		{
			std::vector<int> found;
			for (size_t i = 0; i < all.size(); ++i)
				if (all[i].check == TrafficCheck::RampFar)
					found.push_back(static_cast<int>(i));
			return found;
		};
		const std::vector<TrafficProblem> before = field.Check();
		REQUIRE(twins(before).size() == 2);
		const TrafficProblem picked = before[static_cast<size_t>(twins(before)[1])];
		CHECK(picked.message == before[static_cast<size_t>(twins(before)[0])].message);

		field.airport.startups.erase(field.airport.startups.begin());		// Every ramp start gets another number
		const std::vector<TrafficProblem> after = field.Check();
		REQUIRE(twins(after).size() == 2);
		CHECK(FindSameProblem(after, picked) == twins(after)[1]);
	}
}

// -------------------------------------------------------
