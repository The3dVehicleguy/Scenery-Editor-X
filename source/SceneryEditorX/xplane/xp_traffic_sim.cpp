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
 * xp_traffic_sim.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_traffic_sim.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr int64_t METER = 1000;							// Millimeters
		constexpr int64_t STEPS = TrafficSimulation::STEPS_PER_SECOND;
		constexpr int64_t NO_LIMIT = std::numeric_limits<int64_t>::max() / 4;
		constexpr uint32_t NO_STEP = 0xFFFFFFFFu;

		// How aircraft move: millimeters and seconds. X-Plane doesn't document any of it
		constexpr int64_t TAXI_SPEED = 9 * METER;				// 17 knots
		constexpr int64_t STAND_SPEED = 3 * METER;				// Turning onto a ramp start
		constexpr int64_t PUSHBACK_SPEED = 1300;
		constexpr int64_t ROLLOUT_SPEED = 30 * METER;			// Along the runway to a far exit, once slowed down
		constexpr int64_t LEAST_TURN_SPEED = 1500;
		constexpr int64_t TAXI_ACCELERATION = 600;
		constexpr int64_t TAXI_BRAKES = 700;					// What stops are planned with
		constexpr int64_t HARD_BRAKES = 1800;
		constexpr int64_t TURN_ACCELERATION = 1000;				// Sideways

		constexpr int64_t LOOK_AHEAD = 80 * METER;				// Past the distance it takes to stop
		constexpr int64_t FARTHEST_LOOK = 250 * METER;
		constexpr int64_t SAMPLE = 5 * METER;					// Between the places on a path that are looked at
		constexpr int64_t ON_PATH = 8 * METER;					// An aircraft this near a path is on it
		constexpr int64_t TAIL_GAP = 15 * METER;				// Kept behind the one ahead
		constexpr int64_t WING_GAP = 8 * METER;					// Kept from the wings of the one crossing
		constexpr int64_t STOP_ROOM = 45 * METER;				// Farthest an aircraft stops before a line others need
		constexpr int64_t HOLD_GAP = 1 * METER;					// Nose to the hold short line

		constexpr double FINAL_LENGTH = 5500.0;					// Meters flown before the runway, 3 nautical miles
		constexpr double GO_AROUND_LENGTH = 8000.0;				// Meters past where it would have touched down
		constexpr double GLIDE = 0.0524;						// 3 degrees
		constexpr double TURN_HEIGHT = 122.0;					// 400 ft: the first turn after takeoff
		constexpr double AVOID_COST = 300.0;					// Meters around one line with oncoming traffic

		constexpr int64_t LANDING_CLEARANCE = 45 * STEPS;		// Steps before touchdown
		constexpr int64_t GO_AROUND = 6 * STEPS;
		constexpr int64_t LANDING_MARGIN = 12 * STEPS;			// The runway is free that long before a landing
		constexpr int64_t LEAST_ARRIVAL_SPACING = 80 * STEPS;
		constexpr uint64_t TAKEOFF_SPACING = 80 * STEPS;	// Between clearances
		constexpr uint64_t LINED_UP = 3 * STEPS;
		constexpr uint64_t ENGINE_START = 40 * STEPS;
		constexpr uint64_t TURNAROUND = 20 * 60 * STEPS;
		constexpr uint64_t NEVER = std::numeric_limits<uint64_t>::max();
		constexpr uint32_t PATIENCE = 60 * STEPS;				// Waiting longer, an aircraft looks for another way
		constexpr uint32_t JAMMED = 180 * STEPS;				// Aircraft waiting for each other this long won't ever stop
		constexpr double ON_LINE = 15.0;						// Meters: an aircraft this near a taxi line is on it

		struct TypeData
		{
			AircraftType type;
			AircraftShape shape;
			double approachSpeed;			// Meters per second
			double acceleration;
			double climb;					// Height per distance
			double touchdown;				// Meters past the threshold
			double turnRadius;
		};

		// Sizes from the aircraft X-Plane's library shows them with
		constexpr TypeData TYPES[] = {
			{ { AircraftKind::Heavy, 5 }, { 79.8, 73.0, 5.0, 30.0 }, 74.0, 1.6, 0.09, 300.0, 38.0 },
			{ { AircraftKind::Heavy, 4 }, { 64.7, 73.9, 4.6, 32.5 }, 74.0, 1.7, 0.10, 300.0, 35.0 },
			{ { AircraftKind::Heavy, 3 }, { 47.6, 54.9, 4.6, 22.8 }, 73.0, 1.8, 0.11, 300.0, 30.0 },
			{ { AircraftKind::Jet, 3 }, { 38.0, 47.3, 5.9, 18.3 }, 70.0, 2.0, 0.12, 300.0, 28.0 },
			{ { AircraftKind::Turboprop, 3 }, { 40.4, 29.8, 3.5, 9.8 }, 60.0, 1.9, 0.10, 300.0, 24.0 },
			{ { AircraftKind::Jet, 2 }, { 35.8, 37.6, 5.1, 12.6 }, 70.0, 2.0, 0.12, 300.0, 22.0 },
			{ { AircraftKind::Turboprop, 2 }, { 27.0, 28.7, 2.5, 10.8 }, 57.0, 1.9, 0.09, 250.0, 18.0 },
			{ { AircraftKind::Jet, 1 }, { 22.1, 28.1, 2.9, 11.4 }, 65.0, 2.2, 0.13, 250.0, 17.0 },
			{ { AircraftKind::Turboprop, 1 }, { 16.3, 14.4, 2.5, 3.5 }, 45.0, 1.9, 0.09, 200.0, 13.0 },
			{ { AircraftKind::Jet, 0 }, { 12.2, 12.9, 1.3, 5.2 }, 52.0, 2.2, 0.13, 200.0, 12.0 },
			{ { AircraftKind::Fighter, 0 }, { 13.1, 19.4, 6.5, 5.5 }, 72.0, 4.0, 0.20, 250.0, 14.0 },
			{ { AircraftKind::Turboprop, 0 }, { 13.1, 9.2, 1.5, 2.4 }, 42.0, 1.9, 0.09, 150.0, 11.0 },
			{ { AircraftKind::Prop, 0 }, { 10.8, 7.3, 1.0, 2.0 }, 33.0, 1.8, 0.07, 150.0, 10.0 },
		};

		const TypeData &DataOf(const AircraftType &type)
		{
			for (const TypeData &data : TYPES)
			{
				if (data.type == type)
					return data;
			}
			assert(false && "Not one of GetTrafficAircraftTypes()");
			return TYPES[5];		// A narrow-body's
		}

		int64_t Millimeters(const double meters)
		{
			return std::llround(meters * 1000.0);
		}

		/** @brief How far an aircraft reaches ahead of its nose wheel and behind it, and to each side. */
		int64_t NoseOf(const TrafficAircraft &aircraft) { return Millimeters(DataOf(aircraft.type).shape.nose); }
		int64_t TailOf(const TrafficAircraft &aircraft) { return Millimeters(DataOf(aircraft.type).shape.length - DataOf(aircraft.type).shape.nose); }
		int64_t WingOf(const TrafficAircraft &aircraft) { return Millimeters(DataOf(aircraft.type).shape.wingspan / 2.0); }

		Point2 Along(const Point2 &from, const Point2 &direction, const double distance)
		{
			return { from.x + direction.x * distance, from.z + direction.z * distance };
		}

		double LengthOf(const Point2 &v)
		{
			return std::sqrt(v.x * v.x + v.z * v.z);
		}

		/** @brief How far a place is from a line between two others. */
		double GetDistance(const Point2 &point, const Point2 &from, const Point2 &to)
		{
			const Point2 v{ to.x - from.x, to.z - from.z }, p{ point.x - from.x, point.z - from.z };
			const double part = std::clamp((p.x * v.x + p.z * v.z) / std::max(1e-6, v.x * v.x + v.z * v.z), 0.0, 1.0);
			return LengthOf({ p.x - v.x * part, p.z - v.z * part });
		}

		/**
		 * @brief True when two lines cross, rather than touch or go on from each other as the wings of aircraft in a row do.
		 * Both of the ends of each are clearly off the other: rounding, which differs between compilers, never decides.
		 */
		bool AreCrossing(const std::pair<Point2, Point2> &a, const std::pair<Point2, Point2> &b)
		{
			constexpr double CLEARLY = 0.1;		// Meters
			const auto isBetween = [](const std::pair<Point2, Point2> &ends, const std::pair<Point2, Point2> &line)
			{
				const Point2 along{ line.second.x - line.first.x, line.second.z - line.first.z };
				const double length = std::max(1e-6, LengthOf(along));
				const auto side = [&](const Point2 &point) { return (along.x * (point.z - line.first.z) - along.z * (point.x - line.first.x)) / length; };
				const double first = side(ends.first), second = side(ends.second);
				return std::min(first, second) < -CLEARLY && std::max(first, second) > CLEARLY;
			};
			return isBetween(b, a) && isBetween(a, b);
		}

		std::optional<Point2> DirectionOf(const Point2 &from, const Point2 &to)
		{
			const Point2 v{ to.x - from.x, to.z - from.z };
			const double length = LengthOf(v);
			return length > 0.01 ? std::optional(Point2{ v.x / length, v.z / length }) : std::nullopt;
		}

		/** @brief Unit vector of a true heading. */
		Point2 HeadingVector(const double degrees)
		{
			const double radians = degrees / 57.29577951308232;
			return { std::sin(radians), -std::cos(radians) };
		}

		/** @brief apt.dat's word for a kind in 1100 and 1300 rows. */
		constexpr std::string_view TYPE_WORDS[AIRCRAFT_KIND_COUNT] = { "heavy", "jets", "turboprops", "props", "fighters" };

		bool HasWord(const std::string_view list, const std::string_view word)
		{
			for (size_t start = 0; start <= list.size();)
			{
				const size_t end = std::min(list.find('|', start), list.size());
				if (list.substr(start, end - start) == word)
					return true;
				start = end + 1;
			}
			return false;
		}

		/** @brief The largest aircraft a ramp start takes; without a size, as large as its largest kind usually is. */
		int GetWidthClassOf(const AptStartup &startup)
		{
			if (const int size = startup.hasMetadata ? GetWidthClass(startup.widthCode) : -1; size >= 0)
				return size;
			return HasWord(startup.aircraftTypes, "heavy") ? 4 : HasWord(startup.aircraftTypes, "jets") ? 2 : HasWord(startup.aircraftTypes, "turboprops") ? 1 : 0;
		}
	}

	// -------------------------------------------------------

	/** @brief Where an aircraft goes. Never changes once made: aircraft of several copies of a run share it. */
	struct TrafficPlan
	{
		/** @brief A runway the path crosses or enters. */
		struct Pass
		{
			std::vector<uint32_t> runways;	// The first is the one taken off from
			int64_t hold = 0;				// Along the path: the hold short line
			int64_t clear = 0;				// Where the runway is behind
			int64_t steps = 0;				// It takes from a stop at the line until the runway is free again
			bool crossing = true;

			bool operator==(const Pass &) const = default;
		};

		uint32_t runway = TAXI_NONE;
		TrafficPath path;
		std::vector<int64_t> limits;		// Speed at each of the path's points that still allows for the ones ahead

		std::vector<TaxiRouteStep> steps;	// The taxi route
		std::vector<int64_t> stepEnds;		// Where along the path each step ends
		std::vector<uint32_t> nodes;		// The node there, TAXI_NONE part way along a line
		std::vector<std::pair<uint32_t, uint32_t>> stepOf;	// Edge and step, sorted
		int64_t taxiStart = 0;				// Where the first step starts
		uint32_t startNode = TAXI_NONE;		// The node there, for a departure that starts on or near it
		std::vector<Pass> passes;

		TrafficPath pushback;				// From where the tug lets go to the ramp start, nose first; empty without
		int64_t touchdown = 0;				// Arrivals
		int64_t turnOff = 0;
		int64_t runwayLeft = 0;
		int64_t brakes = HARD_BRAKES;
		int64_t stepsOnRunway = 0;			// From touchdown until the next one could leave the runway the same way
		int64_t rollStart = NO_LIMIT;		// Departures
		int64_t liftoff = NO_LIMIT;
		int64_t runwayPassed = 0;
		int64_t start = 0;					// Along the path: where an aircraft that was on its way already goes on
		bool stranded = false;				// It stops at the path's end until there is a way on

		bool operator==(const TrafficPlan &) const = default;

		/** @brief Where a step starts. */
		[[nodiscard]] int64_t StartOf(const uint32_t step) const { return step == 0 ? taxiStart : stepEnds[step - 1]; }

		/** @brief The first step at or after one that takes an edge a way, NO_STEP for none. */
		[[nodiscard]] uint32_t FindStep(const uint32_t edge, const bool forward, const uint32_t from) const
		{
			for (auto it = std::lower_bound(stepOf.begin(), stepOf.end(), std::pair(edge, from)); it != stepOf.end() && it->first == edge; ++it)
			{
				if (steps[it->second].forward == forward)
					return it->second;
			}
			return NO_STEP;
		}
	};

	struct TrafficSimulation::Field
	{
		struct RampStart
		{
			std::string name;
			Point2 position;
			double heading = 0.0;			// True, degrees
			int widthClass = 0;
			std::string kinds;				// apt.dat's words
			std::string operation;
			bool gate = false;
			std::vector<AircraftType> types;	// What comes here: the largest that fit
			std::vector<int> airlines;		// It lists; none: it is for any
			std::vector<int> neighbors;			// Ramp starts an aircraft could be in the way of one here from
		};

		struct Airline
		{
			std::string code;
			int share = 100;				// Percent of what its number of ramp starts gives it
			bool hasFleet = false;			// It flies what the scenario says, else what comes to its ramp starts
			std::vector<int> fleet;			// How many of each of TYPES
			std::vector<int> rampStarts;
		};

		struct RunwayEnd
		{
			std::string name;
			uint32_t runway = 0;
			int end = 0;
			int magnetic = 0;				// From its number, degrees
			double displaced = 0.0;			// Meters
		};

		TaxiGraph graph;
		std::vector<RampStart> rampStarts;	// As AptAirport::startups
		std::vector<Airline> airlines;		// The one with the most ramp starts first
		std::array<int, WIDTH_CLASS_COUNT> sizeShares{};
		std::vector<RunwayEnd> ends;
		std::vector<std::vector<uint32_t>> conflicts;	// Per runway, itself and the ones it crosses
		std::vector<std::vector<uint32_t>> guarded;		// Per line, the runways it needs a clearance for
		std::vector<AptRunwayUse> uses;		// The flow's
		int flow = NO_TRAFFIC_FLOW;

		Field(const AptAirport &airport, const GeoProjection &projection, const TrafficScenario &scenario);

		[[nodiscard]] const RunwayEnd *FindEnd(std::string_view name) const;

		[[nodiscard]] static bool Takes(const RampStart &ramp, const AircraftType &type)
		{
			return ramp.widthClass >= type.widthClass && HasWord(ramp.kinds, TYPE_WORDS[static_cast<int>(type.kind)]);
		}

		/** @brief True when a ramp start takes an aircraft, whatever its airline. */
		[[nodiscard]] static bool Takes(const RampStart &ramp, const TrafficAircraft &aircraft)
		{
			return ramp.operation == aircraft.operation && Takes(ramp, aircraft.type);
		}

		/** @brief Whose a ramp start is to an airline's aircraft, "" for one without. */
		[[nodiscard]] RampChoice GetChoice(const RampStart &ramp, const std::string_view airline) const
		{
			if (ramp.airlines.empty())
				return airline.empty() ? RampChoice::Own : RampChoice::Unlisted;
			const bool listed = std::any_of(ramp.airlines.begin(), ramp.airlines.end(), [&](const int index) { return airlines[static_cast<size_t>(index)].code == airline; });
			return listed ? RampChoice::Own : RampChoice::Other;
		}

		/**
		 * @brief How often an airline's aircraft (-1: ones without an airline) come to a ramp start next to others, percent.
		 * @param here Only what the ramp start takes counts, else all the airline flies.
		 */
		[[nodiscard]] int GetWeight(const RampStart &ramp, const int airline, const bool here) const
		{
			if (airline < 0 || !airlines[static_cast<size_t>(airline)].hasFleet)
				return ramp.types.empty() ? 0 : sizeShares[ramp.types.front().widthClass];
			const std::vector<int> &fleet = airlines[static_cast<size_t>(airline)].fleet;
			int weight = 0;
			for (size_t i = 0; i < fleet.size(); ++i)
			{
				if (fleet[i] > 0 && (!here || Takes(ramp, TYPES[i].type)))
					weight = std::max(weight, sizeShares[TYPES[i].type.widthClass]);
			}
			return weight;
		}

		/** @brief The airlines a ramp start brings, -1 for aircraft without one; here as GetWeight(). */
		[[nodiscard]] std::vector<int> GetComing(const RampStart &ramp, const bool here) const
		{
			std::vector<int> coming = ramp.airlines.empty() ? std::vector<int>{ -1 } : ramp.airlines;
			std::erase_if(coming, [&](const int airline) { return (airline >= 0 && airlines[static_cast<size_t>(airline)].share <= 0) || GetWeight(ramp, airline, here) <= 0; });
			return coming;
		}

		/** @brief Where traffic comes from, by how often: ramp starts and airlines, as numbers with a weight. */
		struct Origins
		{
			std::vector<std::pair<int, uint64_t>> weights;				// A ramp start for aircraft without an airline, else -1 - airline
			std::vector<std::vector<std::pair<int, uint64_t>>> own;		// Per airline, its ramp starts
		};

		/**
		 * @brief How often traffic comes from where. Ramp starts without airlines count as often as the scenario asks for
		 * their size. The others do together, and share that between their airlines by the number of ramp starts of each
		 * and what the scenario makes of it.
		 * @param usable The ramp starts that count, null for all.
		 * @param here Only what fits a ramp start comes from it, else all its airlines fly.
		 */
		[[nodiscard]] Origins GetOrigins(const std::vector<bool> *usable, const bool here) const
		{
			Origins origins;
			origins.own.resize(airlines.size());
			std::vector<uint64_t> owned(airlines.size(), 0);
			uint64_t listing = 0, listed = 0;		// Ramp starts with airlines, and the airlines on them, by their share
			for (size_t i = 0; i < rampStarts.size(); ++i)
			{
				if (usable && !(*usable)[i])
					continue;
				const RampStart &ramp = rampStarts[i];
				uint64_t share = static_cast<uint64_t>(std::max(0, GetWeight(ramp, -1, true)));
				for (const int airline : ramp.airlines)		// One may fly smaller aircraft than those it is made for
					share = std::max(share, static_cast<uint64_t>(std::max(0, GetWeight(ramp, airline, here))));
				if (ramp.airlines.empty())
				{
					if (share > 0)
						origins.weights.emplace_back(static_cast<int>(i), share);
					continue;
				}
				listing += share;
				for (const int airline : ramp.airlines)
				{
					const uint64_t weight = static_cast<uint64_t>(std::max(0, GetWeight(ramp, airline, here)));
					listed += share;
					owned[static_cast<size_t>(airline)] += weight;
					origins.own[static_cast<size_t>(airline)].emplace_back(static_cast<int>(i), weight);
				}
			}
			if (listed > 0)
			{
				for (auto &[index, weight] : origins.weights)
					weight *= listed * 100;
				for (size_t i = 0; i < airlines.size(); ++i)
				{
					if (const uint64_t weight = owned[i] * static_cast<uint64_t>(airlines[i].share) * listing; weight > 0)
						origins.weights.emplace_back(-1 - static_cast<int>(i), weight);
				}
			}
			return origins;
		}

		/**
		 * @brief True when aircraft at two ramp starts would touch: the lines of one's body or wings cross the other's, or
		 * one's nose or tail ends at the other's body, as back to back on one line.
		 */
		[[nodiscard]] static bool AreTouching(const RampStart &a, const AircraftType &typeA, const RampStart &b, const AircraftType &typeB)
		{
			const auto getLines = [](const RampStart &ramp, const AircraftType &type)
			{
				const AircraftShape &shape = DataOf(type).shape;
				const Point2 ahead = HeadingVector(ramp.heading), right{ -ahead.z, ahead.x };
				const Point2 wings = Along(ramp.position, ahead, shape.nose - shape.length / 2.0);
				return std::pair(std::pair(Along(ramp.position, ahead, shape.nose), Along(ramp.position, ahead, shape.nose - shape.length)),
					std::pair(Along(wings, right, shape.wingspan / 2.0), Along(wings, right, -shape.wingspan / 2.0)));
			};
			const auto [bodyA, wingsA] = getLines(a, typeA);
			const auto [bodyB, wingsB] = getLines(b, typeB);
			constexpr double AT_BODY = 2.0;		// Meters, about half a body's width
			const auto endsAt = [](const std::pair<Point2, Point2> &body, const std::pair<Point2, Point2> &other)
			{
				return std::min(GetDistance(body.first, other.first, other.second), GetDistance(body.second, other.first, other.second)) < AT_BODY;
			};
			if (endsAt(bodyA, bodyB) || endsAt(bodyB, bodyA))
				return true;
			return AreCrossing(bodyA, bodyB) || AreCrossing(bodyA, wingsB) || AreCrossing(wingsA, bodyB) || AreCrossing(wingsA, wingsB);
		}
	};

	/** @brief An aircraft that is on its way already, for a route that goes on from there. */
	struct OnTheWay
	{
		struct Line
		{
			TaxiLocation place;
			TaxiLeave leave = TaxiLeave::Forward;
			double distance = 0.0;			// Meters, more for one it has to turn around for
		};

		std::vector<PathCorner> behind;		// Its path up to its nose wheel
		std::vector<Line> lines;			// It could go on along, the best first

		/** @brief True when it is on the line a route starts along rather than away from it. */
		[[nodiscard]] bool IsOn(const Point2 &start) const { return LengthOf({ behind.back().position.x - start.x, behind.back().position.z - start.z }) < ON_LINE; }
	};

	TrafficSimulation::Field::Field(const AptAirport &airport, const GeoProjection &projection, const TrafficScenario &scenario) :
		graph(airport, projection, TrafficNetwork::Aircraft), sizeShares(scenario.sizeShares)
	{
		for (const AptStartup &startup : airport.startups)
		{
			RampStart &ramp = rampStarts.emplace_back();
			ramp.name = startup.name;
			ramp.position = projection.ToLocal(startup.latitude, startup.longitude);
			ramp.heading = startup.heading;
			ramp.kinds = startup.aircraftTypes;
			ramp.operation = startup.hasMetadata ? startup.operationType : "none";
			ramp.gate = startup.type == "gate";
			ramp.widthClass = GetWidthClassOf(startup);
			for (const TypeData &data : TYPES)
			{
				const bool fits = data.type.widthClass <= ramp.widthClass && HasWord(ramp.kinds, TYPE_WORDS[static_cast<int>(data.type.kind)]);
				const bool military = data.type.kind == AircraftKind::Turboprop && data.type.widthClass >= 3;
				if (fits && (!military || ramp.operation == "military") && (ramp.types.empty() || ramp.types.front().widthClass == data.type.widthClass))
					ramp.types.push_back(data.type);
			}
		}
		constexpr double FARTHEST_TOUCH = 142.0;	// Meters between the ramp starts of the largest aircraft tail to tail: twice the 69.3 behind the nose wheel, and some room
		for (size_t i = 0; i < rampStarts.size(); ++i)
		{
			for (size_t j = 0; j < rampStarts.size(); ++j)
			{
				const Point2 &a = rampStarts[i].position, &b = rampStarts[j].position;
				if (i != j && LengthOf({ a.x - b.x, a.z - b.z }) < FARTHEST_TOUCH)
					rampStarts[i].neighbors.push_back(static_cast<int>(j));
			}
		}
		for (const AirportAirline &listed : XPlane::GetAirlines(airport))
		{
			Airline &airline = airlines.emplace_back();
			airline.code = listed.code;
			airline.rampStarts.assign(listed.rampStarts.begin(), listed.rampStarts.end());
			for (const int ramp : airline.rampStarts)
				rampStarts[static_cast<size_t>(ramp)].airlines.push_back(static_cast<int>(airlines.size()) - 1);
			const auto changed = std::find_if(scenario.airlines.begin(), scenario.airlines.end(), [&](const AirlineTraffic &other) { return other.code == listed.code; });
			if (changed == scenario.airlines.end())
				continue;
			airline.share = std::clamp(changed->share, 0, 1000);
			airline.hasFleet = !changed->fleet.empty();
			airline.fleet = changed->fleet;
			airline.fleet.resize(std::size(TYPES), 0);
		}

		const std::vector<TaxiGraphRunway> &runways = graph.GetRunways();
		conflicts.resize(runways.size());
		for (uint32_t i = 0; i < runways.size(); ++i)
		{
			conflicts[i].push_back(i);
			const TaxiGraphRunway &runway = runways[i];
			if (!runway.axis.HasDirection() || graph.GetRunwayNodes(i).empty())
				continue;
			for (int end = 0; end < 2; ++end)
			{
				RunwayEnd &one = ends.emplace_back();
				one.name = runway.ends[end];
				one.runway = i;
				one.end = end;
				one.magnetic = std::atoi(one.name.c_str()) * 10 % 360;
				for (const AptRunway &row : airport.runways)
				{
					if (row.ends[0].designator == runway.ends[0] && row.ends[1].designator == runway.ends[1])
						one.displaced = std::clamp<double>(row.ends[end].displacedThreshold, 0.0, runway.axis.length / 2.0);
				}
			}
			for (uint32_t j = 0; j < runways.size(); ++j)
			{
				const RunwayAxis &a = runway.axis, &b = runways[j].axis;
				if (j == i || !b.HasDirection())
					continue;
				const double cross = a.direction.x * b.direction.z - a.direction.z * b.direction.x;
				if (std::abs(cross) < 0.02)
					continue;		// Side by side
				const Point2 between{ b.ends[0].x - a.ends[0].x, b.ends[0].z - a.ends[0].z };
				const double alongA = (between.x * b.direction.z - between.z * b.direction.x) / cross, alongB = (between.x * a.direction.z - between.z * a.direction.x) / cross;
				const double margin = 60.0;
				if (alongA > -margin && alongA < a.length + margin && alongB > -margin && alongB < b.length + margin)
					conflicts[i].push_back(j);
			}
		}

		// ILS critical areas are only kept clear in low weather (FAA: a ceiling under 800 ft or under 2 miles of visibility)
		const bool low = scenario.weather.ceilingFt < 800 || scenario.weather.visibilitySm < 2.0f;
		for (const TaxiGraphEdge &edge : graph.GetEdges())
		{
			std::vector<uint32_t> &on = guarded.emplace_back(edge.runways);
			for (const TaxiZone &zone : edge.zones)
			{
				for (const std::string &end : zone.runways)
				{
					const uint32_t runway = zone.kind != ActiveZoneKind::Ils || low ? graph.FindRunway(end) : TAXI_NONE;
					if (runway != TAXI_NONE && std::find(on.begin(), on.end(), runway) == on.end())
						on.push_back(runway);
				}
			}
			std::sort(on.begin(), on.end());
		}

		flow = scenario.flow >= 0 && scenario.flow < static_cast<int>(airport.flows.size()) ? scenario.flow : PickTrafficFlow(airport, scenario.weather);
		if (flow != NO_TRAFFIC_FLOW)
			uses = airport.flows[static_cast<size_t>(flow)].runwayUses;
	}

	const TrafficSimulation::Field::RunwayEnd *TrafficSimulation::Field::FindEnd(const std::string_view name) const
	{
		const uint32_t runway = graph.FindRunway(name);
		for (const RunwayEnd &end : ends)
		{
			if (end.runway == runway && (end.name == name || std::atoi(end.name.c_str()) == std::atoi(std::string(name).c_str())))
				return &end;
		}
		return nullptr;
	}

	// -------------------------------------------------------

	/** @brief Moves a run on: made for one step or change, with what it has to look up more than once. */
	struct TrafficSimulation::Mover
	{
		/** @brief Where an aircraft on the ground is or can't help getting to, as lines in millimeters: from its tail to its nose and on. */
		struct Body
		{
			std::vector<std::pair<Point2, Point2>> lines;
			Point2 nose;
			double reach = 0.0;				// From the nose to the farthest of them
		};

		TrafficSimulation &run;
		const Field &field;
		std::vector<Body> bodies;			// As run.m_Aircraft

		explicit Mover(TrafficSimulation &simulation) : run(simulation), field(*simulation.m_Field)
		{
			for (const TrafficAircraft &aircraft : run.m_Aircraft)
				bodies.push_back(GetBody(aircraft));
		}

		// ---- Random numbers (SplitMix64) ----

		uint64_t Random()
		{
			uint64_t z = run.m_Random += 0x9E3779B97F4A7C15ull;
			z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
			z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
			return z ^ (z >> 31);
		}

		/** @brief 0 up to a limit, the limit itself left out. */
		uint64_t Random(const uint64_t limit) { return limit ? Random() % limit : 0; }

		// ---- Places ----

		/** @brief The path an aircraft is on and where, pushed back along it from its end. */
		static std::pair<const TrafficPath *, int64_t> PlaceOf(const TrafficAircraft &aircraft, const int64_t along)
		{
			if (!aircraft.plan)
				return { nullptr, 0 };
			const bool back = !aircraft.plan->pushback.IsEmpty() && (aircraft.phase == TrafficPhase::Pushback || aircraft.phase == TrafficPhase::Parked);
			return back ? std::pair(&aircraft.plan->pushback, aircraft.plan->pushback.GetLength() - along) : std::pair(&aircraft.plan->path, along);
		}

		static bool IsOnGround(const TrafficPhase phase)
		{
			return phase == TrafficPhase::Landing || phase == TrafficPhase::TaxiIn || phase == TrafficPhase::Pushback || phase == TrafficPhase::EngineStart ||
				phase == TrafficPhase::TaxiOut || phase == TrafficPhase::LineUp || phase == TrafficPhase::Takeoff;
		}

		/** @brief An aircraft's line on a path with its nose wheel at a place. */
		static std::pair<Point2, Point2> GetLine(const TrafficAircraft &aircraft, const TrafficPath &path, const int64_t along)
		{
			const int64_t wheelbase = Millimeters(DataOf(aircraft.type).shape.wheelbase);
			const TrafficPoint front = path.At(along), back = GetPointBehind(path, along - wheelbase);
			const Point2 wheel{ static_cast<double>(front.x), static_cast<double>(front.z) };
			const Point2 direction = DirectionOf({ static_cast<double>(back.x), static_cast<double>(back.z) }, wheel).value_or(Point2{ 0.0, -1.0 });
			return { Along(wheel, direction, -static_cast<double>(TailOf(aircraft))), Along(wheel, direction, static_cast<double>(NoseOf(aircraft))) };
		}

		/** @brief A place on a path, straight back from its start for one before that. */
		static TrafficPoint GetPointBehind(const TrafficPath &path, const int64_t along)
		{
			if (along >= 0)
				return path.At(along);
			const TrafficPoint &first = path.GetPoints()[0], &second = path.GetPoints()[1];
			const int64_t piece = path.GetAlongs()[1];
			return { first.x + (second.x - first.x) * along / piece, first.z + (second.z - first.z) * along / piece, 0 };
		}

		static Body GetBody(const TrafficAircraft &aircraft)
		{
			Body body;
			const auto [path, along] = PlaceOf(aircraft, aircraft.along);
			if (!path || path->GetPoints().size() < 2 || !IsOnGround(aircraft.phase))
				return body;
			body.lines.push_back(GetLine(aircraft, *path, along));
			body.nose = body.lines.front().second;
			if (aircraft.phase == TrafficPhase::Pushback)
			{
				// Everywhere the tug takes it is taken from the start
				for (int64_t next = along - 2 * SAMPLE; next > 0; next -= 2 * SAMPLE)
					body.lines.push_back(GetLine(aircraft, *path, next));
				body.lines.push_back(GetLine(aircraft, *path, 0));
			}
			else if (aircraft.phase == TrafficPhase::TaxiIn || aircraft.phase == TrafficPhase::TaxiOut)
			{
				const int64_t end = std::min(path->GetLength(), along + aircraft.speed * aircraft.speed / (2 * TAXI_BRAKES) + NoseOf(aircraft));
				Point2 last = body.nose;
				for (int64_t next = along + NoseOf(aircraft) + 2 * SAMPLE; next < end + 2 * SAMPLE; next += 2 * SAMPLE)
				{
					const TrafficPoint point = path->At(std::min(next, end));
					const Point2 to{ static_cast<double>(point.x), static_cast<double>(point.z) };
					body.lines.emplace_back(last, to);
					last = to;
				}
			}
			for (const auto &[from, to] : body.lines)
				body.reach = std::max({ body.reach, LengthOf({ from.x - body.nose.x, from.z - body.nose.z }), LengthOf({ to.x - body.nose.x, to.z - body.nose.z }) });
			return body;
		}

		/** @brief True when a place is nearer to an aircraft than some distance. */
		static bool IsNear(const Body &body, const TrafficPoint &point, const int64_t distance)
		{
			const Point2 place{ static_cast<double>(point.x), static_cast<double>(point.z) };
			return std::any_of(body.lines.begin(), body.lines.end(), [&](const std::pair<Point2, Point2> &line) { return GetDistance(place, line.first, line.second) < static_cast<double>(distance); });
		}

		// ---- Plans ----

		static std::shared_ptr<const TrafficPlan> Finish(TrafficPlan &&made, const AircraftType &type)
		{
			const std::shared_ptr<TrafficPlan> plan = std::make_shared<TrafficPlan>(std::move(made));
			for (uint32_t i = 0; i < plan->steps.size(); ++i)
				plan->stepOf.emplace_back(plan->steps[i].edge, i);
			std::sort(plan->stepOf.begin(), plan->stepOf.end());
			SetLimits(*plan);

			// How long it keeps runways busy: driven once without anybody else
			TrafficAircraft alone;
			alone.type = type;
			alone.plan = plan;
			for (TrafficPlan::Pass &pass : plan->passes)
			{
				alone.along = pass.hold - NoseOf(alone);
				alone.speed = 0;
				if (!pass.crossing)
					pass.steps = Drive(alone, plan->rollStart) + LINED_UP;
				pass.steps += Drive(alone, pass.clear + TailOf(alone));
			}
			if (plan->touchdown > 0)
			{
				alone.along = plan->touchdown;
				alone.speed = Millimeters(DataOf(type).approachSpeed);
				plan->stepsOnRunway = Drive(alone, plan->runwayLeft + 2 * TailOf(alone) + NoseOf(alone) + STOP_ROOM);
			}
			return plan;
		}

		/** @brief Moves an aircraft to a place on its path, counting the steps. */
		static int64_t Drive(TrafficAircraft &aircraft, const int64_t until)
		{
			const TrafficPlan &plan = *aircraft.plan;
			const int64_t end = std::min(until, plan.path.GetLength());
			int64_t steps = 0;
			for (; aircraft.along < end && steps < 1800 * STEPS; ++steps)
			{
				if (aircraft.along >= plan.rollStart)
					Accelerate(aircraft);
				else if (plan.touchdown > 0 && aircraft.along < plan.turnOff)
					Move(aircraft, ROLLOUT_SPEED, NO_LIMIT, TAXI_ACCELERATION, plan.brakes);
				else
					Move(aircraft, TAXI_SPEED, std::min(plan.rollStart, NO_LIMIT), TAXI_ACCELERATION, HARD_BRAKES);
			}
			return steps;
		}

		/** @brief How fast an aircraft may be at each point of its path: the turns there and ahead, and where it has to stop. */
		static void SetLimits(TrafficPlan &plan)
		{
			const std::vector<TrafficPoint> &points = plan.path.GetPoints();
			const std::vector<int64_t> &alongs = plan.path.GetAlongs();
			plan.limits.assign(points.size(), NO_LIMIT);
			int64_t ahead = NO_LIMIT;
			for (size_t i = points.size(); i-- > 0;)
			{
				if (alongs[i] > plan.rollStart)
					continue;			// Taking off
				int64_t limit = NO_LIMIT;
				if (alongs[i] == plan.rollStart || i + 1 == points.size())
					limit = 0;
				else if (i > 0 && alongs[i] >= plan.touchdown)
				{
					limit = TAXI_SPEED;
					const int64_t ax = points[i].x - points[i - 1].x, az = points[i].z - points[i - 1].z;
					const int64_t bx = points[i + 1].x - points[i].x, bz = points[i + 1].z - points[i].z;
					const int64_t a = alongs[i] - alongs[i - 1], b = alongs[i + 1] - alongs[i];
					// The turn's radius from the sine of how much it turns here
					const double sine = std::abs(static_cast<double>(ax) * static_cast<double>(bz) - static_cast<double>(az) * static_cast<double>(bx)) / (static_cast<double>(a) * static_cast<double>(b));
					const bool back = static_cast<double>(ax) * static_cast<double>(bx) + static_cast<double>(az) * static_cast<double>(bz) < 0.0;
					if (back)
						limit = LEAST_TURN_SPEED;
					else if (sine > 0.001)
						limit = std::clamp(IntegerSqrt(static_cast<int64_t>(static_cast<double>(TURN_ACCELERATION) * static_cast<double>(a + b) / 2.0 / sine)), LEAST_TURN_SPEED, TAXI_SPEED);
					if (sine <= 0.001 && !back && alongs[i] <= plan.turnOff)
						limit = NO_LIMIT;		// Straight along the runway
					if (plan.rollStart == NO_LIMIT && !plan.stepEnds.empty() && alongs[i] > plan.stepEnds.back())
						limit = std::min(limit, STAND_SPEED);
				}
				if (ahead != NO_LIMIT)
					limit = std::min(limit, IntegerSqrt(ahead * ahead + 2 * TAXI_BRAKES * (alongs[i + 1] - alongs[i])));
				plan.limits[i] = ahead = limit;
			}
		}

		/** @brief The places a route passes: where it starts, then each step's end. */
		[[nodiscard]] std::vector<Point2> GetPlaces(const TaxiRoute &route) const
		{
			std::vector<Point2> places{ route.points.front() };
			for (size_t i = 0; i < route.steps.size(); ++i)
			{
				const TaxiGraphEdge &edge = field.graph.GetEdges()[route.steps[i].edge];
				places.push_back(i + 1 < route.steps.size() ? field.graph.GetNodes()[route.steps[i].forward ? edge.to : edge.from].position : route.points.back());
			}
			return places;
		}

		void AddSteps(TrafficPlan &plan, const TaxiRoute &route, const bool endsAtNode) const
		{
			plan.steps = route.steps;
			for (size_t i = 0; i < route.steps.size(); ++i)
			{
				const TaxiGraphEdge &edge = field.graph.GetEdges()[route.steps[i].edge];
				plan.nodes.push_back(i + 1 < route.steps.size() || endsAtNode ? (route.steps[i].forward ? edge.to : edge.from) : TAXI_NONE);
			}
		}

		/** @brief How long a runway stays with a route: the end of the last step from one on that needs a clearance for it. */
		[[nodiscard]] uint32_t GetProtectedEnd(const std::vector<TaxiRouteStep> &steps, const uint32_t first, const std::vector<uint32_t> &runways) const
		{
			uint32_t step = first;
			for (; step < steps.size(); ++step)
			{
				const std::vector<uint32_t> &here = field.guarded[steps[step].edge];
				if (std::none_of(here.begin(), here.end(), [&](const uint32_t runway) { return std::find(runways.begin(), runways.end(), runway) != runways.end(); }))
					break;
			}
			return step;
		}

		/** @brief Where along a path it is a distance to the side of a runway: the last such place before one, or the first after it. */
		static int64_t FindBeside(const TrafficPath &path, const RunwayAxis &axis, const double distance, const int64_t from, const bool before)
		{
			for (int64_t along = from; along >= 0 && along <= path.GetLength(); along += before ? -2 * METER : 2 * METER)
			{
				const Point2 at = ToMeters(path.At(along));
				if (std::abs((at.x - axis.ends[0].x) * axis.right.x + (at.z - axis.ends[0].z) * axis.right.z) >= distance)
					return along;
			}
			return before ? 0 : path.GetLength();
		}

		/** @brief Lines other aircraft are coming along, the way that would meet them. */
		[[nodiscard]] std::vector<TaxiRouteStep> GetOncoming(const uint32_t id) const
		{
			std::vector<TaxiRouteStep> steps;
			for (const TrafficAircraft &other : run.m_Aircraft)
			{
				if (other.id == id || !UsesRoute(other))
					continue;
				for (uint32_t i = other.passed; i < other.plan->steps.size(); ++i)
					steps.push_back({ other.plan->steps[i].edge, !other.plan->steps[i].forward });
			}
			return steps;
		}

		[[nodiscard]] RampRouteRequest MakeRequest(const TrafficAircraft &aircraft, const Field::RunwayEnd &end, const bool departure) const
		{
			RampRouteRequest request;
			if (aircraft.rampStart >= 0)
				request.ramp = field.rampStarts[static_cast<size_t>(aircraft.rampStart)].position;
			request.runway = end.name;
			request.departure = departure;
			request.widthClass = aircraft.type.widthClass;
			request.avoid = GetOncoming(aircraft.id);
			request.avoidCost = AVOID_COST;
			return request;
		}

		/** @brief The route for a request: from an aircraft's place on its way when it has one, over the first of its lines that has one. */
		static TaxiRoute FindRoute(const TaxiGraph &graph, RampRouteRequest request, const OnTheWay *way)
		{
			if (!way)
				return graph.FindRampRoute(request);
			for (const OnTheWay::Line &line : way->lines)
			{
				request.place = line.place;
				request.leave = line.leave;
				if (TaxiRoute route = graph.FindRampRoute(request); route.found && !route.steps.empty())
					return route;
			}
			return {};
		}

		/** @brief Starts a path with where an aircraft already is, and brings it back onto its route's first line. */
		static void AddWay(std::vector<PathCorner> &corners, const OnTheWay &way, const std::vector<Point2> &places, const Point2 &first, const double radius)
		{
			corners = way.behind;
			const Point2 here = corners.back().position;
			const double aside = LengthOf({ here.x - places[0].x, here.z - places[0].z }), length = LengthOf({ places[1].x - places[0].x, places[1].z - places[0].z });
			if (!way.IsOn(places[0]))
				corners.push_back({ places[0], 0.0, radius });		// It has to get there first
			else if (length > 5.0)
				corners.push_back({ Along(places[0], first, std::min(0.4 * length, std::max(10.0, 3.0 * aside))) });
		}

		/** @brief Sets where on a path from AddWay() the aircraft is, and the route starts. */
		static void SetWayStart(TrafficPlan &plan, const RoundedPath &rounded, const OnTheWay &way, const std::vector<Point2> &places)
		{
			plan.start = rounded.corners[way.behind.size() - 1];
			plan.taxiStart = way.IsOn(places[0]) ? 0 : rounded.corners[way.behind.size()];
		}

		/** @brief Starts a path off a ramp start: pushed back when the taxi line is behind the aircraft, or it is at a gate. */
		static void AddWayOffRampStart(TrafficPlan &plan, std::vector<PathCorner> &corners, const Field::RampStart &ramp, const std::vector<Point2> &places, const Point2 &first, const double radius)
		{
			const Point2 heading = HeadingVector(ramp.heading);
			const double firstLength = LengthOf({ places[1].x - places[0].x, places[1].z - places[0].z });
			// In whole millimeters: rounding, which differs between compilers, doesn't decide when the line is exactly beside it
			const bool behind = Millimeters((places[0].x - ramp.position.x) * heading.x + (places[0].z - ramp.position.z) * heading.z) <= 0;
			if (ramp.gate || behind)
			{
				ParkingTurn turn = GetParkingTurn(places[0], first, ramp.position, heading, radius);
				turn.points.front() = Along(places[0], first, std::min(turn.offset, 0.9 * firstLength));
				// Let go once it is in line with the taxi line
				turn.points.insert(turn.points.begin(), Along(turn.points.front(), first, -2.0));
				std::vector<TrafficPoint> points;
				for (const Point2 &point : turn.points)
					points.push_back(ToMillimeters(point));
				plan.pushback = TrafficPath(points);
				if (plan.pushback.GetPoints().size() < 2)
					plan.pushback = TrafficPath({ ToMillimeters(Along(ramp.position, heading, -1.0)), ToMillimeters(ramp.position) });
				corners.push_back({ turn.points.front() });
			}
			else
			{
				ParkingTurn turn = GetParkingTurn(places[0], { -first.x, -first.z }, ramp.position, { -heading.x, -heading.z }, radius);
				turn.points.front() = Along(places[0], first, std::min(-turn.offset, 0.9 * firstLength));
				for (size_t i = turn.points.size(); i-- > 0;)
					corners.push_back({ turn.points[i] });
			}
		}

		/** @brief From a ramp start, or a place on the way out, to the sky; null without a taxi route. */
		std::shared_ptr<const TrafficPlan> PlanDeparture(const TrafficAircraft &aircraft, const Field::RunwayEnd &end, const OnTheWay *way = nullptr)
		{
			const TypeData &data = DataOf(aircraft.type);
			const TaxiGraphRunway &runway = field.graph.GetRunways()[end.runway];
			const RunwayEndFrame frame = runway.axis.GetEndFrame(end.end);
			const TaxiRoute route = FindRoute(field.graph, MakeRequest(aircraft, end, true), way);
			if (!route.found || route.steps.empty())
				return nullptr;
			const std::vector<Point2> places = GetPlaces(route);
			const std::optional<Point2> first = DirectionOf(places[0], places[1]);
			if (!first)
				return nullptr;

			TrafficPlan plan;
			plan.runway = end.runway;
			std::vector<PathCorner> corners;
			if (way)
				AddWay(corners, *way, places, *first, data.turnRadius);
			else
				AddWayOffRampStart(plan, corners, field.rampStarts[static_cast<size_t>(aircraft.rampStart)], places, *first, data.turnRadius);
			const size_t firstStep = corners.size();
			for (size_t i = 1; i < places.size(); ++i)
				corners.push_back({ places[i], 0.0, data.turnRadius });

			// Onto the runway, along it and up
			const double entry = std::max(0.0, (places.back().x - frame.origin.x) * frame.forward.x + (places.back().z - frame.origin.z) * frame.forward.z);
			const double lineUp = std::min(entry + data.turnRadius + data.shape.wheelbase + 10.0, runway.axis.length * 0.9);
			const double rotateSpeed = data.approachSpeed * 1.05;
			const double roll = std::min(rotateSpeed * rotateSpeed / (2.0 * data.acceleration), 0.85 * (runway.axis.length - lineUp));
			const double lift = lineUp + roll;
			const double turnAt = std::max(runway.axis.length + 100.0, lift + TURN_HEIGHT / data.climb);
			corners.push_back({ frame.At(lineUp, 0.0) });
			const size_t rollCorner = corners.size() - 1;
			corners.push_back({ frame.At(lift, 0.0) });
			const size_t endCorner = corners.size();
			if (lift < runway.axis.length)
				corners.push_back({ frame.At(runway.axis.length, 0.0), (runway.axis.length - lift) * data.climb });
			corners.push_back({ frame.At(turnAt, 0.0), (turnAt - lift) * data.climb, data.type.widthClass > 0 ? 900.0 : 400.0 });
			const Point2 course = HeadingVector(runway.axis.GetHeading() + (end.end == 1 ? 180.0 : 0.0) + GetDepartureTurn(end, aircraft));
			corners.push_back({ Along(frame.At(turnAt, 0.0), course, FINAL_LENGTH), (turnAt - lift + FINAL_LENGTH) * data.climb });
			SetTurnBacks(corners, runway.width);

			RoundedPath rounded = RoundCorners(corners);
			plan.path = std::move(rounded.path);
			AddSteps(plan, route, true);
			if (way)
				SetWayStart(plan, rounded, *way, places);
			else
			{
				plan.taxiStart = rounded.corners[firstStep - 1];
				const TaxiGraphEdge &firstEdge = field.graph.GetEdges()[route.steps.front().edge];
				const uint32_t startNode = route.steps.front().forward ? firstEdge.from : firstEdge.to;
				const Point2 start = field.graph.GetNodes()[startNode].position;
				if (LengthOf({ places[0].x - start.x, places[0].z - start.z }) < 1.0)
					plan.startNode = startNode;
			}
			for (size_t i = 0; i < route.steps.size(); ++i)
				plan.stepEnds.push_back(rounded.corners[firstStep + i]);
			plan.rollStart = rounded.corners[rollCorner];
			plan.liftoff = rounded.corners[rollCorner + 1];
			plan.runwayPassed = rounded.corners[endCorner];

			// The runway taken off from is held short of where its active zone starts, or beside it without one
			uint32_t entered = static_cast<uint32_t>(route.steps.size());
			TrafficPlan::Pass takeoff;
			takeoff.runways = { end.runway };
			takeoff.crossing = false;
			takeoff.clear = std::min(plan.liftoff + 600 * METER, plan.runwayPassed);		// High enough for the next one
			while (entered > 0)
			{
				const std::vector<uint32_t> &here = field.guarded[route.steps[entered - 1].edge];
				if (std::find(here.begin(), here.end(), end.runway) == here.end())
					break;
				--entered;
				for (const uint32_t other : here)
				{
					if (std::find(takeoff.runways.begin(), takeoff.runways.end(), other) == takeoff.runways.end())
						takeoff.runways.push_back(other);
				}
			}
			takeoff.hold = entered < route.steps.size() ? plan.StartOf(entered) : FindBeside(plan.path, runway.axis, runway.width / 2.0 + 30.0, plan.stepEnds.back(), true);
			AddCrossings(plan, route, entered, data.shape.length, way && way->IsOn(places[0]) ? field.guarded[route.steps.front().edge] : std::vector<uint32_t>());
			AddPass(plan, std::move(takeoff), data.shape.length);
			return Finish(std::move(plan), aircraft.type);
		}

		/**
		 * @brief The runways a route crosses before a step.
		 * @param held The ones the aircraft is on already where it starts.
		 */
		void AddCrossings(TrafficPlan &plan, const TaxiRoute &route, const uint32_t before, const double length, std::vector<uint32_t> held) const
		{
			for (uint32_t step = 0; step < before; ++step)
			{
				const std::vector<uint32_t> &here = field.guarded[route.steps[step].edge];
				TrafficPlan::Pass pass;
				std::copy_if(here.begin(), here.end(), std::back_inserter(pass.runways), [&](const uint32_t runway) { return std::find(held.begin(), held.end(), runway) == held.end(); });
				held = here;
				if (pass.runways.empty())
					continue;
				pass.hold = plan.StartOf(step);
				pass.clear = plan.stepEnds[GetProtectedEnd(route.steps, step, pass.runways) - 1];
				AddPass(plan, std::move(pass), length);
			}
		}

		/** @brief Adds a runway to pass: together with the last one without room to stop between them. */
		static void AddPass(TrafficPlan &plan, TrafficPlan::Pass &&pass, const double length)
		{
			if (!plan.passes.empty() && pass.hold - plan.passes.back().clear < Millimeters(length) + WING_GAP)
			{
				const TrafficPlan::Pass last = std::move(plan.passes.back());
				plan.passes.pop_back();
				pass.hold = last.hold;
				pass.clear = std::max(pass.clear, last.clear);
				for (const uint32_t runway : last.runways)
				{
					if (std::find(pass.runways.begin(), pass.runways.end(), runway) == pass.runways.end())
						pass.runways.push_back(runway);
				}
			}
			plan.passes.push_back(std::move(pass));
		}

		/** @brief Turning around on a runway takes no more than its width. */
		static void SetTurnBacks(std::vector<PathCorner> &corners, const double width)
		{
			for (size_t i = 1; i + 1 < corners.size(); ++i)
			{
				const std::optional<Point2> in = DirectionOf(corners[i - 1].position, corners[i].position), out = DirectionOf(corners[i].position, corners[i + 1].position);
				if (in && out && in->x * out->x + in->z * out->z < -0.85)
					corners[i].radius = std::min(corners[i].radius, std::max(6.0, width / 3.0));
			}
		}

		/** @brief How far a departure turns once it is up, degrees to the right: into the headings its runway use gives. */
		[[nodiscard]] double GetDepartureTurn(const Field::RunwayEnd &end, const TrafficAircraft &aircraft) const
		{
			for (const AptRunwayUse &use : field.uses)
			{
				if (!use.departures || field.FindEnd(use.runway) != &end || !Takes(use, aircraft))
					continue;
				const int from = WrapAround(use.departureFrom, 360), to = WrapAround(use.departureTo, 360);
				if (use.departureTo - use.departureFrom >= 359 || IsWithin(end.magnetic, from, to))
					return 0.0;
				const auto turn = [&](const int target) { return WrapAround(target - end.magnetic + 180, 360) - 180; };
				return std::abs(turn(from)) <= std::abs(turn(to)) ? turn(from) : turn(to);
			}
			return 0.0;
		}

		/** @brief Ends a path with the turn off its last line onto a ramp start, taking up to a share of that line. */
		static void AddWayOntoRampStart(std::vector<PathCorner> &corners, const Field::RampStart &ramp, const std::vector<Point2> &places, const Point2 &last, const double radius, const double share)
		{
			const double lastLength = LengthOf({ places.back().x - places[places.size() - 2].x, places.back().z - places[places.size() - 2].z });
			ParkingTurn turn = GetParkingTurn(places.back(), last, ramp.position, HeadingVector(ramp.heading), radius);
			turn.points.front() = Along(places.back(), last, std::max(turn.offset, -share * lastLength));
			for (const Point2 &point : turn.points)
				corners.push_back({ point });
		}

		/** @brief From a place on the way in to a ramp start, null without a taxi route. */
		std::shared_ptr<const TrafficPlan> PlanWayIn(const TrafficAircraft &aircraft, const OnTheWay &way) const
		{
			const TypeData &data = DataOf(aircraft.type);
			RampRouteRequest request = MakeRequest(aircraft, {}, false);
			const TaxiRoute route = FindRoute(field.graph, request, &way);
			if (!route.found || route.steps.empty())
				return nullptr;
			const std::vector<Point2> places = GetPlaces(route);
			const std::optional<Point2> first = DirectionOf(places[0], places[1]), last = DirectionOf(places[places.size() - 2], places.back());
			if (!first || !last)
				return nullptr;

			TrafficPlan plan;
			std::vector<PathCorner> corners;
			AddWay(corners, way, places, *first, data.turnRadius);
			const size_t firstStep = corners.size();
			for (size_t i = 1; i + 1 < places.size(); ++i)
				corners.push_back({ places[i], 0.0, data.turnRadius });
			const size_t lineLeft = corners.size();
			AddWayOntoRampStart(corners, field.rampStarts[static_cast<size_t>(aircraft.rampStart)], places, *last, data.turnRadius, places.size() > 2 ? 0.9 : 0.5);
			SetTurnBacks(corners, 45.0);

			RoundedPath rounded = RoundCorners(corners);
			plan.path = std::move(rounded.path);
			SetWayStart(plan, rounded, way, places);
			AddSteps(plan, route, false);
			for (size_t i = 0; i < route.steps.size(); ++i)
				plan.stepEnds.push_back(i + 1 < route.steps.size() ? rounded.corners[firstStep + i] : rounded.corners[lineLeft]);
			AddCrossings(plan, route, static_cast<uint32_t>(route.steps.size()), data.shape.length, way.IsOn(places[0]) ? field.guarded[route.steps.front().edge] : std::vector<uint32_t>());
			return Finish(std::move(plan), aircraft.type);
		}

		/**
		 * @brief From the sky to a ramp start, null without a taxi route.
		 * @param rollout Meters past the runway end before which it is too fast to turn off, when that is farther than usual.
		 */
		std::shared_ptr<const TrafficPlan> PlanArrival(const TrafficAircraft &aircraft, const Field::RunwayEnd &end, const double rollout = 0.0)
		{
			const TypeData &data = DataOf(aircraft.type);
			const TaxiGraphRunway &runway = field.graph.GetRunways()[end.runway];
			const RunwayEndFrame frame = runway.axis.GetEndFrame(end.end);
			const double down = end.displaced + std::min(data.touchdown, 0.15 * (runway.axis.length - end.displaced));
			const double slow = 15.0;
			RampRouteRequest request = MakeRequest(aircraft, end, false);
			request.rollout = std::max(rollout, down + (data.approachSpeed * data.approachSpeed - slow * slow) / (2.0 * 1.8) + 100.0);
			const TaxiRoute route = field.graph.FindRampRoute(request);
			if (!route.found || route.steps.empty())
				return nullptr;
			const std::vector<Point2> places = GetPlaces(route);
			const std::optional<Point2> last = DirectionOf(places[places.size() - 2], places.back());
			if (!last)
				return nullptr;

			TrafficPlan plan;
			plan.runway = end.runway;
			std::vector<PathCorner> corners;
			corners.push_back({ frame.At(end.displaced - FINAL_LENGTH, 0.0), (FINAL_LENGTH + down - end.displaced) * GLIDE });
			corners.push_back({ frame.At(down, 0.0) });
			for (size_t i = 0; i + 1 < places.size(); ++i)
				corners.push_back({ places[i], 0.0, data.turnRadius });
			const size_t lineLeft = corners.size();
			AddWayOntoRampStart(corners, field.rampStarts[static_cast<size_t>(aircraft.rampStart)], places, *last, data.turnRadius, 0.9);
			SetTurnBacks(corners, runway.width);

			RoundedPath rounded = RoundCorners(corners);
			plan.path = std::move(rounded.path);
			AddSteps(plan, route, false);
			plan.touchdown = rounded.corners[1];
			plan.turnOff = plan.taxiStart = rounded.corners[2];
			for (size_t i = 0; i < route.steps.size(); ++i)
				plan.stepEnds.push_back(i + 1 < route.steps.size() ? rounded.corners[3 + i] : rounded.corners[lineLeft]);

			const uint32_t left = GetProtectedEnd(route.steps, 0, { end.runway });
			plan.runwayLeft = FindBeside(plan.path, runway.axis, runway.width / 2.0 + 5.0, plan.turnOff, false);
			if (left > 0)
				plan.runwayLeft = std::max(plan.runwayLeft, plan.stepEnds[left - 1]);
			// It is on the runways where it turns off already
			std::vector<uint32_t> held;
			const TaxiGraphEdge &first = field.graph.GetEdges()[route.steps.front().edge];
			for (const uint32_t index : field.graph.GetNodes()[route.steps.front().forward ? first.from : first.to].edges)
				held.insert(held.end(), field.graph.GetEdges()[index].runways.begin(), field.graph.GetEdges()[index].runways.end());
			AddCrossings(plan, route, static_cast<uint32_t>(route.steps.size()), data.shape.length, std::move(held));

			const double room = static_cast<double>(plan.turnOff - plan.touchdown) / 1000.0 - 150.0;
			plan.brakes = Millimeters(std::clamp((data.approachSpeed * data.approachSpeed - slow * slow) / (2.0 * std::max(room, 50.0)), 1.8, 5.0));
			return Finish(std::move(plan), aircraft.type);
		}

		// ---- Runways ----

		static bool Takes(const AptRunwayUse &use, const TrafficAircraft &aircraft)
		{
			// Runway uses don't name fighters: they go where jets do
			const std::string_view word = TYPE_WORDS[static_cast<int>(aircraft.type.kind)];
			return HasWord(use.aircraftTypes, word) || (aircraft.type.kind == AircraftKind::Fighter && HasWord(use.aircraftTypes, "jets"));
		}

		/** @brief The runway ends for an aircraft, the one it should use first. */
		[[nodiscard]] std::vector<const Field::RunwayEnd *> PickEnds(const TrafficAircraft &aircraft, const bool departure) const
		{
			std::vector<const Field::RunwayEnd *> picked;
			const auto add = [&](const Field::RunwayEnd *end)
			{
				if (end && std::find(picked.begin(), picked.end(), end) == picked.end())
					picked.push_back(end);
			};
			// The first runway use that takes it, in the flow's order (apt.dat 12.00: "The first ... to 'pass' will be used"); then
			// any for its type, whatever the course
			for (const bool byCourse : { true, false })
			{
				for (const AptRunwayUse &use : field.uses)
				{
					const bool course = use.onCourseTo - use.onCourseFrom >= 359 || IsWithin(aircraft.onCourse, WrapAround(use.onCourseFrom, 360), WrapAround(use.onCourseTo, 360));
					if ((departure ? use.departures : use.arrivals) && Takes(use, aircraft) && (course || !byCourse))
						add(field.FindEnd(use.runway));
				}
			}
			if (!picked.empty())
				return picked;

			// No flow: into the wind, on a runway long enough
			static constexpr double LENGTHS[WIDTH_CLASS_COUNT] = { 500.0, 1200.0, 1600.0, 2000.0, 2300.0, 2500.0 };
			std::vector<std::pair<std::array<int64_t, 4>, const Field::RunwayEnd *>> order;
			for (const Field::RunwayEnd &end : field.ends)
			{
				const double length = field.graph.GetRunways()[end.runway].axis.length;
				const double headwind = run.m_Scenario.weather.windSpeedKnots * std::cos((run.m_Scenario.weather.windDirection - end.magnetic) / 57.29577951308232);
				// Runways side by side share the traffic
				const int64_t users = std::count_if(run.m_Aircraft.begin(), run.m_Aircraft.end(), [&](const TrafficAircraft &other)
				{
					return other.id != aircraft.id && other.plan && other.plan->runway == end.runway;
				});
				// Whole knots, rounded where no wind gives exactly that much: none of whole knots and degrees up to 200 knots comes
				// nearer than 0.00001 knots, and the last bit of a cosine, which differs between platforms, is far less
				order.push_back({ { length >= LENGTHS[aircraft.type.widthClass] ? 0 : 1, -std::llround(headwind + 0.25), users, -std::llround(length) }, &end });
			}
			std::stable_sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
			for (const auto &[key, end] : order)
				add(end);
			return picked;
		}

		/** @brief Steps until an arrival is over the runway it lands on, 0 once it is down. */
		static int64_t GetStepsToLanding(const TrafficAircraft &aircraft)
		{
			return aircraft.phase == TrafficPhase::Approach ? std::max<int64_t>(0, (aircraft.plan->touchdown - aircraft.along) * STEPS / std::max<int64_t>(1, aircraft.speed)) : 0;
		}

		void Wait(TrafficAircraft &aircraft, const TrafficWait wait, const uint32_t other = 0, const uint32_t runway = TAXI_NONE) const
		{
			aircraft.wait = wait;
			aircraft.waitsFor = other;
			aircraft.waitRunway = runway;
		}

		/** @brief True when nobody is on a runway or about to be; else says who. */
		bool IsRunwayFree(TrafficAircraft &aircraft, const uint32_t runway, const bool crossing, const int64_t steps) const
		{
			for (const uint32_t blocking : crossing ? std::vector<uint32_t>{ runway } : field.conflicts[runway])
			{
				for (const TrafficAircraft &other : run.m_Aircraft)
				{
					if (other.id == aircraft.id || other.id == aircraft.passing)
						continue;
					for (const RunwayClearance &clearance : other.clearances)
					{
						// Two may cross together, and nobody minds one crossing another runway
						if (clearance.runway == blocking && !(clearance.crossing && (crossing || blocking != runway)))
						{
							Wait(aircraft, other.phase == TrafficPhase::Approach ? TrafficWait::Arrival : TrafficWait::Runway, other.id, runway);
							return false;
						}
					}
					if (other.phase == TrafficPhase::Approach && other.plan->runway == blocking && GetStepsToLanding(other) < steps)
					{
						Wait(aircraft, TrafficWait::Arrival, other.id, runway);
						return false;
					}
				}
			}
			return true;
		}

		/** @brief True when an aircraft has waited long enough to cross a runway that no more arrivals come before it does. */
		static bool WaitsToCross(const TrafficAircraft &aircraft, const uint32_t runway)
		{
			return aircraft.waitRunway == runway && aircraft.waitedSteps > PATIENCE && aircraft.plan && aircraft.nextRunway < aircraft.plan->passes.size() &&
				aircraft.plan->passes[aircraft.nextRunway].crossing;
		}

		/** @brief Clears an aircraft to cross or enter a runway when it is free, and stays free long enough. */
		bool ClearRunway(TrafficAircraft &aircraft, const TrafficPlan::Pass &pass)
		{
			const int64_t until = pass.crossing ? pass.clear + TailOf(aircraft) : aircraft.plan->stepEnds.empty() ? 0 : aircraft.plan->stepEnds.back();
			const int64_t steps = pass.steps + LANDING_MARGIN + std::max<int64_t>(0, pass.hold - NoseOf(aircraft) - aircraft.along) * STEPS / TAXI_SPEED;
			if (!CanLeaveBy(aircraft, until))
				return false;
			for (const uint32_t runway : pass.runways)
			{
				const bool crossing = pass.crossing || runway != pass.runways.front();
				if (!IsRunwayFree(aircraft, runway, crossing, steps))
					return false;
			}
			if (const uint64_t last = pass.crossing ? 0 : run.m_LastTakeoff[pass.runways.front()]; last != 0 && run.m_Step - last < TAKEOFF_SPACING)
			{
				Wait(aircraft, TrafficWait::Spacing, 0, pass.runways.front());
				return false;
			}
			for (const uint32_t runway : pass.runways)
			{
				aircraft.clearances.push_back({ runway, pass.crossing || runway != pass.runways.front(), pass.clear });
				run.m_RunwayFree[runway] = std::max(run.m_RunwayFree[runway], run.m_Step + static_cast<uint64_t>(steps));
			}
			if (!pass.crossing)
				run.m_LastTakeoff[pass.runways.front()] = run.m_Step;
			return true;
		}

		// ---- Taxi lines ----

		/** @brief True while an aircraft's taxi route counts for others. */
		static bool UsesRoute(const TrafficAircraft &aircraft)
		{
			return aircraft.plan && (IsOnGround(aircraft.phase) || aircraft.phase == TrafficPhase::Approach) && aircraft.phase != TrafficPhase::Takeoff;
		}

		/** @brief True while a departure still stands on the node its route starts at. */
		static bool IsAtStart(const TrafficAircraft &aircraft)
		{
			return aircraft.plan->startNode != TAXI_NONE && GetPlace(aircraft) - TailOf(aircraft) <= aircraft.plan->taxiStart;
		}

		/** @brief How far along its path an aircraft counts as: at its start until a tug has let go. */
		static int64_t GetPlace(const TrafficAircraft &aircraft) { return aircraft.phase == TrafficPhase::Pushback ? 0 : aircraft.along; }

		/** @brief How often each line and node is held. */
		struct Holds
		{
			std::vector<uint16_t> edges;
			std::vector<uint16_t> nodes;

			void Add(const TrafficAircraft &aircraft, const int count)
			{
				if (IsAtStart(aircraft))
					nodes[aircraft.plan->startNode] += static_cast<uint16_t>(count);
				for (uint32_t i = aircraft.passed; i < aircraft.claimed; ++i)
					edges[aircraft.plan->steps[i].edge] += static_cast<uint16_t>(count);
				for (uint32_t i = aircraft.passed; i < aircraft.reserved; ++i)
				{
					if (aircraft.plan->nodes[i] != TAXI_NONE)
						nodes[aircraft.plan->nodes[i]] += static_cast<uint16_t>(count);
				}
			}
		};

		/** @brief How far an aircraft still has to the end of a step. */
		static int64_t GetDistanceTo(const TrafficAircraft &aircraft, const uint32_t step)
		{
			return aircraft.plan->stepEnds[step] - GetPlace(aircraft);
		}

		/** @brief True when an aircraft could taxi to its end if none of the others left moved; its own holds are not in. */
		static bool CanFinish(const TrafficAircraft &aircraft, const Holds &holds, const std::vector<const TrafficAircraft *> &left)
		{
			const TrafficPlan &plan = *aircraft.plan;
			for (uint32_t i = aircraft.claimed; i < plan.steps.size(); ++i)
			{
				if (holds.edges[plan.steps[i].edge] != 0)
					return false;
			}
			for (uint32_t i = std::max(aircraft.passed, aircraft.reserved); i < plan.steps.size(); ++i)
			{
				if (plan.nodes[i] != TAXI_NONE && holds.nodes[plan.nodes[i]] != 0)
					return false;
			}
			for (uint32_t i = aircraft.passed; i < aircraft.claimed; ++i)
			{
				if (holds.edges[plan.steps[i].edge] == 0)
					continue;
				// Somebody on the same line: behind is fine
				for (const TrafficAircraft *other : left)
				{
					if (other == &aircraft)
						continue;
					const uint32_t step = other->plan->FindStep(plan.steps[i].edge, plan.steps[i].forward, other->passed);
					if (step < other->claimed && GetDistanceTo(*other, step) < GetDistanceTo(aircraft, i))
						return false;
				}
			}
			return true;
		}

		/** @brief The aircraft that couldn't get to their ends, in whatever order they went. */
		[[nodiscard]] std::vector<const TrafficAircraft *> FindStuck() const
		{
			Holds holds{ std::vector<uint16_t>(field.graph.GetEdges().size(), 0), std::vector<uint16_t>(field.graph.GetNodes().size(), 0) };
			std::vector<const TrafficAircraft *> left;
			for (const TrafficAircraft &aircraft : run.m_Aircraft)
			{
				if (!UsesRoute(aircraft))
					continue;
				left.push_back(&aircraft);
				holds.Add(aircraft, 1);
			}
			for (bool found = true; found;)
			{
				found = false;
				for (size_t i = 0; i < left.size();)
				{
					holds.Add(*left[i], -1);
					if (CanFinish(*left[i], holds, left))
					{
						left.erase(left.begin() + static_cast<std::ptrdiff_t>(i));
						found = true;
						continue;
					}
					holds.Add(*left[i], 1);
					++i;
				}
			}
			return left;
		}

		/** @brief Lets an aircraft hold its way up to a line and a node when everybody can still get to their ends. */
		bool Hold(TrafficAircraft &aircraft, const uint32_t claimed, const uint32_t reserved)
		{
			const uint32_t before[] = { aircraft.claimed, aircraft.reserved };
			aircraft.claimed = claimed;
			aircraft.reserved = reserved;
			if (aircraft.passing != 0)
				return true;		// Out of a jam, whatever it takes
			const std::vector<const TrafficAircraft *> stuck = FindStuck();
			if (stuck.empty())
				return true;
			aircraft.claimed = before[0];
			aircraft.reserved = before[1];
			if (stuck.size() <= FindStuck().size())		// They were already: no worse
			{
				aircraft.claimed = claimed;
				aircraft.reserved = reserved;
				return true;
			}
			uint32_t cause = FindOncoming(aircraft);
			for (size_t i = 0; i < stuck.size() && cause == 0; ++i)
				cause = stuck[i]->id != aircraft.id ? stuck[i]->id : 0;
			Wait(aircraft, TrafficWait::Oncoming, cause);
			return false;
		}

		/** @brief Who comes the other way along the rest of a route, or stands on it; 0 for nobody. */
		[[nodiscard]] uint32_t FindOncoming(const TrafficAircraft &aircraft) const
		{
			const TrafficPlan &plan = *aircraft.plan;
			for (uint32_t i = aircraft.passed; i < plan.steps.size(); ++i)
			{
				for (const TrafficAircraft &other : run.m_Aircraft)
				{
					if (other.id != aircraft.id && UsesRoute(other) && other.plan->FindStep(plan.steps[i].edge, !plan.steps[i].forward, other.passed) < other.claimed)
						return other.id;
				}
				if (const TrafficAircraft *holder = i >= aircraft.reserved ? GetHolder(aircraft, plan.nodes[i]) : nullptr)
					return holder->id;
			}
			return 0;
		}

		/** @brief Claims an aircraft's next line: nobody may be on it the other way. */
		bool Claim(TrafficAircraft &aircraft)
		{
			const TaxiRouteStep &next = aircraft.plan->steps[aircraft.claimed];
			for (const TrafficAircraft &other : run.m_Aircraft)
			{
				if (other.id != aircraft.id && !GoesBy(aircraft, other) && UsesRoute(other) && other.plan->FindStep(next.edge, !next.forward, other.passed) < other.claimed)
				{
					Wait(aircraft, TrafficWait::Oncoming, other.id);
					return false;
				}
			}
			return Hold(aircraft, aircraft.claimed + 1, aircraft.reserved);
		}

		/** @brief Who holds a node, null for nobody else. */
		[[nodiscard]] const TrafficAircraft *GetHolder(const TrafficAircraft &aircraft, const uint32_t node) const
		{
			if (node == TAXI_NONE)
				return nullptr;
			for (const TrafficAircraft &other : run.m_Aircraft)
			{
				if (other.id == aircraft.id || GoesBy(aircraft, other) || !UsesRoute(other))
					continue;
				if (other.plan->startNode == node && IsAtStart(other))
					return &other;
				for (uint32_t i = other.passed; i < other.reserved; ++i)
				{
					if (other.plan->nodes[i] == node)
						return &other;
				}
			}
			return nullptr;
		}

		/** @brief Claims and reserves the way to a place, all of it or nothing, so that an aircraft doesn't have to stop before it. */
		bool CanLeaveBy(TrafficAircraft &aircraft, const int64_t until)
		{
			if (const uint32_t id = FindObstacle(aircraft, aircraft.along, until + NoseOf(aircraft) + TAIL_GAP).second; id != 0)
			{
				Wait(aircraft, TrafficWait::Aircraft, id);
				return false;
			}
			return HoldTo(aircraft, until, true);
		}

		/** @brief Holds an aircraft's way until its tail is past a place, with the room to stop behind it; only the lines or the nodes too. */
		bool HoldTo(TrafficAircraft &aircraft, const int64_t until, const bool nodes)
		{
			const TrafficPlan &plan = *aircraft.plan;
			const uint32_t claimed = aircraft.claimed, reserved = aircraft.reserved;
			const int64_t end = until + NoseOf(aircraft) + STOP_ROOM;
			bool held = true;
			while (held && aircraft.claimed < plan.steps.size() && plan.StartOf(aircraft.claimed) < end)
				held = Claim(aircraft);
			while (held && nodes && aircraft.reserved < plan.steps.size() && plan.stepEnds[aircraft.reserved] <= end)
				held = Reserve(aircraft);
			if (!held)
			{
				aircraft.claimed = claimed;
				aircraft.reserved = reserved;
			}
			return held;
		}

		/** @brief Reserves the node at the end of a step for an aircraft. */
		bool Reserve(TrafficAircraft &aircraft)
		{
			if (const TrafficAircraft *holder = GetHolder(aircraft, aircraft.plan->nodes[aircraft.reserved]))
			{
				Wait(aircraft, TrafficWait::Aircraft, holder->id);
				return false;
			}
			return Hold(aircraft, aircraft.claimed, aircraft.reserved + 1);
		}

		/** @brief The first place ahead of an aircraft's nose, up to one along its path, where another one stands or moves, and who. */
		[[nodiscard]] std::pair<int64_t, uint32_t> FindObstacle(const TrafficAircraft &aircraft, const int64_t from, const int64_t to) const
		{
			std::pair<int64_t, uint32_t> found{ NO_LIMIT, 0 };
			const TrafficPath &path = aircraft.plan->path;
			const TrafficPoint here = path.At(from);
			for (size_t i = 0; i < bodies.size(); ++i)
			{
				const TrafficAircraft &other = run.m_Aircraft[i];
				if (other.id == aircraft.id || GoesBy(aircraft, other) || bodies[i].lines.empty())
					continue;
				const double x = bodies[i].nose.x - static_cast<double>(here.x), z = bodies[i].nose.z - static_cast<double>(here.z);
				if (LengthOf({ x, z }) > static_cast<double>(to - from + ON_PATH) + bodies[i].reach)
					continue;
				for (int64_t along = from + NoseOf(aircraft); along <= std::min(to, path.GetLength()) && along < found.first; along += SAMPLE)
				{
					if (IsNear(bodies[i], path.At(along), ON_PATH))
						found = { along, other.id };
				}
			}
			return found;
		}

		/** @brief The last place on an aircraft's path before a step where whoever it waits for can pass its nose, on any line there. */
		[[nodiscard]] int64_t FindStopBefore(const TrafficAircraft &aircraft, const uint32_t step) const
		{
			const TrafficPlan &plan = *aircraft.plan;
			const int64_t start = plan.StartOf(step);
			const uint32_t node = step > 0 ? plan.nodes[step - 1] : TAXI_NONE;
			const TrafficAircraft *other = run.Find(aircraft.waitsFor);
			const double room = static_cast<double>(std::max(WING_GAP + (other ? WingOf(*other) : 0), ON_PATH + 4 * METER)) / 1000.0;
			if (node == TAXI_NONE)
				return start - Millimeters(room);
			const std::vector<TaxiGraphNode> &nodes = field.graph.GetNodes();
			for (int64_t along = start - Millimeters(room); along > std::max<int64_t>(0, start - 120 * METER); along -= 2 * METER)
			{
				const Point2 at = ToMeters(plan.path.At(along));
				const bool clear = std::all_of(nodes[node].edges.begin(), nodes[node].edges.end(), [&](const uint32_t index)
				{
					const TaxiGraphEdge &edge = field.graph.GetEdges()[index];
					return index == plan.steps[step - 1].edge || GetDistance(at, nodes[edge.from].position, nodes[edge.to].position) >= room;
				});
				if (clear)
					return along;
			}
			return start - Millimeters(room);
		}

		/** @brief True when an aircraft let out of a jam doesn't mind another one. */
		static bool GoesBy(const TrafficAircraft &aircraft, const TrafficAircraft &other)
		{
			return aircraft.passing != 0 && (other.id == aircraft.passing || (other.speed == 0 && other.wait != TrafficWait::None));
		}

		/** @brief Lets an aircraft out of a jam: when some wait for each other in a circle for long, the one that has for longest goes by the others. */
		void SolveJam(TrafficAircraft &aircraft)
		{
			if (aircraft.passing != 0)
			{
				// Until nobody is around it any more
				const Point2 here = run.GetPose(aircraft).position;
				const bool around = std::any_of(run.m_Aircraft.begin(), run.m_Aircraft.end(), [&](const TrafficAircraft &other)
				{
					if (other.id == aircraft.id || !other.plan || !IsOnGround(other.phase))
						return false;
					const Point2 there = run.GetPose(other).position;
					return LengthOf({ here.x - there.x, here.z - there.z }) * 1000.0 < static_cast<double>(TailOf(aircraft) + NoseOf(aircraft) + TailOf(other) + NoseOf(other) + 30 * METER);
				});
				if (!around)
					aircraft.passing = 0;
				return;
			}
			if (aircraft.speed != 0 || aircraft.waitedSteps < JAMMED || aircraft.waitedSteps % (5 * STEPS) != 0)
				return;
			const TrafficAircraft *next = run.Find(aircraft.waitsFor);
			for (size_t i = 0; i < run.m_Aircraft.size() && next && next->id != aircraft.id; ++i)
			{
				const bool stuck = next->speed == 0 && next->waitedSteps >= PATIENCE && next->waitedSteps <= aircraft.waitedSteps;
				next = stuck ? run.Find(next->waitsFor) : nullptr;
			}
			if (!next || next->id != aircraft.id)
				return;
			aircraft.passing = aircraft.waitsFor;
			run.m_Jams.push_back({ run.m_Step, run.GetPose(aircraft).position, aircraft.id, aircraft.passing, aircraft.airline, run.Find(aircraft.passing)->airline });
		}

		/** @brief How far an aircraft may go on for now: the lines, nodes, runways and aircraft ahead. */
		int64_t LookAhead(TrafficAircraft &aircraft)
		{
			const TrafficPlan &plan = *aircraft.plan;
			const int64_t nose = NoseOf(aircraft), braking = aircraft.speed * aircraft.speed / (2 * TAXI_BRAKES);
			const int64_t horizon = aircraft.along + std::min(braking + LOOK_AHEAD, FARTHEST_LOOK);
			int64_t stop = NO_LIMIT;
			SolveJam(aircraft);
			Wait(aircraft, TrafficWait::None);

			while (aircraft.passed < plan.steps.size() && aircraft.along - TailOf(aircraft) > plan.stepEnds[aircraft.passed])
				++aircraft.passed;
			std::erase_if(aircraft.clearances, [&](const RunwayClearance &clearance) { return aircraft.along - TailOf(aircraft) > clearance.until; });

			// Another aircraft on the way, up to where a runway has to be asked for anyway
			const int64_t hold = aircraft.nextRunway < plan.passes.size() ? plan.passes[aircraft.nextRunway].hold : NO_LIMIT;
			const int64_t runwayStop = hold == NO_LIMIT ? NO_LIMIT : hold - nose - HOLD_GAP;
			const auto [obstacle, obstacleId] = FindObstacle(aircraft, aircraft.along, std::min(horizon + nose, runwayStop + nose));
			if (obstacleId != 0)
			{
				stop = obstacle - nose - TAIL_GAP;
				Wait(aircraft, TrafficWait::Aircraft, obstacleId);
				// Nodes behind it are for others to pass meanwhile
				while (aircraft.reserved > aircraft.passed && plan.stepEnds[aircraft.reserved - 1] > obstacle + TailOf(aircraft))
					--aircraft.reserved;
			}

			while (aircraft.claimed < plan.steps.size())
			{
				const int64_t before = plan.StartOf(aircraft.claimed) - nose - WING_GAP;
				if (before > horizon || before > stop || plan.StartOf(aircraft.claimed) >= hold)
					break;
				if (!Claim(aircraft))
				{
					stop = std::min(stop, FindStopBefore(aircraft, aircraft.claimed) - nose);
					break;
				}
			}
			while (aircraft.reserved < plan.steps.size())
			{
				// Only one it can go on from, or stops at for a runway
				const int64_t node = plan.stepEnds[aircraft.reserved], before = node - nose - WING_GAP;
				const bool beyond = aircraft.reserved + 1 >= plan.steps.size() || aircraft.claimed > aircraft.reserved + 1 || node == hold;
				if (before > horizon || !beyond || node > hold)
					break;
				const bool held = GetHolder(aircraft, plan.nodes[aircraft.reserved]) != nullptr;
				if (!held && (node > obstacle || before > stop))
					break;
				if (!Reserve(aircraft))
				{
					stop = std::min(stop, FindStopBefore(aircraft, aircraft.reserved + 1) - nose);
					break;
				}
			}
			if (runwayStop < stop)
			{
				if (runwayStop > aircraft.along + braking + 10 * METER)
					;		// Too early to ask
				else if (ClearRunway(aircraft, plan.passes[aircraft.nextRunway]))
					++aircraft.nextRunway;
				else
					stop = runwayStop;
			}
			return stop;
		}

		/** @brief Moves an aircraft on along its path for a step. */
		static void Move(TrafficAircraft &aircraft, const int64_t fastest, const int64_t stop, const int64_t acceleration, const int64_t brakes)
		{
			const TrafficPlan &plan = *aircraft.plan;
			int64_t allowed = fastest;
			if (const size_t next = plan.path.GetNextPoint(aircraft.along); !plan.limits.empty() && plan.limits[next] < NO_LIMIT)
				allowed = std::min(allowed, IntegerSqrt(plan.limits[next] * plan.limits[next] + 2 * TAXI_BRAKES * (plan.path.GetAlongs()[next] - aircraft.along)));
			const int64_t left = std::max<int64_t>(0, stop - aircraft.along);
			if (stop < NO_LIMIT)
				allowed = std::min(allowed, IntegerSqrt(2 * TAXI_BRAKES * left));
			aircraft.speed = aircraft.speed > allowed ? std::max(allowed, aircraft.speed - brakes / STEPS) : std::min(allowed, aircraft.speed + acceleration / STEPS);
			aircraft.along += std::min({ aircraft.speed / STEPS, left, plan.path.GetLength() - aircraft.along });
			if (left == 0)
				aircraft.speed = 0;
		}

		/** @brief Moves an aircraft that is taking off or climbing. */
		static void Accelerate(TrafficAircraft &aircraft)
		{
			const TypeData &data = DataOf(aircraft.type);
			aircraft.speed = std::min(aircraft.speed + Millimeters(data.acceleration) / STEPS, Millimeters(data.approachSpeed) * 5 / 4);
			aircraft.along += aircraft.speed / STEPS;
		}

		// ---- Coming and going ----

		/** @brief Who has each ramp start, as an index into the run's aircraft, -1 for a free one. */
		[[nodiscard]] std::vector<int> GetHolders() const
		{
			std::vector<int> holders(field.rampStarts.size(), -1);
			for (size_t i = 0; i < run.m_Aircraft.size(); ++i)
			{
				if (run.m_Aircraft[i].holdsRampStart && run.m_Aircraft[i].rampStart >= 0)
					holders[static_cast<size_t>(run.m_Aircraft[i].rampStart)] = static_cast<int>(i);
			}
			return holders;
		}

		/** @brief True when nobody has a ramp start, or one so near that an aircraft of a type has no room there. */
		[[nodiscard]] bool IsFree(const int rampStart, const AircraftType &type, const std::vector<int> &holders) const
		{
			const Field::RampStart &ramp = field.rampStarts[static_cast<size_t>(rampStart)];
			return holders[static_cast<size_t>(rampStart)] < 0 && std::none_of(ramp.neighbors.begin(), ramp.neighbors.end(), [&](const int other)
			{
				const int holder = holders[static_cast<size_t>(other)];
				return holder >= 0 && Field::AreTouching(ramp, type, field.rampStarts[static_cast<size_t>(other)], run.m_Aircraft[static_cast<size_t>(holder)].type);
			});
		}

		/** @brief Picks one of some numbers by chance, as often as its weight asks for; -1 when they are all 0. */
		int PickByWeight(const std::vector<std::pair<int, uint64_t>> &weights)
		{
			uint64_t sum = 0;
			for (const auto &[number, weight] : weights)
				sum += weight;
			if (sum == 0)
				return -1;
			uint64_t pick = Random(sum);
			for (const auto &[number, weight] : weights)
			{
				if (pick < weight)
					return number;
				pick -= weight;
			}
			return -1;
		}

		/** @brief The ramp start an aircraft comes from, or would like to go to, and its airline (-1 for none). */
		struct Origin
		{
			int rampStart = -1;				// -1: there is no traffic
			int airline = -1;
		};

		/** @brief Picks where an aircraft comes from by chance, from a free ramp start or any. */
		Origin PickOrigin(const bool onlyFree)
		{
			std::vector<bool> usable(field.rampStarts.size(), true);
			if (onlyFree)
			{
				const std::vector<int> holders = GetHolders();
				for (size_t i = 0; i < usable.size(); ++i)
					usable[i] = !field.rampStarts[i].types.empty() && IsFree(static_cast<int>(i), field.rampStarts[i].types.front(), holders);
			}
			const Field::Origins origins = field.GetOrigins(&usable, onlyFree);
			if (origins.weights.empty())
				return {};
			const int picked = PickByWeight(origins.weights);
			return picked >= 0 ? Origin{ picked, -1 } : Origin{ PickByWeight(origins.own[static_cast<size_t>(-1 - picked)]), -1 - picked };
		}

		/** @brief One of the types an airline flies by chance, here only one that a ramp start takes. */
		AircraftType PickType(const Field::RampStart &ramp, const int airline, const bool here)
		{
			if (airline < 0 || !field.airlines[static_cast<size_t>(airline)].hasFleet)
				return ramp.types[Random(ramp.types.size())];
			const std::vector<int> &fleet = field.airlines[static_cast<size_t>(airline)].fleet;
			std::vector<std::pair<int, uint64_t>> weights;
			for (size_t i = 0; i < std::size(TYPES); ++i)
			{
				const int64_t weight = static_cast<int64_t>(fleet[i]) * field.sizeShares[TYPES[i].type.widthClass];
				if (weight > 0 && (!here || Field::Takes(ramp, TYPES[i].type)))
					weights.emplace_back(static_cast<int>(i), static_cast<uint64_t>(weight));
			}
			return TYPES[std::max(0, PickByWeight(weights))].type;
		}

		/** @param here It starts at the ramp start, else it will look for one. */
		TrafficAircraft &AddAircraft(const Origin &origin, const bool here)
		{
			const Field::RampStart *ramp = &field.rampStarts[static_cast<size_t>(origin.rampStart)];
			TrafficAircraft &aircraft = run.m_Aircraft.emplace_back();
			aircraft.id = ++run.m_LastId;
			aircraft.type = PickType(*ramp, origin.airline, here);
			if (origin.airline >= 0)
			{
				const Field::Airline &airline = field.airlines[static_cast<size_t>(origin.airline)];
				aircraft.airline = airline.code;
				// Passengers and cargo of one airline go to different ramp starts
				for (size_t i = 0; i < airline.rampStarts.size() && !Field::Takes(*ramp, aircraft.type); ++i)
				{
					if (const Field::RampStart &other = field.rampStarts[static_cast<size_t>(airline.rampStarts[i])]; Field::Takes(other, aircraft.type))
						ramp = &other;
				}
			}
			aircraft.operation = ramp->operation;
			aircraft.onCourse = static_cast<int>(Random(360));
			bodies.emplace_back();
			return aircraft;
		}

		/** @brief Finds a runway an aircraft has a way to or from, and that way. */
		bool FindPlan(TrafficAircraft &aircraft, const bool departure)
		{
			for (const Field::RunwayEnd *end : PickEnds(aircraft, departure))
			{
				if (std::shared_ptr<const TrafficPlan> plan = departure ? PlanDeparture(aircraft, *end) : PlanArrival(aircraft, *end))
				{
					SetPlan(aircraft, std::move(plan));
					aircraft.runway = end->name;
					return true;
				}
			}
			return false;
		}

		static void SetPlan(TrafficAircraft &aircraft, std::shared_ptr<const TrafficPlan> plan)
		{
			// One that waits looks for a way every minute: while that is the same, all copies of the run share the plan
			if (!aircraft.plan || !plan || *aircraft.plan != *plan)
				aircraft.plan = std::move(plan);
			aircraft.along = aircraft.previousAlong = 0;
			aircraft.claimed = aircraft.reserved = aircraft.passed = aircraft.nextRunway = 0;
			aircraft.clearances.clear();
		}

		/** @brief What an airline did so far. */
		[[nodiscard]] TrafficAirline &CountsOf(const std::string &code) const
		{
			const auto found = std::lower_bound(run.m_Airlines.begin(), run.m_Airlines.end(), code, [](const TrafficAirline &airline, const std::string &other) { return airline.code < other; });
			if (found != run.m_Airlines.end() && found->code == code)
				return *found;
			TrafficAirline airline;
			airline.code = code;
			return *run.m_Airlines.insert(found, std::move(airline));
		}

		/** @brief Puts aircraft on the share of the ramp starts the scenario asks for, where there is room for them. */
		void Populate()
		{
			std::vector<int> rampStarts;
			for (size_t i = 0; i < field.rampStarts.size(); ++i)
			{
				if (!field.GetComing(field.rampStarts[i], true).empty())
					rampStarts.push_back(static_cast<int>(i));
			}
			size_t left = (rampStarts.size() * static_cast<size_t>(std::clamp(run.m_Scenario.parkedShare, 0, 100)) + 50) / 100;
			std::vector<int> holders = GetHolders();
			for (size_t i = 0; i < rampStarts.size() && left > 0; ++i)
			{
				std::swap(rampStarts[i], rampStarts[i + Random(rampStarts.size() - i)]);
				const Field::RampStart &ramp = field.rampStarts[static_cast<size_t>(rampStarts[i])];
				std::vector<std::pair<int, uint64_t>> airlines;
				for (const int airline : field.GetComing(ramp, true))
					airlines.emplace_back(airline, airline < 0 ? 1 : static_cast<uint64_t>(field.airlines[static_cast<size_t>(airline)].share));
				TrafficAircraft &aircraft = AddAircraft({ rampStarts[i], PickByWeight(airlines) }, true);
				if (!IsFree(rampStarts[i], aircraft.type, holders))
				{
					RemoveLast();
					continue;
				}
				aircraft.phase = TrafficPhase::Parked;
				aircraft.rampStart = rampStarts[i];
				aircraft.holdsRampStart = aircraft.fromStart = true;
				aircraft.nextStep = Random(TURNAROUND);
				holders[static_cast<size_t>(rampStarts[i])] = static_cast<int>(run.m_Aircraft.size()) - 1;
				--left;
			}
		}

		/** @brief Takes the aircraft added last back. */
		void RemoveLast()
		{
			run.m_Aircraft.pop_back();
			bodies.pop_back();
			--run.m_LastId;
		}

		void SpawnDeparture()
		{
			// One that is ready to leave, else the next one of those there from the start, else a new one, else the one that is ready next
			const auto pickParked = [&](const bool ready, const bool fromStart = false)
			{
				TrafficAircraft *picked = nullptr;
				for (TrafficAircraft &aircraft : run.m_Aircraft)
				{
					if (aircraft.phase == TrafficPhase::Parked && !aircraft.departing && aircraft.nextStep != NEVER && (!ready || aircraft.nextStep <= run.m_Step) &&
						(!fromStart || aircraft.fromStart) && (!picked || aircraft.nextStep < picked->nextStep))
						picked = &aircraft;
				}
				return picked;
			};
			const auto leave = [&](TrafficAircraft &aircraft)
			{
				aircraft.departing = true;
				aircraft.fromStart = false;
				aircraft.onCourse = static_cast<int>(Random(360));
				aircraft.nextStep = run.m_Step + (15 + Random(30)) * STEPS;
			};
			while (TrafficAircraft *parked = pickParked(true) ? pickParked(true) : pickParked(false, true))
			{
				if (!parked->fromStart || FindPlan(*parked, true))
					return leave(*parked);
				parked->nextStep = NEVER;		// It was put where it has no way out from: the checks say why
			}
			for (int attempt = 0; attempt < 6; ++attempt)
			{
				const Origin origin = PickOrigin(true);
				if (origin.rampStart < 0)
					break;
				TrafficAircraft &aircraft = AddAircraft(origin, true);
				aircraft.phase = TrafficPhase::Parked;
				aircraft.rampStart = origin.rampStart;
				if (IsFree(origin.rampStart, aircraft.type, GetHolders()) && FindPlan(aircraft, true))		// The ramp start was free for its largest aircraft
				{
					aircraft.holdsRampStart = true;
					return leave(aircraft);
				}
				RemoveLast();		// The checks say why one has no way out
			}
			if (TrafficAircraft *next = pickParked(false))
				return leave(*next);
			run.m_NextDeparture = run.m_Step + 10 * STEPS;
		}

		void SpawnArrival()
		{
			const Origin like = PickOrigin(false);
			if (like.rampStart < 0)
				return;
			TrafficAircraft &aircraft = AddAircraft(like, false);
			aircraft.phase = TrafficPhase::Holding;
			if (!aircraft.airline.empty())
				++CountsOf(aircraft.airline).looked;
		}

		/** @brief Gives an arrival a free ramp start that takes it: its airline's, else one the scenario lets it have, and of those the tightest fit. */
		bool FindRampStart(TrafficAircraft &aircraft)
		{
			const std::vector<int> holders = GetHolders();
			std::vector<int> fitting;
			std::pair best(RampChoice::Other, WIDTH_CLASS_COUNT);
			bool ownTakes = false, ownFree = false;
			for (size_t i = 0; i < field.rampStarts.size(); ++i)
			{
				const Field::RampStart &ramp = field.rampStarts[i];
				if (!Field::Takes(ramp, aircraft))
					continue;
				const std::pair fit(field.GetChoice(ramp, aircraft.airline), ramp.widthClass - aircraft.type.widthClass);
				ownTakes = ownTakes || fit.first == RampChoice::Own;
				const RampOverflow overflow = run.m_Scenario.overflow;
				const bool allowed = fit.first == RampChoice::Own || overflow == RampOverflow::Any || (fit.first == RampChoice::Unlisted && overflow == RampOverflow::Unlisted);
				if (!allowed || fit > best || !IsFree(static_cast<int>(i), aircraft.type, holders))
					continue;
				ownFree = ownFree || fit.first == RampChoice::Own;
				if (fit < best)
					fitting.clear();
				best = fit;
				fitting.push_back(static_cast<int>(i));
			}
			if (ownTakes && !ownFree && !aircraft.ranOut && !aircraft.airline.empty())
			{
				aircraft.ranOut = true;
				++CountsOf(aircraft.airline).ranOut;
			}
			if (fitting.empty())
				return false;
			aircraft.rampStart = fitting[Random(fitting.size())];
			aircraft.holdsRampStart = true;
			aircraft.choice = best.first;
			aircraft.noneFits = !ownTakes;
			return true;
		}

		/** @brief Counts an arrival that parked. */
		void CountArrival(const TrafficAircraft &aircraft)
		{
			++run.m_Counts.arrived;
			const bool elsewhere = aircraft.choice != RampChoice::Own;
			if (!aircraft.airline.empty())
			{
				TrafficAirline &airline = CountsOf(aircraft.airline);
				++airline.arrived;
				airline.elsewhere += elsewhere ? 1 : 0;
			}
			if (!elsewhere)
				return;
			const Field::RampStart &ramp = field.rampStarts[static_cast<size_t>(aircraft.rampStart)];
			run.m_Diversions.push_back({ run.m_Step, aircraft.id, aircraft.airline, aircraft.type, ramp.name.empty() ? "#" + std::to_string(aircraft.rampStart + 1) : ramp.name,
				ramp.position, aircraft.choice, aircraft.noneFits });
		}

		/** @brief Brings a waiting arrival onto its final approach when there is a ramp start, a way there and room for it. */
		void TryApproach(TrafficAircraft &aircraft)
		{
			++aircraft.waitedSteps;
			if ((run.m_Step + aircraft.id) % STEPS != 0 || run.m_Step < aircraft.nextStep)
				return;
			if (!aircraft.holdsRampStart && !FindRampStart(aircraft))
			{
				if (!aircraft.airline.empty())
					CountsOf(aircraft.airline).waitedSteps += STEPS;
				return Wait(aircraft, TrafficWait::RampStart);
			}
			if (!aircraft.plan || aircraft.waitedSteps % PATIENCE < STEPS)
			{
				if (!FindPlan(aircraft, false))
				{
					aircraft.holdsRampStart = false;		// Another one next time
					aircraft.nextStep = run.m_Step + 10 * STEPS;
					return Wait(aircraft, TrafficWait::Route);
				}
			}
			const TrafficPlan &plan = *aircraft.plan;
			const int64_t speed = Millimeters(DataOf(aircraft.type).approachSpeed);
			const int64_t landing = plan.touchdown * STEPS / speed;
			const auto conflicts = [&](const uint32_t runway) { return std::find(field.conflicts[plan.runway].begin(), field.conflicts[plan.runway].end(), runway) != field.conflicts[plan.runway].end(); };
			// Arrivals and departures take turns when both wait
			const auto last = [&](const std::vector<uint64_t> &steps)
			{
				uint64_t step = 0;
				for (const uint32_t runway : field.conflicts[plan.runway])
					step = std::max(step, steps[runway]);
				return step;
			};
			const bool turn = last(run.m_LastTakeoff) > last(run.m_LastApproach);
			for (const TrafficAircraft &other : run.m_Aircraft)
			{
				if ((other.phase != TrafficPhase::TaxiOut && other.phase != TrafficPhase::TaxiIn) || other.wait == TrafficWait::None)
					continue;
				const TrafficAircraft *cause = run.Find(other.waitsFor);
				const bool forArrival = cause && (cause->phase == TrafficPhase::Approach || cause->phase == TrafficPhase::Landing);
				if ((conflicts(other.waitRunway) && !turn) || WaitsToCross(other, plan.runway) || (forArrival && other.waitedSteps > PATIENCE))
					return Wait(aircraft, TrafficWait::Spacing, other.id, plan.runway);
			}
			for (const uint32_t runway : field.conflicts[plan.runway])
			{
				if (run.m_Step + static_cast<uint64_t>(landing) < run.m_RunwayFree[runway])
					return Wait(aircraft, TrafficWait::Spacing, 0, plan.runway);
			}
			for (const TrafficAircraft &other : run.m_Aircraft)
			{
				// Whoever has waited longer for the same gap gets it
				if (other.phase == TrafficPhase::Holding && other.plan && other.wait == TrafficWait::Spacing && other.waitedSteps > aircraft.waitedSteps && conflicts(other.plan->runway))
					return Wait(aircraft, TrafficWait::Spacing, other.id, plan.runway);
			}

			// Nobody may come the other way along its way off the runway from here on
			aircraft.phase = TrafficPhase::Approach;
			if (!HoldTo(aircraft, plan.runwayLeft + TailOf(aircraft), false))
			{
				aircraft.phase = TrafficPhase::Holding;
				return;
			}
			run.m_LastApproach[plan.runway] = run.m_Step;
			run.m_RunwayFree[plan.runway] = run.m_Step + static_cast<uint64_t>(landing + std::max(LEAST_ARRIVAL_SPACING, plan.stepsOnRunway + LANDING_MARGIN));
			aircraft.speed = speed;
			aircraft.waitedSteps = 0;
			Wait(aircraft, TrafficWait::None);
		}

		/** @brief True when nobody is where an aircraft leaving its ramp start would go, or about to be. */
		bool IsWayOutClear(TrafficAircraft &aircraft) const
		{
			const bool back = !aircraft.plan->pushback.IsEmpty();
			const TrafficPath &path = back ? aircraft.plan->pushback : aircraft.plan->path;
			const int64_t end = back ? path.GetLength() : std::min(path.GetLength(), aircraft.plan->taxiStart + 40 * METER);
			std::vector<TrafficPoint> places;
			for (int64_t along = 0; along <= end; along += SAMPLE)
				places.push_back(path.At(along));
			for (int64_t behind = SAMPLE; back && behind <= TailOf(aircraft); behind += SAMPLE)
				places.push_back(GetPointBehind(path, -behind));		// Its tail ends up behind where the way out starts
			const int64_t wing = WingOf(aircraft) + WING_GAP;
			for (size_t i = 0; i < bodies.size(); ++i)
			{
				const TrafficAircraft &other = run.m_Aircraft[i];
				if (other.id == aircraft.id || bodies[i].lines.empty() || other.phase == TrafficPhase::Takeoff)
					continue;
				const double x = bodies[i].nose.x - static_cast<double>(places.front().x), z = bodies[i].nose.z - static_cast<double>(places.front().z);
				if (x * x + z * z > 400.0 * METER * 400.0 * METER)
					continue;
				bool close = std::any_of(places.begin(), places.end(), [&](const TrafficPoint &place) { return IsNear(bodies[i], place, wing); });
				for (int64_t ahead = 0; !close && ahead <= 120 * METER && other.phase != TrafficPhase::Pushback; ahead += 2 * SAMPLE)
				{
					const TrafficPoint next = other.plan->path.At(other.along + ahead);
					close = std::any_of(places.begin(), places.end(), [&](const TrafficPoint &place)
					{
						const double dx = static_cast<double>(place.x - next.x), dz = static_cast<double>(place.z - next.z);
						return dx * dx + dz * dz < static_cast<double>(wing) * static_cast<double>(wing);
					});
				}
				if (close)
				{
					Wait(aircraft, TrafficWait::Aircraft, other.id);
					return false;
				}
			}
			return true;
		}

		/** @brief An arrival that has waited longer for a line this aircraft would claim the other way goes first. */
		bool LetsArrivalsIn(TrafficAircraft &aircraft) const
		{
			for (const TrafficAircraft &other : run.m_Aircraft)
			{
				if (other.phase != TrafficPhase::Holding || !other.plan || other.wait != TrafficWait::Oncoming || other.waitedSteps < std::max(PATIENCE, aircraft.waitedSteps))
					continue;
				for (const TaxiRouteStep &step : aircraft.plan->steps)
				{
					if (other.plan->FindStep(step.edge, !step.forward, 0) != NO_STEP)
					{
						Wait(aircraft, TrafficWait::Oncoming, other.id);
						return false;
					}
				}
			}
			return true;
		}

		/** @brief Sends a parked aircraft on its way when it is ready and nobody is in it. */
		void TryLeave(TrafficAircraft &aircraft)
		{
			if (run.m_Step < aircraft.nextStep)
				return;
			++aircraft.waitedSteps;
			if ((run.m_Step + aircraft.id) % STEPS != 0)
				return;
			if ((!aircraft.plan || aircraft.waitedSteps == STEPS || aircraft.waitedSteps % PATIENCE < STEPS) && !FindPlan(aircraft, true))
				return Wait(aircraft, TrafficWait::Route);
			if (!IsWayOutClear(aircraft) || !LetsArrivalsIn(aircraft))
				return;
			if (const TrafficAircraft *holder = GetHolder(aircraft, aircraft.plan->startNode))
				return Wait(aircraft, TrafficWait::Aircraft, holder->id);
			aircraft.phase = TrafficPhase::Pushback;
			aircraft.claimed = 0;
			if (!Claim(aircraft))
			{
				aircraft.phase = TrafficPhase::Parked;
				return;
			}
			aircraft.waitedSteps = 0;
			aircraft.speed = 0;
			Wait(aircraft, TrafficWait::None);
			aircraft.phase = aircraft.plan->pushback.IsEmpty() ? TrafficPhase::TaxiOut : TrafficPhase::Pushback;
			if (aircraft.phase == TrafficPhase::TaxiOut)
				aircraft.holdsRampStart = false;
		}

		/** @brief Breaks an approach off: straight on over the runway and back to waiting. */
		void GoAround(TrafficAircraft &aircraft)
		{
			const TrafficPath &path = aircraft.plan->path;
			const TrafficPoint here = path.At(aircraft.along);
			const Point2 start = ToMeters(path.At(0)), down = ToMeters(path.At(aircraft.plan->touchdown));
			const Point2 ahead = DirectionOf(start, down).value_or(Point2{ 0.0, -1.0 });
			TrafficPlan plan;
			// The point behind keeps its heading
			TrafficPoint behind = GetPointBehind(path, aircraft.along - 50 * METER);
			behind.height = std::max(behind.height, here.height);
			plan.path = TrafficPath({ behind, here, ToMillimeters(Along(down, ahead, GO_AROUND_LENGTH), static_cast<double>(here.height) / 1000.0 + 250.0) });
			SetPlan(aircraft, std::make_shared<TrafficPlan>(std::move(plan)));
			aircraft.along = aircraft.previousAlong = aircraft.plan->path.GetAlongs()[1];
			aircraft.phase = TrafficPhase::GoAround;
			Wait(aircraft, TrafficWait::None);
			++run.m_Counts.goArounds;
		}

		// ---- An airport that was edited ----

		/** @brief What an airport's runways, nodes and lines are numbered at another one: TAXI_NONE for those that aren't there or changed. */
		struct Renumbering
		{
			std::vector<uint32_t> runways;		// By name
			std::vector<bool> sameRunway;		// In the same place too
			std::vector<uint32_t> nodes;
			std::vector<uint32_t> edges;
			bool sameLines = false;				// Nothing added either

			Renumbering(const Field &from, const Field &to)
			{
				const std::vector<TaxiGraphRunway> &before = from.graph.GetRunways(), &after = to.graph.GetRunways();
				for (const TaxiGraphRunway &runway : before)
				{
					const auto found = std::find_if(after.begin(), after.end(), [&](const TaxiGraphRunway &other) { return other.ends[0] == runway.ends[0] && other.ends[1] == runway.ends[1]; });
					runways.push_back(found != after.end() ? static_cast<uint32_t>(found - after.begin()) : TAXI_NONE);
					sameRunway.push_back(found != after.end() && found->width == runway.width && IsSamePlace(found->axis.ends[0], runway.axis.ends[0]) && IsSamePlace(found->axis.ends[1], runway.axis.ends[1]));
				}

				std::map<std::pair<int64_t, int64_t>, uint32_t> places;
				const auto keyOf = [](const TaxiGraphNode &node) { return std::pair(Millimeters(node.position.x), Millimeters(node.position.z)); };
				for (uint32_t i = 0; i < to.graph.GetNodes().size(); ++i)
					places.emplace(keyOf(to.graph.GetNodes()[i]), i);
				for (const TaxiGraphNode &node : from.graph.GetNodes())
				{
					const auto found = places.find(keyOf(node));
					nodes.push_back(found != places.end() ? found->second : TAXI_NONE);
				}

				sameLines = from.graph.GetEdges().size() == to.graph.GetEdges().size();
				for (uint32_t i = 0; i < from.graph.GetEdges().size(); ++i)
				{
					const TaxiGraphEdge &edge = from.graph.GetEdges()[i];
					uint32_t same = TAXI_NONE;
					if (nodes[edge.from] != TAXI_NONE && nodes[edge.to] != TAXI_NONE)
					{
						for (const uint32_t index : to.graph.GetNodes()[nodes[edge.from]].edges)
						{
							const TaxiGraphEdge &other = to.graph.GetEdges()[index];
							if (other.from == nodes[edge.from] && other.to == nodes[edge.to] && other.oneWay == edge.oneWay && other.runway == edge.runway && other.widthClass == edge.widthClass && AreSame(from.guarded[i], to.guarded[index]))
								same = std::min(same, index);
						}
					}
					edges.push_back(same);
					sameLines = sameLines && same != TAXI_NONE;
				}
			}

			/** @brief A number at the other airport; one that was TAXI_NONE already stays that. */
			static uint32_t Get(const std::vector<uint32_t> &numbers, const uint32_t index) { return index < numbers.size() ? numbers[index] : TAXI_NONE; }

			static bool IsSamePlace(const Point2 &a, const Point2 &b) { return LengthOf({ a.x - b.x, a.z - b.z }) < 0.01; }

			/** @brief True when two lists name the same runways, all of them where they were. */
			[[nodiscard]] bool AreSame(const std::vector<uint32_t> &before, const std::vector<uint32_t> &after) const
			{
				return before.size() == after.size() && std::all_of(before.begin(), before.end(), [&](const uint32_t runway) { return sameRunway[runway] && std::find(after.begin(), after.end(), runways[runway]) != after.end(); });
			}
		};

		/** @brief Where an aircraft on the ground is on its way, and the lines around it. */
		static OnTheWay GetOnTheWay(const TaxiGraph &graph, const TrafficAircraft &aircraft)
		{
			OnTheWay way;
			const auto [path, along] = PlaceOf(aircraft, aircraft.along);
			const int64_t back = along - Millimeters(DataOf(aircraft.type).shape.wheelbase) - 3 * METER;
			way.behind.push_back({ ToMeters(GetPointBehind(*path, back)) });
			for (size_t i = 0; i < path->GetPoints().size() && path->GetAlongs()[i] < along; ++i)
			{
				if (path->GetAlongs()[i] > back)
					way.behind.push_back({ ToMeters(path->GetPoints()[i]) });
			}
			const Point2 here = ToMeters(path->At(along));
			way.behind.push_back({ here });

			const auto [tail, nose] = GetLine(aircraft, *path, along);
			const Point2 heading = DirectionOf(tail, nose).value_or(Point2{ 0.0, -1.0 });
			for (const TaxiLocation &place : graph.FindWithin(here, 150.0, aircraft.type.widthClass, true))
			{
				if (way.lines.size() >= 24)
					break;
				const TaxiGraphEdge &edge = graph.GetEdges()[place.edge];
				const Point2 direction = DirectionOf(graph.GetNodes()[edge.from].position, graph.GetNodes()[edge.to].position).value_or(heading);
				const double facing = direction.x * heading.x + direction.z * heading.z;
				way.lines.push_back({ place, TaxiLeave::Forward, place.distance + 20.0 * (1.0 - facing) });
				way.lines.push_back({ place, TaxiLeave::Backward, place.distance + 20.0 * (1.0 + facing) });
			}
			std::stable_sort(way.lines.begin(), way.lines.end(), [](const OnTheWay::Line &a, const OnTheWay::Line &b) { return Millimeters(a.distance) < Millimeters(b.distance); });
			return way;
		}

		/** @brief A plan that keeps an aircraft on its path without a route: it is on a runway, in the air or nearly parked. */
		static void KeepPath(TrafficAircraft &aircraft)
		{
			TrafficPlan plan = *aircraft.plan;
			plan.runway = plan.startNode = TAXI_NONE;
			plan.steps.clear();
			plan.stepEnds.clear();
			plan.nodes.clear();
			plan.stepOf.clear();
			plan.passes.clear();
			aircraft.plan = std::make_shared<const TrafficPlan>(std::move(plan));
			aircraft.claimed = aircraft.reserved = aircraft.passed = aircraft.nextRunway = 0;
		}

		/** @brief Numbers an aircraft's plan as the airport is now. False when some of its way isn't there any more. */
		bool Renumber(TrafficAircraft &aircraft, const Field &before, const Renumbering &to) const
		{
			TrafficPlan plan = *aircraft.plan;
			if (plan.stranded || (plan.runway != TAXI_NONE && !to.sameRunway[plan.runway]))
				return false;
			if (plan.runway != TAXI_NONE)
			{
				if (aircraft.departing)
				{
					// A flow that doesn't take off there any more sends it elsewhere
					const std::vector<const Field::RunwayEnd *> ends = PickEnds(aircraft, true);
					if (aircraft.nextRunway < plan.passes.size() && std::none_of(ends.begin(), ends.end(), [&](const Field::RunwayEnd *end) { return end->name == aircraft.runway; }))
						return false;
				}
				else if (const Field::RunwayEnd *was = before.FindEnd(aircraft.runway), *is = field.FindEnd(aircraft.runway); aircraft.phase == TrafficPhase::Approach && (!was || !is || was->displaced != is->displaced))
					return false;
				plan.runway = to.runways[plan.runway];
			}
			for (uint32_t i = 0; i < plan.steps.size(); ++i)
			{
				TaxiRouteStep &step = plan.steps[i];
				step.edge = Renumbering::Get(to.edges, step.edge);
				if (i >= aircraft.passed && step.edge == TAXI_NONE)
					return false;
				plan.nodes[i] = Renumbering::Get(to.nodes, plan.nodes[i]);
			}
			for (TrafficPlan::Pass &pass : plan.passes)
			{
				for (uint32_t &runway : pass.runways)
					runway = Renumbering::Get(to.runways, runway);
			}
			plan.startNode = Renumbering::Get(to.nodes, plan.startNode);
			plan.stepOf.clear();
			for (uint32_t i = 0; i < plan.steps.size(); ++i)
			{
				if (plan.steps[i].edge != TAXI_NONE)
					plan.stepOf.emplace_back(plan.steps[i].edge, i);
			}
			std::sort(plan.stepOf.begin(), plan.stepOf.end());
			aircraft.plan = std::make_shared<const TrafficPlan>(std::move(plan));
			return true;
		}

		/** @brief True when the airport as it is now has a shorter way for an aircraft than the one before. */
		[[nodiscard]] bool HasShorterWay(const TrafficAircraft &aircraft, const Field &before, const Point2 &oldRampStart) const
		{
			if (aircraft.phase != TrafficPhase::TaxiIn && aircraft.phase != TrafficPhase::TaxiOut && aircraft.phase != TrafficPhase::EngineStart)
				return false;
			const auto getLength = [&](const Field &at, const Point2 &rampStart)
			{
				RampRouteRequest request;
				request.ramp = rampStart;
				request.runway = aircraft.runway;
				request.departure = aircraft.departing;
				request.widthClass = aircraft.type.widthClass;
				const OnTheWay way = GetOnTheWay(at.graph, aircraft);
				const TaxiRoute route = FindRoute(at.graph, request, &way);
				return route.found ? route.length : 1e9;
			};
			return getLength(field, aircraft.rampStart >= 0 ? field.rampStarts[static_cast<size_t>(aircraft.rampStart)].position : Point2{}) + 10.0 < getLength(before, oldRampStart);
		}

		/** @brief Holds an aircraft's lines and nodes from its tail to where it can stop, whoever else does. */
		static void HoldPlace(TrafficAircraft &aircraft)
		{
			const TrafficPlan &plan = *aircraft.plan;
			const int64_t end = aircraft.along + NoseOf(aircraft) + aircraft.speed * aircraft.speed / (2 * TAXI_BRAKES);
			while (aircraft.claimed < plan.steps.size() && plan.StartOf(aircraft.claimed) <= end)
				++aircraft.claimed;
			while (aircraft.reserved < plan.steps.size() && plan.stepEnds[aircraft.reserved] <= end)
				++aircraft.reserved;
		}

		/** @brief Gives an aircraft on the ground a way on from where it is. False without one. */
		bool FindWayOn(TrafficAircraft &aircraft)
		{
			const OnTheWay way = GetOnTheWay(field.graph, aircraft);
			std::shared_ptr<const TrafficPlan> plan;
			if (!aircraft.departing)
				plan = aircraft.rampStart >= 0 ? PlanWayIn(aircraft, way) : nullptr;
			else
			{
				for (const Field::RunwayEnd *end : PickEnds(aircraft, true))
				{
					plan = PlanDeparture(aircraft, *end, &way);
					if (plan)
					{
						aircraft.runway = end->name;
						break;
					}
				}
			}
			if (!plan)
				return false;

			// Runways it is on, or in the zone of, stay with it until it has left them
			std::vector<RunwayClearance> clearances;
			const auto keep = [&](const uint32_t runway, const bool crossing, const int64_t until)
			{
				const auto found = std::find_if(clearances.begin(), clearances.end(), [&](const RunwayClearance &clearance) { return clearance.runway == runway; });
				if (found != clearances.end())
					found->until = std::max(found->until, until);
				else if (until > plan->start)
					clearances.push_back({ runway, crossing, until });
			};
			for (const RunwayClearance &clearance : aircraft.clearances)
			{
				const TaxiGraphRunway &runway = field.graph.GetRunways()[clearance.runway];
				keep(clearance.runway, clearance.crossing, FindBeside(plan->path, runway.axis, runway.width / 2.0 + 5.0, plan->start, false));
			}
			for (const uint32_t runway : plan->taxiStart == 0 ? field.guarded[plan->steps.front().edge] : std::vector<uint32_t>())
				keep(runway, true, plan->stepEnds[GetProtectedEnd(plan->steps, 0, { runway }) - 1]);

			const int64_t moved = aircraft.phase == TrafficPhase::Pushback ? 0 : aircraft.along - aircraft.previousAlong;
			if (aircraft.phase == TrafficPhase::Pushback)
			{
				// The tug lets go right there
				aircraft.phase = TrafficPhase::EngineStart;
				aircraft.nextStep = run.m_Step + ENGINE_START;
				aircraft.speed = 0;
				aircraft.holdsRampStart = false;
			}
			SetPlan(aircraft, std::move(plan));
			aircraft.along = aircraft.plan->start;
			aircraft.previousAlong = aircraft.along - moved;
			aircraft.clearances = std::move(clearances);
			HoldPlace(aircraft);
			return true;
		}

		/** @brief Has an aircraft on the ground stop, and wait there for a way on. */
		void Strand(TrafficAircraft &aircraft) const
		{
			const OnTheWay way = GetOnTheWay(field.graph, aircraft);
			const bool pushed = aircraft.phase == TrafficPhase::Pushback;
			if (pushed || aircraft.phase == TrafficPhase::EngineStart)
			{
				aircraft.speed = 0;
				aircraft.holdsRampStart = false;
			}
			const int64_t moved = pushed ? 0 : aircraft.along - aircraft.previousAlong;
			const Point2 here = way.behind.back().position;
			const Point2 ahead = DirectionOf(way.behind[way.behind.size() - 2].position, here).value_or(Point2{ 0.0, -1.0 });
			std::vector<PathCorner> corners = way.behind;
			corners.push_back({ Along(here, ahead, 1.0 + static_cast<double>(aircraft.speed * aircraft.speed) / (2000.0 * HARD_BRAKES)) });
			RoundedPath rounded = RoundCorners(corners);
			TrafficPlan plan;
			plan.path = std::move(rounded.path);
			plan.start = rounded.corners[way.behind.size() - 1];
			plan.stranded = true;
			std::vector<RunwayClearance> clearances = std::move(aircraft.clearances);
			SetPlan(aircraft, Finish(std::move(plan), aircraft.type));
			aircraft.along = aircraft.plan->start;
			aircraft.previousAlong = aircraft.along - moved;
			aircraft.clearances = std::move(clearances);
			for (RunwayClearance &clearance : aircraft.clearances)
				clearance.until = NO_LIMIT;
			aircraft.phase = aircraft.departing ? TrafficPhase::TaxiOut : TrafficPhase::TaxiIn;
			Wait(aircraft, TrafficWait::Route);
		}

		/** @brief Moves a stranded aircraft on: it stops, and looks for a way every second. */
		void AdvanceStranded(TrafficAircraft &aircraft)
		{
			if (aircraft.speed > 0)
			{
				Move(aircraft, ROLLOUT_SPEED, LookAhead(aircraft), TAXI_ACCELERATION, HARD_BRAKES);
				if (aircraft.along >= aircraft.plan->path.GetLength())
					aircraft.speed = 0;
			}
			++aircraft.waitedSteps;
			Wait(aircraft, TrafficWait::Route);
			if (aircraft.speed != 0 || (run.m_Step + aircraft.id) % STEPS != 0)
				return;
			if (!aircraft.departing && aircraft.rampStart < 0 && !FindRampStart(aircraft))
				return Wait(aircraft, TrafficWait::RampStart);
			if (FindWayOn(aircraft))
			{
				Wait(aircraft, TrafficWait::None);
				aircraft.waitedSteps = 0;
			}
		}

		/** @brief Plans the rest of an approach or a landing again, on the same line down to the runway. False when that isn't there. */
		bool FindLandingAgain(TrafficAircraft &aircraft)
		{
			const Field::RunwayEnd *end = field.FindEnd(aircraft.runway);
			if (!end || (aircraft.rampStart < 0 && !FindRampStart(aircraft)))
				return false;
			const TrafficPoint here = aircraft.plan->path.At(aircraft.along);
			const int64_t along = aircraft.along, previous = aircraft.previousAlong;
			const double braking = static_cast<double>(aircraft.speed * aircraft.speed) / (2.0e6 * 1.8);
			const double rollout = aircraft.phase == TrafficPhase::Landing ? static_cast<double>(along) / 1000.0 - FINAL_LENGTH + end->displaced + braking + 50.0 : 0.0;
			std::shared_ptr<const TrafficPlan> plan = PlanArrival(aircraft, *end, rollout);
			if (!plan || plan->turnOff < along)
				return false;
			const TrafficPoint there = plan->path.At(along);
			if (std::abs(there.x - here.x) > METER || std::abs(there.z - here.z) > METER || std::abs(there.height - here.height) > METER)
				return false;
			const bool cleared = !aircraft.clearances.empty();
			SetPlan(aircraft, std::move(plan));
			aircraft.along = along;
			aircraft.previousAlong = previous;
			if (!HoldTo(aircraft, aircraft.plan->runwayLeft + TailOf(aircraft), cleared))
			{
				if (aircraft.phase == TrafficPhase::Approach)
					return false;
				HoldPlace(aircraft);
			}
			if (cleared)
				aircraft.clearances.push_back({ aircraft.plan->runway, false, aircraft.plan->runwayLeft });
			return true;
		}

		/** @brief Goes on where the run was at the airport before it was edited. */
		void CarryOver(const Field &before)
		{
			const Renumbering to(before, field);
			const auto carryRunways = [&](std::vector<uint64_t> &steps)
			{
				std::vector<uint64_t> carried(field.graph.GetRunways().size(), 0);
				for (size_t i = 0; i < steps.size(); ++i)
				{
					if (to.runways[i] != TAXI_NONE)
						carried[to.runways[i]] = steps[i];
				}
				steps = std::move(carried);
			};
			carryRunways(run.m_LastTakeoff);
			carryRunways(run.m_RunwayFree);
			carryRunways(run.m_LastApproach);

			// Parked aircraft stay with their ramp start, and go with one that is gone or doesn't take them any more
			std::vector<Point2> oldRampStarts;
			for (const TrafficAircraft &aircraft : run.m_Aircraft)
				oldRampStarts.push_back(aircraft.rampStart >= 0 ? before.rampStarts[static_cast<size_t>(aircraft.rampStart)].position : Point2{});
			CarryRampStarts(before);
			for (size_t i = 0; i < run.m_Aircraft.size();)
			{
				TrafficAircraft &aircraft = run.m_Aircraft[i];
				if (aircraft.phase != TrafficPhase::Parked || aircraft.rampStart >= 0)
				{
					++i;
					continue;
				}
				run.m_Aircraft.erase(run.m_Aircraft.begin() + static_cast<std::ptrdiff_t>(i));
				bodies.erase(bodies.begin() + static_cast<std::ptrdiff_t>(i));
				oldRampStarts.erase(oldRampStarts.begin() + static_cast<std::ptrdiff_t>(i));
			}

			// Whoever's way is still there keeps it; the others are planned around them
			std::vector<size_t> lost;
			for (size_t i = 0; i < run.m_Aircraft.size(); ++i)
			{
				TrafficAircraft &aircraft = run.m_Aircraft[i];
				aircraft.waitRunway = Renumbering::Get(to.runways, aircraft.waitRunway);
				for (RunwayClearance &clearance : aircraft.clearances)
					clearance.runway = to.runways[clearance.runway];
				std::erase_if(aircraft.clearances, [](const RunwayClearance &clearance) { return clearance.runway == TAXI_NONE; });
				if (aircraft.phase == TrafficPhase::Parked || aircraft.phase == TrafficPhase::Holding)
				{
					SetPlan(aircraft, nullptr);		// It finds one when it goes
					if (aircraft.phase == TrafficPhase::Parked && aircraft.nextStep == NEVER)
						aircraft.nextStep = run.m_Step;		// There may be a way out now
					continue;
				}
				if (aircraft.phase == TrafficPhase::Takeoff || aircraft.phase == TrafficPhase::Climb || aircraft.phase == TrafficPhase::GoAround)
				{
					KeepPath(aircraft);
					continue;
				}
				const bool arriving = !aircraft.departing;
				const bool sameRampStart = !arriving || (aircraft.rampStart >= 0 && Renumbering::IsSamePlace(oldRampStarts[i], field.rampStarts[static_cast<size_t>(aircraft.rampStart)].position));
				if (sameRampStart && Renumber(aircraft, before, to) && (to.sameLines || !HasShorterWay(aircraft, before, oldRampStarts[i])))
					continue;
				const TrafficPlan &plan = *aircraft.plan;
				const bool entering = aircraft.phase == TrafficPhase::LineUp || (aircraft.phase == TrafficPhase::TaxiOut && !plan.passes.empty() && aircraft.nextRunway == plan.passes.size());
				const bool parking = aircraft.phase == TrafficPhase::TaxiIn && sameRampStart && !plan.stepEnds.empty() && aircraft.along >= plan.stepEnds.back();
				KeepPath(aircraft);
				if (entering)
					aircraft.phase = TrafficPhase::LineUp;
				else if (!parking)
					lost.push_back(i);
			}
			for (const size_t i : lost)
			{
				TrafficAircraft &aircraft = run.m_Aircraft[i];
				if (aircraft.phase == TrafficPhase::Approach || aircraft.phase == TrafficPhase::Landing)
				{
					if (FindLandingAgain(aircraft))
						continue;
					if (aircraft.phase == TrafficPhase::Approach)
						GoAround(aircraft);
					else
						Strand(aircraft);
				}
				else if ((!aircraft.departing && aircraft.rampStart < 0 && !FindRampStart(aircraft)) || !FindWayOn(aircraft))
					Strand(aircraft);
			}
		}

		/** @brief Numbers the ramp starts of aircraft as the airport is now, -1 for one that is gone or doesn't take its aircraft any more. */
		void CarryRampStarts(const Field &before)
		{
			std::vector<bool> taken(field.rampStarts.size(), false);
			std::vector<int> found(run.m_Aircraft.size(), -1);
			// By name and place, then by one of them
			for (int pass = 0; pass < 3; ++pass)
			{
				for (size_t i = 0; i < run.m_Aircraft.size(); ++i)
				{
					if (found[i] >= 0 || run.m_Aircraft[i].rampStart < 0)
						continue;
					const Field::RampStart &was = before.rampStarts[static_cast<size_t>(run.m_Aircraft[i].rampStart)];
					for (size_t j = 0; j < field.rampStarts.size() && found[i] < 0; ++j)
					{
						const Field::RampStart &is = field.rampStarts[j];
						const bool samePlace = Renumbering::IsSamePlace(was.position, is.position), sameName = was.name == is.name;
						if ((pass == 0 ? samePlace && sameName : pass == 1 ? samePlace : sameName) && !(taken[j] && run.m_Aircraft[i].holdsRampStart))
							found[i] = static_cast<int>(j);
					}
					if (found[i] >= 0 && run.m_Aircraft[i].holdsRampStart)
						taken[static_cast<size_t>(found[i])] = true;
				}
			}
			for (size_t i = 0; i < run.m_Aircraft.size(); ++i)
			{
				TrafficAircraft &aircraft = run.m_Aircraft[i];
				bool stays = found[i] >= 0;
				if (stays && !aircraft.departing)
				{
					const Field::RampStart &ramp = field.rampStarts[static_cast<size_t>(found[i])];
					const RampChoice choice = field.GetChoice(ramp, aircraft.airline);
					stays = Field::Takes(ramp, aircraft) && choice <= aircraft.choice;
					aircraft.choice = std::min(aircraft.choice, choice);
				}
				aircraft.rampStart = stays ? found[i] : -1;
				aircraft.holdsRampStart = aircraft.holdsRampStart && stays;
			}
		}

		// ---- One step ----

		/** @brief Moves an aircraft on. False when it is gone. */
		bool Advance(TrafficAircraft &aircraft)
		{
			aircraft.previousAlong = aircraft.along;
			if (aircraft.plan && aircraft.plan->stranded)
			{
				AdvanceStranded(aircraft);
				return true;
			}
			switch (aircraft.phase)
			{
				case TrafficPhase::Holding:
					TryApproach(aircraft);
					return true;
				case TrafficPhase::Parked:
					if (aircraft.departing)
						TryLeave(aircraft);
					return true;
				case TrafficPhase::Approach:
				{
					const int64_t left = GetStepsToLanding(aircraft);
					if (aircraft.clearances.empty() && left <= LANDING_CLEARANCE)
					{
						if (IsRunwayFree(aircraft, aircraft.plan->runway, false, left) && HoldTo(aircraft, aircraft.plan->runwayLeft + TailOf(aircraft), true))
						{
							aircraft.clearances.push_back({ aircraft.plan->runway, false, aircraft.plan->runwayLeft });
							Wait(aircraft, TrafficWait::None);
						}
						else if (left <= GO_AROUND)
						{
							GoAround(aircraft);
							return true;
						}
					}
					aircraft.along += aircraft.speed / STEPS;
					if (aircraft.along >= aircraft.plan->touchdown)
						aircraft.phase = TrafficPhase::Landing;
					break;
				}
				case TrafficPhase::Landing:
				case TrafficPhase::TaxiIn:
				{
					const bool landing = aircraft.phase == TrafficPhase::Landing;
					Move(aircraft, landing ? ROLLOUT_SPEED : TAXI_SPEED, LookAhead(aircraft), TAXI_ACCELERATION, landing ? aircraft.plan->brakes : HARD_BRAKES);
					if (landing && aircraft.along >= aircraft.plan->turnOff)
						aircraft.phase = TrafficPhase::TaxiIn;
					if (aircraft.along >= aircraft.plan->path.GetLength())
					{
						aircraft.phase = TrafficPhase::Parked;
						aircraft.plan = nullptr;
						aircraft.along = aircraft.previousAlong = aircraft.speed = 0;
						aircraft.claimed = aircraft.reserved = aircraft.passed = aircraft.nextRunway = 0;
						aircraft.clearances.clear();
						aircraft.nextStep = run.m_Step + TURNAROUND;
						Wait(aircraft, TrafficWait::None);
						CountArrival(aircraft);
					}
					break;
				}
				case TrafficPhase::Pushback:
				{
					const int64_t left = aircraft.plan->pushback.GetLength() - aircraft.along;
					aircraft.speed = std::min({ aircraft.speed + 100, PUSHBACK_SPEED, std::max<int64_t>(IntegerSqrt(2 * 200 * left), 40) });
					aircraft.along += std::min(aircraft.speed / STEPS, left);
					if (aircraft.along >= aircraft.plan->pushback.GetLength())
					{
						aircraft.phase = TrafficPhase::EngineStart;
						aircraft.along = aircraft.previousAlong = aircraft.speed = 0;
						aircraft.nextStep = run.m_Step + ENGINE_START;
						aircraft.holdsRampStart = false;
					}
					break;
				}
				case TrafficPhase::EngineStart:
					if (run.m_Step >= aircraft.nextStep)
						aircraft.phase = TrafficPhase::TaxiOut;
					break;
				case TrafficPhase::TaxiOut:
				case TrafficPhase::LineUp:
				{
					Move(aircraft, TAXI_SPEED, std::min(LookAhead(aircraft), aircraft.plan->rollStart), TAXI_ACCELERATION, HARD_BRAKES);
					if (aircraft.phase == TrafficPhase::TaxiOut && aircraft.nextRunway == aircraft.plan->passes.size() && aircraft.along + NoseOf(aircraft) >= aircraft.plan->passes.back().hold)
						aircraft.phase = TrafficPhase::LineUp;
					if (aircraft.along < aircraft.plan->rollStart)
						aircraft.nextStep = run.m_Step + LINED_UP;
					else if (run.m_Step >= aircraft.nextStep)
						aircraft.phase = TrafficPhase::Takeoff;
					break;
				}
				case TrafficPhase::Takeoff:
				case TrafficPhase::Climb:
				case TrafficPhase::GoAround:
				{
					Accelerate(aircraft);
					if (aircraft.phase == TrafficPhase::Takeoff && aircraft.along > aircraft.plan->liftoff)
						aircraft.phase = TrafficPhase::Climb;
					std::erase_if(aircraft.clearances, [&](const RunwayClearance &clearance) { return aircraft.along - TailOf(aircraft) > clearance.until; });
					if (aircraft.along < aircraft.plan->path.GetLength())
						break;
					if (aircraft.phase == TrafficPhase::GoAround)
					{
						aircraft.phase = TrafficPhase::Holding;
						aircraft.plan = nullptr;
						aircraft.nextStep = run.m_Step + 120 * STEPS;
						break;
					}
					++run.m_Counts.departed;
					if (!aircraft.airline.empty())
						++CountsOf(aircraft.airline).departed;
					return false;
				}
			}
			if (aircraft.speed == 0 && aircraft.wait != TrafficWait::None)
				++aircraft.waitedSteps;
			else
				aircraft.waitedSteps = 0;
			return true;
		}

		void Spawn()
		{
			const auto next = [&](const int perHour)
			{
				const uint64_t interval = 3600 * STEPS / static_cast<uint64_t>(perHour);
				return run.m_Step + interval / 2 + Random(interval);
			};
			if (run.m_Scenario.departuresPerHour > 0 && run.m_Step >= run.m_NextDeparture)
			{
				run.m_NextDeparture = next(run.m_Scenario.departuresPerHour);
				SpawnDeparture();
			}
			if (run.m_Scenario.arrivalsPerHour > 0 && run.m_Step >= run.m_NextArrival)
			{
				run.m_NextArrival = next(run.m_Scenario.arrivalsPerHour);
				SpawnArrival();
			}
		}

		void Step()
		{
			Spawn();
			for (size_t i = 0; i < run.m_Aircraft.size();)
			{
				if (Advance(run.m_Aircraft[i]))
				{
					bodies[i] = GetBody(run.m_Aircraft[i]);
					++i;
					continue;
				}
				run.m_Aircraft.erase(run.m_Aircraft.begin() + static_cast<std::ptrdiff_t>(i));
				bodies.erase(bodies.begin() + static_cast<std::ptrdiff_t>(i));
			}
		}
	};

	// -------------------------------------------------------

	const Msg &GetAircraftKindName(const AircraftKind kind)
	{
		static constexpr Msg NAMES[] = { TrNoop("Heavy"), TrNoop("Jet"), TrNoop("Turboprop"), TrNoop("Prop"), TrNoop("Fighter") };
		return NAMES[static_cast<size_t>(kind)];
	}

	const Msg &GetTrafficPhaseName(const TrafficPhase phase)
	{
		static constexpr Msg NAMES[] =		// In TrafficPhase's order
		{
			TrNoop("Waiting to come in"),
			TrNoop("On final approach"),
			TrNoop("Landing"),
			TrNoop("Taxiing in"),
			TrNoop("Parked"),
			TrNoop("Pushing back"),
			TrNoop("Starting engines"),
			TrNoop("Taxiing out"),
			TrNoop("Lining up"),
			TrNoop("Taking off"),
			TrNoop("Climbing out"),
			TrNoop("Going around"),
		};
		return NAMES[static_cast<size_t>(phase)];
	}

	const std::vector<AircraftType> &GetTrafficAircraftTypes()
	{
		static const std::vector<AircraftType> TYPE_LIST = []
		{
			std::vector<AircraftType> types;
			for (const TypeData &data : TYPES)
				types.push_back(data.type);
			return types;
		}();
		return TYPE_LIST;
	}

	AircraftShape GetAircraftShape(const AircraftType &type)
	{
		return DataOf(type).shape;
	}

	bool TakesAircraft(const AptStartup &startup, const AircraftType &type)
	{
		return GetWidthClassOf(startup) >= type.widthClass && HasWord(startup.aircraftTypes, TYPE_WORDS[static_cast<int>(type.kind)]);
	}

	std::vector<std::string> GetAircraftObjects(const AircraftType &type, const std::string_view operation, const std::string_view airline)
	{
		static constexpr const char *KINDS[AIRCRAFT_KIND_COUNT] = { "heavy", "jet", "turboprop", "prop", "fighter" };
		const std::string file = std::string("/") + KINDS[static_cast<int>(type.kind)] + "_" + static_cast<char>(GetWidthClassLetter(type.widthClass) - 'A' + 'a');
		const std::string_view own = operation == "airline" ? "airliners" : operation == "cargo" || operation == "general_aviation" || operation == "military" ? operation :
			type.kind == AircraftKind::Fighter ? "military" : type.widthClass <= 1 ? "general_aviation" : "airliners";
		std::vector<std::string> objects;
		const auto add = [&](const std::string &name)
		{
			for (const std::string_view folder : { own, std::string_view("airliners"), std::string_view("general_aviation"), std::string_view("cargo"), std::string_view("military") })
			{
				if (std::string object = "lib/airport/aircraft/" + std::string(folder) + name + ".obj"; std::find(objects.begin(), objects.end(), object) == objects.end())
					objects.push_back(std::move(object));
			}
		};
		if (!airline.empty())
			add(file + "_" + std::string(airline));
		add(file);
		return objects;
	}

	// -------------------------------------------------------

	TrafficSimulation::TrafficSimulation(const AptAirport &airport, const GeoProjection &projection, const TrafficScenario &scenario) :
		m_Field(std::make_shared<const Field>(airport, projection, scenario)), m_Scenario(scenario), m_Random(scenario.seed)
	{
		m_LastTakeoff.assign(m_Field->graph.GetRunways().size(), 0);
		m_RunwayFree = m_LastApproach = m_LastTakeoff;
		Mover mover(*this);
		mover.Populate();
		// Something to see soon: the first ones come within a third of the usual time
		if (scenario.arrivalsPerHour > 0)
			m_NextArrival = mover.Random(3600 * STEPS / static_cast<uint64_t>(scenario.arrivalsPerHour) / 3);
		if (scenario.departuresPerHour > 0)
			m_NextDeparture = mover.Random(3600 * STEPS / static_cast<uint64_t>(scenario.departuresPerHour) / 3);
	}

	void TrafficSimulation::Step()
	{
		++m_Step;
		if (CanRun())
			Mover(*this).Step();
	}

	bool TrafficSimulation::CanRun() const
	{
		return m_Field && !m_Field->ends.empty() && (m_Scenario.arrivalsPerHour > 0 || m_Scenario.departuresPerHour > 0) &&
			std::any_of(m_Field->rampStarts.begin(), m_Field->rampStarts.end(), [&](const Field::RampStart &ramp) { return !m_Field->GetComing(ramp, m_Scenario.arrivalsPerHour <= 0).empty(); });
	}

	std::vector<AircraftUse> TrafficSimulation::GetPossibleAircraft() const
	{
		std::vector<AircraftUse> uses;
		if (!CanRun())
			return uses;
		for (const Field::RampStart &ramp : m_Field->rampStarts)
		{
			for (const int index : m_Field->GetComing(ramp, false))
			{
				const Field::Airline *airline = index >= 0 ? &m_Field->airlines[static_cast<size_t>(index)] : nullptr;
				for (size_t i = 0; i < std::size(TYPES); ++i)
				{
					const AircraftType &type = TYPES[i].type;
					const bool flown = airline && airline->hasFleet ? airline->fleet[i] > 0 : std::find(ramp.types.begin(), ramp.types.end(), type) != ramp.types.end();
					AircraftUse use{ type, ramp.operation, airline ? airline->code : std::string() };
					if (flown && m_Scenario.sizeShares[type.widthClass] > 0 && std::find(uses.begin(), uses.end(), use) == uses.end())
						uses.push_back(std::move(use));
				}
			}
		}
		return uses;
	}

	std::string GetCallsign(const std::string_view airline, const uint32_t id)
	{
		if (airline.empty())
			return {};
		return CapitalizeAirline(airline) + std::to_string(100 + id * 7ull % 8900);		// Each of the first 8,900 aircraft has another number
	}

	std::vector<TrafficAirline> TrafficSimulation::GetAirlines() const
	{
		std::vector<TrafficAirline> airlines, before = m_Airlines;
		if (!m_Field)
			return airlines;
		std::vector<bool> held(m_Field->rampStarts.size(), false);
		for (const TrafficAircraft &aircraft : m_Aircraft)
		{
			if (aircraft.holdsRampStart && aircraft.rampStart >= 0)
				held[static_cast<size_t>(aircraft.rampStart)] = true;
		}
		const Field::Origins origins = m_Field->GetOrigins(nullptr, false);
		double all = 0.0;
		std::vector<double> shares(m_Field->airlines.size(), 0.0);
		for (const auto &[origin, weight] : origins.weights)
		{
			all += static_cast<double>(weight);
			if (origin < 0)
				shares[static_cast<size_t>(-1 - origin)] = static_cast<double>(weight);
		}
		for (const Field::Airline &listed : m_Field->airlines)
		{
			TrafficAirline &airline = airlines.emplace_back();
			if (const auto did = std::find_if(before.begin(), before.end(), [&](const TrafficAirline &other) { return other.code == listed.code; }); did != before.end())
			{
				airline = *did;
				before.erase(did);
			}
			airline.code = listed.code;
			airline.share = all > 0.0 ? shares[airlines.size() - 1] / all * 100.0 : 0.0;
			airline.rampStarts = static_cast<uint32_t>(listed.rampStarts.size());
			airline.occupied = static_cast<uint32_t>(std::count_if(listed.rampStarts.begin(), listed.rampStarts.end(), [&](const int ramp) { return held[static_cast<size_t>(ramp)]; }));
		}
		airlines.insert(airlines.end(), before.begin(), before.end());		// An edit took their last ramp start
		return airlines;
	}

	int TrafficSimulation::GetFlow() const
	{
		return m_Field ? m_Field->flow : NO_TRAFFIC_FLOW;
	}

	const TrafficAircraft *TrafficSimulation::Find(const uint32_t id) const
	{
		const auto found = std::lower_bound(m_Aircraft.begin(), m_Aircraft.end(), id, [](const TrafficAircraft &aircraft, const uint32_t other) { return aircraft.id < other; });
		return found != m_Aircraft.end() && found->id == id ? &*found : nullptr;
	}

	TrafficPose TrafficSimulation::GetPose(const TrafficAircraft &aircraft, const double part) const
	{
		TrafficPose pose;
		const int64_t now = aircraft.previousAlong + std::llround(static_cast<double>(aircraft.along - aircraft.previousAlong) * std::clamp(part, 0.0, 1.0));
		const auto [path, along] = Mover::PlaceOf(aircraft, now);
		if (aircraft.phase == TrafficPhase::Parked || !path)
		{
			if (m_Field && aircraft.rampStart >= 0 && aircraft.rampStart < static_cast<int>(m_Field->rampStarts.size()))
			{
				const Field::RampStart &ramp = m_Field->rampStarts[static_cast<size_t>(aircraft.rampStart)];
				pose.position = pose.heightFrom = ramp.position;
				pose.heading = ramp.heading;
			}
			return pose;
		}
		const TrafficPoint at = path->At(along);
		pose.position = pose.heightFrom = ToMeters(at);
		pose.height = static_cast<double>(at.height) / 1000.0;
		pose.heading = path->GetHeading(along, Millimeters(GetAircraftShape(aircraft.type).wheelbase));
		// Over the length of an aircraft, on the ground too: the nose comes up before it lifts off and goes down once it landed
		const int64_t before = path->At(along - 40 * METER).height, after = path->At(along + 40 * METER).height;
		if (after > before)
			pose.pitch = std::atan2(static_cast<double>(after - before), 80.0 * METER) * 57.29577951308232 + std::min(4.0, pose.height * 0.1);
		else if (before > 0)
			pose.pitch = 2.5 * std::min(1.0, static_cast<double>(before) / (2.0 * METER));	// An approach is flown nose up

		if (at.height > 0)
		{
			// The end of the ground ahead when it comes down, else behind
			const std::vector<TrafficPoint> &points = path->GetPoints();
			const auto next = points.begin() + static_cast<std::ptrdiff_t>(path->GetNextPoint(along));
			const auto onGround = [](const TrafficPoint &point) { return point.height == 0; };
			const auto ahead = std::find_if(next, points.end(), onGround);
			const auto behind = std::find_if(std::make_reverse_iterator(next), points.rend(), onGround);
			if (ahead != points.end() && (after <= before || behind == points.rend()))
				pose.heightFrom = ToMeters(*ahead);
			else if (behind != points.rend())
				pose.heightFrom = ToMeters(*behind);
		}
		return pose;
	}

	std::vector<Point2> TrafficSimulation::GetWayAhead(const TrafficAircraft &aircraft) const
	{
		std::vector<Point2> way;
		if (!aircraft.plan || aircraft.phase == TrafficPhase::Holding)
			return way;
		const auto add = [&](const TrafficPath &path, const int64_t from)
		{
			way.push_back(ToMeters(path.At(from)));
			for (size_t i = path.GetNextPoint(from); i < path.GetPoints().size(); ++i)
			{
				if (path.GetAlongs()[i] > from)
					way.push_back(ToMeters(path.GetPoints()[i]));
			}
		};
		const auto [path, along] = Mover::PlaceOf(aircraft, aircraft.along);
		if (path == &aircraft.plan->path)
			add(*path, along);
		else
		{
			// Backwards off the ramp start first
			way.push_back(ToMeters(path->At(along)));
			for (size_t i = path->GetPoints().size(); i-- > 0;)
			{
				if (path->GetAlongs()[i] < along)
					way.push_back(ToMeters(path->GetPoints()[i]));
			}
			add(aircraft.plan->path, 0);
		}
		return way;
	}

	void TrafficSimulation::ChangeAirport(const AptAirport &airport, const GeoProjection &projection)
	{
		Change(std::make_shared<const Field>(airport, projection, m_Scenario));
	}

	void TrafficSimulation::ChangeAirport(const TrafficSimulation &other)
	{
		if (!IsAtSameAirport(other) && other.m_Field)
			Change(other.m_Field);
	}

	void TrafficSimulation::Change(std::shared_ptr<const Field> field)
	{
		const std::shared_ptr<const Field> before = std::exchange(m_Field, std::move(field));
		if (before)
			Mover(*this).CarryOver(*before);
	}

	uint64_t TrafficSimulation::GetFingerprint() const
	{
		uint64_t hash = 0xCBF29CE484222325ull;		// FNV-1a
		const auto add = [&](const uint64_t value)
		{
			for (int shift = 0; shift < 64; shift += 8)
				hash = (hash ^ (value >> shift & 0xFF)) * 0x100000001B3ull;
		};
		add(m_Step);
		add(m_Random);
		for (const uint64_t step : m_RunwayFree)
			add(step);
		add(m_Counts.arrived);
		add(m_Counts.departed);
		add(m_Counts.goArounds);
		for (const TrafficAircraft &aircraft : m_Aircraft)
		{
			add(aircraft.id);
			add(static_cast<uint64_t>(aircraft.phase));
			add(static_cast<uint64_t>(aircraft.wait));
			add(aircraft.waitsFor);
			add(static_cast<uint64_t>(aircraft.rampStart));
			add(static_cast<uint64_t>(aircraft.along));
			add(static_cast<uint64_t>(aircraft.speed));
			for (const char c : aircraft.airline)
				add(static_cast<uint64_t>(c));
			if (aircraft.choice != RampChoice::Own)
				add(static_cast<uint64_t>(aircraft.choice));
		}
		return hash;
	}
}

// -------------------------------------------------------
