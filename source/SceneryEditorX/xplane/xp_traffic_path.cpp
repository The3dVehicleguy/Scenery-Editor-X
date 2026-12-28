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
 * xp_traffic_path.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_traffic_path.h"
#include <algorithm>
#include <cmath>
#include <limits>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr double SAME_PLACE = 1e-3;			// Meters
		constexpr double STRAIGHT = 0.9998;			// Cosine of the turn a corner isn't rounded below: 1 degree
		constexpr double TURN_BACK = -0.9;			// Cosine from which a corner is a half circle: 154 degrees
		constexpr double MERGE = 6.0;				// Radii a half circle takes to get back onto the line

		// A turn of 90 degrees and more, cut in steps of 22.5: sines and cosines aren't the same on every platform
		constexpr double HALF_CIRCLE_SIN[] = { 0.0, 0.3826834323650898, 0.7071067811865475, 0.9238795325112867, 1.0, 0.9238795325112867, 0.7071067811865475, 0.3826834323650898, 0.0 };
		constexpr double HALF_CIRCLE_COS[] = { 1.0, 0.9238795325112867, 0.7071067811865475, 0.3826834323650898, 0.0, -0.3826834323650898, -0.7071067811865475, -0.9238795325112867, -1.0 };

		double Length(const Point2 &v)
		{
			return std::sqrt(v.x * v.x + v.z * v.z);
		}

		Point2 Along(const Point2 &from, const Point2 &direction, const double distance)
		{
			return { from.x + direction.x * distance, from.z + direction.z * distance };
		}

		double Dot(const Point2 &a, const Point2 &b)
		{
			return a.x * b.x + a.z * b.z;
		}

		/** @brief Adds the arc that touches both lines of a corner at the same distance from it, its first point included. */
		template<typename Add>
		void AddArc(const Point2 &first, const Point2 &corner, const Point2 &last, const double cosine, const Add &add)
		{
			// A quadratic curve weighted by the cosine of half the turn is exactly the circle's arc
			const double weight = std::sqrt((1.0 + cosine) / 2.0);
			const int pieces = cosine > 0.9 ? 4 : cosine > 0.01 ? 8 : 12;		// Clear of right angles, where the last bit would decide
			for (int i = 0; i <= pieces; ++i)
			{
				const double t = static_cast<double>(i) / pieces;
				const double a = (1.0 - t) * (1.0 - t), b = 2.0 * t * (1.0 - t) * weight, c = t * t;
				add(Point2{ (first.x * a + corner.x * b + last.x * c) / (a + b + c), (first.z * a + corner.z * b + last.z * c) / (a + b + c) }, t, i * 2 == pieces);
			}
		}

		/** @brief Tangent of half the turn between two directions, from its cosine. */
		double HalfTangent(const double cosine)
		{
			return std::sqrt(std::max(0.0, 1.0 - cosine) / (1.0 + cosine));
		}
	}

	int64_t IntegerSqrt(const int64_t value)
	{
		if (value <= 0)
			return 0;
		constexpr int64_t LARGEST = 3037000499;		// Its square still fits
		int64_t root = std::min(LARGEST, static_cast<int64_t>(std::sqrt(static_cast<double>(value))));
		while (root * root > value)
			--root;
		while (root < LARGEST && (root + 1) * (root + 1) <= value)
			++root;
		return root;
	}

	int64_t ToMillimeters(const double meters)
	{
		constexpr double UP = 0.5001;		// Rounding errors at an airport are below a millionth of a millimeter
		return static_cast<int64_t>(std::floor(meters * 1000.0 + UP));
	}

	TrafficPoint ToMillimeters(const Point2 &point, const double height)
	{
		return { ToMillimeters(point.x), ToMillimeters(point.z), ToMillimeters(height) };
	}

	Point2 ToMeters(const TrafficPoint &point)
	{
		return { static_cast<double>(point.x) / 1000.0, static_cast<double>(point.z) / 1000.0 };
	}

	// -------------------------------------------------------

	TrafficPath::TrafficPath(const std::vector<TrafficPoint> &points)
	{
		for (const TrafficPoint &point : points)
		{
			int64_t along = 0;
			if (!m_Points.empty())
			{
				const int64_t x = point.x - m_Points.back().x, z = point.z - m_Points.back().z;
				const int64_t length = IntegerSqrt(x * x + z * z);
				if (length == 0)
					continue;
				along = m_Alongs.back() + length;
			}
			m_Points.push_back(point);
			m_Alongs.push_back(along);
		}
	}

	size_t TrafficPath::GetNextPoint(const int64_t along) const
	{
		const size_t next = static_cast<size_t>(std::upper_bound(m_Alongs.begin(), m_Alongs.end(), along) - m_Alongs.begin());
		return m_Points.empty() ? 0 : std::min(next, m_Points.size() - 1);
	}

	TrafficPoint TrafficPath::At(const int64_t along) const
	{
		if (m_Points.empty())
			return {};
		if (along <= 0)
			return m_Points.front();
		if (along >= m_Alongs.back())
			return m_Points.back();
		const size_t next = GetNextPoint(along);
		const TrafficPoint &a = m_Points[next - 1], &b = m_Points[next];
		const int64_t part = along - m_Alongs[next - 1], whole = m_Alongs[next] - m_Alongs[next - 1];
		return { a.x + (b.x - a.x) * part / whole, a.z + (b.z - a.z) * part / whole, a.height + (b.height - a.height) * part / whole };
	}

	TrafficPoint TrafficPath::GetPointBehind(const int64_t along) const
	{
		if (along >= 0 || m_Points.size() < 2)
			return At(along);
		const TrafficPoint &first = m_Points[0], &second = m_Points[1];
		const int64_t piece = m_Alongs[1];		// Never 0: a path has no two points in one place
		return { first.x + (second.x - first.x) * along / piece, first.z + (second.z - first.z) * along / piece, first.height };
	}

	double TrafficPath::GetHeading(const int64_t along, const int64_t wheelbase) const
	{
		if (m_Points.size() < 2)
			return 0.0;
		const int64_t nose = std::clamp<int64_t>(along, 0, GetLength());
		const TrafficPoint front = At(nose);
		double x = 0.0, z = 0.0;
		if (const int64_t main = nose - std::max<int64_t>(wheelbase, 1); main >= 0)
		{
			const TrafficPoint back = At(main);
			x = static_cast<double>(front.x - back.x);
			z = static_cast<double>(front.z - back.z);
		}
		else
		{
			const double x0 = static_cast<double>(m_Points[1].x - m_Points[0].x), z0 = static_cast<double>(m_Points[1].z - m_Points[0].z);
			const double scale = static_cast<double>(-main) / static_cast<double>(m_Alongs[1]);
			x = static_cast<double>(front.x - m_Points[0].x) + x0 * scale;
			z = static_cast<double>(front.z - m_Points[0].z) + z0 * scale;
		}
		if (x == 0.0 && z == 0.0)
			return 0.0;
		const double heading = std::atan2(x, -z) * 57.29577951308232;
		return heading < 0.0 ? heading + 360.0 : heading;
	}

	// -------------------------------------------------------

	RoundedPath RoundCorners(const std::vector<PathCorner> &corners)
	{
		// Corners on top of each other are one
		std::vector<PathCorner> kept;
		std::vector<size_t> keptOf;
		for (const PathCorner &corner : corners)
		{
			if (kept.empty() || Length({ corner.position.x - kept.back().position.x, corner.position.z - kept.back().position.z }) > SAME_PLACE)
				kept.push_back(corner);
			else
				kept.back().radius = std::max(kept.back().radius, corner.radius);
			keptOf.push_back(kept.size() - 1);
		}

		std::vector<TrafficPoint> points;
		std::vector<size_t> pointOf(kept.size());
		for (size_t i = 0; i < kept.size(); ++i)
		{
			const PathCorner &corner = kept[i];
			const auto keep = [&] { pointOf[i] = points.size(); points.push_back(ToMillimeters(corner.position, corner.height)); };
			if (i == 0 || i + 1 == kept.size() || corner.radius <= 0.0)
			{
				keep();
				continue;
			}
			const PathCorner &before = kept[i - 1], &after = kept[i + 1];
			Point2 in{ corner.position.x - before.position.x, corner.position.z - before.position.z };
			Point2 out{ after.position.x - corner.position.x, after.position.z - corner.position.z };
			const double inLength = Length(in), outLength = Length(out);
			in = { in.x / inLength, in.z / inLength };
			out = { out.x / outLength, out.z / outLength };
			const double cosine = Dot(in, out);
			const auto heightAt = [&](const double distance)		// Along the lines, negative before the corner
			{
				return distance < 0.0 ? corner.height + (before.height - corner.height) * (-distance / inLength) : corner.height + (after.height - corner.height) * (distance / outLength);
			};
			if (cosine > STRAIGHT)
				keep();
			else if (cosine < TURN_BACK)
			{
				const Point2 right{ -in.z, in.x };
				const double radius = corner.radius;
				pointOf[i] = points.size();
				for (size_t step = 0; step < std::size(HALF_CIRCLE_SIN); ++step)
					points.push_back(ToMillimeters(Along(Along(corner.position, right, radius * (1.0 - HALF_CIRCLE_COS[step])), in, radius * HALF_CIRCLE_SIN[step]), corner.height));
				// Back onto the line without a kink, where there is room (in whole millimeters, the same on every platform)
				if (const double merge = std::min(MERGE * radius, outLength / 2.0); ToMillimeters(merge) > ToMillimeters(2.0 * radius))
				{
					constexpr int PIECES = 12;
					for (int piece = 1; piece <= PIECES; ++piece)
					{
						const double t = static_cast<double>(piece) / PIECES;
						points.push_back(ToMillimeters(Along(Along(corner.position, out, merge * t), right, 2.0 * radius * (1.0 - t * t * (3.0 - 2.0 * t))), heightAt(merge * t)));
					}
				}
			}
			else
			{
				const double cut = std::min({ corner.radius * HalfTangent(cosine), inLength / 2.0, outLength / 2.0 });
				AddArc(Along(corner.position, in, -cut), corner.position, Along(corner.position, out, cut), cosine, [&](const Point2 &point, const double t, const bool middle)
				{
					if (middle)
						pointOf[i] = points.size();
					points.push_back(ToMillimeters(point, heightAt((2.0 * t - 1.0) * cut)));
				});
			}
		}

		RoundedPath rounded;
		rounded.path = TrafficPath(points);
		std::vector<int64_t> alongs(points.size(), 0);
		TrafficPoint last = points.empty() ? TrafficPoint{} : points.front();
		for (size_t i = 1; i < points.size(); ++i)
		{
			const int64_t x = points[i].x - last.x, z = points[i].z - last.z;
			const int64_t length = IntegerSqrt(x * x + z * z);
			alongs[i] = alongs[i - 1] + length;
			if (length > 0)
				last = points[i];
		}
		for (const size_t index : keptOf)
			rounded.corners.push_back(alongs[pointOf[index]]);
		return rounded;
	}

	ParkingTurn GetParkingTurn(const Point2 &line, const Point2 &direction, const Point2 &rampStart, const Point2 &heading, const double radius)
	{
		ParkingTurn turn;
		const Point2 across{ rampStart.x - line.x, rampStart.z - line.z };
		const double distance = Length(across);
		if (distance <= SAME_PLACE)
		{
			turn.points.push_back(rampStart);
			return turn;
		}
		const auto add = [&](const Point2 &point, double, bool) { turn.points.push_back(point); };

		// Where the line through the ramp start's heading crosses the taxi line
		constexpr double LEAST_ANGLE = 0.26;	// Sine of 15 degrees
		if (const double cross = direction.x * heading.z - direction.z * heading.x; std::abs(cross) > LEAST_ANGLE)
		{
			const double offset = (across.x * heading.z - across.z * heading.x) / cross;
			const Point2 corner = Along(line, direction, offset);
			const double straight = Dot({ rampStart.x - corner.x, rampStart.z - corner.z }, heading);
			if (straight > SAME_PLACE && std::abs(offset) <= 1.5 * distance + 5.0)
			{
				const double cosine = Dot(direction, heading);
				const double cut = std::min(radius * HalfTangent(cosine), straight);
				turn.offset = offset - cut;
				AddArc(Along(corner, direction, -cut), corner, Along(corner, heading, cut), cosine, add);
				if (cut < straight)
					turn.points.push_back(rampStart);
				else
					turn.points.back() = rampStart;
				return turn;
			}
		}

		// A curve from the one direction into the other
		turn.offset = -std::min(distance, radius);
		const Point2 start = Along(line, direction, turn.offset);
		const double handle = 0.55 * Length({ rampStart.x - start.x, rampStart.z - start.z });
		const Point2 first = Along(start, direction, handle), second = Along(rampStart, heading, -handle);
		constexpr int PIECES = 16;
		for (int i = 0; i <= PIECES; ++i)
		{
			const double t = static_cast<double>(i) / PIECES, u = 1.0 - t;
			const double a = u * u * u, b = 3.0 * u * u * t, c = 3.0 * u * t * t, d = t * t * t;
			turn.points.push_back({ start.x * a + first.x * b + second.x * c + rampStart.x * d, start.z * a + first.z * b + second.z * c + rampStart.z * d });
		}
		return turn;
	}
}

// -------------------------------------------------------
