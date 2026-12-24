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
 * xp_traffic_flow.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_traffic_flow.h"
#include <algorithm>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		/** @brief True when a value lies in from..to on a circle (from > to: through its zero). */
		bool InRange(const int value, const int from, const int to)
		{
			return from <= to ? value >= from && value <= to : value >= from || value <= to;
		}

		bool WindPasses(const AptWindRule &rule, const TrafficWeather &weather)
		{
			if (weather.windSpeedKnots > rule.maxSpeedKnots)
				return false;
			if (weather.windSpeedKnots <= 0 || rule.maxDirection - rule.minDirection >= 359)
				return true;
			const auto wrap = [](const int degrees) { return ((degrees % 360) + 360) % 360; };
			return InRange(wrap(weather.windDirection), wrap(rule.minDirection), wrap(rule.maxDirection));
		}

		bool TimePasses(const AptTimeRule &rule, const TrafficWeather &weather)
		{
			const int start = rule.startUtc % 2400, end = rule.endUtc % 2400;
			// The end isn't part of it; the same start and end is the whole day
			return start == end || (InRange(weather.timeUtc % 2400, start, end) && weather.timeUtc % 2400 != end);
		}

		/** @brief True without rules, or when one passes. */
		template<typename Rule, typename Test>
		bool AnyPasses(const std::vector<Rule> &rules, const Test &test)
		{
			return rules.empty() || std::any_of(rules.begin(), rules.end(), test);
		}
	}

	bool FlowPasses(const AptFlow &flow, const TrafficWeather &weather)
	{
		return AnyPasses(flow.windRules, [&](const AptWindRule &rule) { return WindPasses(rule, weather); }) &&
			AnyPasses(flow.ceilingRules, [&](const AptCeilingRule &rule) { return weather.ceilingFt >= rule.minCeilingFt; }) &&
			AnyPasses(flow.visibilityRules, [&](const AptVisibilityRule &rule) { return weather.visibilitySm >= rule.minVisibilitySm; }) &&
			AnyPasses(flow.timeRules, [&](const AptTimeRule &rule) { return TimePasses(rule, weather); });
	}

	int PickTrafficFlow(const AptAirport &airport, const TrafficWeather &weather)
	{
		for (size_t i = 0; i < airport.flows.size(); ++i)
		{
			if (FlowPasses(airport.flows[i], weather))
				return static_cast<int>(i);
		}
		return NO_TRAFFIC_FLOW;
	}
}

// -------------------------------------------------------
