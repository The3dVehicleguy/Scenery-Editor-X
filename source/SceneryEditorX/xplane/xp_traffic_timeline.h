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
 * xp_traffic_timeline.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_traffic_sim.h"
#include <cstdint>
#include <functional>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * @class TrafficTimeline
	 * @brief A run that can be looked at anywhere from its start: it keeps a copy for every minute, and steps on from the
	 * nearest. After MOST_KEPT minutes it keeps every other one, then every fourth...
	 */
	class TrafficTimeline
	{
	public:
		static constexpr uint64_t KEPT_EVERY = 60 * TrafficSimulation::STEPS_PER_SECOND;	// Steps
		static constexpr size_t MOST_KEPT = 240;	// Copies: a day has them 8 minutes apart, up to a second of work to step through at the largest airports

		TrafficTimeline() = default;
		explicit TrafficTimeline(TrafficSimulation start);

		/** @brief True without a run to show. */
		[[nodiscard]] bool IsEmpty() const { return m_Kept.empty(); }

		/** @brief The run where the timeline is now. */
		[[nodiscard]] const TrafficSimulation &GetRun() const { return m_Run; }

		/** @brief The latest step the run has been to. An edit leaves it: a slider that ends there stays as long as it was. */
		[[nodiscard]] uint64_t GetEnd() const { return m_End; }

		/**
		 * @brief Moves to a step, or some of the way.
		 * @param most Steps to work out at most: the rest is left for the next call.
		 * @return True when it is there.
		 */
		bool MoveTo(uint64_t step, uint32_t most);

		/**
		 * @brief Goes on from now at an airport that was edited. Moving back shows what was, going on from there at the
		 * airport as it is now. Copies from later on are dropped: they show the airport as it was, so moving there again
		 * works it out anew.
		 */
		void ChangeAirport(const AptAirport &airport, const GeoProjection &projection);

	private:
		void Step();

		TrafficSimulation m_Run;
		std::vector<TrafficSimulation> m_Kept;		// At m_KeptEvery times its index
		uint64_t m_KeptEvery = KEPT_EVERY;			// Steps
		uint64_t m_End = 0;
	};

	/**
	 * @class TrafficPlayback
	 * @brief Plays a run like a video: on, paused, faster, or moved to another time. Working it out never holds up a frame.
	 */
	class TrafficPlayback
	{
	public:
		static constexpr double MOST_SECONDS = 24.0 * 3600.0;	// It pauses there

		TrafficPlayback() = default;
		explicit TrafficPlayback(TrafficSimulation start);

		[[nodiscard]] bool IsPlaying() const { return m_Playing; }
		void SetPlaying(const bool playing) { m_Playing = playing; }

		/** @brief Times real time. */
		[[nodiscard]] double GetSpeed() const { return m_Speed; }
		void SetSpeed(const double speed) { m_Speed = speed; }

		/** @brief The time it shows, or is on its way to. */
		[[nodiscard]] double GetSeconds() const { return m_Steps / TrafficSimulation::STEPS_PER_SECOND; }

		/** @brief The latest time the run has been to. */
		[[nodiscard]] double GetEndSeconds() const { return static_cast<double>(m_Timeline.GetEnd()) / TrafficSimulation::STEPS_PER_SECOND; }

		/** @brief Moves to a time: Update() works its way there. */
		void SeekTo(double seconds);

		/** @brief True while it is on its way to the time it was moved to. */
		[[nodiscard]] bool IsWorking() const { return m_Seeking; }

		/**
		 * @brief Goes on by a frame.
		 * @param elapsedSeconds Real time since the last one.
		 * @param mayWork Asked every few steps whether there is time for more. Without enough of it a run plays slower than asked.
		 * @return True when what it shows changed.
		 */
		bool Update(double elapsedSeconds, const std::function<bool()> &mayWork);

		/** @brief The run at the end of the step it shows, and how much of that step is over (0 - 1): TrafficSimulation::GetPose(). */
		[[nodiscard]] const TrafficSimulation &GetRun() const { return m_Timeline.GetRun(); }
		[[nodiscard]] double GetPart() const;

		/** @brief TrafficTimeline::ChangeAirport(). */
		void ChangeAirport(const AptAirport &airport, const GeoProjection &projection);

	private:
		/** @brief The step a time is in: the one that ends there or after it. */
		[[nodiscard]] uint64_t GetStep() const;

		TrafficTimeline m_Timeline;
		double m_Steps = 0.0;			// The time in steps
		double m_Speed = 1.0;
		bool m_Playing = false;
		bool m_Seeking = false;
		bool m_Changed = false;			// Since the last Update()
	};
}

// -------------------------------------------------------
