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
 * xp_traffic_flow.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_apt.h"

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * Which traffic flow (rows 1000 - 1004) an airport uses: the first one whose rules all pass, in file order. Rules of
	 * one kind are alternatives (any may pass), and a kind without rules always passes. Standard library only.
	 */

	/** @brief The weather and time a flow is picked for. Every weather station named in the rules reports the same. */
	struct TrafficWeather
	{
		int windDirection = 0;			// Magnetic, the direction the wind comes from
		int windSpeedKnots = 0;			// 0: calm, the direction doesn't matter
		int ceilingFt = 99999;
		float visibilitySm = 99.0f;
		int timeUtc = 1200;				// hhmm

		bool operator==(const TrafficWeather &) const = default;
	};

	/** @brief A value on a circle of that size, negative ones included: degrees on 360, hhmm times on 2400. */
	[[nodiscard]] constexpr int WrapAround(const int value, const int size) { return (value % size + size) % size; }

	/** @brief True when a value lies in from..to on a circle (from > to: through its zero). */
	[[nodiscard]] constexpr bool IsWithin(const int value, const int from, const int to)
	{
		return from <= to ? value >= from && value <= to : value >= from || value <= to;
	}

	/** @brief No flow. */
	inline constexpr int NO_TRAFFIC_FLOW = -1;

	/** @brief True when every kind of rule the flow has passes. */
	bool FlowPasses(const AptFlow &flow, const TrafficWeather &weather);

	/** @brief The flow in use: an index into AptAirport::flows, NO_TRAFFIC_FLOW when none passes. */
	int PickTrafficFlow(const AptAirport &airport, const TrafficWeather &weather);
}

// -------------------------------------------------------
