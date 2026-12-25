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
 * xp_airlines.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_apt.h"
#include "xp_taxi_graph.h"
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * The airlines an airport's ramp starts are for: the codes on their 1301 rows. X-Plane's own airports write them as
	 * three-letter ICAO codes in lowercase ("ual", not "UA"). Standard library only.
	 */

	/** @brief The words of a 1301 row's airlines, as they are written. */
	std::vector<std::string_view> SplitAirlines(std::string_view text);

	/** @brief The airlines a 1301 row lists: lowercase, each once, in its order. */
	std::vector<std::string> GetAirlineCodes(std::string_view text);

	/** @brief A code the way callsigns write it: "UAL". */
	std::string CapitalizeAirline(std::string_view code);

	/** @brief An airline of an airport. */
	struct AirportAirline
	{
		std::string code;									// Lowercase
		std::vector<uint32_t> rampStarts;					// AptAirport::startups that list it
		std::array<int, WIDTH_CLASS_COUNT> sizes{};			// How many of them take aircraft up to each size
		std::vector<std::pair<std::string, int>> operations;	// Their operation types ("airline"), and how many are of each, most first
	};

	/** @brief The airlines an airport's ramp starts list, the one with the most ramp starts first, then by code. */
	std::vector<AirportAirline> GetAirlines(const AptAirport &airport);

	/** @brief An airline's part of a traffic run where it isn't what the ramp starts give it. */
	struct AirlineTraffic
	{
		std::string code;
		int share = 100;			// Percent of the traffic its number of ramp starts gives it, 0 for none
		std::vector<int> fleet;		// How many of each of GetTrafficAircraftTypes() it flies, by any measure; empty for what its ramp starts take

		bool operator==(const AirlineTraffic &) const = default;
	};

	/** @brief True for a lowercase code X-Plane 12's own airports list or its library has an aircraft of. */
	bool IsKnownAirline(std::string_view code);

	/** @brief The ICAO code of a well-known airline's two-letter IATA code ("ual" for "ua"), "" for others. */
	std::string_view GetIcaoAirline(std::string_view iata);

	/**
	 * @brief What a code that isn't known was probably meant to be: an airline's ICAO code for its IATA code, else the
	 * known airline of the airport with the most ramp starts that is one letter off or has two letters swapped.
	 * @param airlines The airport's: GetAirlines().
	 * @return "" when nothing comes close.
	 */
	std::string SuggestAirline(std::string_view code, const std::vector<AirportAirline> &airlines);
}

// -------------------------------------------------------
