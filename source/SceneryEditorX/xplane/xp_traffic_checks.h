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
 * xp_traffic_checks.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_airlines.h"
#include "xp_apt.h"
#include "xp_apt_geometry.h"
#include <cstdint>
#include <string>
#include <vector>
#include <SceneryEditorX/i18n/message.h>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * Checks of an airport's traffic setup that need no simulation: the taxi and truck networks, active zones, ramp
	 * starts and traffic flows. The rules are X-Plane's published ones (apt.dat 12.00, the WorldEditor manual, "ATC Taxi
	 * Route Authoring"); the distances are where the airports X-Plane 12 ships with stop, about their 1st or 99th
	 * percentile. Standard library only.
	 */

	/** @brief What a check looks for, in the order problems are listed. */
	enum class TrafficCheck : uint8_t
	{
		LooseNode,			// A taxi node on no line
		CutOff,				// Taxi lines not connected to the rest
		CrossingLines,		// Taxi lines that cross without a node
		OneWayTrap,			// One-way lines with no way out
		DeadEnd,			// A taxi line that ends nowhere near a ramp start
		NoRunwayLine,		// A runway in use without a taxi line along it
		RunwayLineOff,		// A runway's taxi line leaves the runway
		RunwayLineShort,	// ... or covers too little of it
		RunwayUnreachable,	// No route between a runway and any ramp start
		UnknownRunway,		// A taxi line, active zone or flow names a runway the airport doesn't have
		MissingZone,		// A taxi line on a runway without an active zone for it
		FarZone,			// An active zone for a runway that isn't near
		RampUnreachable,	// No route between a ramp start and any runway
		TaxiwayTooNarrow,	// ... only for aircraft smaller than the ramp start takes
		RampFar,			// A ramp start far from every taxi line
		RampOnLine,			// An aircraft parked there blocks a taxi line
		NoPushback,			// A gate with no line behind it, or another ramp start in the way
		AirlineCode,		// An airline code that isn't three lowercase letters
		AirlineUnknown,		// ... that X-Plane's own airports don't use
		AirlineTwice,		// ... that a ramp start lists more than once
		AirlineOperation,	// Airline codes on a ramp start whose operation type is "none"
		AirlineUnreachable,	// An airline none of whose ramp starts has a route to a runway
		AirlineFleet,		// ... none of whose ramp starts take some of its aircraft
		FlowWindGap,		// Winds no flow takes
		FlowWeatherGap,		// Low clouds or visibility no flow takes
		FlowIncomplete,		// A flow without arrivals or departures
		TruckCutOff,		// Truck parking without a route to any ramp start
		TruckFar,			// Truck parking far from every truck route
		TruckRouteOnRunway,	// A truck route over a runway
		TruckTypeMissing,	// A truck destination for trucks that park nowhere
		Count
	};

	/** @brief A check as a list heading ("Taxi lines cross without a node"). */
	const Msg &GetTrafficCheckName(TrafficCheck check);

	enum class TrafficSeverity : uint8_t
	{
		Error,				// Traffic stops, goes astray or X-Plane rejects it
		Warning				// Traffic suffers, or it may be meant
	};

	/** @brief A row of the airport a problem is about. */
	struct TrafficElement
	{
		enum class Kind : uint8_t
		{
			Node,				// AptTaxiNetwork::nodes
			Edge,				// AptTaxiNetwork::edges
			RampStart,			// AptAirport::startups
			TruckParking,		// AptAirport::truckParkings
			TruckDestination,	// AptAirport::truckDestinations
			Runway,				// AptAirport::runways
			Flow				// AptAirport::flows
		};

		Kind kind = Kind::Node;
		uint32_t index = 0;

		bool operator==(const TrafficElement &) const = default;
	};

	struct TrafficProblem
	{
		TrafficCheck check = TrafficCheck::LooseNode;
		TrafficSeverity severity = TrafficSeverity::Error;
		std::string message;					// "Ramp start B12: ..."
		std::vector<TrafficElement> elements;	// The first is the one it is about
		std::vector<Point2> points;				// Where to look, local meters; empty for flows
	};

	/** @brief Distances the checks allow, meters. */
	struct TrafficLimits
	{
		double rampToLine = 200.0;				// Ramp start to a taxi line; also how far behind a gate one may be
		double deadEndToRamp = 200.0;			// The end of a taxi line to a ramp start
		double runwayLineOutside = 5.0;			// A runway line's node outside the runway
		double runwayLineCover = 0.75;			// Share of the runway's length its line covers
		double zoneToCenterline = 400.0;		// An active zone to the (extended) centerline of the runway it names
		double truckToRoute = 200.0;			// Truck parking, and ramp starts trucks serve, to a truck route
	};

	/**
	 * @brief Every problem of an airport, by check, then in file order.
	 * @param airlines The airlines whose fleet isn't what their ramp starts take.
	 */
	std::vector<TrafficProblem> CheckTraffic(const AptAirport &airport, const GeoProjection &projection, const TrafficLimits &limits = {}, const std::vector<AirlineTraffic> &airlines = {});

	/**
	 * @brief Finds a problem again after an edit, which renumbers rows and problems: the one that says the same, of
	 * several (two gates with one name) the one nearest to where it was.
	 * @param problems The edited airport's.
	 * @param before The problem as it was before the edit.
	 * @return Its index in problems, -1 when nothing says the same.
	 */
	[[nodiscard]] int FindSameProblem(const std::vector<TrafficProblem> &problems, const TrafficProblem &before);
}

// -------------------------------------------------------
