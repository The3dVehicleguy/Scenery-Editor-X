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
 * xp_traffic_path.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_apt_geometry.h"
#include <cstdint>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * The way a simulated aircraft goes, from a ramp start to the sky or back, as one line it moves along. Everything is
	 * whole millimeters: sums, comparisons and square roots of them come out the same on every platform, so a traffic
	 * simulation does too. Standard library only.
	 */

	/** @brief The square root of a whole number, rounded down (0 for negative ones). */
	int64_t IntegerSqrt(int64_t value);

	/** @brief A place in local millimeters (x east, z south) and its height above the ground. */
	struct TrafficPoint
	{
		int64_t x = 0;
		int64_t z = 0;
		int64_t height = 0;

		bool operator==(const TrafficPoint &) const = default;
	};

	/**
	 * @brief The nearest whole millimeters. What is decided or placed in them is the same on every platform, although the last
	 * bits of a length aren't: a half goes up, and so does what misses it by less than any rounding error.
	 */
	int64_t ToMillimeters(double meters);

	/** @brief The nearest whole millimeters. */
	TrafficPoint ToMillimeters(const Point2 &point, double height = 0.0);

	/** @brief Local meters. */
	Point2 ToMeters(const TrafficPoint &point);

	/**
	 * @class TrafficPath
	 * @brief A line through points, measured along the ground.
	 */
	class TrafficPath
	{
	public:
		TrafficPath() = default;

		/** @brief Through the points in order. Points at the place of the one before are left out. */
		explicit TrafficPath(const std::vector<TrafficPoint> &points);

		[[nodiscard]] bool IsEmpty() const { return m_Points.empty(); }
		[[nodiscard]] int64_t GetLength() const { return m_Alongs.empty() ? 0 : m_Alongs.back(); }
		[[nodiscard]] const std::vector<TrafficPoint> &GetPoints() const { return m_Points; }

		/** @brief How far along the path each of its points is. */
		[[nodiscard]] const std::vector<int64_t> &GetAlongs() const { return m_Alongs; }

		/** @brief The first point past a distance, the last one from the end on. */
		[[nodiscard]] size_t GetNextPoint(int64_t along) const;

		/** @brief The place at a distance along the path, held to its ends. */
		[[nodiscard]] TrafficPoint At(int64_t along) const;

		/** @brief At(), but before the path's start the place that far straight back from it, where an aircraft's tail is. */
		[[nodiscard]] TrafficPoint GetPointBehind(int64_t along) const;

		/**
		 * @brief True heading of an aircraft with its nose wheel on the path, degrees clockwise from north (0 - 360): the
		 * main wheels follow on the path behind it, before its start on a line straight back.
		 * @param wheelbase Millimeters from the nose wheel to the main wheels.
		 */
		[[nodiscard]] double GetHeading(int64_t along, int64_t wheelbase) const;

		bool operator==(const TrafficPath &) const = default;

	private:
		std::vector<TrafficPoint> m_Points;
		std::vector<int64_t> m_Alongs;
	};

	/** @brief A corner of a path before it is rounded. */
	struct PathCorner
	{
		Point2 position;				// Local meters
		double height = 0.0;			// Meters above the ground
		double radius = 0.0;			// Of the turn that rounds it, 0 for none
	};

	struct RoundedPath
	{
		TrafficPath path;
		std::vector<int64_t> corners;	// How far along the path is when it passes each corner
	};

	/**
	 * @brief A path from the first corner to the last, turning through the ones between. A turn takes no more than half of
	 * the lines beside it; turning back the way it came (at the end of a runway) takes a half circle to the right.
	 */
	RoundedPath RoundCorners(const std::vector<PathCorner> &corners);

	/** @brief The way from a taxi line onto a ramp start. */
	struct ParkingTurn
	{
		double offset = 0.0;			// Where it leaves the line: meters past the place asked from, negative before it
		std::vector<Point2> points;		// From there to the ramp start, its last stretch along the ramp start's heading
	};

	/**
	 * @brief Turns off a taxi line onto a ramp start, onto the line through its heading when that crosses the taxi line
	 * nearby, else on a curve that ends at its heading. Played backwards it is a pushback.
	 * @param line The taxi line's nearest place to the ramp start.
	 * @param direction Unit, the way the aircraft moves along the line.
	 * @param heading Unit, the way it stands on the ramp start.
	 * @param radius Of the turn, meters.
	 */
	ParkingTurn GetParkingTurn(const Point2 &line, const Point2 &direction, const Point2 &rampStart, const Point2 &heading, double radius);
}

// -------------------------------------------------------
