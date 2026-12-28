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
 * xp_taxi_graph.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_apt.h"
#include "xp_apt_geometry.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * The taxi network of an airport (rows 1200 - 1206) as a graph routes can be found on: aircraft follow the 1202
	 * edges, ground trucks the 1206 ones. Positions are local meters (GeoProjection). Standard library only, and the
	 * same airport gives the same routes on every platform: lengths are compared as whole millimeters, ties by index.
	 */

	/** @brief Which edges of the network a graph holds. */
	enum class TrafficNetwork : uint8_t
	{
		Aircraft,			// 1202
		GroundTrucks		// 1206
	};

	/** @brief No node, edge or runway. */
	inline constexpr uint32_t TAXI_NONE = 0xFFFFFFFFu;

	/** @brief ICAO width codes A - F as 0 - 5. */
	inline constexpr int WIDTH_CLASS_COUNT = 6;

	/** @brief The class of a width code ("C", "c": 2), -1 when it isn't one. */
	int GetWidthClass(std::string_view code);

	/** @brief The letter of a width class ('A' - 'F'; outside 0 - 5 it is held to the nearest). */
	char GetWidthClassLetter(int widthClass);

	/** @brief The largest wingspan of a width class, meters (A 15, B 24, C 36, D 52, E 65, F 80). */
	double GetWidthClassWingspan(int widthClass);

	/** @brief What makes an active zone active. */
	enum class ActiveZoneKind : uint8_t
	{
		Arrival,
		Departure,
		Ils
	};

	/** @brief A 1204 row: its kind and the runway ends it names. */
	struct TaxiZone
	{
		ActiveZoneKind kind = ActiveZoneKind::Arrival;
		std::vector<std::string> runways;
	};

	/** @brief A 1201 node. Its index in the graph is its index in AptTaxiNetwork::nodes. */
	struct TaxiGraphNode
	{
		Point2 position;
		int id = 0;
		std::vector<uint32_t> edges;		// This network's edges at the node, ascending
	};

	/** @brief A 1202 or 1206 edge between two nodes the file has. */
	struct TaxiGraphEdge
	{
		uint32_t from = 0;
		uint32_t to = 0;
		uint32_t source = 0;				// Index in AptTaxiNetwork::edges
		bool oneWay = false;				// Only from -> to
		bool runway = false;				// On a runway: entered only when cleared
		int widthClass = WIDTH_CLASS_COUNT - 1;	// Largest aircraft; runway and truck edges take every size
		double length = 0.0;				// Meters
		std::string name;
		std::vector<uint32_t> runways;		// Runway edges: the runway they lie on (TaxiGraph::GetRunways())
		std::vector<TaxiZone> zones;
	};

	/** @brief A land or water runway, for the names in edges, zones and flows. */
	struct TaxiGraphRunway
	{
		std::string ends[2];
		RunwayAxis axis;
		double width = 0.0;					// Meters
		bool water = false;
	};

	/** @brief A place on the graph: a point along an edge. */
	struct TaxiLocation
	{
		uint32_t edge = TAXI_NONE;
		double along = 0.0;					// Meters from the edge's from node
		Point2 point;
		double distance = 0.0;				// From the point asked for (FindNearest, FindWithin)

		[[nodiscard]] bool IsValid() const { return edge != TAXI_NONE; }
	};

	/** @brief One edge of a route. */
	struct TaxiRouteStep
	{
		uint32_t edge = 0;
		bool forward = true;				// Along the edge's from -> to

		bool operator==(const TaxiRouteStep &) const = default;
	};

	/** @brief Which way a route may leave the place it starts from, along the edge that place is on. */
	enum class TaxiLeave : uint8_t
	{
		EitherWay,
		Forward,							// Toward the edge's to node
		Backward
	};

	/** @brief What FindRoute() is asked. */
	struct TaxiRouteRequest
	{
		TaxiLocation from;
		TaxiLocation to;
		int widthClass = 0;					// The aircraft's
		std::vector<std::string> clearedRunways;	// Runway ends ("28R", either end) whose edges may be taxied along
		bool allRunwaysCleared = false;
		TaxiLeave leave = TaxiLeave::EitherWay;
		std::vector<TaxiRouteStep> avoid;	// Edges not to take that way when there is another one
		double avoidCost = 0.0;				// How much longer that way may be for each of them, meters
	};

	/** @brief Where a route holds short: the node before the first edge in a runway's active zone, or on the runway. */
	struct TaxiHoldShort
	{
		uint32_t step = 0;					// The route step that needs the clearance
		Point2 position;
		std::vector<uint32_t> runways;		// TaxiGraph::GetRunways(), ascending
	};

	struct TaxiRoute
	{
		bool found = false;
		double length = 0.0;				// Meters
		std::vector<TaxiRouteStep> steps;
		std::vector<Point2> points;			// From the start to the end, through every node
		std::vector<TaxiHoldShort> holds;
		std::vector<std::string> names;		// Taxiway names in order, repeats and unnamed edges left out ("A", "B4")
	};

	/** @brief What FindRampRoute() is asked: taxi out from a ramp start to a runway end, or in from it. */
	struct RampRouteRequest
	{
		Point2 ramp;
		std::string runway;					// The end taken off from or landed on ("28R")
		bool departure = true;
		int widthClass = 0;					// The aircraft's
		double reach = 200.0;				// Taxi lines this near the ramp start can serve it, meters
		double rollout = 0.0;				// Arrivals: meters from the runway end before which it is too fast to turn off, 0 for the runway's middle
		std::vector<TaxiRouteStep> avoid;	// As TaxiRouteRequest's
		double avoidCost = 0.0;
		TaxiLocation place;					// On its way already: where it goes on from, instead of the ramp start or the runway
		TaxiLeave leave = TaxiLeave::EitherWay;		// From that place
	};

	/**
	 * @class TaxiGraph
	 * @brief Nodes and edges of one of an airport's two networks, and the routes over them.
	 */
	class TaxiGraph
	{
	public:
		TaxiGraph() = default;

		/** @brief Builds the graph of an airport's network. Edges naming a node the file doesn't have are left out. */
		TaxiGraph(const AptAirport &airport, const GeoProjection &projection, TrafficNetwork network);

		[[nodiscard]] TrafficNetwork GetNetwork() const { return m_Network; }
		[[nodiscard]] const std::vector<TaxiGraphNode> &GetNodes() const { return m_Nodes; }
		[[nodiscard]] const std::vector<TaxiGraphEdge> &GetEdges() const { return m_Edges; }
		[[nodiscard]] const std::vector<TaxiGraphRunway> &GetRunways() const { return m_Runways; }
		[[nodiscard]] bool IsEmpty() const { return m_Edges.empty(); }

		/** @brief The runway with an end of that name ("9" is "09"), TAXI_NONE without one. */
		[[nodiscard]] uint32_t FindRunway(std::string_view end) const;

		/** @brief True when an aircraft of a width class may use an edge (runway edges take every size). */
		[[nodiscard]] bool Fits(uint32_t edge, int widthClass) const;

		/** @brief The runways an edge needs a clearance for: those its active zones name and the one it lies on, ascending. */
		[[nodiscard]] std::vector<uint32_t> GetProtectedRunways(uint32_t edge) const;

		/** @brief The nodes on a runway's edges, ascending. */
		[[nodiscard]] std::vector<uint32_t> GetRunwayNodes(uint32_t runway) const;

		/**
		 * @brief The nearest place on the network to a point.
		 * @param widthClass Only edges an aircraft of that class may use.
		 * @param includeRunways False leaves out the edges on runways.
		 * @return An invalid location when no edge qualifies.
		 */
		[[nodiscard]] TaxiLocation FindNearest(const Point2 &point, int widthClass = 0, bool includeRunways = false) const;

		/**
		 * @brief The nearest place on every edge within a distance of a point, nearest first.
		 * @param maxDistance Meters.
		 * @param widthClass Only edges an aircraft of that class may use.
		 * @param includeRunways False leaves out the edges on runways.
		 */
		[[nodiscard]] std::vector<TaxiLocation> FindWithin(const Point2 &point, double maxDistance, int widthClass = 0, bool includeRunways = false) const;

		/** @brief The location at a node (on its first edge); invalid for a node without edges. */
		[[nodiscard]] TaxiLocation GetNodeLocation(uint32_t node) const;

		/**
		 * @brief The shortest route between two places that follows one-way edges and the aircraft's size, and taxis along
		 * a runway only when it is cleared. Crossing a runway's active zone is allowed, holding short of it first.
		 * @note A start or an end part way along an edge the aircraft may not use (too narrow, or a runway that isn't
		 * cleared) has no route, however close the next node is: standing on a node is fine. FindNearest and FindWithin
		 * give places on edges of the aircraft's size only.
		 */
		[[nodiscard]] TaxiRoute FindRoute(const TaxiRouteRequest &request) const;

		/**
		 * @brief The route between a ramp start and a runway, over the nearest line to the ramp start that has one. Out:
		 * to the entry nearest the runway end, along the runway itself only when no taxiway gets near it. In: from the exit past the middle of
		 * the runway with the shortest way, or from its far end, back along the runway, when there is none. With a rollout,
		 * in from the exit past it with the shortest way, the runway to it included, or back along the runway from the
		 * first place past it that has one.
		 */
		[[nodiscard]] TaxiRoute FindRampRoute(const RampRouteRequest &request) const;

		/**
		 * @brief Which nodes traffic can get to from the start nodes, runways included.
		 * @param backwards Which nodes can get to the start nodes instead.
		 */
		[[nodiscard]] std::vector<bool> GetReachable(const std::vector<uint32_t> &starts, int widthClass = 0, bool backwards = false) const;

		/** @brief Per node, which connected piece of the network it is in, directions ignored (TAXI_NONE without edges). Numbered by lowest node. */
		[[nodiscard]] std::vector<uint32_t> GetPieces() const;

		/**
		 * @brief Per node, which group of nodes that can all reach each other it is in, one-way edges followed (TAXI_NONE
		 * without edges). Numbered by lowest node.
		 */
		[[nodiscard]] std::vector<uint32_t> GetLoops() const;

	private:
		/** @brief The place on an edge nearest to a point. */
		[[nodiscard]] TaxiLocation NearestOnEdge(uint32_t index, const Point2 &point) const;

		TrafficNetwork m_Network = TrafficNetwork::Aircraft;
		std::vector<TaxiGraphNode> m_Nodes;
		std::vector<TaxiGraphEdge> m_Edges;
		std::vector<TaxiGraphRunway> m_Runways;
	};
}

// -------------------------------------------------------
