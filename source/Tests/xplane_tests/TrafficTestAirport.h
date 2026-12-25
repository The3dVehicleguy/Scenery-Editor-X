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
 * TrafficTestAirport.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <SceneryEditorX/xplane/xp_apt.h>
#include <SceneryEditorX/xplane/xp_apt_geometry.h>
#include <string>
#include <utility>
#include <vector>

// -------------------------------------------------------

namespace TrafficTest
{
	/**
	 * @brief An airport laid out in meters east and north of its datum, for the taxi graph and traffic check tests.
	 */
	struct Field
	{
		SceneryEditorX::XPlane::AptAirport airport;
		SceneryEditorX::XPlane::GeoProjection projection{ 40.0, -100.0 };

		Field()
		{
			airport.id = "KTST";
			airport.name = "Test Field";
			airport.taxiNetwork.emplace();
		}

		void Place(const double east, const double north, double &latitude, double &longitude) const
		{
			projection.ToGeo({ east, -north }, latitude, longitude);
		}

		/** @brief A runway from its first end to its second. */
		void Runway(const std::string &first, const std::string &second, const double x0, const double y0, const double x1, const double y1, const float width = 45.0f)
		{
			SceneryEditorX::XPlane::AptRunway runway;
			runway.width = width;
			runway.ends[0].designator = first;
			runway.ends[1].designator = second;
			Place(x0, y0, runway.ends[0].latitude, runway.ends[0].longitude);
			Place(x1, y1, runway.ends[1].latitude, runway.ends[1].longitude);
			airport.runways.push_back(std::move(runway));
		}

		/** @brief A taxi node; its id is its index. */
		int Node(const double east, const double north)
		{
			SceneryEditorX::XPlane::AptTaxiNode node;
			node.id = static_cast<int>(airport.taxiNetwork->nodes.size());
			Place(east, north, node.latitude, node.longitude);
			airport.taxiNetwork->nodes.push_back(node);
			return node.id;
		}

		SceneryEditorX::XPlane::AptTaxiEdge &Edge(const int from, const int to, const std::string &name = "A", const std::string &restriction = "taxiway_E", const bool oneWay = false)
		{
			SceneryEditorX::XPlane::AptTaxiEdge edge;
			edge.from = from;
			edge.to = to;
			edge.name = name;
			edge.restriction = restriction;
			edge.oneWay = oneWay;
			airport.taxiNetwork->edges.push_back(edge);
			return airport.taxiNetwork->edges.back();
		}

		/** @brief A taxiway edge in a runway's active zones, arrivals and departures. */
		SceneryEditorX::XPlane::AptTaxiEdge &HotEdge(const int from, const int to, const std::string &runways, const std::string &name = "A", const std::string &restriction = "taxiway_E")
		{
			SceneryEditorX::XPlane::AptTaxiEdge &edge = Edge(from, to, name, restriction);
			edge.activeZones = { { "arrival", runways }, { "departure", runways } };
			return edge;
		}

		SceneryEditorX::XPlane::AptTaxiEdge &TruckEdge(const int from, const int to, const bool oneWay = false)
		{
			SceneryEditorX::XPlane::AptTaxiEdge &edge = Edge(from, to, "", "", oneWay);
			edge.groundVehicles = true;
			return edge;
		}

		SceneryEditorX::XPlane::AptStartup &Ramp(const std::string &name, const double east, const double north, const float heading, const std::string &width = "C", const std::string &type = "gate")
		{
			SceneryEditorX::XPlane::AptStartup startup;
			startup.name = name;
			startup.heading = heading;
			startup.type = type;
			startup.hasMetadata = true;
			startup.widthCode = width;
			startup.operationType = "airline";
			Place(east, north, startup.latitude, startup.longitude);
			airport.startups.push_back(std::move(startup));
			return airport.startups.back();
		}

		void Truck(const std::string &type, const std::string &name, const double east, const double north)
		{
			SceneryEditorX::XPlane::AptTruckParking truck;
			truck.type = type;
			truck.name = name;
			Place(east, north, truck.latitude, truck.longitude);
			airport.truckParkings.push_back(std::move(truck));
		}
	};

	/**
	 * @brief A small airport with nothing wrong: runway 09/27, taxiway A along it with three entries, an apron lane with
	 * two gates pushing back onto it, a truck route behind the gates, and a flow for either wind.
	 */
	struct CompleteField : Field
	{
		int r0, r1, r2, h0, h1, h2, a0, a1, a2, b0, b1, t0, t1;
		size_t entry1 = 0, laneIn = 0, laneOut = 0, runwayLine2 = 0;		// Edge indices

		CompleteField()
		{
			Runway("09", "27", 0, 0, 2000, 0);
			r0 = Node(0, 0), r1 = Node(1000, 0), r2 = Node(2000, 0);
			h0 = Node(0, 90), h1 = Node(1000, 90), h2 = Node(2000, 90);
			a0 = Node(0, 200), a1 = Node(1000, 200), a2 = Node(2000, 200);
			b0 = Node(1000, 350), b1 = Node(1300, 350);
			Edge(r0, r1, "09/27", "runway");
			runwayLine2 = Next();
			Edge(r1, r2, "09/27", "runway");
			HotEdge(r0, h0, "09,27", "A1");
			entry1 = Next();
			HotEdge(r1, h1, "09,27", "A2");
			HotEdge(r2, h2, "09,27", "A3");
			Edge(h0, a0, "A1");
			Edge(h1, a1, "A2");
			Edge(h2, a2, "A3");
			Edge(a0, a1, "A");
			Edge(a1, a2, "A");
			laneIn = Next();
			Edge(a1, b0, "B");
			Edge(b0, b1, "B");
			laneOut = Next();
			Edge(b1, a2, "B");
			Ramp("Gate 1", 1050, 450, 0.0f);
			Ramp("Gate 2", 1150, 450, 0.0f);
			t0 = Node(1000, 500), t1 = Node(1200, 500);
			TruckEdge(t0, t1);
			Truck("pushback", "Tug 1", 1000, 510);
			Wind("East", 0, 179, "09");
			Wind("West", 180, 359, "27");
		}

		[[nodiscard]] size_t Next() const { return airport.taxiNetwork->edges.size(); }
		SceneryEditorX::XPlane::AptTaxiEdge &At(const size_t edge) { return airport.taxiNetwork->edges[edge]; }
		void Remove(const size_t edge) { airport.taxiNetwork->edges.erase(airport.taxiNetwork->edges.begin() + static_cast<std::ptrdiff_t>(edge)); }

		SceneryEditorX::XPlane::AptFlow &Wind(const std::string &name, const int from, const int to, const std::string &runway, const int maxSpeed = 999)
		{
			SceneryEditorX::XPlane::AptFlow flow;
			flow.name = name;
			flow.windRules = { { "KTST", from, to, maxSpeed } };
			flow.runwayUses.emplace_back().runway = runway;
			airport.flows.push_back(std::move(flow));
			return airport.flows.back();
		}
	};
}

// -------------------------------------------------------
