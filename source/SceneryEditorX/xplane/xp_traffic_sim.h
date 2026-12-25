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
 * xp_traffic_sim.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_taxi_graph.h"
#include "xp_traffic_flow.h"
#include "xp_traffic_path.h"
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <SceneryEditorX/i18n/message.h>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * Aircraft taking off and landing at an airport, the way its traffic flows, taxi routes and ramp starts have them go.
	 * It runs in steps of a quarter second on whole millimeters with random numbers of its own, so an airport, a scenario
	 * and its seed give the same run every time on every platform. Standard library only.
	 *
	 * apt.dat's documentation says which runways a flow uses and what a ramp start takes. It doesn't say which exit an
	 * aircraft takes, which way it is pushed back, or how fast and how close together aircraft move: those are estimates.
	 */

	/** @brief apt.dat's aircraft types. Helicopters are left out: they don't taxi. */
	enum class AircraftKind : uint8_t
	{
		Heavy,
		Jet,
		Turboprop,
		Prop,
		Fighter
	};

	inline constexpr int AIRCRAFT_KIND_COUNT = 5;

	/** @brief "Heavy", "Jet"... */
	const Msg &GetAircraftKindName(AircraftKind kind);

	struct AircraftType
	{
		AircraftKind kind = AircraftKind::Jet;
		int widthClass = 2;				// GetWidthClass

		bool operator==(const AircraftType &) const = default;
	};

	/** @brief A type of aircraft at a ramp start's operation type ("airline", "cargo", ...): what picks its model. */
	struct AircraftUse
	{
		AircraftType type;
		std::string operation;

		bool operator==(const AircraftUse &) const = default;
	};

	/** @brief An aircraft type's usual size, meters. The nose wheel is where a ramp start puts it. */
	struct AircraftShape
	{
		double wingspan = 0.0;
		double length = 0.0;
		double nose = 0.0;				// Ahead of the nose wheel
		double wheelbase = 0.0;			// Nose wheel to main wheels
	};

	/** @brief The types an airport's traffic is made of, largest first. */
	const std::vector<AircraftType> &GetTrafficAircraftTypes();
	/** @param type One of GetTrafficAircraftTypes(). */
	AircraftShape GetAircraftShape(const AircraftType &type);

	/**
	 * @brief The X-Plane library objects that show an aircraft, the best one first ("lib/airport/aircraft/airliners/jet_c.obj").
	 * @param operation The ramp start's operation type ("airline", "general_aviation", ...).
	 */
	std::vector<std::string> GetAircraftObjects(const AircraftType &type, std::string_view operation);

	// -------------------------------------------------------

	/** @brief The flow in the weather's rules, rather than one asked for. */
	inline constexpr int AUTOMATIC_FLOW = -2;

	/** @brief What a run is made from, next to the airport. */
	struct TrafficScenario
	{
		TrafficWeather weather;
		int flow = AUTOMATIC_FLOW;			// An index into AptAirport::flows to use whatever the weather
		int arrivalsPerHour = 20;
		int departuresPerHour = 20;
		std::array<int, WIDTH_CLASS_COUNT> sizeShares = { 100, 100, 100, 100, 100, 100 };	// Percent of the share the ramp starts give each size
		uint32_t seed = 42;

		bool operator==(const TrafficScenario &) const = default;
	};

	/** @brief What an aircraft is doing. */
	enum class TrafficPhase : uint8_t
	{
		Holding,			// Away from the airport, until it can come in
		Approach,
		Landing,			// On the runway, slowing down
		TaxiIn,
		Parked,
		Pushback,
		EngineStart,
		TaxiOut,
		LineUp,
		Takeoff,
		Climb,
		GoAround
	};

	inline constexpr int TRAFFIC_PHASE_COUNT = 12;

	/** @brief "On final approach", "Taxiing out"... */
	const Msg &GetTrafficPhaseName(TrafficPhase phase);

	/** @brief Why an aircraft isn't moving on. */
	enum class TrafficWait : uint8_t
	{
		None,
		Aircraft,			// Another one is in the way
		Oncoming,			// Another one comes the other way
		Runway,				// Another one is on the runway
		Arrival,			// Another one is about to land on the runway
		Spacing,			// The one before it on the runway is too close
		RampStart,			// None that fits is free
		Route				// No taxi route gets it there
	};

	struct TrafficPlan;		// Where an aircraft goes: xp_traffic_sim.cpp

	/** @brief A runway an aircraft may be on, until its tail is past a place on its path. */
	struct RunwayClearance
	{
		uint32_t runway = TAXI_NONE;	// TaxiGraph::GetRunways()
		bool crossing = true;			// Shared with others that cross; taking off and landing aren't
		int64_t until = 0;				// Millimeters along the path
	};

	/** @brief An aircraft of a run. */
	struct TrafficAircraft
	{
		uint32_t id = 0;					// From 1, never used twice in a run
		AircraftType type;
		std::string operation;				// Its ramp start's operation type
		bool departing = false;				// Leaving, or getting ready to; an arrival that parked may leave again
		TrafficPhase phase = TrafficPhase::Parked;
		int rampStart = -1;					// AptAirport::startups: where it is parked, came from or goes, -1 for none yet
		std::string runway;					// The end it takes off from or lands on, "" before that is known
		int onCourse = 0;					// Degrees, where it goes to or comes from

		TrafficWait wait = TrafficWait::None;
		uint32_t waitsFor = 0;				// The other aircraft's id, 0 for none
		uint32_t waitRunway = TAXI_NONE;
		uint32_t waitedSteps = 0;			// For how long it has been waiting
		uint32_t passing = 0;				// Another one it is in a jam with: it goes by it, and by all others that wait, as if they weren't there

		// Where it is
		std::shared_ptr<const TrafficPlan> plan;
		int64_t along = 0;					// Millimeters along the plan's path (its pushback path while pushed back)
		int64_t previousAlong = 0;			// One step ago
		int64_t speed = 0;					// Millimeters per second
		uint64_t nextStep = 0;				// Parked: when it leaves; standing still for a time: when it goes on
		bool holdsRampStart = false;

		// What it has of the taxi routes, as counts of the plan's steps
		uint32_t claimed = 0;				// Lines no one else may come along the other way
		uint32_t reserved = 0;				// Line ends no one else may pass
		uint32_t passed = 0;				// Line ends its tail is past
		uint32_t nextRunway = 0;			// The plan's next runway to cross or enter
		std::vector<RunwayClearance> clearances;
	};

	/** @brief Where an aircraft is drawn. */
	struct TrafficPose
	{
		Point2 position;					// The nose wheel, local meters
		double height = 0.0;				// Meters above the ground at heightFrom
		Point2 heightFrom;					// Below it on the ground; in the air where it lands or took off, whatever it flies over
		double heading = 0.0;				// True, degrees
		double pitch = 0.0;					// Nose up, degrees
	};

	/** @brief What a run has done so far. */
	struct TrafficCounts
	{
		uint32_t arrived = 0;				// Parked at a ramp start
		uint32_t departed = 0;				// Left the airport
		uint32_t goArounds = 0;
	};

	/** @brief Aircraft that blocked each other until one was let by, which it couldn't be at the real place. */
	struct TrafficJam
	{
		uint64_t step = 0;
		Point2 position;					// Local meters
		uint32_t aircraft = 0;				// The one let by
		uint32_t other = 0;
	};

	/**
	 * @class TrafficSimulation
	 * @brief One run. Copies are cheap and go on by themselves: what they share never changes.
	 */
	class TrafficSimulation
	{
	public:
		static constexpr uint32_t STEPS_PER_SECOND = 4;

		TrafficSimulation() = default;
		TrafficSimulation(const AptAirport &airport, const GeoProjection &projection, const TrafficScenario &scenario);

		/** @brief Goes on by one step. */
		void Step();

		[[nodiscard]] uint64_t GetSteps() const { return m_Step; }
		[[nodiscard]] const TrafficScenario &GetScenario() const { return m_Scenario; }

		/** @brief True when there is something to run: ramp starts with taxi routes to a runway in use, and traffic asked for. */
		[[nodiscard]] bool CanRun() const;

		/** @brief Every aircraft this run may bring, each once: what the ramp starts take, of the sizes asked for. */
		[[nodiscard]] std::vector<AircraftUse> GetPossibleAircraft() const;

		/** @brief The flow in use, NO_TRAFFIC_FLOW when the wind alone picks the runways. */
		[[nodiscard]] int GetFlow() const;

		/** @brief The aircraft around, by id. */
		[[nodiscard]] const std::vector<TrafficAircraft> &GetAircraft() const { return m_Aircraft; }

		/** @brief The aircraft with an id, null when it is gone. */
		[[nodiscard]] const TrafficAircraft *Find(uint32_t id) const;

		[[nodiscard]] const TrafficCounts &GetCounts() const { return m_Counts; }

		/** @brief Where aircraft got stuck so far, in order. */
		[[nodiscard]] const std::vector<TrafficJam> &GetJams() const { return m_Jams; }

		/** @brief Where an aircraft is, a part of the way (0 - 1) from the step before to this one. */
		[[nodiscard]] TrafficPose GetPose(const TrafficAircraft &aircraft, double part = 1.0) const;

		/** @brief The way an aircraft still has to go, local meters, empty when it is parked or away. */
		[[nodiscard]] std::vector<Point2> GetWayAhead(const TrafficAircraft &aircraft) const;

		/** @brief True when an aircraft can be seen: not away from the airport. */
		[[nodiscard]] static bool IsVisible(const TrafficAircraft &aircraft) { return aircraft.phase != TrafficPhase::Holding; }

		/** @brief Goes on at an airport that was edited: aircraft stay where they are and find their way from there again. */
		void ChangeAirport(const AptAirport &airport, const GeoProjection &projection);

		/** @brief As ChangeAirport(), to the airport another run is at. */
		void ChangeAirport(const TrafficSimulation &other);

		[[nodiscard]] bool IsAtSameAirport(const TrafficSimulation &other) const { return m_Field == other.m_Field; }

		/** @brief A number that differs when anything about the run does. */
		[[nodiscard]] uint64_t GetFingerprint() const;

	private:
		struct Field;					// The airport as the run needs it: xp_traffic_sim.cpp
		struct Mover;

		void Change(std::shared_ptr<const Field> field);

		std::shared_ptr<const Field> m_Field;
		TrafficScenario m_Scenario;
		uint64_t m_Step = 0;
		uint64_t m_Random = 0;
		uint64_t m_NextArrival = 0;
		uint64_t m_NextDeparture = 0;
		uint32_t m_LastId = 0;
		std::vector<TrafficAircraft> m_Aircraft;
		std::vector<uint64_t> m_LastTakeoff;	// Per runway, the step it was cleared in, 0 for none yet
		std::vector<uint64_t> m_RunwayFree;		// Per runway, the step from which the next arrival may land
		std::vector<uint64_t> m_LastApproach;	// Per runway, the step the last one began in
		TrafficCounts m_Counts;
		std::vector<TrafficJam> m_Jams;
	};
}

// -------------------------------------------------------
