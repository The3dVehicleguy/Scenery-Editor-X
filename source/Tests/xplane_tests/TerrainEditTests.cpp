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
 * TerrainEditTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
// Height edits of the terrain: posts filled inside an outline, layers added up, and both applied to a base mesh so that its
// corners still meet, water stays level and everything that isn't edited is the very same.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_dsf.h>
#include <SceneryEditorX/xplane/xp_terrain.h>
#include <SceneryEditorX/xplane/xp_terrain_edit.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <string>
#include <utility>
#include <vector>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;
namespace fs = std::filesystem;
using Catch::Matchers::WithinAbs;

namespace
{
	constexpr double POST = 1.0 / TERRAIN_EDIT_POSTS_PER_DEGREE;
	constexpr double METERS_PER_DEGREE = 6371008.8 * std::numbers::pi / 180.0;

	TerrainRing Box(const double south, const double west, const double north, const double east)
	{
		return { { south, west }, { south, east }, { north, east }, { north, west } };
	}

	TerrainHeights Filled(const TerrainRing &ring, const TerrainFill &fill, TerrainHeights heights = {})
	{
		REQUIRE(FillTerrainHeights(heights, ring, fill) == TerrainFillResult::Done);
		CHECK(CheckTerrainHeights(heights).empty());
		return heights;
	}

	TerrainHeightStack Stack(const std::vector<TerrainHeights> &layers)
	{
		TerrainHeightStack stack;
		for (const TerrainHeights &layer : layers)
			stack.Add(layer);
		return stack;
	}

	/** @brief A tile of ground definitions: 0 water, 1 grass, 2 an overlay's. */
	DsfFile MakeTile(const std::vector<float> &elevation, const uint32_t posts)
	{
		DsfFile tile;
		tile.west = -73.0;
		tile.east = -72.0;
		tile.south = 41.0;
		tile.north = 42.0;
		tile.properties = { { "sim/west", "-73" }, { "sim/east", "-72" }, { "sim/south", "41" }, { "sim/north", "42" } };
		tile.terrainDefinitions = { "terrain_Water", "lib/g10/terrain10/grass.ter", "lib/g10/terrain10/apt_tmp_wet.ter" };
		if (posts > 0)
		{
			tile.rasterDefinitions = { "elevation" };
			DsfRaster raster;
			raster.name = "elevation";
			raster.version = 1;
			raster.bytesPerPixel = 2;
			raster.flags = 5;						// Signed whole meters, post-centric: what the Global Scenery has
			raster.width = raster.height = posts;
			raster.values = elevation;
			tile.rasters.push_back(raster);
		}
		return tile;
	}

	struct Corner
	{
		double longitude, latitude, height, normalEast = 0.0, normalNorth = 0.0;
	};

	DsfTerrainPatch Patch(const uint32_t definition, const std::vector<Corner> &corners, const uint8_t flags = DsfTerrainPatch::Physical)
	{
		DsfTerrainPatch patch;
		patch.definition = definition;
		patch.flags = flags;
		patch.planes = 5;
		for (const Corner &corner : corners)
			patch.points.insert(patch.points.end(), { corner.longitude, corner.latitude, corner.height, corner.normalEast, corner.normalNorth });
		for (uint32_t i = 0; i < corners.size(); ++i)
			patch.indices.push_back(i);
		return patch;
	}

	double HeightOf(const DsfFile &tile, const double *point)
	{
		return point[2] > DSF_ELEVATION_FROM_RASTER + 0.5 ? point[2]
			 : tile.FindRaster("elevation")->Sample(point[0], point[1], tile.west, tile.south, tile.east, tile.north);
	}
}

// -------------------------------------------------------

TEST_CASE("Ground without edits keeps the very same height", "[terrain-edit]")
{
	TerrainHeightStack stack;
	CHECK(stack.IsEmpty());
	CHECK(stack.At(-72.5, 41.5).IsNone());
	CHECK(stack.At(-72.5, 41.5).Apply(12.3456789012345) == 12.3456789012345);
	double west, south, east, north;
	CHECK_FALSE(stack.GetBounds(west, south, east, north));

	// A layer of untouched blocks is one without edits
	TerrainHeights nothing(1);
	stack.Add(nothing);
	stack.Add({});
	CHECK(stack.IsEmpty());
}

TEST_CASE("Raising an area raises the ground inside its outline alone", "[terrain-edit]")
{
	// Every quarter of the globe: posts are counted from longitude 0 and the equator both ways
	const double south = GENERATE(41.3, -33.9, -0.005);
	const double west = GENERATE(-72.05, 151.17, -0.004);
	const double north = south + 0.0101, east = west + 0.0121;
	const TerrainHeights heights = Filled(Box(south, west, north, east), { TerrainFill::Mode::Raise, 3.048, 0.0 });
	const TerrainHeightStack stack = Stack({ heights });

	CHECK(std::ranges::is_sorted(heights, [](const TerrainHeightBlock &a, const TerrainHeightBlock &b) { return std::pair(a.y, a.x) < std::pair(b.y, b.x); }));
	const TerrainHeightChange middle = stack.At(west + 0.006, south + 0.005);
	CHECK(middle.keep == 1.0);
	CHECK_THAT(middle.add, WithinAbs(3.048, 1e-12));
	CHECK_THAT(middle.Apply(100.0), WithinAbs(103.048, 1e-9));
	CHECK(stack.At(west - 1.01 * POST, south + 0.005).IsNone());
	CHECK(stack.At(east + 1.01 * POST, south + 0.005).IsNone());
	CHECK(stack.At(west + 0.006, south - 1.01 * POST).IsNone());
	CHECK(stack.At(west + 0.006, north + 1.01 * POST).IsNone());

	double boundsWest, boundsSouth, boundsEast, boundsNorth;
	REQUIRE(stack.GetBounds(boundsWest, boundsSouth, boundsEast, boundsNorth));
	CHECK((boundsWest <= west && boundsWest >= west - 1.5 * POST));
	CHECK((boundsSouth <= south && boundsSouth >= south - 1.5 * POST));
	CHECK((boundsEast >= east && boundsEast <= east + 1.5 * POST));
	CHECK((boundsNorth >= north && boundsNorth <= north + 1.5 * POST));

	const TerrainHeightsSummary summary = SummarizeTerrainHeights(heights);
	CHECK(summary.posts >= 36u * 43u);
	CHECK(summary.posts <= 37u * 44u);
	CHECK(summary.raises);
	CHECK_FALSE(summary.levels);
	CHECK_THAT(summary.lowestRaise, WithinAbs(3.048, 1e-12));
	CHECK_THAT(summary.highestRaise, WithinAbs(3.048, 1e-12));
}

TEST_CASE("Between posts the change is bilinear and has no steps, across blocks too", "[terrain-edit]")
{
	const TerrainHeightStack stack = Stack({ Filled(Box(41.30, -72.06, 41.33, -72.02), { TerrainFill::Mode::Raise, 30.0, 700.0 }) });
	// Along a line through several blocks: no step over an inch between places 4 inches apart
	double last = stack.At(-72.0605, 41.3141).add;
	double steepest = 0.0, highest = 0.0;
	for (int i = 1; i <= 40000; ++i)
	{
		const double add = stack.At(-72.0605 + i * 1.03e-6, 41.3141).add;
		steepest = std::max(steepest, std::abs(add - last));
		highest = std::max(highest, add);
		last = add;
	}
	CHECK(steepest < 0.0254);
	CHECK_THAT(highest, WithinAbs(30.0, 0.0015));

	// Halfway between two posts: their mean
	const int column = static_cast<int>(std::floor(-72.0585 * TERRAIN_EDIT_POSTS_PER_DEGREE)), row = static_cast<int>(std::floor(41.3141 * TERRAIN_EDIT_POSTS_PER_DEGREE));
	const double a = stack.At(column * POST, row * POST).add, b = stack.At((column + 1) * POST, row * POST).add;
	REQUIRE(a != b);
	CHECK_THAT(stack.At((column + 0.5) * POST, row * POST).add, WithinAbs((a + b) / 2.0, 1e-6));
}

TEST_CASE("A blend fades to nothing at the outline", "[terrain-edit]")
{
	const TerrainRing ring = Box(41.30, -72.06, 41.33, -72.02);
	const TerrainHeightStack stack = Stack({ Filled(ring, { TerrainFill::Mode::Raise, 10.0, 300.0 }) });
	double last = 0.0;
	for (int post = 0; post <= 20; ++post)
	{
		const double add = stack.At(-72.04, 41.30 + post * POST).add;
		CHECK(add >= last);
		if (post == 0)
			CHECK(add < 0.01);
		if (post * POST * METERS_PER_DEGREE > 300.0)
			CHECK_THAT(add, WithinAbs(10.0, 1e-9));
		last = add;
	}
	// Halfway in, half of it
	const double halfway = 150.0 / METERS_PER_DEGREE;
	CHECK_THAT(stack.At(-72.04, 41.30 + halfway).add, WithinAbs(5.0, 0.35));
}

TEST_CASE("Leveling replaces the ground's height, raising follows it", "[terrain-edit]")
{
	const TerrainRing ring = Box(41.30, -72.06, 41.33, -72.02);
	const TerrainHeights raised = Filled(ring, { TerrainFill::Mode::Raise, 10.0, 0.0 });
	const TerrainHeights leveled = Filled(ring, { TerrainFill::Mode::Level, 5.0, 0.0 });
	const auto at = [](const TerrainHeightStack &stack, const double height) { return stack.At(-72.04, 41.31).Apply(height); };

	CHECK_THAT(at(Stack({ raised }), 7.0), WithinAbs(17.0, 1e-9));
	CHECK_THAT(at(Stack({ leveled }), 7.0), WithinAbs(5.0, 1e-9));
	CHECK_THAT(at(Stack({ leveled }), 700.0), WithinAbs(5.0, 1e-9));
	// The order of the layers counts: the upper one has the last word
	CHECK_THAT(at(Stack({ raised, leveled }), 7.0), WithinAbs(5.0, 1e-9));
	CHECK_THAT(at(Stack({ leveled, raised }), 7.0), WithinAbs(15.0, 1e-9));

	const TerrainHeightsSummary summary = SummarizeTerrainHeights(leveled);
	CHECK(summary.levels);
	CHECK_FALSE(summary.raises);
	CHECK_THAT(summary.lowestLevel, WithinAbs(5.0, 1e-12));
}

TEST_CASE("Changes made one after the other in a layer add up like layers do", "[terrain-edit]")
{
	const TerrainRing first = Box(41.30, -72.06, 41.33, -72.02), second = Box(41.31, -72.05, 41.34, -72.01);
	const TerrainFill raise{ TerrainFill::Mode::Raise, 4.0, 200.0 }, level{ TerrainFill::Mode::Level, 25.0, 250.0 }, lower{ TerrainFill::Mode::Raise, -1.5, 100.0 };
	const TerrainHeightStack one = Stack({ Filled(second, lower, Filled(second, level, Filled(first, raise))) });
	const TerrainHeightStack three = Stack({ Filled(first, raise), Filled(second, level), Filled(second, lower) });
	int compared = 0;
	for (int row = 41 * 3600 + 1060; row < 41 * 3600 + 1240; row += 7)
	{
		for (int column = -72 * 3600 - 230; column < -72 * 3600 - 20; column += 5)
		{
			const double height = 12.5;
			CHECK_THAT(one.At(column * POST, row * POST).Apply(height), WithinAbs(three.At(column * POST, row * POST).Apply(height), 0.0025));
			++compared;
		}
	}
	CHECK(compared > 1000);

	// Taking back what was added leaves nothing behind
	const TerrainFill back{ TerrainFill::Mode::Raise, -4.0, 200.0 };
	CHECK(Filled(first, back, Filled(first, raise)).empty());
}

TEST_CASE("A fill that can't be done changes nothing and says why", "[terrain-edit]")
{
	const TerrainRing ring = Box(41.30, -72.06, 41.33, -72.02);
	const TerrainHeights before = Filled(ring, { TerrainFill::Mode::Raise, 4.0, 200.0 });
	const auto refusal = [&before](const TerrainRing &outline, const TerrainFill &fill)
	{
		TerrainHeights heights = before;
		const TerrainFillResult result = FillTerrainHeights(heights, outline, fill);
		CHECK(heights == before);
		return result;
	};
	const TerrainFill raise{ TerrainFill::Mode::Raise, 1.0, 0.0 };
	CHECK(refusal({ { 41.3, -72.0 }, { 41.4, -72.0 } }, raise) == TerrainFillResult::TooFewCorners);
	CHECK(refusal(ring, { TerrainFill::Mode::Raise, 20000.5, 0.0 }) == TerrainFillResult::OutOfRange);
	CHECK(refusal(ring, { TerrainFill::Mode::Level, std::nan(""), 0.0 }) == TerrainFillResult::OutOfRange);
	CHECK(refusal(ring, { TerrainFill::Mode::Raise, 1.0, -1.0 }) == TerrainFillResult::OutOfRange);
	CHECK(refusal({ { 41.3, -72.0 }, { 41.4, -72.0 }, { 91.0, -72.1 } }, raise) == TerrainFillResult::OffGlobe);
	CHECK(refusal({ { 41.3, -72.0 }, { 41.4, -72.0 }, { std::nan(""), -72.1 } }, raise) == TerrainFillResult::OffGlobe);
	CHECK(refusal(Box(41.0, -73.0, 42.01, -72.0), raise) == TerrainFillResult::TooLarge);
}

TEST_CASE("A whole tile can be changed at once, and its neighbors keep their height", "[terrain-edit]")
{
	const auto [south, west] = GENERATE(std::pair(41.0, -73.0), std::pair(-1.0, 179.0));
	const TerrainHeightStack stack = Stack({ Filled(Box(south, west, south + 1.0, west + 1.0), { TerrainFill::Mode::Raise, 10.0, 0.0 }) });
	CHECK(stack.GetTiles() == std::vector<std::pair<int, int>>{ { static_cast<int>(south), static_cast<int>(west) } });
	CHECK(stack.At(west + 0.5, south + 0.5).add == 10.0);
	CHECK(stack.At(west + POST, south + POST).add == 10.0);
	CHECK(stack.At(west, south + 0.5).IsNone());
	CHECK(stack.At(west + 0.5, south + 1.0).IsNone());
}

TEST_CASE("Blocks from a bad merge are found", "[terrain-edit]")
{
	TerrainHeights heights = Filled(Box(41.30, -72.06, 41.33, -72.02), { TerrainFill::Mode::Raise, 4.0, 0.0 });
	REQUIRE(heights.size() > 2);
	const std::string name = "block " + std::to_string(heights[1].x) + ", " + std::to_string(heights[1].y);
	{
		TerrainHeights broken = heights;
		broken.push_back(broken[1]);
		CHECK(CheckTerrainHeights(broken) == name + " is there twice");
		// Counted once all the same
		CHECK(Stack({ broken }).At(-72.04, 41.31).add == Stack({ heights }).At(-72.04, 41.31).add);
	}
	{
		TerrainHeights broken = heights;
		broken[1].cover[3][4] = -1;
		CHECK(CheckTerrainHeights(broken) == name + " has a cover of -1 (0 to 1000000)");
		broken[1].cover[3][4] = 0;
		broken[1].add[0][0] = 20000001;
		CHECK(CheckTerrainHeights(broken) == name + " has a height of 20000001 mm, which is out of range");
	}
	{
		TerrainHeights broken(1);
		broken[0].x = 30000;
		CHECK(CheckTerrainHeights(broken) == "block 30000, 0 isn't on the globe");
	}
	for (const int32_t far : { 100000000, -8000000, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max() })
	{
		// One mistyped digit costs that block: no tile nobody has, and the rest counts
		TerrainHeights broken = heights;
		broken[1].x = far;
		TerrainHeights rest = heights;
		rest.erase(rest.begin() + 1);
		CHECK_FALSE(CheckTerrainHeights(broken).empty());
		CHECK_FALSE(IsTerrainBlockOnGlobe(far, broken[1].y));
		CHECK_FALSE(IsTerrainBlockOnGlobe(0, far));
		CHECK(Stack({ broken }).GetTiles() == Stack({ rest }).GetTiles());
		TerrainHeightStack stack = Stack({ { broken[1] }, broken });
		CHECK(stack.Holds({ &broken }));
	}
	CHECK(CheckTerrainHeights({}).empty());
}

// -------------------------------------------------------

TEST_CASE("Edits applied to a base mesh move its corners and leave the water level", "[terrain-edit]")
{
	// 41 x 41 posts of whole meters; the ground climbs 1 m a post to the east
	std::vector<float> elevation;
	for (int row = 0; row < 41; ++row)
		for (int column = 0; column < 41; ++column)
			elevation.push_back(static_cast<float>(100 + column));
	DsfFile tile = MakeTile(elevation, 41);
	constexpr double RASTER = DSF_ELEVATION_FROM_RASTER;
	tile.terrainPatches = {
		Patch(0, { { -72.52, 41.50, 80.0 }, { -72.50, 41.50, 80.0 }, { -72.50, 41.52, 80.0 } }),						// Water
		Patch(1, { { -72.50, 41.50, 80.0 }, { -72.48, 41.51, 120.25 }, { -72.50, 41.52, 80.0 } }),						// Its shore and a corner of its own height
		Patch(1, { { -72.48, 41.51, 120.25 }, { -72.46, 41.513, RASTER }, { -72.47, 41.53, RASTER } }),
		Patch(2, { { -72.48, 41.51, 120.25 }, { -72.46, 41.513, RASTER }, { -72.47, 41.53, RASTER } }, DsfTerrainPatch::Overlay),
		Patch(1, { { -72.10, 41.10, RASTER }, { -72.11, 41.10, 77.5, 0.25, -0.125 }, { -72.10, 41.11, RASTER } }),		// Far away
	};
	const DsfFile before = tile;

	SECTION("nothing to apply")
	{
		const TerrainHeightsReport report = ApplyTerrainHeights(tile, TerrainHeightStack());
		CHECK((report.corners == 0 && report.posts == 0 && report.shoreCorners == 0));
		CHECK(FindDsfDifference(before, tile).empty());
	}
	SECTION("raised")
	{
		const TerrainHeightStack stack = Stack({ Filled(Box(41.45, -72.55, 41.55, -72.42), { TerrainFill::Mode::Raise, 10.5, 0.0 }) });
		const TerrainHeightsReport report = ApplyTerrainHeights(tile, stack);
		CHECK(report.corners == 3);
		CHECK(report.shoreCorners == 2);
		CHECK(report.posts > 0);
		CHECK_THAT(report.lowestChange, WithinAbs(10.5, 1e-9));
		CHECK_THAT(report.highestChange, WithinAbs(10.5, 1e-9));

		CHECK(tile.terrainPatches[0].points == before.terrainPatches[0].points);
		CHECK(tile.terrainPatches[1].GetPoint(0)[2] == 80.0);
		CHECK(tile.terrainPatches[1].GetPoint(2)[2] == 80.0);
		CHECK_THAT(tile.terrainPatches[1].GetPoint(1)[2], WithinAbs(130.75, 1e-9));
		for (const uint32_t corner : { 1u, 2u })
		{
			const double *point = tile.terrainPatches[2].GetPoint(corner);
			CHECK_THAT(point[2], WithinAbs(HeightOf(before, before.terrainPatches[2].GetPoint(corner)) + 10.5, 1e-4));
			CHECK((point[3] == 0.0 && point[4] == 0.0));		// Still shaded by the raster
		}
		// Patches that share corners still meet
		CHECK(tile.terrainPatches[2].points == tile.terrainPatches[3].points);
		CHECK(tile.terrainPatches[2].GetPoint(0)[2] == tile.terrainPatches[1].GetPoint(1)[2]);
		CHECK(tile.terrainPatches[4].points == before.terrainPatches[4].points);

		const DsfRaster &raster = *tile.FindRaster("elevation");
		CHECK(raster.At(20, 20) == 130.5f);
		CHECK(raster.At(0, 0) == 100.0f);
		CHECK((raster.flags & 3) == 2);
		CHECK(raster.bytesPerPixel == 2);
		CHECK(raster.scale == 1.0f / 128.0f);
		CHECK(raster.offset == 100.0f);
	}
	SECTION("written and read again")
	{
		const TerrainHeightStack stack = Stack({ Filled(Box(41.45, -72.55, 41.55, -72.42), { TerrainFill::Mode::Raise, -3.3, 1500.0 }) });
		ApplyTerrainHeights(tile, stack);
		std::vector<uint8_t> bytes;
		std::string error;
		const bool written = WriteDsf(tile, bytes, &error);
		INFO(error);
		REQUIRE(written);
		DsfReadOptions options;
		options.terrain = options.rasters = true;
		DsfFile read;
		REQUIRE(ReadDsf(bytes.data(), bytes.size(), read, options, &error));
		CHECK(FindDsfDifference(tile, read, DsfMatch::Written).empty());
		// Whole meters that weren't edited come back exactly
		const DsfRaster &raster = *read.FindRaster("elevation");
		for (uint32_t row = 0; row < raster.height; ++row)
			for (uint32_t column = 0; column < raster.width; ++column)
				if (tile.FindRaster("elevation")->At(column, row) == before.FindRaster("elevation")->At(column, row))
					CHECK(raster.At(column, row) == before.FindRaster("elevation")->At(column, row));
	}
}

TEST_CASE("A corner on the shore in one of two tiles stays in both", "[terrain-edit]")
{
	// Water up to the border in the western tile, land on the other side of it, which stores the places a little off
	constexpr double OFF = 6e-7;
	const auto make = [](const double west)
	{
		DsfFile tile = MakeTile({}, 0);
		tile.west = west;
		tile.east = west + 1.0;
		return tile;
	};
	DsfFile western = make(-73.0), eastern = make(-72.0);
	western.terrainPatches = {
		Patch(0, { { -72.0, 41.50, 2.0 }, { -72.0, 41.51, 2.0 }, { -72.01, 41.505, 2.0 } }),
		Patch(1, { { -72.0, 41.51, 2.0 }, { -72.0, 41.52, 9.0 }, { -72.01, 41.515, 8.0 } }),
	};
	eastern.terrainPatches = {
		Patch(1, { { -72.0 + OFF, 41.50 + OFF, 2.0 }, { -72.0, 41.51 - OFF, 2.0 }, { -71.99, 41.505, 5.0 } }),
		Patch(1, { { -72.0, 41.51 - OFF, 2.0 }, { -72.0, 41.52, 9.0 }, { -71.99, 41.515, 8.0 } }),
	};
	TerrainShore westernShore, easternShore;
	AddTerrainBorderShore(western, westernShore);
	AddTerrainBorderShore(eastern, easternShore);
	CHECK(westernShore == TerrainShore{ { 41.50, -72.0 }, { 41.51, -72.0 } });		// Not the corner inside the tile
	CHECK(easternShore.empty());

	const TerrainHeightStack raised = Stack({ Filled(Box(41.4, -72.1, 41.6, -71.9), { TerrainFill::Mode::Raise, 50.0, 0.0 }) });
	DsfFile alone = eastern;
	ApplyTerrainHeights(alone, raised);
	CHECK(alone.terrainPatches[0].GetPoint(0)[2] == 52.0);							// What it takes the other tile for
	const TerrainHeightsReport west = ApplyTerrainHeights(western, raised, easternShore), east = ApplyTerrainHeights(eastern, raised, westernShore);
	CHECK(west.shoreCorners == 1);
	CHECK(east.shoreCorners == 2);
	CHECK(eastern.terrainPatches[0].GetPoint(0)[2] == 2.0);
	CHECK(eastern.terrainPatches[0].GetPoint(1)[2] == 2.0);
	CHECK(eastern.terrainPatches[1].GetPoint(0)[2] == 2.0);
	CHECK(western.terrainPatches[1].GetPoint(0)[2] == 2.0);
	CHECK(western.terrainPatches[1].GetPoint(1)[2] == 59.0);
	CHECK(eastern.terrainPatches[1].GetPoint(1)[2] == 59.0);
	CHECK(eastern.terrainPatches[0].GetPoint(2)[2] == 55.0);
}

TEST_CASE("Corners beside an edit keep the height the raster gave them", "[terrain-edit]")
{
	// One post of the coarse raster is raised; corners in the cells around it that the edit doesn't reach must stay
	DsfFile tile = MakeTile(std::vector<float>(41 * 41, 50.0f), 41);
	const double postLon = -72.5, postLat = 41.5;
	tile.terrainPatches = {
		Patch(1, { { postLon + 0.012, postLat, DSF_ELEVATION_FROM_RASTER }, { postLon + 0.02, postLat + 0.01, DSF_ELEVATION_FROM_RASTER }, { postLon + 0.3, postLat, DSF_ELEVATION_FROM_RASTER } }),
		Patch(0, { { postLon, postLat - 0.0004, DSF_ELEVATION_FROM_RASTER }, { postLon + 0.001, postLat - 0.01, DSF_ELEVATION_FROM_RASTER }, { postLon - 0.001, postLat - 0.01, DSF_ELEVATION_FROM_RASTER } }),
	};
	const TerrainHeightsReport report = ApplyTerrainHeights(tile, Stack({ Filled(Box(postLat - 0.001, postLon - 0.001, postLat + 0.001, postLon + 0.001), { TerrainFill::Mode::Raise, 40.0, 0.0 }) }));
	CHECK(report.posts == 1);
	CHECK(report.corners == 0);
	CHECK(tile.FindRaster("elevation")->At(20, 20) == 90.0f);
	const DsfTerrainPatch &ground = tile.terrainPatches[0], &water = tile.terrainPatches[1];
	CHECK(ground.GetPoint(0)[2] == 50.0);
	CHECK(ground.GetPoint(1)[2] == 50.0);
	CHECK(ground.GetPoint(2)[2] == DSF_ELEVATION_FROM_RASTER);		// Two cells away: nothing changed around it
	for (uint32_t i = 0; i < 3; ++i)
		CHECK(water.GetPoint(i)[2] == 50.0);
}

TEST_CASE("A corner's own normal turns with the slope an edit adds", "[terrain-edit]")
{
	// A 700 m wide ramp up to 70 m; the corner sits in its middle, where the blend is steepest: 1.5 times the mean slope
	DsfFile tile = MakeTile({}, 0);
	const double middle = 350.0 / METERS_PER_DEGREE;
	const double flat = 1e-9;		// Not 0, 0, which asks for the raster's slope
	tile.terrainPatches = { Patch(1, { { -72.5, 41.4 + middle, 10.0, flat, flat }, { -72.5, 41.45, 10.0, 0.3, 0.1 }, { -72.7, 41.45, 10.0, 0.3, 0.1 } }) };
	ApplyTerrainHeights(tile, Stack({ Filled(Box(41.4, -72.6, 41.5, -72.4), { TerrainFill::Mode::Raise, 70.0, 700.0 }) }));
	const double *steep = tile.terrainPatches[0].GetPoint(0), *top = tile.terrainPatches[0].GetPoint(1), *outside = tile.terrainPatches[0].GetPoint(2);
	const double slope = 0.15;
	CHECK_THAT(steep[4], WithinAbs(-slope / std::sqrt(1.0 + slope * slope), 0.004));
	CHECK_THAT(steep[3], WithinAbs(0.0, 1e-6));
	CHECK_THAT(top[2], WithinAbs(80.0, 1e-9));
	CHECK_THAT(top[3], WithinAbs(0.3, 1e-9));
	CHECK_THAT(top[4], WithinAbs(0.1, 1e-9));
	CHECK((outside[2] == 10.0 && outside[3] == 0.3 && outside[4] == 0.1));

	// Leveled ground is flat whatever it was
	ApplyTerrainHeights(tile, Stack({ Filled(Box(41.4, -72.6, 41.5, -72.4), { TerrainFill::Mode::Level, 5.0, 0.0 }) }));
	CHECK_THAT(top[2], WithinAbs(5.0, 1e-9));
	CHECK_THAT(top[3], WithinAbs(0.0, 1e-9));
	CHECK_THAT(top[4], WithinAbs(0.0, 1e-9));
}

TEST_CASE("An edited elevation raster gets the finest steps its range allows", "[terrain-edit]")
{
	const auto [highest, scale] = GENERATE(std::pair(500.0f, 1.0f / 128.0f), std::pair(1500.0f, 1.0f / 32.0f), std::pair(4000.0f, 1.0f / 16.0f), std::pair(8848.0f, 1.0f / 4.0f));
	std::vector<float> elevation(41 * 41, 0.0f);
	elevation[5] = highest;
	DsfFile tile = MakeTile(elevation, 41);
	ApplyTerrainHeights(tile, Stack({ Filled(Box(41.45, -72.55, 41.55, -72.42), { TerrainFill::Mode::Raise, 0.5, 0.0 }) }));
	const DsfRaster &raster = *tile.FindRaster("elevation");
	CHECK(raster.scale == scale);
	CHECK(raster.offset == 0.0f);
	CHECK((highest - raster.offset) / raster.scale <= 65535.0f);
	std::vector<uint8_t> bytes;
	std::string error;
	CHECK(WriteDsf(tile, bytes, &error));
	CHECK(error.empty());
}

TEST_CASE("A raster that is fine enough keeps its format", "[terrain-edit]")
{
	DsfFile tile = MakeTile(std::vector<float>(41 * 41, 10.0f), 41);
	DsfRaster &raster = tile.rasters[0];
	const TerrainHeightStack stack = Stack({ Filled(Box(41.45, -72.55, 41.55, -72.42), { TerrainFill::Mode::Raise, 0.5, 0.0 }) });
	SECTION("floating point")
	{
		raster.flags = 4;
		raster.bytesPerPixel = 4;
		ApplyTerrainHeights(tile, stack);
		CHECK((raster.flags == 4 && raster.bytesPerPixel == 4 && raster.scale == 1.0f && raster.offset == 0.0f));
	}
	SECTION("1/64 m steps")
	{
		raster.scale = 1.0f / 64.0f;
		ApplyTerrainHeights(tile, stack);
		CHECK((raster.flags == 5 && raster.scale == 1.0f / 64.0f));
	}
	SECTION("1/64 m steps that can't hold the new height")
	{
		raster.scale = 1.0f / 64.0f;
		ApplyTerrainHeights(tile, Stack({ Filled(Box(41.45, -72.55, 41.55, -72.42), { TerrainFill::Mode::Raise, 800.0, 0.0 }) }));
		CHECK((raster.flags == 6 && raster.scale == 1.0f / 64.0f && raster.offset == 10.0f));
	}
	CHECK(raster.At(20, 20) != 10.0f);
}

// -------------------------------------------------------

TEST_CASE("Places inside an outline, its area and its crossings", "[terrain-edit]")
{
	const TerrainRing ring{ { 41.0, -72.0 }, { 41.0, -71.9 }, { 41.1, -71.9 }, { 41.02, -71.95 }, { 41.1, -72.0 } };
	CHECK(IsInTerrainRing(ring, 41.01, -71.95));
	CHECK(IsInTerrainRing(ring, 41.08, -71.99));
	CHECK_FALSE(IsInTerrainRing(ring, 41.05, -71.95));		// In the notch
	CHECK_FALSE(IsInTerrainRing(ring, 41.05, -72.01));
	CHECK_FALSE(IsInTerrainRing({}, 41.05, -72.01));
	CHECK_FALSE(IsTerrainRingCrossed(ring));

	// A square mile, either way round
	const double side = 1609.344 / METERS_PER_DEGREE, width = side / std::cos((41.0 + side / 2.0) * std::numbers::pi / 180.0);
	TerrainRing mile = Box(41.0, -72.0, 41.0 + side, -72.0 + width);
	CHECK_THAT(GetTerrainRingArea(mile), WithinAbs(1609.344 * 1609.344, 1.0));
	std::ranges::reverse(mile);
	CHECK_THAT(GetTerrainRingArea(mile), WithinAbs(1609.344 * 1609.344, 1.0));
	CHECK(GetTerrainRingArea({ { 41.0, -72.0 }, { 41.1, -72.0 } }) == 0.0);

	CHECK(IsTerrainRingCrossed({ { 41.0, -72.0 }, { 41.1, -71.9 }, { 41.1, -72.0 }, { 41.0, -71.9 } }));						// A bow tie
	CHECK(IsTerrainRingCrossed({ { 41.0, -72.0 }, { 41.0, -71.0 }, { 41.5, -71.5 }, { 41.0, -71.5 }, { 41.5, -72.0 } }));	// A corner on another edge
	CHECK(IsTerrainRingCrossed({ { 41.0, -72.0 }, { 41.0, -71.0 }, { 41.0, -71.5 }, { 41.5, -71.5 } }));					// Straight back along an edge
	CHECK_FALSE(IsTerrainRingCrossed({ { 41.0, -72.0 }, { 41.0, -71.0 }, { 41.5, -71.5 } }));
	CHECK_FALSE(IsTerrainRingCrossed({ { 41.0, -72.0 }, { 41.0, -71.5 }, { 41.0, -71.0 }, { 41.5, -71.5 } }));				// A corner along a straight edge
}

// -------------------------------------------------------

TEST_CASE("A Global Scenery tile stays whole when it is edited", "[terrain-edit][xplane-install]")
{
	fs::path file;
	for (const fs::path &root : SceneryEditorX::VFS::FindXPlaneInstalls(12))
	{
		const fs::path candidate = root / "Global Scenery" / "X-Plane 12 Global Scenery" / "Earth nav data" / "+40-080" / "+41-073.dsf";
		if (fs::exists(candidate))
			file = candidate;
	}
	if (file.empty())
		SKIP("No X-Plane 12 with the tile of KGON");
	DsfReadOptions options;
	options.terrain = options.rasters = true;
	DsfFile tile;
	std::string error;
	REQUIRE(LoadDsf(file, tile, options, &error));
	const DsfFile before = tile;

	const TerrainRing ring = Box(41.30, -72.09, 41.36, -72.02);		// The airport, the Thames and Long Island Sound
	const TerrainHeightsReport report = ApplyTerrainHeights(tile, Stack({ Filled(ring, { TerrainFill::Mode::Raise, 3.048, 150.0 }) }));
	CHECK(report.corners > 50);
	CHECK(report.shoreCorners > 0);
	CHECK(report.posts > 100);
	CHECK_THAT(report.highestChange, WithinAbs(3.048, 1e-6));

	// Every corner by its place: no corner of a place that had one height may end up with two, and none outside may move
	const auto collect = [](const DsfFile &dsf)
	{
		std::map<std::pair<double, double>, std::set<double>> heights;
		for (const DsfTerrainPatch &patch : dsf.terrainPatches)
			for (uint32_t i = 0; i < patch.GetPointCount(); ++i)
				heights[{ patch.GetPoint(i)[0], patch.GetPoint(i)[1] }].insert(HeightOf(dsf, patch.GetPoint(i)));
		return heights;
	};
	const auto was = collect(before), is = collect(tile);
	REQUIRE(was.size() == is.size());
	size_t torn = 0, movedOutside = 0, moved = 0;
	for (const auto &[place, heights] : is)
	{
		const std::set<double> &old = was.at(place);
		torn += heights.size() > old.size() ? 1 : 0;
		if (heights == old)
			continue;
		++moved;
		movedOutside += IsInTerrainRing(ring, place.second, place.first) ? 0 : 1;
	}
	CHECK(torn == 0);
	CHECK(movedOutside == 0);
	CHECK(moved == report.corners);

	std::vector<uint8_t> bytes;
	const bool written = WriteDsf(tile, bytes, &error);
	INFO(error);
	REQUIRE(written);
	DsfFile read;
	REQUIRE(ReadDsf(bytes.data(), bytes.size(), read, options, &error));
	CHECK(FindDsfDifference(tile, read, DsfMatch::Written).empty());
}

TEST_CASE("Two Global Scenery tiles still meet once an edit went over their border", "[terrain-edit][xplane-install]")
{
	fs::path folder;
	for (const fs::path &root : SceneryEditorX::VFS::FindXPlaneInstalls(12))
	{
		const fs::path candidate = root / "Global Scenery" / "X-Plane 12 Global Scenery" / "Earth nav data" / "+40-080";
		if (fs::exists(candidate / "+41-073.dsf") && fs::exists(candidate / "+41-072.dsf"))
			folder = candidate;
	}
	if (folder.empty())
		SKIP("No X-Plane 12 with the tiles of KGON");
	DsfReadOptions options;
	options.terrain = options.rasters = true;
	options.overlays = false;
	DsfFile west, east;
	std::string error;
	REQUIRE(LoadDsf(folder / "+41-073.dsf", west, options, &error));
	REQUIRE(LoadDsf(folder / "+41-072.dsf", east, options, &error));

	// Corners on the border by latitude. The tiles store a few of them up to 2 millionths of a degree apart
	using Border = std::map<double, double>;
	const auto borderOf = [](const DsfFile &tile)
	{
		Border border;
		for (const DsfTerrainPatch &patch : tile.terrainPatches)
		{
			for (uint32_t i = 0; !patch.IsOverlay() && i < patch.GetPointCount(); ++i)
			{
				if (std::abs(patch.GetPoint(i)[0] + 72.0) < 1e-5)
					border[patch.GetPoint(i)[1]] = HeightOf(tile, patch.GetPoint(i));
			}
		}
		return border;
	};
	const auto gapsIn = [](const Border &a, const Border &b)
	{
		std::vector<double> gaps;
		for (const auto &[latitude, height] : a)
		{
			const auto twin = b.lower_bound(latitude - 5e-6);
			if (twin != b.end() && twin->first < latitude + 5e-6)
				gaps.push_back(height - twin->second);
		}
		return gaps;
	};
	const std::vector<double> before = gapsIn(borderOf(west), borderOf(east));
	REQUIRE(before.size() > 100);

	const TerrainHeightStack stack = Stack({ Filled(Box(41.02, -72.01, 41.98, -71.99), { TerrainFill::Mode::Raise, 15.24, 0.0 }) });
	TerrainShore westShore, eastShore;
	AddTerrainBorderShore(west, westShore);
	AddTerrainBorderShore(east, eastShore);
	CHECK(ApplyTerrainHeights(west, stack, eastShore).corners > 50);
	CHECK(ApplyTerrainHeights(east, stack, westShore).corners > 50);
	const std::vector<double> after = gapsIn(borderOf(west), borderOf(east));
	REQUIRE(after.size() == before.size());
	size_t torn = 0;
	for (size_t i = 0; i < before.size(); ++i)
		torn += std::abs(after[i] - before[i]) > 0.5 ? 1 : 0;
	CHECK(torn == 0);
}

TEST_CASE("The tiles edits reach, by the posts that hold a change", "[terrain-edit]")
{
	// One raised post, given as whole posts from longitude 0 and the equator
	const auto tilesOf = [](const int32_t x, const int32_t y)
	{
		const auto split = [](const int32_t post) { const int32_t block = post / TERRAIN_EDIT_BLOCK_POSTS - (post % TERRAIN_EDIT_BLOCK_POSTS < 0 ? 1 : 0); return std::pair(block, post - block * TERRAIN_EDIT_BLOCK_POSTS); };
		TerrainHeightBlock block;
		block.x = split(x).first;
		block.y = split(y).first;
		block.add[static_cast<size_t>(split(y).second)][static_cast<size_t>(split(x).second)] = 1000;
		TerrainHeightStack stack;
		stack.Add({ block });
		return stack.GetTiles();
	};
	using Tiles = std::vector<std::pair<int, int>>;
	constexpr int32_t DEGREE = TERRAIN_EDIT_POSTS_PER_DEGREE;
	CHECK(tilesOf(-72 * DEGREE + 5, 41 * DEGREE + 5) == Tiles{ { 41, -72 } });
	CHECK(tilesOf(-72 * DEGREE - 1, 41 * DEGREE + 5) == Tiles{ { 41, -73 } });			// Fades out right at the border
	CHECK(tilesOf(-72 * DEGREE, 41 * DEGREE + 5) == Tiles{ { 41, -73 }, { 41, -72 } });	// On it: both have corners there
	CHECK(tilesOf(-72 * DEGREE, 41 * DEGREE) == Tiles{ { 40, -73 }, { 40, -72 }, { 41, -73 }, { 41, -72 } });
	CHECK(tilesOf(0, -1) == Tiles{ { -1, -1 }, { -1, 0 } });
	CHECK(tilesOf(180 * DEGREE, 5) == Tiles{ { 0, -180 }, { 0, 179 } });
	CHECK(tilesOf(-180 * DEGREE, 5) == Tiles{ { 0, -180 }, { 0, 179 } });
	CHECK(TerrainHeightStack().GetTiles().empty());
}

TEST_CASE("A tile names the projects whose edits it holds", "[terrain-edit]")
{
	DsfFile tile;
	tile.properties = { { "sim/west", "-72" } };
	CHECK(GetTerrainProject(tile).empty());
	CHECK_FALSE(HasTerrainOfProject(tile, ""));
	SetTerrainProject(tile, "a");
	SetTerrainProject(tile, "a");
	CHECK(tile.properties.size() == 2);
	SetTerrainProject(tile, "b");
	CHECK(GetTerrainProject(tile) == "b");
	CHECK(HasTerrainOfProject(tile, "a"));
	CHECK(HasTerrainOfProject(tile, "b"));
	CHECK_FALSE(HasTerrainOfProject(tile, "c"));
}

TEST_CASE("A stack knows the layers it was made of", "[terrain-edit]")
{
	TerrainHeightBlock low, high;
	low.add[3][4] = 500;
	high.add[3][4] = 700;
	const TerrainHeights a = { low }, b = { high }, none;
	TerrainHeightStack stack;
	CHECK(stack.Holds({}));
	CHECK(stack.Holds({ &none }));
	stack.Add(a);
	stack.Add(b);
	CHECK(stack.Holds({ &a, &b }));
	CHECK(stack.Holds({ &a, &none, &b }));
	CHECK_FALSE(stack.Holds({ &b, &a }));
	CHECK_FALSE(stack.Holds({ &a }));
	CHECK_FALSE(stack.Holds({ &a, &b, &b }));
}
