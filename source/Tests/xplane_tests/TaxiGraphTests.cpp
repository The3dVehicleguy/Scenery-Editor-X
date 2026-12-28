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
 * TaxiGraphTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "TrafficTestAirport.h"
#include <SceneryEditorX/xplane/xp_taxi_graph.h>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;
using Catch::Approx;
using TrafficTest::Field;

namespace
{
	/** @brief The node ids a route passes, its ends' edges included. */
	std::vector<uint32_t> NodesOf(const TaxiGraph &graph, const TaxiRoute &route)
	{
		std::vector<uint32_t> nodes;
		for (const TaxiRouteStep &step : route.steps)
		{
			const TaxiGraphEdge &edge = graph.GetEdges()[step.edge];
			if (nodes.empty())
				nodes.push_back(step.forward ? edge.from : edge.to);
			nodes.push_back(step.forward ? edge.to : edge.from);
		}
		return nodes;
	}

	TaxiRouteRequest Between(const TaxiGraph &graph, const int from, const int to, const int widthClass = 0)
	{
		TaxiRouteRequest request;
		request.from = graph.GetNodeLocation(static_cast<uint32_t>(from));
		request.to = graph.GetNodeLocation(static_cast<uint32_t>(to));
		request.widthClass = widthClass;
		return request;
	}
}

// -------------------------------------------------------

TEST_CASE("Width codes are classes with a largest wingspan", "[xplane][traffic]")
{
	CHECK(GetWidthClass("A") == 0);
	CHECK(GetWidthClass("F") == 5);
	CHECK(GetWidthClass("c") == 2);
	CHECK(GetWidthClass("G") == -1);
	CHECK(GetWidthClass("") == -1);
	CHECK(GetWidthClass("CC") == -1);
	CHECK(GetWidthClassLetter(3) == 'D');
	CHECK(GetWidthClassLetter(99) == 'F');
	CHECK(GetWidthClassWingspan(2) == Approx(36.0));
	CHECK(GetWidthClassWingspan(5) == Approx(80.0));
}

TEST_CASE("The aircraft and truck graphs hold their own edges", "[xplane][traffic]")
{
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0), c = field.Node(100, 50);
	field.Edge(a, b, "A", "taxiway_D");
	field.TruckEdge(b, c, true);

	const TaxiGraph aircraft(field.airport, field.projection, TrafficNetwork::Aircraft);
	REQUIRE(aircraft.GetNodes().size() == 3);
	REQUIRE(aircraft.GetEdges().size() == 1);
	CHECK(aircraft.GetEdges()[0].source == 0);
	CHECK(aircraft.GetEdges()[0].widthClass == 3);
	CHECK(aircraft.GetEdges()[0].length == Approx(100.0).margin(0.001));
	CHECK(aircraft.GetNodes()[1].edges == std::vector<uint32_t>{ 0 });
	CHECK(aircraft.GetNodes()[2].edges.empty());

	const TaxiGraph trucks(field.airport, field.projection, TrafficNetwork::GroundTrucks);
	REQUIRE(trucks.GetEdges().size() == 1);
	CHECK(trucks.GetEdges()[0].source == 1);
	CHECK(trucks.GetEdges()[0].oneWay);
	CHECK(trucks.GetEdges()[0].length == Approx(50.0).margin(0.001));
}

TEST_CASE("A taxi graph leaves out edges to nodes the file doesn't have", "[xplane][traffic]")
{
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0);
	field.Edge(a, 77);
	field.Edge(a, b);
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	REQUIRE(graph.GetEdges().size() == 1);
	CHECK(graph.GetEdges()[0].source == 1);
}

TEST_CASE("An airport without a taxi network has an empty graph", "[xplane][traffic]")
{
	AptAirport airport;
	const TaxiGraph graph(airport, GeoProjection(40.0, -100.0), TrafficNetwork::Aircraft);
	CHECK(graph.IsEmpty());
	CHECK_FALSE(graph.FindNearest({ 0.0, 0.0 }).IsValid());
	CHECK_FALSE(graph.FindRoute({}).found);
	CHECK(graph.GetPieces().empty());
}

TEST_CASE("Runways are found by either end, with or without the leading zero", "[xplane][traffic]")
{
	Field field;
	field.Runway("09", "27", 0, 0, 2000, 0);
	field.Runway("16L", "34R", 0, 0, 0, -2000);
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	CHECK(graph.FindRunway("09") == 0);
	CHECK(graph.FindRunway("9") == 0);
	CHECK(graph.FindRunway("27") == 0);
	CHECK(graph.FindRunway("34r") == 1);
	CHECK(graph.FindRunway("34L") == TAXI_NONE);
	CHECK(graph.FindRunway("") == TAXI_NONE);
}

TEST_CASE("The nearest place on the network is a point along an edge", "[xplane][traffic]")
{
	Field field;
	field.Runway("09", "27", 0, 0, 1000, 0);
	const int a = field.Node(0, 100), b = field.Node(1000, 100), c = field.Node(0, 0), d = field.Node(1000, 0);
	field.Edge(a, b, "A", "taxiway_C");
	field.Edge(c, d, "09/27", "runway");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);

	const TaxiLocation nearest = graph.FindNearest({ 250.0, -130.0 });
	REQUIRE(nearest.IsValid());
	CHECK(nearest.edge == 0);
	CHECK(nearest.along == Approx(250.0).margin(0.01));
	CHECK(nearest.distance == Approx(30.0).margin(0.01));

	SECTION("past an end it is the node")
	{
		const TaxiLocation end = graph.FindNearest({ 1040.0, -130.0 });
		CHECK(end.along == Approx(1000.0).margin(0.01));
		CHECK(end.distance == Approx(50.0).margin(0.01));
	}
	SECTION("runways count only when asked for")
	{
		CHECK(graph.FindNearest({ 250.0, -10.0 }).edge == 0);
		CHECK(graph.FindNearest({ 250.0, -10.0 }, 0, true).edge == 1);
	}
	SECTION("every edge within a distance, nearest first")
	{
		const std::vector<TaxiLocation> all = graph.FindWithin({ 250.0, -80.0 }, 90.0, 0, true);
		REQUIRE(all.size() == 2);
		CHECK(all[0].edge == 0);
		CHECK(all[1].edge == 1);
		CHECK(all[1].distance == Approx(80.0).margin(0.01));
		CHECK(graph.FindWithin({ 250.0, -80.0 }, 90.0).size() == 1);
		CHECK(graph.FindWithin({ 250.0, -80.0 }, 10.0, 0, true).empty());
		CHECK(graph.FindWithin({ 250.0, -80.0 }, 90.0, 4).empty());
	}
	SECTION("edges too narrow for the aircraft don't count")
	{
		CHECK_FALSE(graph.FindNearest({ 250.0, -130.0 }, 4).IsValid());
	}
}

// -------------------------------------------------------

TEST_CASE("A route is the shortest way between two places", "[xplane][traffic]")
{
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0), c = field.Node(100, 100), d = field.Node(0, 300);
	field.Edge(a, d, "Z");
	field.Edge(d, c, "Z");
	field.Edge(a, b, "A");
	field.Edge(b, c, "B");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	const TaxiRoute route = graph.FindRoute(Between(graph, a, c));
	REQUIRE(route.found);
	CHECK(NodesOf(graph, route) == std::vector<uint32_t>{ 0, 1, 2 });
	CHECK(route.length == Approx(200.0).margin(0.01));
	CHECK(route.names == std::vector<std::string>{ "A", "B" });
	REQUIRE(route.points.size() == 3);
	CHECK(route.points[1].x == Approx(100.0).margin(0.01));
}

TEST_CASE("A route can start and end part way along an edge", "[xplane][traffic]")
{
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0), c = field.Node(100, 100);
	field.Edge(a, b, "A");
	field.Edge(b, c, "B");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);

	TaxiRouteRequest request;
	request.from = graph.FindNearest({ 70.0, 5.0 });
	request.to = graph.FindNearest({ 105.0, -40.0 });
	const TaxiRoute route = graph.FindRoute(request);
	REQUIRE(route.found);
	CHECK(route.length == Approx(70.0).margin(0.01));
	REQUIRE(route.points.size() == 3);
	CHECK(route.points.front().x == Approx(70.0).margin(0.01));
	CHECK(route.points.back().z == Approx(-40.0).margin(0.01));

	SECTION("on the same edge it goes straight there")
	{
		request.to = graph.FindNearest({ 20.0, 0.0 });
		const TaxiRoute back = graph.FindRoute(request);
		REQUIRE(back.found);
		CHECK(back.length == Approx(50.0).margin(0.01));
		REQUIRE(back.steps.size() == 1);
		CHECK_FALSE(back.steps[0].forward);
	}
}

TEST_CASE("A route never goes the wrong way along a one-way edge", "[xplane][traffic]")
{
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0), c = field.Node(50, 200);
	field.Edge(a, b, "A", "taxiway_E", true);
	field.Edge(b, c, "B", "taxiway_E", true);
	field.Edge(c, a, "C", "taxiway_E", true);
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	CHECK(NodesOf(graph, graph.FindRoute(Between(graph, a, b))) == std::vector<uint32_t>{ 0, 1 });
	CHECK(NodesOf(graph, graph.FindRoute(Between(graph, b, a))) == std::vector<uint32_t>{ 1, 2, 0 });

	SECTION("nor back along the edge it starts on")
	{
		TaxiRouteRequest request;
		request.from = graph.FindNearest({ 80.0, 0.0 });
		request.to = graph.FindNearest({ 20.0, 0.0 });
		REQUIRE(request.from.edge == request.to.edge);
		const TaxiRoute route = graph.FindRoute(request);
		REQUIRE(route.found);
		CHECK(route.length == Approx(20.0 + 2.0 * std::hypot(50.0, 200.0) + 20.0).margin(0.01));
	}
}

TEST_CASE("A route keeps to taxiways wide enough for the aircraft", "[xplane][traffic]")
{
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0), c = field.Node(50, 200);
	field.Edge(a, b, "A", "taxiway_B");
	field.Edge(a, c, "W", "taxiway_E");
	field.Edge(c, b, "W", "taxiway_D");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	CHECK(graph.FindRoute(Between(graph, a, b, 1)).names == std::vector<std::string>{ "A" });
	CHECK(graph.FindRoute(Between(graph, a, b, 3)).names == std::vector<std::string>{ "W" });
	CHECK_FALSE(graph.FindRoute(Between(graph, a, b, 4)).found);

	SECTION("and doesn't start or end part way along one that is too narrow")
	{
		TaxiRouteRequest request = Between(graph, a, c, 3);
		REQUIRE(graph.FindRoute(request).found);
		request.from = graph.FindNearest({ 5.0, 0.0 });			// On A, 5 m from the node both lines meet at
		CHECK_FALSE(graph.FindRoute(request).found);
		CHECK_FALSE(graph.FindRoute({ request.to, request.from, 3, {}, false }).found);
		request.widthClass = 1;
		CHECK(graph.FindRoute(request).found);
	}
}

TEST_CASE("A route taxis along a runway only when it is cleared", "[xplane][traffic]")
{
	Field field;
	field.Runway("09", "27", 0, 0, 1000, 0);
	const int a = field.Node(0, 0), b = field.Node(1000, 0);
	field.Edge(a, b, "09/27", "runway");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	TaxiRouteRequest request = Between(graph, a, b, 5);
	CHECK_FALSE(graph.FindRoute(request).found);
	request.clearedRunways = { "27" };
	CHECK(graph.FindRoute(request).found);
	request.clearedRunways = { "18" };
	CHECK_FALSE(graph.FindRoute(request).found);
	request.allRunwaysCleared = true;
	CHECK(graph.FindRoute(request).found);
}

TEST_CASE("A route holds short once before each runway's active zone", "[xplane][traffic]")
{
	Field field;
	field.Runway("09", "27", -1000, 0, 1000, 0);
	field.Runway("10", "28", -1000, 1000, 1000, 1000);
	std::vector<int> n;
	for (const double north : { -200.0, -80.0, 0.0, 80.0, 920.0, 1000.0, 1080.0, 1200.0 })
		n.push_back(field.Node(0, north));
	field.Edge(n[0], n[1]);
	field.HotEdge(n[1], n[2], "09");		// One end on this side ...
	field.HotEdge(n[2], n[3], "27");		// ... and the other on that: still one runway
	field.Edge(n[3], n[4]);
	field.HotEdge(n[4], n[5], "10,28");
	field.HotEdge(n[5], n[6], "10,28");
	field.Edge(n[6], n[7]);
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	const TaxiRoute route = graph.FindRoute(Between(graph, n[0], n[7]));
	REQUIRE(route.found);
	REQUIRE(route.holds.size() == 2);
	CHECK(route.holds[0].step == 1);
	CHECK(route.holds[0].runways == std::vector<uint32_t>{ 0 });
	CHECK(route.holds[0].position.z == Approx(80.0).margin(0.01));
	CHECK(route.holds[1].step == 4);
	CHECK(route.holds[1].runways == std::vector<uint32_t>{ 1 });
}

TEST_CASE("A route holds short before a runway without an active zone too", "[xplane][traffic]")
{
	Field field;
	field.Runway("09", "27", 0, 0, 1000, 0);
	const int a = field.Node(0, 100), b = field.Node(0, 0), c = field.Node(1000, 0);
	field.Edge(a, b);
	field.Edge(b, c, "09/27", "runway");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	TaxiRouteRequest request = Between(graph, a, c);
	request.clearedRunways = { "09" };
	const TaxiRoute route = graph.FindRoute(request);
	REQUIRE(route.found);
	REQUIRE(route.holds.size() == 1);
	CHECK(route.holds[0].step == 1);
}

TEST_CASE("Two routes of the same length always give the same one", "[xplane][traffic]")
{
	// A square: both ways round are 200 m to the millimeter, whatever the rounding of each side
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0), c = field.Node(0, 100), d = field.Node(100, 100);
	field.Edge(c, d, "Y");
	field.Edge(a, c, "Y");
	field.Edge(b, d, "X");
	field.Edge(a, b, "X");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	CHECK(NodesOf(graph, graph.FindRoute(Between(graph, a, d))) == std::vector<uint32_t>{ 0, 1, 3 });
}

// -------------------------------------------------------

TEST_CASE("A route goes around the lines it is asked to stay off", "[xplane][traffic]")
{
	// Straight from 0 to 1, or 200 m longer over 2
	Field field;
	field.Node(0, 0), field.Node(400, 0), field.Node(200, 224);
	field.Edge(0, 1, "A");
	field.Edge(0, 2, "B");
	field.Edge(2, 1, "B");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	TaxiRouteRequest request = Between(graph, 0, 1);
	request.avoid = { { 0, true } };
	request.avoidCost = 1000.0;
	CHECK(graph.FindRoute(request).names == std::vector<std::string>{ "B" });
	CHECK(graph.FindRoute(request).length == Approx(600.6).margin(0.5));

	SECTION("only when the way around is worth it")
	{
		request.avoidCost = 100.0;
		CHECK(graph.FindRoute(request).names == std::vector<std::string>{ "A" });
	}
	SECTION("and takes them without another way")
	{
		request.avoid = { { 0, true }, { 1, true } };
		const TaxiRoute route = graph.FindRoute(request);
		CHECK(route.names == std::vector<std::string>{ "A" });
		CHECK(route.length == Approx(400.0).margin(0.01));
	}
	SECTION("only the way they are asked for")
	{
		request.avoid = { { 0, false } };
		CHECK(graph.FindRoute(request).names == std::vector<std::string>{ "A" });
	}
}

TEST_CASE("A route leaves the way the aircraft faces", "[xplane][traffic]")
{
	// A square, the aircraft on its south side facing east
	Field field;
	field.Node(0, 0), field.Node(300, 0), field.Node(300, 300), field.Node(0, 300);
	field.Edge(0, 1, "S");
	field.Edge(1, 2, "E");
	field.Edge(2, 3, "N");
	field.Edge(3, 0, "W");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	TaxiRouteRequest request;
	request.from = graph.FindNearest({ 100.0, 0.0 });
	request.to = graph.GetNodeLocation(3);
	using Names = std::vector<std::string>;
	CHECK(graph.FindRoute(request).names == Names{ "S", "W" });
	request.leave = TaxiLeave::Forward;
	CHECK(graph.FindRoute(request).names == Names{ "S", "E", "N" });
	request.leave = TaxiLeave::Backward;
	CHECK(graph.FindRoute(request).names == Names{ "S", "W" });

	SECTION("to a place behind it on the same line too")
	{
		request.to = graph.FindNearest({ 50.0, 0.0 });
		request.leave = TaxiLeave::Forward;
		CHECK(graph.FindRoute(request).names == Names{ "S", "E", "N", "W", "S" });
		CHECK(graph.FindRoute(request).length == Approx(1150.0).margin(0.1));
	}
	SECTION("and not at all without a way there")
	{
		field.airport.taxiNetwork->edges.resize(1);
		const TaxiGraph single(field.airport, field.projection, TrafficNetwork::Aircraft);
		request.from = single.FindNearest({ 100.0, 0.0 });
		request.to = single.FindNearest({ 50.0, 0.0 });
		request.leave = TaxiLeave::Forward;
		CHECK_FALSE(single.FindRoute(request).found);
	}
}

TEST_CASE("Reachable nodes follow direction and size", "[xplane][traffic]")
{
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0), c = field.Node(200, 0);
	field.Edge(a, b, "A", "taxiway_E", true);
	field.Edge(b, c, "B", "taxiway_B");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	const uint32_t start = static_cast<uint32_t>(a), end = static_cast<uint32_t>(c);
	CHECK(graph.GetReachable({ start }) == std::vector<bool>{ true, true, true });
	CHECK(graph.GetReachable({ start }, 2) == std::vector<bool>{ true, true, false });
	CHECK(graph.GetReachable({ end }) == std::vector<bool>{ false, true, true });
	CHECK(graph.GetReachable({ end }, 0, true) == std::vector<bool>{ true, true, true });
}

TEST_CASE("The network's separate pieces and its one-way loops are told apart", "[xplane][traffic]")
{
	Field field;
	const int a = field.Node(0, 0), b = field.Node(100, 0);
	const int c = field.Node(0, 500), d = field.Node(100, 500), e = field.Node(50, 600);
	field.Node(900, 900);					// On no edge
	field.Edge(a, b);
	field.Edge(c, d, "L", "taxiway_E", true);
	field.Edge(d, e, "L", "taxiway_E", true);
	field.Edge(e, c, "L", "taxiway_E", true);
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	CHECK(graph.GetPieces() == std::vector<uint32_t>{ 0, 0, 1, 1, 1, TAXI_NONE });

	SECTION("a one-way way in joins the pieces but not the loops")
	{
		field.Edge(b, d, "T", "taxiway_E", true);
		const TaxiGraph joined(field.airport, field.projection, TrafficNetwork::Aircraft);
		CHECK(joined.GetPieces() == std::vector<uint32_t>{ 0, 0, 0, 0, 0, TAXI_NONE });
		CHECK(joined.GetLoops() == std::vector<uint32_t>{ 0, 0, 1, 1, 1, TAXI_NONE });
	}
}

TEST_CASE("A runway's nodes and the runways an edge needs clearance for", "[xplane][traffic]")
{
	Field field;
	field.Runway("09", "27", 0, 0, 1000, 0);
	const int a = field.Node(0, 100), b = field.Node(0, 0), c = field.Node(500, 0), d = field.Node(1000, 0);
	field.HotEdge(a, b, "09,27");
	field.Edge(b, c, "09/27", "runway");
	field.Edge(c, d, "09/27", "runway");
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	CHECK(graph.GetRunwayNodes(0) == std::vector<uint32_t>{ 1, 2, 3 });
	CHECK(graph.GetProtectedRunways(0) == std::vector<uint32_t>{ 0 });
	CHECK(graph.GetProtectedRunways(1) == std::vector<uint32_t>{ 0 });
	CHECK(graph.Fits(1, 5));
}

TEST_CASE("Routes between a ramp start and a runway", "[xplane][traffic]")
{
	// Runway 09/27 with taxiway A along it, an entry at each end and one in the middle, and an apron lane off A
	Field field;
	field.Runway("09", "27", 0, 0, 2000, 0);
	const int r0 = field.Node(0, 0), r1 = field.Node(1000, 0), r2 = field.Node(2000, 0);
	const int a0 = field.Node(0, 200), a1 = field.Node(1000, 200), a2 = field.Node(2000, 200);
	const int b0 = field.Node(1000, 350), b1 = field.Node(1300, 350);
	field.Edge(r0, r1, "09/27", "runway");
	field.Edge(r1, r2, "09/27", "runway");
	field.HotEdge(r0, a0, "09,27", "A1");
	field.HotEdge(r1, a1, "09,27", "A2");
	field.HotEdge(r2, a2, "09,27", "A3");
	field.Edge(a0, a1, "A");
	field.Edge(a1, a2, "A");
	field.Edge(a1, b0, "B");
	field.Edge(b0, b1, "B");
	RampRouteRequest request;
	request.ramp = { 1050.0, -450.0 };
	request.runway = "09";
	request.widthClass = GetWidthClass("E");
	const auto find = [&] { return TaxiGraph(field.airport, field.projection, TrafficNetwork::Aircraft).FindRampRoute(request); };
	using Names = std::vector<std::string>;

	SECTION("out to the end the takeoff starts from, by the taxiways")
	{
		const TaxiRoute route = find();
		REQUIRE(route.found);
		CHECK(route.names == Names{ "B", "A", "A1" });
		CHECK(route.points.back().x == Approx(0.0).margin(0.01));
		REQUIRE(route.holds.size() == 1);
		CHECK(route.holds[0].position.z == Approx(-200.0).margin(0.01));
		request.runway = "27";
		CHECK(find().names == Names{ "B", "A", "A3" });
	}
	SECTION("out to an entry just past the end, not back along the runway to it")
	{
		// The runway's line starts at its end, the entry joins 100 m on
		AptTaxiNode &entry = field.airport.taxiNetwork->nodes[static_cast<size_t>(r0)];
		field.Place(100, 0, entry.latitude, entry.longitude);
		field.Edge(field.Node(0, 0), r0, "09/27", "runway");
		const TaxiRoute route = find();
		REQUIRE(route.found);
		CHECK(route.names == Names{ "B", "A", "A1" });
		CHECK(route.points.back().x == Approx(100.0).margin(0.01));
	}
	SECTION("out along the runway when no taxiway gets to the end")
	{
		field.airport.taxiNetwork->edges.erase(field.airport.taxiNetwork->edges.begin() + 2);
		const TaxiRoute route = find();
		REQUIRE(route.found);
		CHECK(route.names == Names{ "B", "A2", "09/27" });
	}
	SECTION("in from the best exit past the middle")
	{
		request.departure = false;
		TaxiRoute route = find();
		REQUIRE(route.found);
		CHECK(route.names == Names{ "A2", "B" });
		CHECK(route.holds.empty());			// Leaving the runway it landed on
		CHECK(route.points.back().x == Approx(1050.0).margin(0.01));

		field.airport.taxiNetwork->edges.erase(field.airport.taxiNetwork->edges.begin() + 3);
		CHECK(find().names == Names{ "A3", "A", "B" });
		request.runway = "27";
		CHECK(find().names == Names{ "A1", "A", "B" });
	}
	SECTION("in from the far end, back along the runway, without an exit past the middle")
	{
		request.departure = false;
		field.airport.taxiNetwork->edges.erase(field.airport.taxiNetwork->edges.begin() + 3, field.airport.taxiNetwork->edges.begin() + 5);
		const TaxiRoute route = find();
		REQUIRE(route.found);
		CHECK(route.names == Names{ "09/27", "A1", "A", "B" });
		CHECK(route.points.front().x == Approx(2000.0).margin(0.01));
	}
	SECTION("in from an exit the aircraft has slowed down for")
	{
		request.departure = false;
		request.rollout = 900.0;
		CHECK(find().names == Names{ "A2", "B" });
		request.rollout = 1100.0;
		CHECK(find().names == Names{ "A3", "A", "B" });

		// None past there: turning around as soon as it can
		field.airport.taxiNetwork->edges.erase(field.airport.taxiNetwork->edges.begin() + 4);
		const int middle = field.Node(1500, 0);
		field.airport.taxiNetwork->edges[1].to = middle;
		field.Edge(middle, r2, "09/27", "runway");
		const TaxiRoute route = find();
		REQUIRE(route.found);
		CHECK(route.names == Names{ "09/27", "A2", "B" });
		CHECK(route.points.front().x == Approx(1500.0).margin(0.01));

		request.rollout = 5000.0;		// Longer than the runway: from its last place
		CHECK(find().points.front().x == Approx(2000.0).margin(0.01));
	}
	SECTION("around the lines it is asked to stay off")
	{
		request.departure = false;
		request.avoid = { { 3, true } };	// A2
		request.avoidCost = 5000.0;
		CHECK(find().names == Names{ "A3", "A", "B" });
	}
	SECTION("over the next line when the nearest one goes the wrong way")
	{
		const int end = field.Node(1050, 440);
		field.Edge(b0, end, "L", "taxiway_E", true);
		CHECK(find().names == Names{ "B", "A", "A1" });
		request.departure = false;
		CHECK(find().names == Names{ "A2", "B", "L" });
	}
	SECTION("not for an aircraft too big for the taxiways, nor to a runway that isn't there, nor out of reach")
	{
		request.widthClass = GetWidthClass("F");
		CHECK_FALSE(find().found);
		request.widthClass = 0;
		request.runway = "18";
		CHECK_FALSE(find().found);
		request.runway = "09";
		request.reach = 50.0;
		CHECK_FALSE(find().found);
	}
}

TEST_CASE("Of two runway entries as far down it, the first row is taken whichever way the runway lies", "[xplane][traffic]")
{
	// Entries across from each other, each with a taxiway of the same length from the ramp start's line behind the runway's end
	for (int degrees = 0; degrees < 360; ++degrees)
	{
		const double angle = degrees * 3.14159265358979323846 / 180.0;
		Field field;
		const auto at = [&](const double along, const double side) { return std::pair(along * std::sin(angle) + side * std::cos(angle), along * std::cos(angle) - side * std::sin(angle)); };
		const auto node = [&](const double along, const double side) { const auto [east, north] = at(along, side); return field.Node(east, north); };
		const auto [startEast, startNorth] = at(0, 0);
		const auto [endEast, endNorth] = at(2000, 0);
		field.Runway("09", "27", startEast, startNorth, endEast, endNorth);
		const int left = node(137, -11), right = node(137, 11), middle = node(1000, 0);
		const int behind = node(-300, 0), outLeft = node(-100, -200), outRight = node(-100, 200), ramp = node(-400, 0);
		field.Edge(left, middle, "09/27", "runway");
		field.Edge(right, middle, "09/27", "runway");
		field.HotEdge(outLeft, left, "09,27", "L");
		field.HotEdge(outRight, right, "09,27", "R");
		field.Edge(behind, outLeft, "L");
		field.Edge(behind, outRight, "R");
		field.Edge(ramp, behind, "A");
		const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
		RampRouteRequest request;
		request.ramp = graph.GetNodes()[static_cast<size_t>(ramp)].position;
		request.runway = "09";
		const TaxiRoute route = graph.FindRampRoute(request);
		INFO("Runway at " << degrees << " degrees");
		REQUIRE(route.found);
		CHECK(route.names == std::vector<std::string>{ "A", "L" });
	}
}

TEST_CASE("A route goes on from where an aircraft already is", "[xplane][traffic]")
{
	const TrafficTest::CompleteField field;
	const TaxiGraph graph(field.airport, field.projection, TrafficNetwork::Aircraft);
	RampRouteRequest request;
	request.ramp = { 1050.0, -450.0 };		// Gate 1
	request.runway = "27";
	const auto nearest = [&](const double x, const double z) { return graph.FindNearest({ x, z }, 0, true); };

	SECTION("out to the runway")
	{
		request.place = nearest(1500.0, -200.0);		// On A, east of A2
		const TaxiRoute route = graph.FindRampRoute(request);
		REQUIRE(route.found);
		CHECK(route.length == Catch::Approx(500.0 + 200.0).margin(1.0));
		CHECK(route.points.front().x == Catch::Approx(1500.0).margin(0.5));
	}
	SECTION("the way it faces")
	{
		request.place = nearest(1500.0, -200.0);
		const TaxiGraphEdge &edge = graph.GetEdges()[request.place.edge];
		const bool east = graph.GetNodes()[edge.to].position.x > graph.GetNodes()[edge.from].position.x;
		request.leave = east ? TaxiLeave::Backward : TaxiLeave::Forward;		// West, then around over B
		const TaxiRoute route = graph.FindRampRoute(request);
		REQUIRE(route.found);
		CHECK(route.length > 1500.0);
	}
	SECTION("in to the ramp start, whatever the runway")
	{
		request.departure = false;
		request.runway.clear();
		request.place = nearest(1500.0, -200.0);
		const TaxiRoute route = graph.FindRampRoute(request);
		REQUIRE(route.found);
		CHECK(route.length == Catch::Approx(500.0 + 150.0 + 50.0).margin(1.0));
		CHECK(route.points.back().x == Catch::Approx(1050.0).margin(0.5));
	}
	SECTION("off the runway it stands on")
	{
		request.departure = false;
		request.runway.clear();
		request.place = nearest(1500.0, 0.0);
		REQUIRE(graph.GetEdges()[request.place.edge].runway);
		CHECK(graph.FindRampRoute(request).found);
	}
}

// -------------------------------------------------------
