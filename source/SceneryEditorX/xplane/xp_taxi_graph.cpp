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
 * xp_taxi_graph.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_taxi_graph.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <queue>
#include <set>
#include <unordered_map>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr double AT_NODE = 0.001;		// A location this close to an edge's end is at the node (meters)
		constexpr double ENTRY_SHARE = 0.15;		// Of a runway's length from its end: where an entry still leaves enough to take off
		constexpr int64_t UNREACHED = std::numeric_limits<int64_t>::max();

		/** @brief Meters as the whole millimeters routes are compared in. */
		int64_t ToMillimeters(const double meters)
		{
			return std::llround(meters * 1000.0);
		}

		double Distance(const Point2 &a, const Point2 &b)
		{
			const double x = b.x - a.x, z = b.z - a.z;
			return std::sqrt(x * x + z * z);
		}

		char ToUpper(const char c)
		{
			return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
		}

		/** @brief A runway end's name to compare by: "09l" is "9L". */
		std::string RunwayKey(std::string_view name)
		{
			while (!name.empty() && (name.front() == ' ' || name.front() == '0'))
				name.remove_prefix(1);
			while (!name.empty() && name.back() == ' ')
				name.remove_suffix(1);
			std::string key(name);
			std::transform(key.begin(), key.end(), key.begin(), ToUpper);
			return key;
		}

		std::vector<std::string> Split(const std::string_view text, const char separator)
		{
			std::vector<std::string> parts;
			size_t start = 0;
			while (start <= text.size())
			{
				const size_t end = std::min(text.find(separator, start), text.size());
				if (end > start)
					parts.emplace_back(text.substr(start, end - start));
				start = end + 1;
			}
			return parts;
		}

		void SortUnique(std::vector<uint32_t> &values)
		{
			std::sort(values.begin(), values.end());
			values.erase(std::unique(values.begin(), values.end()), values.end());
		}

		/** @brief Renumbers group ids by the lowest node in each. */
		void NumberByLowestNode(std::vector<uint32_t> &groups)
		{
			std::unordered_map<uint32_t, uint32_t> numbers;
			for (uint32_t &group : groups)
			{
				if (group != TAXI_NONE)
					group = numbers.try_emplace(group, static_cast<uint32_t>(numbers.size())).first->second;
			}
		}
	}

	int GetWidthClass(const std::string_view code)
	{
		if (code.size() != 1)
			return -1;
		const char letter = ToUpper(code[0]);
		return letter >= 'A' && letter <= 'F' ? letter - 'A' : -1;
	}

	char GetWidthClassLetter(const int widthClass)
	{
		return static_cast<char>('A' + std::clamp(widthClass, 0, WIDTH_CLASS_COUNT - 1));
	}

	double GetWidthClassWingspan(const int widthClass)
	{
		static constexpr double WINGSPANS[WIDTH_CLASS_COUNT] = { 15.0, 24.0, 36.0, 52.0, 65.0, 80.0 };
		return WINGSPANS[std::clamp(widthClass, 0, WIDTH_CLASS_COUNT - 1)];
	}

	// -------------------------------------------------------

	TaxiGraph::TaxiGraph(const AptAirport &airport, const GeoProjection &projection, const TrafficNetwork network) : m_Network(network)
	{
		for (const AptRunway &runway : airport.runways)
			m_Runways.push_back({ { runway.ends[0].designator, runway.ends[1].designator }, GetRunwayAxis(runway, projection), runway.width, false });
		for (const AptWaterRunway &runway : airport.waterRunways)
			m_Runways.push_back({ { runway.ends[0].designator, runway.ends[1].designator }, GetRunwayAxis(runway, projection), runway.width, true });

		if (!airport.taxiNetwork)
			return;

		std::unordered_map<int, uint32_t> nodeIndices;
		for (const AptTaxiNode &node : airport.taxiNetwork->nodes)
		{
			nodeIndices.try_emplace(node.id, static_cast<uint32_t>(m_Nodes.size()));
			m_Nodes.push_back({ projection.ToLocal(node.latitude, node.longitude), node.id, {} });
		}

		const std::vector<AptTaxiEdge> &rows = airport.taxiNetwork->edges;
		for (uint32_t row = 0; row < rows.size(); ++row)
		{
			const AptTaxiEdge &source = rows[row];
			if (source.groundVehicles != (network == TrafficNetwork::GroundTrucks))
				continue;
			const auto from = nodeIndices.find(source.from), to = nodeIndices.find(source.to);
			if (from == nodeIndices.end() || to == nodeIndices.end())
				continue;

			TaxiGraphEdge edge;
			edge.from = from->second;
			edge.to = to->second;
			edge.source = row;
			edge.oneWay = source.oneWay;
			edge.length = Distance(m_Nodes[edge.from].position, m_Nodes[edge.to].position);
			edge.name = source.name;
			if (network == TrafficNetwork::Aircraft)
			{
				edge.runway = source.restriction == "runway";
				if (edge.runway)
				{
					for (const std::string &end : Split(source.name, '/'))
					{
						if (const uint32_t runway = FindRunway(end); runway != TAXI_NONE)
							edge.runways.push_back(runway);
					}
					SortUnique(edge.runways);
				}
				else if (const size_t letter = source.restriction.rfind('_'); letter != std::string::npos)
				{
					if (const int widthClass = GetWidthClass(std::string_view(source.restriction).substr(letter + 1)); widthClass >= 0)
						edge.widthClass = widthClass;
				}
				for (const AptActiveZone &zone : source.activeZones)
				{
					const ActiveZoneKind kind = zone.classification == "departure" ? ActiveZoneKind::Departure
						: zone.classification == "ils" ? ActiveZoneKind::Ils : ActiveZoneKind::Arrival;
					edge.zones.push_back({ kind, Split(zone.runways, ',') });
				}
			}

			const uint32_t index = static_cast<uint32_t>(m_Edges.size());
			m_Nodes[edge.from].edges.push_back(index);
			if (edge.to != edge.from)
				m_Nodes[edge.to].edges.push_back(index);
			m_Edges.push_back(std::move(edge));
		}
	}

	uint32_t TaxiGraph::FindRunway(const std::string_view end) const
	{
		const std::string key = RunwayKey(end);
		if (key.empty())
			return TAXI_NONE;
		for (uint32_t i = 0; i < m_Runways.size(); ++i)
		{
			if (RunwayKey(m_Runways[i].ends[0]) == key || RunwayKey(m_Runways[i].ends[1]) == key)
				return i;
		}
		return TAXI_NONE;
	}

	bool TaxiGraph::Fits(const uint32_t edge, const int widthClass) const
	{
		return m_Edges[edge].runway || m_Edges[edge].widthClass >= widthClass;
	}

	std::vector<uint32_t> TaxiGraph::GetProtectedRunways(const uint32_t edge) const
	{
		std::vector<uint32_t> runways = m_Edges[edge].runways;
		for (const TaxiZone &zone : m_Edges[edge].zones)
		{
			for (const std::string &end : zone.runways)
			{
				if (const uint32_t runway = FindRunway(end); runway != TAXI_NONE)
					runways.push_back(runway);
			}
		}
		SortUnique(runways);
		return runways;
	}

	std::vector<uint32_t> TaxiGraph::GetRunwayNodes(const uint32_t runway) const
	{
		std::vector<uint32_t> nodes;
		for (const TaxiGraphEdge &edge : m_Edges)
		{
			if (std::find(edge.runways.begin(), edge.runways.end(), runway) == edge.runways.end())
				continue;
			nodes.push_back(edge.from);
			nodes.push_back(edge.to);
		}
		SortUnique(nodes);
		return nodes;
	}

	TaxiLocation TaxiGraph::NearestOnEdge(const uint32_t index, const Point2 &point) const
	{
		const TaxiGraphEdge &edge = m_Edges[index];
		const Point2 &a = m_Nodes[edge.from].position, &b = m_Nodes[edge.to].position;
		const double x = b.x - a.x, z = b.z - a.z;
		const double squared = x * x + z * z;
		const double t = squared > 0.0 ? std::clamp(((point.x - a.x) * x + (point.z - a.z) * z) / squared, 0.0, 1.0) : 0.0;
		const Point2 at{ a.x + x * t, a.z + z * t };
		return { index, t * edge.length, at, Distance(at, point) };
	}

	TaxiLocation TaxiGraph::FindNearest(const Point2 &point, const int widthClass, const bool includeRunways) const
	{
		TaxiLocation best;
		for (uint32_t i = 0; i < m_Edges.size(); ++i)
		{
			if ((m_Edges[i].runway && !includeRunways) || !Fits(i, widthClass))
				continue;
			if (const TaxiLocation at = NearestOnEdge(i, point); !best.IsValid() || ToMillimeters(at.distance) < ToMillimeters(best.distance))
				best = at;
		}
		return best;
	}

	std::vector<TaxiLocation> TaxiGraph::FindWithin(const Point2 &point, const double maxDistance, const int widthClass, const bool includeRunways) const
	{
		std::vector<TaxiLocation> found;
		for (uint32_t i = 0; i < m_Edges.size(); ++i)
		{
			if ((m_Edges[i].runway && !includeRunways) || !Fits(i, widthClass))
				continue;
			if (const TaxiLocation at = NearestOnEdge(i, point); at.distance <= maxDistance)
				found.push_back(at);
		}
		std::stable_sort(found.begin(), found.end(), [](const TaxiLocation &a, const TaxiLocation &b) { return ToMillimeters(a.distance) < ToMillimeters(b.distance); });
		return found;
	}

	TaxiLocation TaxiGraph::GetNodeLocation(const uint32_t node) const
	{
		if (node >= m_Nodes.size() || m_Nodes[node].edges.empty())
			return {};
		const uint32_t edge = m_Nodes[node].edges.front();
		return { edge, m_Edges[edge].from == node ? 0.0 : m_Edges[edge].length, m_Nodes[node].position, 0.0 };
	}

	// -------------------------------------------------------

	TaxiRoute TaxiGraph::FindRoute(const TaxiRouteRequest &request) const
	{
		TaxiRoute route;
		if (request.from.edge >= m_Edges.size() || request.to.edge >= m_Edges.size())
			return route;

		std::vector<bool> cleared(m_Runways.size(), request.allRunwaysCleared);
		for (const std::string &end : request.clearedRunways)
		{
			if (const uint32_t runway = FindRunway(end); runway != TAXI_NONE)
				cleared[runway] = true;
		}
		std::vector<bool> allowed(m_Edges.size());
		for (uint32_t i = 0; i < m_Edges.size(); ++i)
		{
			const TaxiGraphEdge &edge = m_Edges[i];
			allowed[i] = Fits(i, request.widthClass);
			if (edge.runway && !request.allRunwaysCleared)
				allowed[i] = !edge.runways.empty() && std::all_of(edge.runways.begin(), edge.runways.end(), [&](const uint32_t runway) { return cleared[runway]; });
		}

		std::vector<int64_t> avoided[2] = { std::vector<int64_t>(m_Edges.size(), 0), std::vector<int64_t>(m_Edges.size(), 0) };
		for (const TaxiRouteStep &step : request.avoid)
		{
			if (step.edge < m_Edges.size())
				avoided[step.forward][step.edge] = ToMillimeters(request.avoidCost);
		}
		const auto extra = [&](const uint32_t edge, const bool forward) { return avoided[forward][edge]; };

		const TaxiGraphEdge &first = m_Edges[request.from.edge];
		const TaxiGraphEdge &last = m_Edges[request.to.edge];
		const double startAlong = std::clamp(request.from.along, 0.0, first.length);
		const double endAlong = std::clamp(request.to.along, 0.0, last.length);

		const bool canLeaveForward = request.leave != TaxiLeave::Backward, canLeaveBackward = request.leave != TaxiLeave::Forward;
		const bool straight = request.from.edge == request.to.edge && (!first.oneWay || endAlong >= startAlong) && (endAlong >= startAlong ? canLeaveForward : canLeaveBackward) &&
			(allowed[request.from.edge] || std::abs(endAlong - startAlong) <= AT_NODE);
		const auto goStraight = [&]
		{
			route.found = true;
			if (std::abs(endAlong - startAlong) > AT_NODE)
				route.steps.push_back({ request.from.edge, endAlong >= startAlong });
		};
		if (straight && extra(request.from.edge, endAlong >= startAlong) == 0)
			goStraight();		// Along the one edge
		else
		{
			// Dijkstra over the nodes, from the start edge's ends to the end edge's
			struct Arrival
			{
				int64_t cost = UNREACHED;
				uint32_t edge = TAXI_NONE;		// Edge taken to get here; TAXI_NONE at a start standing on the node
				bool forward = true;
				bool start = false;				// The edge is the start's own, taken part way
			};
			std::vector<Arrival> arrivals(m_Nodes.size());
			using Entry = std::pair<int64_t, uint32_t>;
			std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
			const auto reach = [&](const uint32_t node, const Arrival &arrival)
			{
				if (arrival.cost >= arrivals[node].cost)
					return;
				arrivals[node] = arrival;
				open.emplace(arrival.cost, node);
			};

			// From a node it faces away from, the aircraft leaves along the start edge itself
			const bool startFits = allowed[request.from.edge];
			const double startLeft = first.length - startAlong;
			const bool atFrom = startAlong <= AT_NODE && request.leave != TaxiLeave::Forward;
			const bool atTo = startLeft <= AT_NODE && request.leave != TaxiLeave::Backward;
			if (atFrom)
				reach(first.from, { 0, TAXI_NONE, true, true });
			else if (startFits && !first.oneWay && canLeaveBackward)
				reach(first.from, { ToMillimeters(startAlong) + extra(request.from.edge, false), request.from.edge, false, true });
			if (atTo)
				reach(first.to, { 0, TAXI_NONE, true, true });
			else if (startFits && canLeaveForward && !atFrom)
				reach(first.to, { ToMillimeters(startLeft) + extra(request.from.edge, true), request.from.edge, true, true });

			// Leaving the way it faces, the aircraft doesn't come straight back along the start edge
			const auto turnsBack = [&](const uint32_t node) { return request.leave != TaxiLeave::EitherWay && arrivals[node].start; };
			while (!open.empty())
			{
				const auto [cost, node] = open.top();
				open.pop();
				if (cost > arrivals[node].cost)
					continue;
				for (const uint32_t index : m_Nodes[node].edges)
				{
					const TaxiGraphEdge &edge = m_Edges[index];
					if (!allowed[index])
						continue;
					if (index == request.from.edge && turnsBack(node))
						continue;
					if (edge.from == node)
						reach(edge.to, { cost + ToMillimeters(edge.length) + extra(index, true), index, true, false });
					else if (!edge.oneWay)
						reach(edge.from, { cost + ToMillimeters(edge.length) + extra(index, false), index, false, false });
				}
			}

			// The end edge from whichever side is shorter
			const bool endFits = allowed[request.to.edge];
			const double endLeft = last.length - endAlong;
			const auto finish = [&](const uint32_t node, const double rest, const bool passable) -> int64_t
			{
				const bool back = rest > AT_NODE && request.to.edge == request.from.edge && turnsBack(node);
				return arrivals[node].cost == UNREACHED || (rest > AT_NODE && !passable) || back ? UNREACHED
					: arrivals[node].cost + (rest > AT_NODE ? ToMillimeters(rest) + extra(request.to.edge, node == last.from) : 0);
			};
			// An end on a node is that node, however it is reached: its edge is one way there among the others
			const int64_t viaFrom = endLeft <= AT_NODE && endAlong > AT_NODE ? UNREACHED : finish(last.from, endAlong, endFits);
			const int64_t viaTo = endAlong <= AT_NODE ? UNREACHED : finish(last.to, endLeft, endFits && !last.oneWay);
			if (straight && ToMillimeters(std::abs(endAlong - startAlong)) + extra(request.from.edge, endAlong >= startAlong) <= std::min(viaFrom, viaTo))
				goStraight();
			else if (viaFrom == UNREACHED && viaTo == UNREACHED)
				return route;
			else
			{
				const bool forward = viaFrom <= viaTo;
				if ((forward ? endAlong : endLeft) > AT_NODE)
					route.steps.push_back({ request.to.edge, forward });
				uint32_t node = forward ? last.from : last.to;
				while (arrivals[node].edge != TAXI_NONE)
				{
					const Arrival &arrival = arrivals[node];
					route.steps.push_back({ arrival.edge, arrival.forward });
					if (arrival.start)
						break;
					node = arrival.forward ? m_Edges[arrival.edge].from : m_Edges[arrival.edge].to;
				}
				std::reverse(route.steps.begin(), route.steps.end());
				route.found = true;
			}
		}

		// What the steps pass: points, names and the runways to hold short of
		const auto add = [&](const Point2 &point)
		{
			if (route.points.empty())
				route.points.push_back(point);
			else if (const double distance = Distance(route.points.back(), point); distance > AT_NODE)
			{
				route.length += distance;
				route.points.push_back(point);
			}
		};
		const bool insideStart = startAlong > AT_NODE && first.length - startAlong > AT_NODE;
		std::vector<uint32_t> held;
		if (insideStart)
			held = GetProtectedRunways(request.from.edge);
		else
		{
			// Already on the runways that run through the node
			for (const uint32_t index : m_Nodes[startAlong <= AT_NODE ? first.from : first.to].edges)
				held.insert(held.end(), m_Edges[index].runways.begin(), m_Edges[index].runways.end());
			SortUnique(held);
		}
		add(request.from.point);
		for (uint32_t i = 0; i < route.steps.size(); ++i)
		{
			const TaxiRouteStep &step = route.steps[i];
			const TaxiGraphEdge &edge = m_Edges[step.edge];
			std::vector<uint32_t> runways = GetProtectedRunways(step.edge);
			std::vector<uint32_t> entered;
			std::set_difference(runways.begin(), runways.end(), held.begin(), held.end(), std::back_inserter(entered));
			if (!entered.empty())
				route.holds.push_back({ i, route.points.back(), std::move(entered) });
			held = std::move(runways);
			if (!edge.name.empty() && (route.names.empty() || route.names.back() != edge.name))
				route.names.push_back(edge.name);
			if (i + 1 < route.steps.size())
				add(m_Nodes[step.forward ? edge.to : edge.from].position);
		}
		add(request.to.point);
		return route;
	}

	TaxiRoute TaxiGraph::FindRampRoute(const RampRouteRequest &request) const
	{
		if (request.place.IsValid() && !request.departure)
		{
			// In from a place: along the runway only when it stands there
			TaxiRouteRequest route;
			route.from = request.place;
			route.leave = request.leave;
			route.widthClass = request.widthClass;
			route.avoid = request.avoid;
			route.avoidCost = request.avoidCost;
			if (request.place.edge < m_Edges.size())
			{
				for (const uint32_t runway : m_Edges[request.place.edge].runways)
					route.clearedRunways.push_back(m_Runways[runway].ends[0]);
			}
			for (const TaxiLocation &line : FindWithin(request.ramp, request.reach, request.widthClass))
			{
				route.to = line;
				if (TaxiRoute found = FindRoute(route); found.found)
					return found;
			}
			return {};
		}

		const uint32_t index = FindRunway(request.runway);
		if (index == TAXI_NONE)
			return {};

		// The runway's nodes by their distance from the end asked for, in whole millimeters: the last bit, which differs between
		// platforms, doesn't decide which of two across from each other comes first
		const TaxiGraphRunway &runway = m_Runways[index];
		const bool second = RunwayKey(runway.ends[1]) == RunwayKey(request.runway);
		std::vector<std::pair<int64_t, uint32_t>> nodes;
		for (const uint32_t node : GetRunwayNodes(index))
		{
			const Point2 &at = m_Nodes[node].position;
			const double along = (at.x - runway.axis.ends[0].x) * runway.axis.direction.x + (at.z - runway.axis.ends[0].z) * runway.axis.direction.z;
			nodes.emplace_back(ToMillimeters(second ? runway.axis.length - along : along), node);
		}
		if (nodes.empty())
			return {};
		std::sort(nodes.begin(), nodes.end());

		const int64_t turnOff = request.rollout > 0.0 ? std::min(ToMillimeters(request.rollout), nodes.back().first) : ToMillimeters(0.5 * runway.axis.length);
		std::vector<uint32_t> entries;
		std::vector<std::pair<int64_t, uint32_t>> exits;
		for (const auto &[along, node] : nodes)
		{
			if (along <= ToMillimeters(ENTRY_SHARE * runway.axis.length))
				entries.push_back(node);
			if (along >= turnOff - ToMillimeters(AT_NODE))
				exits.emplace_back(along, node);
		}
		const std::vector<TaxiLocation> lines = request.place.IsValid() ? std::vector{ request.place } : FindWithin(request.ramp, request.reach, request.widthClass);
		const auto find = [&](const TaxiLocation &line, const uint32_t node, const bool cleared)
		{
			TaxiRouteRequest route;
			route.from = request.departure ? line : GetNodeLocation(node);
			route.to = request.departure ? GetNodeLocation(node) : line;
			route.leave = request.leave;
			route.widthClass = request.widthClass;
			route.avoid = request.avoid;
			route.avoidCost = request.avoidCost;
			if (cleared)
				route.clearedRunways = { request.runway };
			return FindRoute(route);
		};
		const auto findExit = [&](const TaxiLocation &line, const bool cleared)
		{
			TaxiRoute best;
			int64_t bestCost = 0;
			for (const auto &[along, node] : exits)
			{
				TaxiRoute route = find(line, node, cleared);
				if (!route.found)
					continue;
				int64_t cost = ToMillimeters(route.length) + (request.rollout > 0.0 ? along : 0);
				for (const TaxiRouteStep &step : route.steps)
				{
					if (std::any_of(request.avoid.begin(), request.avoid.end(), [&](const TaxiRouteStep &other) { return other.edge == step.edge && other.forward == step.forward; }))
						cost += ToMillimeters(request.avoidCost);
				}
				if (!best.found || cost < bestCost)
				{
					best = std::move(route);
					bestCost = cost;
				}
			}
			return best;
		};
		for (const bool cleared : { false, true })
		{
			for (const TaxiLocation &line : lines)
			{
				if (cleared && !(request.rollout > 0.0 && !request.departure))
				{
					if (TaxiRoute route = find(line, request.departure ? nodes.front().second : nodes.back().second, true); route.found)
						return route;
					continue;
				}
				if (request.departure)
				{
					for (const uint32_t node : entries)
					{
						if (TaxiRoute route = find(line, node, false); route.found)
							return route;
					}
					continue;
				}
				if (TaxiRoute route = findExit(line, cleared); route.found)
					return route;
			}
		}
		return {};
	}

	std::vector<bool> TaxiGraph::GetReachable(const std::vector<uint32_t> &starts, const int widthClass, const bool backwards) const
	{
		std::vector<bool> reached(m_Nodes.size(), false);
		std::vector<uint32_t> open;
		for (const uint32_t start : starts)
		{
			if (start < reached.size() && !reached[start])
			{
				reached[start] = true;
				open.push_back(start);
			}
		}
		while (!open.empty())
		{
			const uint32_t node = open.back();
			open.pop_back();
			for (const uint32_t index : m_Nodes[node].edges)
			{
				const TaxiGraphEdge &edge = m_Edges[index];
				if (!Fits(index, widthClass))
					continue;
				const bool leaves = edge.from == node;
				if (edge.oneWay && leaves == backwards)
					continue;
				const uint32_t other = leaves ? edge.to : edge.from;
				if (!reached[other])
				{
					reached[other] = true;
					open.push_back(other);
				}
			}
		}
		return reached;
	}

	std::vector<uint32_t> TaxiGraph::GetPieces() const
	{
		std::vector<uint32_t> pieces(m_Nodes.size(), TAXI_NONE);
		std::vector<uint32_t> open;
		uint32_t count = 0;
		for (uint32_t start = 0; start < m_Nodes.size(); ++start)
		{
			if (pieces[start] != TAXI_NONE || m_Nodes[start].edges.empty())
				continue;
			pieces[start] = count;
			open.push_back(start);
			while (!open.empty())
			{
				const uint32_t node = open.back();
				open.pop_back();
				for (const uint32_t index : m_Nodes[node].edges)
				{
					const uint32_t other = m_Edges[index].from == node ? m_Edges[index].to : m_Edges[index].from;
					if (pieces[other] == TAXI_NONE)
					{
						pieces[other] = count;
						open.push_back(other);
					}
				}
			}
			++count;
		}
		return pieces;
	}

	std::vector<uint32_t> TaxiGraph::GetLoops() const
	{
		// Tarjan's strongly connected components, on a stack of its own (networks of thousands of nodes in a line)
		std::vector<uint32_t> loops(m_Nodes.size(), TAXI_NONE);
		std::vector<uint32_t> order(m_Nodes.size(), TAXI_NONE), low(m_Nodes.size(), 0), stack;
		std::vector<bool> onStack(m_Nodes.size(), false);
		std::vector<std::pair<uint32_t, size_t>> calls;		// Node, next of its edges
		uint32_t counter = 0, count = 0;
		for (uint32_t start = 0; start < m_Nodes.size(); ++start)
		{
			if (order[start] != TAXI_NONE || m_Nodes[start].edges.empty())
				continue;
			calls.emplace_back(start, 0);
			while (!calls.empty())
			{
				const uint32_t node = calls.back().first;
				if (calls.back().second == 0)
				{
					order[node] = low[node] = counter++;
					stack.push_back(node);
					onStack[node] = true;
				}
				bool descended = false;
				while (calls.back().second < m_Nodes[node].edges.size())
				{
					const TaxiGraphEdge &edge = m_Edges[m_Nodes[node].edges[calls.back().second++]];
					if (edge.oneWay && edge.from != node)
						continue;
					const uint32_t other = edge.from == node ? edge.to : edge.from;
					if (order[other] == TAXI_NONE)
					{
						calls.emplace_back(other, 0);
						descended = true;
						break;
					}
					if (onStack[other])
						low[node] = std::min(low[node], order[other]);
				}
				if (descended)
					continue;
				if (low[node] == order[node])
				{
					uint32_t member = TAXI_NONE;
					do
					{
						member = stack.back();
						stack.pop_back();
						onStack[member] = false;
						loops[member] = count;
					} while (member != node);
					++count;
				}
				calls.pop_back();
				if (!calls.empty())
					low[calls.back().first] = std::min(low[calls.back().first], low[node]);
			}
		}
		NumberByLowestNode(loops);
		return loops;
	}
}

// -------------------------------------------------------
