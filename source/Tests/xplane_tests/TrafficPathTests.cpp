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
 * TrafficPathTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include <SceneryEditorX/xplane/xp_traffic_path.h>
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <set>
#include <vector>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;
using Catch::Approx;

namespace
{
	/** @brief Meters east and north of the datum. */
	Point2 At(const double east, const double north)
	{
		return { east, -north };
	}

	/** @brief The sharpest turn between two pieces of a path, degrees. */
	double SharpestTurn(const TrafficPath &path)
	{
		const std::vector<TrafficPoint> &points = path.GetPoints();
		double sharpest = 0.0;
		for (size_t i = 1; i + 1 < points.size(); ++i)
		{
			const double ax = static_cast<double>(points[i].x - points[i - 1].x), az = static_cast<double>(points[i].z - points[i - 1].z);
			const double bx = static_cast<double>(points[i + 1].x - points[i].x), bz = static_cast<double>(points[i + 1].z - points[i].z);
			sharpest = std::max(sharpest, std::abs(std::atan2(ax * bz - az * bx, ax * bx + az * bz)) * 57.29577951308232);
		}
		return sharpest;
	}

	/** @brief Unit vector of a heading in degrees. */
	Point2 Heading(const int degrees)
	{
		const double radians = degrees / 57.29577951308232;
		return { std::sin(radians), -std::cos(radians) };
	}

	double DistanceTo(const TrafficPoint &point, const Point2 &place)
	{
		const Point2 at = ToMeters(point);
		return std::hypot(at.x - place.x, at.z - place.z);
	}
}

// -------------------------------------------------------

TEST_CASE("Whole square roots round down", "[xplane][traffic]")
{
	CHECK(IntegerSqrt(-4) == 0);
	CHECK(IntegerSqrt(0) == 0);
	CHECK(IntegerSqrt(1) == 1);
	CHECK(IntegerSqrt(3) == 1);
	CHECK(IntegerSqrt(4) == 2);
	const int64_t large = 3037000499;	// Its square is the largest one 64 bits hold
	CHECK(IntegerSqrt(large * large) == large);
	CHECK(IntegerSqrt(large * large - 1) == large - 1);
	CHECK(IntegerSqrt(INT64_MAX) == large);
}

TEST_CASE("A length's last bit doesn't decide its whole millimeters", "[xplane][traffic]")
{
	// Halves are common: the middle between two places in whole millimeters is one, and platforms differ in the last bit of it
	int differ = 0, wrong = 0;
	for (int64_t halves = -200'001; halves <= 200'001; ++halves)
	{
		const double meters = static_cast<double>(halves) / 2000.0;
		const int64_t whole = ToMillimeters(meters);
		if (ToMillimeters(std::nextafter(meters, -1000.0)) != whole || ToMillimeters(std::nextafter(meters, 1000.0)) != whole)
			++differ;
		if (std::abs(2 * whole - halves) > 1)
			++wrong;
	}
	CHECK(differ == 0);
	CHECK(wrong == 0);
}

TEST_CASE("A turn cut at half of its first line begins at the same place on every platform", "[xplane][traffic]")
{
	// An aircraft that stands on whole millimeters, close to a crossing that is on one but for the last bit
	int differ = 0;
	for (int millimeters = 10'001; millimeters < 30'000; millimeters += 2)
	{
		const auto begin = [&](const double x) { return RoundCorners({ { { 250.0 + millimeters / 1000.0, -180.0 } }, { { x, -180.0 }, 0.0, 22.0 }, { { 250.0, -90.0 } } }).path.GetPoints()[1]; };
		if (begin(250.0) != begin(std::nextafter(250.0, 0.0)) || begin(250.0) != begin(std::nextafter(250.0, 1000.0)))
			++differ;
	}
	CHECK(differ == 0);
}

TEST_CASE("A traffic path is measured along the ground", "[xplane][traffic]")
{
	const TrafficPath path({ ToMillimeters(At(0.0, 0.0)), ToMillimeters(At(30.0, 40.0)), ToMillimeters(At(30.0, 40.0)), ToMillimeters(At(130.0, 40.0), 50.0) });
	REQUIRE(path.GetPoints().size() == 3);
	CHECK(path.GetAlongs() == std::vector<int64_t>{ 0, 50000, 150000 });
	CHECK(path.GetLength() == 150000);

	CHECK(path.At(25000) == ToMillimeters(At(15.0, 20.0)));
	CHECK(path.At(100000) == ToMillimeters(At(80.0, 40.0), 25.0));

	SECTION("Past its ends it stays at them")
	{
		CHECK(path.At(-1) == path.GetPoints().front());
		CHECK(path.At(150001) == path.GetPoints().back());
	}
	SECTION("The next point is the one ahead")
	{
		CHECK(path.GetNextPoint(-5) == 0);
		CHECK(path.GetNextPoint(0) == 1);
		CHECK(path.GetNextPoint(49999) == 1);
		CHECK(path.GetNextPoint(50000) == 2);
		CHECK(path.GetNextPoint(900000) == 2);
	}
	SECTION("An aircraft's tail is behind the start on the line of the first piece")
	{
		CHECK(path.GetPointBehind(-5000) == ToMillimeters(At(-3.0, -4.0)));
		CHECK(path.GetPointBehind(0) == path.At(0));
		CHECK(path.GetPointBehind(25000) == path.At(25000));
		CHECK(path.GetPointBehind(150001) == path.At(150001));
	}
	SECTION("Empty paths have no length")
	{
		CHECK(TrafficPath().IsEmpty());
		CHECK(TrafficPath().GetLength() == 0);
		CHECK(TrafficPath().At(10) == TrafficPoint{});
		CHECK(TrafficPath().GetPointBehind(-10) == TrafficPoint{});
	}
	SECTION("One place, however often it is given, has nothing behind it")
	{
		const TrafficPoint place = ToMillimeters(At(30.0, 40.0));
		const TrafficPath still({ place, place });
		CHECK(still.GetPoints().size() == 1);
		CHECK(still.GetPointBehind(-10) == place);
		CHECK(still.GetPointBehind(10) == place);
	}
}

TEST_CASE("An aircraft's main wheels follow its nose wheel along the path", "[xplane][traffic]")
{
	// East, then north
	const TrafficPath path({ ToMillimeters(At(0.0, 0.0)), ToMillimeters(At(100.0, 0.0)), ToMillimeters(At(100.0, 100.0)) });
	CHECK(path.GetHeading(50000, 10000) == Approx(90.0));
	CHECK(path.GetHeading(150000, 10000) == Approx(0.0).margin(1e-6));
	CHECK(path.GetHeading(110000, 20000) == Approx(45.0));	// 10 m around the corner, the main wheels 10 m before it

	SECTION("Straight back from the path's start")
	{
		CHECK(path.GetHeading(0, 10000) == Approx(90.0));
		CHECK(path.GetHeading(4000, 10000) == Approx(90.0));
	}
	SECTION("Every way of the compass")
	{
		CHECK(TrafficPath({ {}, ToMillimeters(At(0.0, -10.0)) }).GetHeading(5000, 1000) == Approx(180.0));
		CHECK(TrafficPath({ {}, ToMillimeters(At(-10.0, 0.0)) }).GetHeading(5000, 1000) == Approx(270.0));
	}
}

TEST_CASE("Corners of a path are rounded", "[xplane][traffic]")
{
	const RoundedPath rounded = RoundCorners({ { At(0.0, 0.0) }, { At(200.0, 0.0), 0.0, 25.0 }, { At(200.0, 200.0) } });
	REQUIRE(rounded.path.GetPoints().size() > 3);
	CHECK(rounded.path.GetPoints().front() == ToMillimeters(At(0.0, 0.0)));
	CHECK(rounded.path.GetPoints().back() == ToMillimeters(At(200.0, 200.0)));
	CHECK(SharpestTurn(rounded.path) < 25.0);
	CHECK(rounded.path.GetLength() < 400000);
	CHECK(rounded.path.GetLength() > 380000);

	SECTION("Each corner has its place along the path")
	{
		REQUIRE(rounded.corners.size() == 3);
		CHECK(rounded.corners[0] == 0);
		CHECK(rounded.corners[2] == rounded.path.GetLength());
		CHECK(rounded.corners[1] == Approx(rounded.path.GetLength() / 2).margin(1500));
		CHECK(DistanceTo(rounded.path.At(rounded.corners[1]), At(200.0, 0.0)) < 12.0);
	}
	SECTION("A turn takes no more than half of a short line")
	{
		const RoundedPath tight = RoundCorners({ { At(0.0, 0.0) }, { At(10.0, 0.0), 0.0, 25.0 }, { At(10.0, 10.0), 0.0, 25.0 }, { At(100.0, 10.0) } });
		REQUIRE(tight.corners.size() == 4);
		CHECK(tight.corners[1] < tight.corners[2]);
		CHECK(DistanceTo(tight.path.At((tight.corners[1] + tight.corners[2]) / 2), At(10.0, 5.0)) < 0.5);
	}
	SECTION("Without a radius the corner stays")
	{
		CHECK(RoundCorners({ { At(0.0, 0.0) }, { At(10.0, 0.0) }, { At(10.0, 10.0) } }).path.GetPoints().size() == 3);
	}
	SECTION("Corners on top of each other share a place")
	{
		const RoundedPath same = RoundCorners({ { At(0.0, 0.0) }, { At(50.0, 0.0), 0.0, 20.0 }, { At(50.0, 0.0), 0.0, 20.0 }, { At(50.0, 50.0) } });
		REQUIRE(same.corners.size() == 4);
		CHECK(same.corners[1] <= same.corners[2]);
		CHECK(SharpestTurn(same.path) < 25.0);
	}
	SECTION("Heights are kept")
	{
		const RoundedPath climb = RoundCorners({ { At(0.0, 0.0) }, { At(1000.0, 0.0), 100.0, 200.0 }, { At(1000.0, 1000.0), 200.0 } });
		REQUIRE(climb.corners.size() == 3);
		CHECK(climb.path.At(climb.corners[1]).height == Approx(100000).margin(3000));
		CHECK(climb.path.GetPoints().back().height == 200000);
	}
}

TEST_CASE("A right angle is rounded the same way whichever way it lies", "[xplane][traffic]")
{
	// The cosine of the turn is 0 but for the last bit, which isn't the same on every platform
	std::set<size_t> counts;
	for (int degrees = 0; degrees < 360; ++degrees)
	{
		const Point2 corner = At(123.4, 246.8), in = Heading(degrees), out = Heading(degrees + 90);
		counts.insert(RoundCorners({ { { corner.x - in.x * 100.0, corner.z - in.z * 100.0 } }, { corner, 0.0, 25.0 }, { { corner.x + out.x * 100.0, corner.z + out.z * 100.0 } } }).path.GetPoints().size());
	}
	CHECK(counts.size() == 1);
}

TEST_CASE("Turning back the way it came takes a half circle", "[xplane][traffic]")
{
	// To the end of a runway and back along it
	const RoundedPath back = RoundCorners({ { At(0.0, 0.0) }, { At(500.0, 0.0), 0.0, 15.0 }, { At(100.0, 0.0) } });
	REQUIRE(back.path.GetPoints().size() > 3);
	CHECK(SharpestTurn(back.path) < 40.0);
	CHECK(back.path.GetPoints().back() == ToMillimeters(At(100.0, 0.0)));
	CHECK(back.path.GetHeading(back.path.GetLength() - 1000, 5000) == Approx(270.0).margin(5.0));

	// To the right of the way it came: south of an eastbound line
	double south = 0.0;
	for (const TrafficPoint &point : back.path.GetPoints())
		south = std::max(south, ToMeters(point).z);
	CHECK(south == Approx(30.0).margin(1.0));
}

TEST_CASE("Room to get back onto the line is found whichever way the runway lies", "[xplane][traffic]")
{
	// A 58.5 m (192 ft) wide runway: a large aircraft's half circle, with exactly as much room behind it as the way back takes.
	// The last bits of the lengths, which differ between directions and platforms, must not decide whether it is taken
	std::set<size_t> counts;
	for (int degrees = 0; degrees < 360; ++degrees)
	{
		const double angle = degrees * 0.017453292519943295;
		const Point2 in{ std::sin(angle), -std::cos(angle) };
		const Point2 end = At(1000.0, -500.0);
		counts.insert(RoundCorners({ { { end.x - in.x * 500.0, end.z - in.z * 500.0 } }, { end, 0.0, 19.5 }, { { end.x - in.x * 78.0, end.z - in.z * 78.0 } } }).path.GetPoints().size());
	}
	CHECK(counts.size() == 1);
}

TEST_CASE("An aircraft turns off a taxi line onto a ramp start", "[xplane][traffic]")
{
	const Point2 east{ 1.0, 0.0 }, north{ 0.0, -1.0 };

	SECTION("Onto the line through the ramp start's heading")
	{
		const ParkingTurn turn = GetParkingTurn(At(100.0, 0.0), east, At(100.0, 60.0), north, 20.0);
		REQUIRE(turn.points.size() > 2);
		CHECK(turn.offset == Approx(-20.0));
		CHECK(turn.points.front().x == Approx(80.0));
		CHECK(turn.points.front().z == Approx(0.0).margin(1e-9));
		CHECK(turn.points.back().x == Approx(100.0));
		CHECK(turn.points.back().z == Approx(-60.0));
		std::vector<TrafficPoint> points;
		for (const Point2 &point : turn.points)
			points.push_back(ToMillimeters(point));
		const TrafficPath path(points);
		CHECK(SharpestTurn(path) < 25.0);
		CHECK(path.GetHeading(path.GetLength(), 15000) == Approx(0.0).margin(0.01));
	}
	SECTION("A ramp start at an angle is entered along it")
	{
		// Heading 30 degrees: its line meets the taxi line 34.6 m before the nearest place, and a 60 degree turn starts 11.5 m before that
		const Point2 heading{ 0.5, -std::sqrt(3.0) / 2.0 };
		const ParkingTurn turn = GetParkingTurn(At(100.0, 0.0), east, At(100.0, 60.0), heading, 20.0);
		REQUIRE(turn.points.size() > 2);
		CHECK(turn.offset == Approx(-46.2).margin(0.05));
		const Point2 last = turn.points.back(), before = turn.points[turn.points.size() - 2];
		CHECK(std::atan2(last.x - before.x, before.z - last.z) * 57.29577951308232 == Approx(30.0).margin(0.01));
	}
	SECTION("A ramp start close to the line turns as tight as it needs")
	{
		const ParkingTurn turn = GetParkingTurn(At(100.0, 0.0), east, At(100.0, 8.0), north, 20.0);
		CHECK(turn.offset == Approx(-8.0));
	}
	SECTION("A ramp start along the line is reached on a curve")
	{
		const ParkingTurn turn = GetParkingTurn(At(100.0, 0.0), east, At(100.0, 30.0), east, 20.0);
		REQUIRE(turn.points.size() > 4);
		CHECK(turn.offset < 0.0);
		const Point2 last = turn.points.back(), before = turn.points[turn.points.size() - 2];
		CHECK(last.x == Approx(100.0));
		CHECK(last.z == Approx(-30.0));
		CHECK(std::atan2(last.x - before.x, before.z - last.z) * 57.29577951308232 == Approx(90.0).margin(12.0));
	}
	SECTION("A ramp start on the line, but not along it, is reached the same way whichever way the line lies")
	{
		std::set<size_t> counts;
		for (int degrees = 0; degrees < 360; ++degrees)
		{
			const Point2 line = Heading(degrees);
			counts.insert(GetParkingTurn({}, line, { line.x * 40.0, line.z * 40.0 }, Heading(degrees + 60), 20.0).points.size());
		}
		CHECK(counts.size() == 1);
	}
	SECTION("On the line itself there is nothing to turn")
	{
		const ParkingTurn turn = GetParkingTurn(At(100.0, 0.0), east, At(100.0, 0.0), east, 20.0);
		CHECK(turn.offset == Approx(0.0).margin(1e-9));
		REQUIRE_FALSE(turn.points.empty());
		CHECK(turn.points.back().x == Approx(100.0));
	}
}
