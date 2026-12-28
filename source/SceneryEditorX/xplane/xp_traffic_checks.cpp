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
 * xp_traffic_checks.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_traffic_checks.h"
#include "xp_taxi_graph.h"
#include "xp_traffic_flow.h"
#include "xp_traffic_sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		using Kind = TrafficElement::Kind;

		constexpr double ON_RUNWAY = 1.0;			// Meters of a line over a runway that count as on it
		constexpr double CROSSING_MARGIN = 0.5;		// Lines that meet closer to an end than this touch, they don't cross
		constexpr int STRONGEST_WIND = 35;			// Knots: flows needn't take more
		constexpr int WEAKEST_WIND = 5;				// Below it the direction hardly counts

		double Length(const Point2 &v)
		{
			return std::sqrt(v.x * v.x + v.z * v.z);
		}

		Point2 Minus(const Point2 &a, const Point2 &b)
		{
			return { a.x - b.x, a.z - b.z };
		}

		double Dot(const Point2 &a, const Point2 &b)
		{
			return a.x * b.x + a.z * b.z;
		}

		double Cross(const Point2 &a, const Point2 &b)
		{
			return a.x * b.z - a.z * b.x;
		}

		Point2 Mix(const Point2 &a, const Point2 &b, const double t)
		{
			return { a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t };
		}

		/** @brief The point of a segment nearest to a point. */
		Point2 NearestOnSegment(const Point2 &p, const Point2 &a, const Point2 &b)
		{
			const Point2 ab = Minus(b, a);
			const double squared = Dot(ab, ab);
			return squared > 0.0 ? Mix(a, b, std::clamp(Dot(Minus(p, a), ab) / squared, 0.0, 1.0)) : a;
		}

		/** @brief A point in a runway's frame: x meters along from end 0, z meters to the right. */
		Point2 InRunwayFrame(const TaxiGraphRunway &runway, const Point2 &p)
		{
			const Point2 d = Minus(p, runway.axis.ends[0]);
			return { Dot(d, runway.axis.direction), Dot(d, runway.axis.right) };
		}

		/** @brief How far outside a runway a point is, meters (0 on it). */
		double OutsideRunway(const TaxiGraphRunway &runway, const Point2 &p)
		{
			const Point2 at = InRunwayFrame(runway, p);
			return Length({ std::max({ 0.0, -at.x, at.x - runway.axis.length }), std::max(0.0, std::abs(at.z) - 0.5 * runway.width) });
		}

		/** @brief The part of a segment on a runway, meters (Liang-Barsky); outMiddle is its middle. */
		double LengthOnRunway(const TaxiGraphRunway &runway, const Point2 &a, const Point2 &b, Point2 &outMiddle)
		{
			const Point2 from = InRunwayFrame(runway, a), to = InRunwayFrame(runway, b);
			const Point2 d = Minus(to, from);
			double first = 0.0, last = 1.0;
			const auto clip = [&](const double step, const double room)
			{
				if (step == 0.0)
					return room >= 0.0;
				const double t = room / step;
				(step < 0.0 ? first : last) = step < 0.0 ? std::max(first, t) : std::min(last, t);
				return first <= last;
			};
			const double half = 0.5 * runway.width;
			if (!clip(-d.x, from.x) || !clip(d.x, runway.axis.length - from.x) || !clip(-d.z, from.z + half) || !clip(d.z, half - from.z))
				return 0.0;
			outMiddle = Mix(a, b, 0.5 * (first + last));
			return (last - first) * Length(d);
		}

		std::string Number(const double value)
		{
			char text[32];
			std::snprintf(text, sizeof(text), "%.6g", value);
			return text;
		}

		/** @brief "330 ft (100 m)". */
		std::string Feet(const double meters)
		{
			return std::to_string(std::lround(meters / 0.3048)) + " ft (" + std::to_string(std::lround(meters)) + " m)";
		}

		std::string Degrees(const int direction)
		{
			char text[16];
			std::snprintf(text, sizeof(text), "%03d", direction);
			return text;
		}

		std::string Time(const int hhmm)
		{
			char text[16];
			std::snprintf(text, sizeof(text), "%04d", hhmm);
			return text;
		}

		/** @brief A name used inside a sentence: "Taxi line A4" -> "taxi line A4". */
		std::string Lower(std::string text)
		{
			if (!text.empty() && text[0] >= 'A' && text[0] <= 'Z')
				text[0] = static_cast<char>(text[0] - 'A' + 'a');
			return text;
		}

		/** @brief True for two ways to use one stand: "Gate 5A" and "Gate 5B", "Gate 5" and "Gate 5 X1", but not "Gate 5" and "Gate 51". */
		bool SameStand(const std::string_view a, const std::string_view b)
		{
			const auto isDigit = [](const char c) { return c >= '0' && c <= '9'; };
			const auto number = [](const std::string_view name) { return name.substr(0, name.find_last_of("0123456789") + 1); };
			if (number(a).empty() || number(b).empty())
				return false;
			const std::string_view shorter = a.size() < b.size() ? a : b, longer = a.size() < b.size() ? b : a;
			// Equal names have equal numbers, so past the || longer has a character after shorter
			return number(a) == number(b) || (longer.substr(0, shorter.size()) == shorter && !isDigit(longer[shorter.size()]));
		}

		std::string Name(const TaxiGraphRunway &runway)
		{
			return runway.ends[0] + "/" + runway.ends[1];
		}

		/** @brief One check run over one airport. */
		struct Checker
		{
			const AptAirport &airport;
			const GeoProjection &projection;
			const TrafficLimits &limits;
			TaxiGraph aircraft;
			TaxiGraph trucks;
			std::vector<TrafficProblem> problems;

			/** @brief A ramp start on the aircraft network. */
			struct Ramp
			{
				Point2 position;
				int widthClass = -1;			// -1 when the airport doesn't say
				bool works = true;				// Small aircraft get from it to a runway and back
				std::vector<TaxiLocation> lines;	// Taxi lines in reach, nearest first. X-Plane doesn't document which it takes
			};
			std::vector<Ramp> ramps;

			Checker(const AptAirport &checked, const GeoProjection &local, const TrafficLimits &allowed) :
				airport(checked), projection(local), limits(allowed),
				aircraft(checked, local, TrafficNetwork::Aircraft), trucks(checked, local, TrafficNetwork::GroundTrucks)
			{
				for (const AptStartup &startup : airport.startups)
				{
					Ramp &ramp = ramps.emplace_back();
					ramp.position = projection.ToLocal(startup.latitude, startup.longitude);
					ramp.widthClass = startup.hasMetadata ? GetWidthClass(startup.widthCode) : -1;
					ramp.lines = aircraft.FindWithin(ramp.position, limits.rampToLine);
				}
			}

			void Add(const TrafficCheck check, const TrafficSeverity severity, std::string message, std::vector<TrafficElement> elements, std::vector<Point2> points = {})
			{
				problems.push_back({ check, severity, std::move(message), std::move(elements), std::move(points) });
			}

			/** @brief The same problem in several places of one taxiway or runway: one row. */
			struct Places
			{
				std::string text;			// "Taxi line B has an active zone for runway 5/23"
				double distance = -1.0;		// Of the worst place, meters; under 0 without one
				std::vector<TrafficElement> elements;
				std::vector<TrafficElement> also;	// Listed once, after the elements (the runway)
				std::vector<Point2> points;
			};

			/** @brief Adds a place to the row that says the same, or starts one. @return The row. */
			static Places &AddPlace(std::vector<Places> &rows, std::string text, const TrafficElement &element, const Point2 &point)
			{
				auto row = std::find_if(rows.begin(), rows.end(), [&](const Places &other) { return other.text == text; });
				if (row == rows.end())
				{
					rows.emplace_back().text = std::move(text);
					row = rows.end() - 1;
				}
				row->elements.push_back(element);
				row->points.push_back(point);
				return *row;
			}

			/** @brief The rows as problems; tail follows the distance ("from its centerline"). */
			void AddRows(const TrafficCheck check, const TrafficSeverity severity, std::vector<Places> rows, const std::string &tail = {})
			{
				for (Places &row : rows)
				{
					if (row.distance >= 0.0)
						row.text += Feet(row.distance) + tail;
					row.elements.insert(row.elements.end(), row.also.begin(), row.also.end());
					if (row.points.size() > 1)
						row.text += " (" + std::to_string(row.points.size()) + " places)";
					Add(check, severity, std::move(row.text), std::move(row.elements), std::move(row.points));
				}
			}

			static const Point2 &PositionOf(const TaxiGraph &graph, const uint32_t node)
			{
				return graph.GetNodes()[node].position;
			}

			[[nodiscard]] Point2 MiddleOf(const TaxiGraph &graph, const uint32_t edge) const
			{
				return Mix(PositionOf(graph, graph.GetEdges()[edge].from), PositionOf(graph, graph.GetEdges()[edge].to), 0.5);
			}

			/** @brief "Taxi line A4", "Runway line 09/27" or "An unnamed taxi line". */
			[[nodiscard]] std::string Describe(const uint32_t edge) const
			{
				const TaxiGraphEdge &line = aircraft.GetEdges()[edge];
				if (line.name.empty())
					return "An unnamed taxi line";
				return (line.runway ? "Runway line " : "Taxi line ") + line.name;
			}

			[[nodiscard]] std::string DescribeRamp(const size_t index) const
			{
				const std::string &name = airport.startups[index].name;
				return "Ramp start " + (name.empty() ? "#" + std::to_string(index + 1) : name);
			}

			// ---- The aircraft network

			void CheckLooseNodes()
			{
				for (uint32_t i = 0; i < aircraft.GetNodes().size(); ++i)
				{
					if (aircraft.GetNodes()[i].edges.empty() && trucks.GetNodes()[i].edges.empty())
						Add(TrafficCheck::LooseNode, TrafficSeverity::Warning, "Taxi node " + std::to_string(aircraft.GetNodes()[i].id) + " is on no taxi line", { { Kind::Node, i } },
							{ PositionOf(aircraft, i) });
				}
			}

			/** @brief Adds one problem for each connected group of marked nodes, with the lines in and into it. */
			void AddGroups(const std::vector<bool> &marked, const TrafficCheck check, const TrafficSeverity severity, const std::string &what)
			{
				std::vector<bool> seen(marked.size(), false);
				for (uint32_t start = 0; start < marked.size(); ++start)
				{
					if (!marked[start] || seen[start])
						continue;
					std::vector<uint32_t> open{ start };
					std::set<uint32_t> lines;
					seen[start] = true;
					while (!open.empty())
					{
						const uint32_t node = open.back();
						open.pop_back();
						for (const uint32_t index : aircraft.GetNodes()[node].edges)
						{
							const TaxiGraphEdge &edge = aircraft.GetEdges()[index];
							lines.insert(index);
							const uint32_t other = edge.from == node ? edge.to : edge.from;
							if (marked[other] && !seen[other])
							{
								seen[other] = true;
								open.push_back(other);
							}
						}
					}
					std::vector<TrafficElement> elements;
					std::vector<Point2> points;
					for (const uint32_t line : lines)
					{
						elements.push_back({ Kind::Edge, aircraft.GetEdges()[line].source });
						points.push_back(MiddleOf(aircraft, line));
					}
					const std::string name = Describe(*lines.begin());
					const std::string more = lines.size() > 1 ? " and " + std::to_string(lines.size() - 1) + " more" : "";
					Add(check, severity, name + more + ": " + what, std::move(elements), std::move(points));
				}
			}

			/**
			 * @brief The main part of the network: of groups of nodes, the one with the longest lines inside it.
			 * @param groups Each node's group, TAXI_NONE for a node in none.
			 * @return The group, TAXI_NONE when no line has both its ends in the same one.
			 */
			[[nodiscard]] uint32_t LongestGroup(const std::vector<uint32_t> &groups) const
			{
				std::map<uint32_t, double> lengths;
				for (const TaxiGraphEdge &edge : aircraft.GetEdges())
				{
					if (groups[edge.from] != TAXI_NONE && groups[edge.from] == groups[edge.to])
						lengths[groups[edge.from]] += edge.length;
				}
				uint32_t longest = TAXI_NONE;
				double best = -1.0;
				for (const auto &[group, length] : lengths)
				{
					if (length > best)
					{
						longest = group;
						best = length;
					}
				}
				return longest;
			}

			void CheckConnections()
			{
				const std::vector<uint32_t> pieces = aircraft.GetPieces();
				const uint32_t mainPiece = LongestGroup(pieces);
				std::vector<bool> apart(pieces.size());
				for (size_t i = 0; i < pieces.size(); ++i)
					apart[i] = pieces[i] != TAXI_NONE && pieces[i] != mainPiece;
				AddGroups(apart, TrafficCheck::CutOff, TrafficSeverity::Error, "not connected to the rest of the taxi network");

				CheckCrossingLines();

				// Lines aircraft can get onto from the main part of the network, but not back from
				std::vector<uint32_t> loops = aircraft.GetLoops();
				for (size_t i = 0; i < loops.size(); ++i)
				{
					if (apart[i])
						loops[i] = TAXI_NONE;
				}
				std::vector<uint32_t> mainLoop;		// Stays empty when aircraft can't taxi in circles anywhere: nothing is a trap then
				if (const uint32_t longest = LongestGroup(loops); longest != TAXI_NONE)
				{
					for (uint32_t i = 0; i < loops.size(); ++i)
					{
						if (loops[i] == longest)
							mainLoop.push_back(i);
					}
				}
				const std::vector<bool> entered = aircraft.GetReachable(mainLoop), left = aircraft.GetReachable(mainLoop, 0, true);
				std::vector<bool> trap(loops.size());
				for (size_t i = 0; i < loops.size(); ++i)
					trap[i] = loops[i] != TAXI_NONE && entered[i] && !left[i];
				AddGroups(trap, TrafficCheck::OneWayTrap, TrafficSeverity::Warning, "one-way lines lead in, none lead back out");

				for (uint32_t i = 0; i < aircraft.GetNodes().size(); ++i)
				{
					const TaxiGraphNode &node = aircraft.GetNodes()[i];
					if (node.edges.size() != 1 || apart[i] || aircraft.GetEdges()[node.edges[0]].runway || IsOnRunway(node.position))
						continue;
					const bool served = std::any_of(ramps.begin(), ramps.end(), [&](const Ramp &ramp) { return Length(Minus(ramp.position, node.position)) <= limits.deadEndToRamp; });
					if (!served)
						Add(TrafficCheck::DeadEnd, TrafficSeverity::Warning, Describe(node.edges[0]) + " ends with no ramp start within " + Feet(limits.deadEndToRamp),
							{ { Kind::Node, i }, { Kind::Edge, aircraft.GetEdges()[node.edges[0]].source } }, { node.position });
				}
			}

			[[nodiscard]] bool IsOnRunway(const Point2 &point) const
			{
				return std::any_of(aircraft.GetRunways().begin(), aircraft.GetRunways().end(), [&](const TaxiGraphRunway &runway) { return OutsideRunway(runway, point) <= 0.0; });
			}

			void CheckCrossingLines()
			{
				// Left to right, comparing only lines whose extents overlap
				const std::vector<TaxiGraphEdge> &edges = aircraft.GetEdges();
				struct Extent
				{
					double minX, maxX, minZ, maxZ;
					uint32_t edge;
				};
				std::vector<Extent> extents;
				for (uint32_t i = 0; i < edges.size(); ++i)
				{
					const Point2 &a = PositionOf(aircraft, edges[i].from), &b = PositionOf(aircraft, edges[i].to);
					extents.push_back({ std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.z, b.z), std::max(a.z, b.z), i });
				}
				std::sort(extents.begin(), extents.end(), [](const Extent &a, const Extent &b) { return a.minX != b.minX ? a.minX < b.minX : a.edge < b.edge; });
				std::vector<std::pair<std::pair<uint32_t, uint32_t>, Point2>> crossings;
				for (size_t i = 0; i < extents.size(); ++i)
				{
					for (size_t j = i + 1; j < extents.size() && extents[j].minX <= extents[i].maxX; ++j)
					{
						if (extents[j].minZ > extents[i].maxZ || extents[j].maxZ < extents[i].minZ)
							continue;
						const uint32_t first = std::min(extents[i].edge, extents[j].edge), second = std::max(extents[i].edge, extents[j].edge);
						const Point2 &a = PositionOf(aircraft, edges[first].from), &c = PositionOf(aircraft, edges[second].from);
						const Point2 ab = Minus(PositionOf(aircraft, edges[first].to), a), cd = Minus(PositionOf(aircraft, edges[second].to), c);
						const double denominator = Cross(ab, cd);
						if (denominator == 0.0)
							continue;
						const double t = Cross(Minus(c, a), cd) / denominator, u = Cross(Minus(c, a), ab) / denominator;
						const auto inside = [](const double at, const double length) { return at * length > CROSSING_MARGIN && (1.0 - at) * length > CROSSING_MARGIN; };
						if (inside(t, edges[first].length) && inside(u, edges[second].length))
							crossings.push_back({ { first, second }, { a.x + ab.x * t, a.z + ab.z * t } });
					}
				}
				std::sort(crossings.begin(), crossings.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
				for (const auto &[pair, point] : crossings)
				{
					Add(TrafficCheck::CrossingLines, TrafficSeverity::Error, Describe(pair.first) + " and " + Lower(Describe(pair.second)) + " cross without a node",
						{ { Kind::Edge, edges[pair.first].source }, { Kind::Edge, edges[pair.second].source } }, { point });
				}
			}

			// ---- Runways and active zones

			/** @brief Runways the flows use, by index; every one when there are no flows. */
			[[nodiscard]] std::vector<bool> GetRunwaysInUse() const
			{
				std::vector<bool> used(aircraft.GetRunways().size(), airport.flows.empty());
				for (const AptFlow &flow : airport.flows)
				{
					for (const AptRunwayUse &use : flow.runwayUses)
					{
						if (const uint32_t runway = aircraft.FindRunway(use.runway); runway != TAXI_NONE)
							used[runway] = true;
					}
				}
				return used;
			}

			[[nodiscard]] static Point2 MiddleOf(const TaxiGraphRunway &runway)
			{
				return Mix(runway.axis.ends[0], runway.axis.ends[1], 0.5);
			}

			void CheckRunways()
			{
				const std::vector<TaxiGraphRunway> &runways = aircraft.GetRunways();
				const std::vector<bool> used = GetRunwaysInUse();

				// Where aircraft get to from the ramp starts, and from where they get back
				std::vector<uint32_t> out, in;
				for (const Ramp &ramp : ramps)
				{
					for (const TaxiLocation &line : ramp.lines)
					{
						const TaxiGraphEdge &edge = aircraft.GetEdges()[line.edge];
						out.push_back(edge.to);
						in.push_back(edge.from);
						if (!edge.oneWay)
						{
							out.push_back(edge.from);
							in.push_back(edge.to);
						}
					}
				}
				const std::vector<bool> departs = aircraft.GetReachable(out), arrives = aircraft.GetReachable(in, 0, true);

				for (uint32_t r = 0; r < runways.size(); ++r)
				{
					const TaxiGraphRunway &runway = runways[r];
					if (runway.water)
						continue;
					const TrafficElement element{ Kind::Runway, r };
					const std::vector<uint32_t> nodes = aircraft.GetRunwayNodes(r);
					if (nodes.empty())
					{
						if (used[r])
							Add(TrafficCheck::NoRunwayLine, airport.flows.empty() ? TrafficSeverity::Warning : TrafficSeverity::Error,
								"Runway " + Name(runway) + (airport.flows.empty() ? " has no taxi line along it" : " is in use but has no taxi line along it"), { element }, { MiddleOf(runway) });
						continue;
					}
					if (!out.empty())
					{
						const bool reached = std::any_of(nodes.begin(), nodes.end(), [&](const uint32_t node) { return departs[node]; });
						const bool returns = std::any_of(nodes.begin(), nodes.end(), [&](const uint32_t node) { return arrives[node]; });
						if (!reached || !returns)
						{
							const std::string what = !reached && !returns ? "No taxi route joins runway " + Name(runway) + " and any ramp start"
								: !reached ? "No ramp start has a taxi route to runway " + Name(runway)
										   : "Runway " + Name(runway) + " has no taxi route back to any ramp start";
							Add(TrafficCheck::RunwayUnreachable, TrafficSeverity::Error, what, { element }, { MiddleOf(runway) });
						}
					}

					std::vector<std::pair<double, double>> covered;
					std::vector<Places> off;
					for (const uint32_t node : nodes)
					{
						if (const double outside = OutsideRunway(runway, PositionOf(aircraft, node)); outside > limits.runwayLineOutside)
						{
							Places &row = AddPlace(off, "The taxi line of runway " + Name(runway) + " leaves the runway by ", { Kind::Node, node }, PositionOf(aircraft, node));
							row.distance = std::max(row.distance, outside);
							row.also = { element };
						}
					}
					AddRows(TrafficCheck::RunwayLineOff, TrafficSeverity::Error, std::move(off));
					for (const TaxiGraphEdge &edge : aircraft.GetEdges())
					{
						if (std::find(edge.runways.begin(), edge.runways.end(), r) == edge.runways.end())
							continue;
						const double a = InRunwayFrame(runway, PositionOf(aircraft, edge.from)).x, b = InRunwayFrame(runway, PositionOf(aircraft, edge.to)).x;
						covered.emplace_back(std::max(0.0, std::min(a, b)), std::min(runway.axis.length, std::max(a, b)));
					}
					std::sort(covered.begin(), covered.end());
					double length = 0.0, reach = 0.0;
					for (const auto &[from, to] : covered)
					{
						length += std::max(0.0, to - std::max(from, reach));
						reach = std::max(reach, to);
					}
					if (runway.axis.HasDirection() && length < limits.runwayLineCover * runway.axis.length)
						Add(TrafficCheck::RunwayLineShort, TrafficSeverity::Warning,
							"The taxi line of runway " + Name(runway) + " covers " + std::to_string(std::lround(100.0 * length / runway.axis.length)) + "% of the runway",
							{ element }, { MiddleOf(runway) });
				}
			}

			void CheckZones()
			{
				std::vector<Places> missing, distant;
				for (uint32_t i = 0; i < aircraft.GetEdges().size(); ++i)
				{
					const TaxiGraphEdge &edge = aircraft.GetEdges()[i];
					const TrafficElement element{ Kind::Edge, edge.source };

					std::set<std::string> unknown;
					for (const TaxiZone &zone : edge.zones)
					{
						for (const std::string &end : zone.runways)
						{
							if (!IsRunwayName(end))
								unknown.insert(end);
						}
					}
					for (const std::string &end : unknown)
						Add(TrafficCheck::UnknownRunway, TrafficSeverity::Error, Describe(i) + " has an active zone for runway " + end + ", which the airport doesn't have", { element },
							{ MiddleOf(aircraft, i) });
					if (edge.runway)
					{
						size_t start = 0;
						while (start <= edge.name.size())
						{
							const size_t end = std::min(edge.name.find('/', start), edge.name.size());
							if (const std::string name = edge.name.substr(start, end - start); !IsRunwayName(name))
								Add(TrafficCheck::UnknownRunway, TrafficSeverity::Error,
									Describe(i) + (name.empty() ? " names no runway" : " names runway " + name + ", which the airport doesn't have"), { element }, { MiddleOf(aircraft, i) });
							start = end + 1;
						}
					}

					const std::vector<uint32_t> named = aircraft.GetProtectedRunways(i);
					const Point2 &a = PositionOf(aircraft, edge.from), &b = PositionOf(aircraft, edge.to);
					for (uint32_t r = 0; r < aircraft.GetRunways().size(); ++r)
					{
						const TaxiGraphRunway &runway = aircraft.GetRunways()[r];
						if (runway.water || !runway.axis.HasDirection())
							continue;
						Point2 where;
						if (!std::binary_search(named.begin(), named.end(), r))
						{
							if (LengthOnRunway(runway, a, b, where) >= ON_RUNWAY)
								AddPlace(missing, Describe(i) + " is on runway " + Name(runway) + " without an active zone for it", element, where);
						}
						// A runway is in the way of every runway it crosses, all along
						else if (std::find(edge.runways.begin(), edge.runways.end(), r) == edge.runways.end() &&
							std::none_of(edge.runways.begin(), edge.runways.end(), [&](const uint32_t on)
							{
								const RunwayAxis &axis = aircraft.GetRunways()[on].axis;
								Point2 crossing;
								return LengthOnRunway(runway, axis.ends[0], axis.ends[1], crossing) >= ON_RUNWAY;
							}))
						{
							const double left = InRunwayFrame(runway, a).z, right = InRunwayFrame(runway, b).z;
							const double distance = left * right <= 0.0 ? 0.0 : std::min(std::abs(left), std::abs(right));
							if (distance > limits.zoneToCenterline)
							{
								Places &row = AddPlace(distant, Describe(i) + " has an active zone for runway " + Name(runway) + ", ", element, MiddleOf(aircraft, i));
								row.distance = row.distance < 0.0 ? distance : std::min(row.distance, distance);
								row.also = { { Kind::Runway, r } };
							}
						}
					}
				}
				AddRows(TrafficCheck::MissingZone, TrafficSeverity::Error, std::move(missing));
				AddRows(TrafficCheck::FarZone, TrafficSeverity::Warning, std::move(distant), " from its centerline");
			}

			/** @brief True for a runway end or helipad of the airport. */
			[[nodiscard]] bool IsRunwayName(const std::string_view name) const
			{
				return aircraft.FindRunway(name) != TAXI_NONE ||
					std::any_of(airport.helipads.begin(), airport.helipads.end(), [&](const AptHelipad &helipad) { return helipad.designator == name; });
			}

			// ---- Ramp starts

			void CheckRamps()
			{
				// Per size: where aircraft can get to a runway from, and where they can get to from one
				std::vector<uint32_t> runwayNodes;
				for (uint32_t r = 0; r < aircraft.GetRunways().size(); ++r)
				{
					const std::vector<uint32_t> nodes = aircraft.GetRunwayNodes(r);
					runwayNodes.insert(runwayNodes.end(), nodes.begin(), nodes.end());
				}
				std::vector<bool> toRunway[WIDTH_CLASS_COUNT], fromRunway[WIDTH_CLASS_COUNT];
				for (int size = 0; size < WIDTH_CLASS_COUNT; ++size)
				{
					toRunway[size] = aircraft.GetReachable(runwayNodes, size, true);
					fromRunway[size] = aircraft.GetReachable(runwayNodes, size);
				}
				struct Access
				{
					bool departs = false, arrives = false;
					[[nodiscard]] bool Works() const { return departs && arrives; }
				};
				const auto access = [&](const Ramp &ramp, const int size)
				{
					Access result;
					for (const TaxiLocation &line : ramp.lines)
					{
						if (!aircraft.Fits(line.edge, size))
							continue;
						const TaxiGraphEdge &edge = aircraft.GetEdges()[line.edge];
						result.departs = result.departs || toRunway[size][edge.to] || (!edge.oneWay && toRunway[size][edge.from]);
						result.arrives = result.arrives || fromRunway[size][edge.from] || (!edge.oneWay && fromRunway[size][edge.to]);
					}
					return result;
				};

				for (size_t i = 0; i < ramps.size(); ++i)
				{
					Ramp &ramp = ramps[i];
					const TrafficElement element{ Kind::RampStart, static_cast<uint32_t>(i) };
					if (ramp.lines.empty())
					{
						ramp.works = runwayNodes.empty();
						Add(TrafficCheck::RampFar, TrafficSeverity::Warning, DescribeRamp(i) + " has no taxi line within " + Feet(limits.rampToLine), { element }, { ramp.position });
						continue;
					}
					if (!runwayNodes.empty())
					{
						const Access smallest = access(ramp, 0);
						ramp.works = smallest.Works();
						if (!ramp.works)
						{
							const char *what = !smallest.departs && !smallest.arrives ? " has no taxi route to or from any runway"
								: !smallest.departs ? " has no taxi route to any runway" : " can't be reached from any runway";
							Add(TrafficCheck::RampUnreachable, TrafficSeverity::Error, DescribeRamp(i) + what, { element }, { ramp.position });
						}
						else if (ramp.widthClass > 0 && !access(ramp, ramp.widthClass).Works())
						{
							int widest = ramp.widthClass - 1;
							while (widest > 0 && !access(ramp, widest).Works())
								--widest;
							Add(TrafficCheck::TaxiwayTooNarrow, TrafficSeverity::Warning, DescribeRamp(i) + " takes size " + GetWidthClassLetter(ramp.widthClass) +
								" aircraft, but the taxiways to a runway only take up to size " + GetWidthClassLetter(widest), { element }, { ramp.position });
						}
					}
					CheckRampOnLine(i);
					if (airport.startups[i].type == "gate")
						CheckPushback(i);
				}
			}

			// ---- Airlines

			/** @brief Problems of codes: one row for all the ramp starts a code is on. */
			void CheckAirlineCodes()
			{
				struct Code
				{
					std::string_view text;		// As it is written
					std::vector<uint32_t> rampStarts;
				};
				std::vector<Code> codes;
				for (uint32_t i = 0; i < airport.startups.size(); ++i)
				{
					const AptStartup &startup = airport.startups[i];
					if (!startup.hasMetadata)
						continue;
					const std::vector<std::string_view> words = SplitAirlines(startup.airlines);
					for (const std::string_view word : words)
					{
						auto code = std::find_if(codes.begin(), codes.end(), [&](const Code &other) { return other.text == word; });
						if (code == codes.end())
							code = codes.insert(code, { word, {} });
						if (code->rampStarts.empty() || code->rampStarts.back() != i)
							code->rampStarts.push_back(i);
					}

					const TrafficElement element{ Kind::RampStart, i };
					std::string twice;
					for (const std::string &code : GetAirlineCodes(startup.airlines))
					{
						if (std::count_if(words.begin(), words.end(), [&](const std::string_view word) { return GetAirlineCodes(word).front() == code; }) > 1)
							twice += (twice.empty() ? "" : ", ") + code;
					}
					if (!twice.empty())
						Add(TrafficCheck::AirlineTwice, TrafficSeverity::Warning, DescribeRamp(i) + " lists " + twice + " more than once", { element }, { ramps[i].position });
					if (!words.empty() && startup.operationType == "none")
						Add(TrafficCheck::AirlineOperation, TrafficSeverity::Warning, DescribeRamp(i) + " lists airlines, but its operation type is \"none\"", { element }, { ramps[i].position });
				}

				const std::vector<AirportAirline> airlines = GetAirlines(airport);
				for (const Code &code : codes)
				{
					const std::string lower = GetAirlineCodes(code.text).front(), quoted = "\"" + std::string(code.text) + "\"";
					const bool letters = lower.size() == 3 && std::all_of(lower.begin(), lower.end(), [](const char c) { return c >= 'a' && c <= 'z'; });
					const std::string where = code.rampStarts.size() == 1 ? DescribeRamp(code.rampStarts.front()) : std::to_string(code.rampStarts.size()) + " ramp starts";
					const auto add = [&](const TrafficCheck check, const TrafficSeverity severity, const std::string &what)
					{
						std::vector<TrafficElement> elements;
						std::vector<Point2> points;
						for (const uint32_t ramp : code.rampStarts)
						{
							elements.push_back({ Kind::RampStart, ramp });
							points.push_back(ramps[ramp].position);
						}
						Add(check, severity, "Airline code " + quoted + what + ": " + Lower(where), std::move(elements), std::move(points));
					};
					const std::string meant = IsKnownAirline(lower) ? std::string() : SuggestAirline(lower, airlines);
					const std::string hint = meant.empty() ? std::string() : ", did you mean \"" + meant + "\"?";
					if (!letters)
						add(TrafficCheck::AirlineCode, TrafficSeverity::Error, " isn't a three-letter ICAO code" + hint);
					else if (lower != code.text)
						add(TrafficCheck::AirlineCode, TrafficSeverity::Warning, " isn't lowercase, X-Plane's own airports write \"" + lower + "\"");
					if (letters && !IsKnownAirline(lower))
						add(TrafficCheck::AirlineUnknown, TrafficSeverity::Warning, " isn't one X-Plane's own airports use" + hint);
				}
			}

			/** @brief Airlines that can't get to any of their ramp starts, or fly aircraft none of them take. */
			void CheckAirlineRamps(const std::vector<AirlineTraffic> &traffic)
			{
				const std::vector<AirportAirline> airlines = GetAirlines(airport);
				const auto add = [&](const TrafficCheck check, const TrafficSeverity severity, std::string message, const std::vector<uint32_t> &rampStarts)
				{
					std::vector<TrafficElement> elements;
					std::vector<Point2> points;
					for (const uint32_t ramp : rampStarts)
					{
						elements.push_back({ Kind::RampStart, ramp });
						points.push_back(ramps[ramp].position);
					}
					Add(check, severity, std::move(message), std::move(elements), std::move(points));
				};
				const auto count = [](const std::vector<uint32_t> &rampStarts)
				{
					return rampStarts.size() == 1 ? std::string("only ramp start") : std::to_string(rampStarts.size()) + " ramp starts";
				};

				// Airlines often share the ramp starts of a terminal: one row for them all
				std::vector<std::pair<std::vector<uint32_t>, std::string>> unreachable;
				for (const AirportAirline &airline : airlines)
				{
					if (std::any_of(airline.rampStarts.begin(), airline.rampStarts.end(), [&](const uint32_t ramp) { return ramps[ramp].works; }))
						continue;
					const auto same = std::find_if(unreachable.begin(), unreachable.end(), [&](const auto &other) { return other.first == airline.rampStarts; });
					if (same == unreachable.end())
						unreachable.emplace_back(airline.rampStarts, airline.code);
					else
						same->second += ", " + airline.code;
				}
				for (const auto &[rampStarts, codes] : unreachable)
				{
					const bool one = codes.find(',') == std::string::npos;
					// Far from any taxi line is a warning, as RampFar: aircraft may cross what is in between
					const bool atLine = std::any_of(rampStarts.begin(), rampStarts.end(), [&](const uint32_t ramp) { return !ramps[ramp].lines.empty(); });
					add(TrafficCheck::AirlineUnreachable, atLine ? TrafficSeverity::Error : TrafficSeverity::Warning, (one ? "Airline " : "Airlines ") + codes + ": no taxi route between a runway and " +
						(one ? "its " : "their ") + count(rampStarts), rampStarts);
				}

				for (const AirportAirline &airline : airlines)
				{
					const auto flown = std::find_if(traffic.begin(), traffic.end(), [&](const AirlineTraffic &other) { return other.code == airline.code; });
					if (flown == traffic.end() || flown->share <= 0)
						continue;
					const std::vector<AircraftType> &types = GetTrafficAircraftTypes();
					std::string homeless;
					for (size_t i = 0; i < std::min(types.size(), flown->fleet.size()); ++i)
					{
						const bool parks = std::any_of(airline.rampStarts.begin(), airline.rampStarts.end(), [&](const uint32_t ramp) { return TakesAircraft(airport.startups[ramp], types[i]); });
						if (flown->fleet[i] > 0 && !parks)
							homeless += (homeless.empty() ? "" : ", ") + std::string(GetAircraftKindName(types[i].kind).text) + " " + GetWidthClassLetter(types[i].widthClass);
					}
					if (!homeless.empty())
						add(TrafficCheck::AirlineFleet, TrafficSeverity::Warning, "Airline " + airline.code + " flies aircraft its " + count(airline.rampStarts) + " can't take: " + homeless, airline.rampStarts);
				}
			}

			void CheckRampOnLine(const size_t index)
			{
				const Ramp &ramp = ramps[index];
				if (ramp.widthClass < 0)
					return;
				const double wing = 0.5 * GetWidthClassWingspan(ramp.widthClass);
				for (uint32_t i = 0; i < aircraft.GetEdges().size(); ++i)
				{
					const TaxiGraphEdge &edge = aircraft.GetEdges()[i];
					const Point2 &a = PositionOf(aircraft, edge.from), &b = PositionOf(aircraft, edge.to);
					if (Length(Minus(NearestOnSegment(ramp.position, a, b), ramp.position)) >= wing)
						continue;
					// A line that ends there is the ramp start's own
					const auto ends = [&](const uint32_t node) { return aircraft.GetNodes()[node].edges.size() == 1 && Length(Minus(PositionOf(aircraft, node), ramp.position)) < wing; };
					if (ends(edge.from) || ends(edge.to))
						continue;
					Add(TrafficCheck::RampOnLine, TrafficSeverity::Warning, "An aircraft at " + Lower(DescribeRamp(index)) + " blocks " + Lower(Describe(i)),
						{ { Kind::RampStart, static_cast<uint32_t>(index) }, { Kind::Edge, edge.source } }, { ramp.position });
					return;
				}
			}

			void CheckPushback(const size_t index)
			{
				const Ramp &ramp = ramps[index];
				const TrafficElement element{ Kind::RampStart, static_cast<uint32_t>(index) };
				const Point2 forward = HeadingToDirection(airport.startups[index].heading);
				const Point2 back{ -forward.x, -forward.z };
				double nearest = std::numeric_limits<double>::max();	// To a line anywhere behind
				double straight = std::numeric_limits<double>::max();	// To a line straight back
				for (const TaxiGraphEdge &edge : aircraft.GetEdges())
				{
					if (edge.runway)
						continue;
					Point2 a = Minus(PositionOf(aircraft, edge.from), ramp.position), b = Minus(PositionOf(aircraft, edge.to), ramp.position);
					const double behindA = Dot(a, back), behindB = Dot(b, back);
					if (behindA <= 0.0 && behindB <= 0.0)
						continue;
					const double sideA = Cross(back, a), sideB = Cross(back, b);
					if (sideA * sideB <= 0.0 && sideA != sideB)
					{
						if (const double distance = behindA + (behindB - behindA) * (sideA / (sideA - sideB)); distance > 0.0)
							straight = std::min(straight, distance);
					}
					if (behindA < 0.0 || behindB < 0.0)
						(behindA < 0.0 ? a : b) = Mix(a, b, behindA / (behindA - behindB));
					nearest = std::min(nearest, Length(NearestOnSegment({}, a, b)));
				}
				if (nearest > limits.rampToLine)
				{
					Add(TrafficCheck::NoPushback, TrafficSeverity::Warning, DescribeRamp(index) + " has no taxi line behind it within " + Feet(limits.rampToLine) + " to be pushed back onto",
						{ element }, { ramp.position });
					return;
				}
				if (straight > limits.rampToLine || ramp.widthClass < 0)
					return;
				for (size_t i = 0; i < ramps.size(); ++i)
				{
					if (i == index || ramps[i].widthClass < 0)
						continue;
					if (SameStand(airport.startups[index].name, airport.startups[i].name))
						continue;
					const Point2 d = Minus(ramps[i].position, ramp.position);
					const double wings = 0.25 * (GetWidthClassWingspan(ramp.widthClass) + GetWidthClassWingspan(ramps[i].widthClass));
					// Closer than that is another place for the same stand
					if (const double behind = Dot(d, back); behind > wings && behind < straight && std::abs(Cross(back, d)) < wings)
					{
						Add(TrafficCheck::NoPushback, TrafficSeverity::Warning, DescribeRamp(index) + " can't push back past an aircraft at " + Lower(DescribeRamp(i)),
							{ element, { Kind::RampStart, static_cast<uint32_t>(i) } }, { ramp.position, ramps[i].position });
						return;
					}
				}
			}

			// ---- Traffic flows

			void CheckFlowRunways()
			{
				for (uint32_t i = 0; i < airport.flows.size(); ++i)
				{
					for (const AptRunwayUse &use : airport.flows[i].runwayUses)
					{
						if (!IsRunwayName(use.runway))
							Add(TrafficCheck::UnknownRunway, TrafficSeverity::Error, "Flow " + airport.flows[i].name + " uses runway " + use.runway + ", which the airport doesn't have",
								{ { Kind::Flow, i } });
					}
				}
			}

			void CheckFlows()
			{
				if (airport.flows.empty())
					return;

				// Rules only change their answer at these values
				std::set<int> directions{ 0 }, speeds{ WEAKEST_WIND }, times{ 0 }, ceilings;
				std::set<float> visibilities;
				for (const AptFlow &flow : airport.flows)
				{
					for (const AptWindRule &rule : flow.windRules)
					{
						directions.insert(WrapAround(rule.minDirection, 360));
						directions.insert(WrapAround(rule.maxDirection + 1, 360));
						if (rule.maxSpeedKnots >= WEAKEST_WIND && rule.maxSpeedKnots < STRONGEST_WIND)
							speeds.insert(rule.maxSpeedKnots + 1);
					}
					for (const AptTimeRule &rule : flow.timeRules)
					{
						times.insert(WrapAround(rule.startUtc, 2400));
						times.insert(WrapAround(rule.endUtc, 2400));
					}
					for (const AptCeilingRule &rule : flow.ceilingRules)
					{
						if (rule.minCeilingFt > 0)
							ceilings.insert(rule.minCeilingFt);
					}
					for (const AptVisibilityRule &rule : flow.visibilityRules)
					{
						if (rule.minVisibilitySm > 0.0f)
							visibilities.insert(rule.minVisibilitySm);
					}
				}
				const std::vector<int> from(directions.begin(), directions.end()), starts(times.begin(), times.end());

				// The winds no flow takes in good weather, and when: (from, to, weakest speed) -> start times
				struct Gap
				{
					int from, to, speed;
					bool operator<(const Gap &other) const { return std::tie(from, to, speed) < std::tie(other.from, other.to, other.speed); }
				};
				std::map<Gap, std::vector<size_t>> gaps;
				for (size_t t = 0; t < starts.size(); ++t)
				{
					std::vector<Gap> found;
					for (size_t d = 0; d < from.size(); ++d)
					{
						TrafficWeather weather;
						weather.timeUtc = starts[t];
						weather.windDirection = from[d];
						for (const int speed : speeds)
						{
							weather.windSpeedKnots = speed;
							if (PickTrafficFlow(airport, weather) != NO_TRAFFIC_FLOW)
								continue;
							const int to = (d + 1 < from.size() ? from[d + 1] : from[0] + 360) - 1;
							if (!found.empty() && found.back().to + 1 == from[d] && found.back().speed == speed)
								found.back().to = to;
							else
								found.push_back({ from[d], to, speed });
							break;
						}
					}
					// 0 is a direction like any other: join the ranges either side of it
					if (found.size() > 1 && found.back().to == from[0] + 359 && found.front().from == from[0] && found.front().speed == found.back().speed)
					{
						found.front().from = found.back().from;
						found.pop_back();
					}
					for (Gap &gap : found)
					{
						gap.to = gap.to - gap.from >= 359 ? gap.from + 359 : gap.to % 360;
						gaps[gap].push_back(t);
					}
				}
				for (const auto &[gap, when] : gaps)
				{
					std::string message = "No flow takes ";
					message += gap.to - gap.from == 359 ? "any wind" : "wind from " + Degrees(gap.from) + " to " + Degrees(gap.to);
					if (gap.speed > WEAKEST_WIND)
						message += " of " + std::to_string(gap.speed) + " kt or more";
					if (when.size() < starts.size())
						message += DescribeTimes(starts, when);
					Add(TrafficCheck::FlowWindGap, TrafficSeverity::Warning, std::move(message), {});
				}

				// Winds a flow takes in good weather, but none does under some ceiling or visibility
				const auto isLost = [&](const int ceiling, const float visibility)
				{
					for (const int time : starts)
					{
						for (const int direction : from)
						{
							for (const int speed : speeds)
							{
								TrafficWeather good{ direction, speed };
								good.timeUtc = time;
								TrafficWeather bad = good;
								bad.ceilingFt = ceiling;
								bad.visibilitySm = visibility;
								if (PickTrafficFlow(airport, good) != NO_TRAFFIC_FLOW && PickTrafficFlow(airport, bad) == NO_TRAFFIC_FLOW)
									return true;
							}
						}
					}
					return false;
				};
				const TrafficWeather good;
				std::string lost;
				for (auto it = ceilings.rbegin(); it != ceilings.rend() && lost.empty(); ++it)
				{
					if (isLost(*it - 1, good.visibilitySm))
						lost = "a ceiling under " + std::to_string(*it) + " ft";
				}
				for (auto it = visibilities.rbegin(); it != visibilities.rend(); ++it)
				{
					if (isLost(good.ceilingFt, *it - 0.01f))
					{
						lost += (lost.empty() ? "" : " or ") + ("visibility under " + Number(*it)) + " sm";
						break;
					}
				}
				if (!lost.empty())
					Add(TrafficCheck::FlowWeatherGap, TrafficSeverity::Warning, "In some winds no flow takes " + lost, {});

				for (uint32_t i = 0; i < airport.flows.size(); ++i)
				{
					const AptFlow &flow = airport.flows[i];
					const bool arrivals = std::any_of(flow.runwayUses.begin(), flow.runwayUses.end(), [](const AptRunwayUse &use) { return use.arrivals; });
					const bool departures = std::any_of(flow.runwayUses.begin(), flow.runwayUses.end(), [](const AptRunwayUse &use) { return use.departures; });
					if (!arrivals || !departures)
						Add(TrafficCheck::FlowIncomplete, TrafficSeverity::Warning,
							"Flow " + flow.name + " has no runway for " + (!arrivals && !departures ? "arrivals or departures" : !arrivals ? "arrivals" : "departures"), { { Kind::Flow, i } });
				}
			}

			/** @brief " between 2200 and 0600 UTC" for the intervals that begin at some of the start times. */
			static std::string DescribeTimes(const std::vector<int> &starts, const std::vector<size_t> &when)
			{
				std::vector<std::pair<size_t, size_t>> spans;		// Intervals from .. to, the last one's end not included
				for (const size_t interval : when)
				{
					if (!spans.empty() && spans.back().second == interval)
						spans.back().second = interval + 1;
					else
						spans.emplace_back(interval, interval + 1);
				}
				if (spans.size() > 1 && spans.front().first == 0 && spans.back().second == starts.size())
				{
					spans.front().first = spans.back().first;		// Through midnight
					spans.pop_back();
				}
				std::string text;
				for (const auto &[first, last] : spans)
					text += (text.empty() ? " between " : ", ") + Time(starts[first]) + " and " + Time(last < starts.size() ? starts[last] : 2400);
				return text + " UTC";
			}

			// ---- Ground trucks

			void CheckTrucks()
			{
				std::vector<uint32_t> missingTypes;
				for (uint32_t i = 0; i < airport.truckDestinations.size(); ++i)
				{
					const AptTruckDestination &destination = airport.truckDestinations[i];
					const bool served = std::any_of(airport.truckParkings.begin(), airport.truckParkings.end(), [&](const AptTruckParking &parking)
					{
						const std::string types = "|" + destination.truckTypes + "|";
						return types.find("|" + parking.type + "|") != std::string::npos;
					});
					if (!served)
						missingTypes.push_back(i);
				}

				if (!trucks.IsEmpty())
				{
					CheckTruckParking();
					for (uint32_t i = 0; i < trucks.GetEdges().size(); ++i)
					{
						const TaxiGraphEdge &edge = trucks.GetEdges()[i];
						for (uint32_t r = 0; r < trucks.GetRunways().size(); ++r)
						{
							const TaxiGraphRunway &runway = trucks.GetRunways()[r];
							Point2 where;
							if (!runway.water && runway.axis.HasDirection() && LengthOnRunway(runway, PositionOf(trucks, edge.from), PositionOf(trucks, edge.to), where) >= ON_RUNWAY)
								Add(TrafficCheck::TruckRouteOnRunway, TrafficSeverity::Error, "A truck route crosses runway " + Name(runway), { { Kind::Edge, edge.source }, { Kind::Runway, r } },
									{ where });
						}
					}
				}

				for (const uint32_t i : missingTypes)
				{
					const AptTruckDestination &destination = airport.truckDestinations[i];
					Add(TrafficCheck::TruckTypeMissing, TrafficSeverity::Warning,
						"Truck destination " + (destination.name.empty() ? "#" + std::to_string(i + 1) : destination.name) + ": no truck it takes (" + destination.truckTypes + ") parks at the airport",
						{ { Kind::TruckDestination, i } }, { projection.ToLocal(destination.latitude, destination.longitude) });
				}
			}

			void CheckTruckParking()
			{
				std::vector<TaxiLocation> stops;		// Where trucks can leave the routes for a ramp start
				std::vector<uint32_t> stopNodes;
				for (const Ramp &ramp : ramps)
				{
					for (const TaxiLocation &stop : trucks.FindWithin(ramp.position, limits.truckToRoute))
					{
						stops.push_back(stop);
						stopNodes.push_back(trucks.GetEdges()[stop.edge].from);
						if (!trucks.GetEdges()[stop.edge].oneWay)
							stopNodes.push_back(trucks.GetEdges()[stop.edge].to);
					}
				}
				const std::vector<bool> serves = trucks.GetReachable(stopNodes, 0, true);
				for (uint32_t i = 0; i < airport.truckParkings.size(); ++i)
				{
					const AptTruckParking &parking = airport.truckParkings[i];
					const Point2 position = projection.ToLocal(parking.latitude, parking.longitude);
					const std::string name = "Truck parking " + (parking.name.empty() ? "#" + std::to_string(i + 1) : parking.name);
					const std::vector<TaxiLocation> routes = trucks.FindWithin(position, limits.truckToRoute);
					if (routes.empty())
					{
						Add(TrafficCheck::TruckFar, TrafficSeverity::Warning, name + " is " + Feet(trucks.FindNearest(position).distance) + " from the nearest truck route", { { Kind::TruckParking, i } }, { position });
						continue;
					}
					if (ramps.empty())
						continue;
					const bool reaches = std::any_of(routes.begin(), routes.end(), [&](const TaxiLocation &route)
					{
						const TaxiGraphEdge &edge = trucks.GetEdges()[route.edge];
						return serves[edge.to] || (!edge.oneWay && serves[edge.from]) ||
							std::any_of(stops.begin(), stops.end(), [&](const TaxiLocation &stop) { return stop.edge == route.edge && (!edge.oneWay || stop.along >= route.along); });
					});
					if (!reaches)
						Add(TrafficCheck::TruckCutOff, TrafficSeverity::Error, name + " has no truck route to any ramp start", { { Kind::TruckParking, i } }, { position });
				}
			}

			void Run(const std::vector<AirlineTraffic> &airlines)
			{
				if (!aircraft.GetNodes().empty())
					CheckLooseNodes();
				if (!aircraft.IsEmpty())
				{
					CheckConnections();
					CheckRunways();
					CheckZones();
				}
				CheckFlowRunways();
				if (!aircraft.IsEmpty())
					CheckRamps();
				CheckAirlineCodes();
				CheckAirlineRamps(airlines);
				CheckFlows();
				CheckTrucks();
				std::stable_sort(problems.begin(), problems.end(), [](const TrafficProblem &a, const TrafficProblem &b) { return a.check < b.check; });
			}
		};
	}

	const Msg &GetTrafficCheckName(const TrafficCheck check)
	{
		static constexpr Msg NAMES[] =		// In TrafficCheck's order
		{
			TrNoop("Taxi nodes on no taxi line"),
			TrNoop("Taxi lines not connected to the rest"),
			TrNoop("Taxi lines that cross without a node"),
			TrNoop("One-way taxi lines with no way out"),
			TrNoop("Taxi lines that end away from ramp starts"),
			TrNoop("Runways without a taxi line"),
			TrNoop("Runway taxi lines off the runway"),
			TrNoop("Runway taxi lines that are too short"),
			TrNoop("Runways with no taxi route to the ramp"),
			TrNoop("Names of runways that don't exist"),
			TrNoop("Missing active zones"),
			TrNoop("Active zones far from their runway"),
			TrNoop("Ramp starts with no taxi route to a runway"),
			TrNoop("Taxiways too narrow for a ramp start's aircraft"),
			TrNoop("Ramp starts far from the taxi lines"),
			TrNoop("Ramp starts that block a taxi line"),
			TrNoop("Gates with no room to push back"),
			TrNoop("Airline codes that aren't three lowercase letters"),
			TrNoop("Airline codes X-Plane's own airports don't use"),
			TrNoop("Airlines listed twice on a ramp start"),
			TrNoop("Airlines on ramp starts that aren't for airlines"),
			TrNoop("Airlines with no taxi route to their ramp starts"),
			TrNoop("Airlines without a ramp start for their aircraft"),
			TrNoop("Winds without a traffic flow"),
			TrNoop("Weather without a traffic flow"),
			TrNoop("Traffic flows without arrivals or departures"),
			TrNoop("Truck parking with no route to the ramp"),
			TrNoop("Truck parking far from the truck routes"),
			TrNoop("Truck routes across a runway"),
			TrNoop("Truck destinations without trucks"),
		};
		static_assert(std::size(NAMES) == static_cast<size_t>(TrafficCheck::Count));
		return NAMES[std::min(static_cast<size_t>(check), std::size(NAMES) - 1)];
	}

	std::vector<TrafficProblem> CheckTraffic(const AptAirport &airport, const GeoProjection &projection, const TrafficLimits &limits, const std::vector<AirlineTraffic> &airlines)
	{
		Checker checker(airport, projection, limits);
		checker.Run(airlines);
		return std::move(checker.problems);
	}

	int FindSameProblem(const std::vector<TrafficProblem> &problems, const TrafficProblem &before)
	{
		int same = -1;
		double nearest = 0.0;
		for (size_t i = 0; i < problems.size(); ++i)
		{
			const TrafficProblem &problem = problems[i];
			if (problem.message != before.message)
				continue;
			const bool placed = !problem.points.empty() && !before.points.empty();
			const double distance = placed ? std::hypot(problem.points.front().x - before.points.front().x, problem.points.front().z - before.points.front().z) : 0.0;
			if (same < 0 || distance < nearest)
			{
				same = static_cast<int>(i);
				nearest = distance;
			}
		}
		return same;
	}
}

// -------------------------------------------------------
