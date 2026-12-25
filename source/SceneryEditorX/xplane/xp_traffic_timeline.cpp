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
 * xp_traffic_timeline.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_traffic_timeline.h"
#include <algorithm>
#include <cmath>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	TrafficTimeline::TrafficTimeline(TrafficSimulation start) : m_Run(std::move(start)), m_Kept{ m_Run }
	{
	}

	bool TrafficTimeline::MoveTo(const uint64_t step, uint32_t most)
	{
		if (m_Kept.empty())
			return step == 0;
		const size_t nearest = std::min(static_cast<size_t>(step / m_KeptEvery), m_Kept.size() - 1);
		if (step < m_Run.GetSteps() || nearest * m_KeptEvery > m_Run.GetSteps())
		{
			// What was kept at the airport as it was before an edit goes on at the one there is now, and so does all after it
			TrafficSimulation kept = m_Kept[nearest];
			if (!kept.IsAtSameAirport(m_Run))
			{
				kept.ChangeAirport(m_Run);
				m_Kept.resize(nearest + 1);
				m_Kept[nearest] = kept;
			}
			m_Run = std::move(kept);
		}
		for (; most > 0 && m_Run.GetSteps() < step; --most)
			Step();
		return m_Run.GetSteps() == step;
	}

	void TrafficTimeline::ChangeAirport(const AptAirport &airport, const GeoProjection &projection)
	{
		if (m_Kept.empty())
			return;
		m_Run.ChangeAirport(airport, projection);
		m_Kept.resize(std::min(m_Kept.size(), static_cast<size_t>(m_Run.GetSteps() / m_KeptEvery) + 1));		// What comes after now is different
	}

	void TrafficTimeline::Step()
	{
		m_Run.Step();
		m_End = std::max(m_End, m_Run.GetSteps());
		if (m_Run.GetSteps() != m_Kept.size() * m_KeptEvery)
			return;
		if (m_Kept.size() == MOST_KEPT)
		{
			// Every other one goes, and the next is due when twice as many steps are over
			for (size_t i = 1; 2 * i < m_Kept.size(); ++i)
				m_Kept[i] = std::move(m_Kept[2 * i]);
			m_Kept.resize((m_Kept.size() + 1) / 2);
			m_KeptEvery *= 2;
		}
		if (m_Run.GetSteps() == m_Kept.size() * m_KeptEvery)
			m_Kept.push_back(m_Run);
	}

	// -------------------------------------------------------

	TrafficPlayback::TrafficPlayback(TrafficSimulation start) : m_Timeline(std::move(start))
	{
	}

	uint64_t TrafficPlayback::GetStep() const
	{
		return static_cast<uint64_t>(std::ceil(m_Steps));
	}

	double TrafficPlayback::GetPart() const
	{
		const uint64_t step = GetStep();
		return step == 0 || GetRun().GetSteps() != step ? 1.0 : m_Steps - static_cast<double>(step - 1);
	}

	void TrafficPlayback::SeekTo(const double seconds)
	{
		m_Steps = std::clamp(seconds, 0.0, MOST_SECONDS) * TrafficSimulation::STEPS_PER_SECOND;
		m_Seeking = true;
	}

	bool TrafficPlayback::Update(const double elapsedSeconds, const std::function<bool()> &mayWork)
	{
		constexpr uint32_t STEPS_AT_ONCE = 8;		// Under a millisecond each at the largest airports

		const bool changed = std::exchange(m_Changed, false);
		if (m_Timeline.IsEmpty() || (!m_Playing && !m_Seeking))
			return changed;
		if (!m_Seeking)
		{
			constexpr double MOST_STEPS = MOST_SECONDS * TrafficSimulation::STEPS_PER_SECOND;
			m_Steps = std::min(m_Steps + elapsedSeconds * m_Speed * TrafficSimulation::STEPS_PER_SECOND, MOST_STEPS);
			if (m_Steps == MOST_STEPS)
				m_Playing = false;
		}
		bool there = m_Timeline.MoveTo(GetStep(), STEPS_AT_ONCE);
		while (!there && mayWork())
			there = m_Timeline.MoveTo(GetStep(), STEPS_AT_ONCE);
		if (there)
			m_Seeking = false;
		else if (!m_Seeking)
			m_Steps = static_cast<double>(GetRun().GetSteps());
		return true;
	}

	void TrafficPlayback::ChangeAirport(const AptAirport &airport, const GeoProjection &projection)
	{
		m_Timeline.ChangeAirport(airport, projection);
		m_Changed = true;
	}
}

// -------------------------------------------------------
