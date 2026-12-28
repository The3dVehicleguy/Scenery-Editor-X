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
 * BaseMeshTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
// Base mesh tiles written back: a tile that was read whole comes out the same (terrain corner for corner, rasters cell for
// cell), what a read left out is never lost silently, and moved terrain still meets.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_dsf.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <vector>

// -------------------------------------------------------

using namespace SceneryEditorX::XPlane;
namespace fs = std::filesystem;
using Catch::Matchers::WithinAbs;

namespace
{
	/* @brief Little-endian bytes of a hand-built DSF, so the reader is tested against the format and not against the writer. */
	struct Bytes
	{
		std::vector<uint8_t> data;

		Bytes &U8(const uint32_t v) { data.push_back(static_cast<uint8_t>(v)); return *this; }
		Bytes &U16(const uint32_t v) { return U8(v & 0xFF).U8((v >> 8) & 0xFF); }
		Bytes &U32(const uint32_t v) { return U16(v & 0xFFFF).U16(v >> 16); }
		Bytes &F32(const float v)
		{
			uint32_t bits;
			std::memcpy(&bits, &v, sizeof(bits));
			return U32(bits);
		}
		Bytes &Text(const std::string &s)
		{
			data.insert(data.end(), s.begin(), s.end());
			return U8(0);
		}
		Bytes &Atom(const char *id, const Bytes &content)
		{
			for (int i = 3; i >= 0; --i)
				U8(static_cast<uint8_t>(id[i]));	// The id reads backwards in the file
			U32(static_cast<uint32_t>(content.data.size() + 8));
			data.insert(data.end(), content.data.begin(), content.data.end());
			return *this;
		}
	};

	struct RawPool
	{
		std::vector<std::pair<float, float>> scales;	// Scale, offset per plane
		std::vector<std::vector<uint32_t>> points;		// Raw values
		bool wide = false;
		uint32_t claimed = 0;							// Points the pool says it has, when that isn't how many it has
	};

	/* @brief A pool with its scales. Planes are differenced runs (encoding 3), as X-Plane's own tiles store them. */
	void PutPool(Bytes &out, const RawPool &pool)
	{
		Bytes content, scales;
		content.U32(pool.claimed != 0 ? pool.claimed : static_cast<uint32_t>(pool.points.size())).U8(static_cast<uint32_t>(pool.scales.size()));
		for (size_t plane = 0; plane < pool.scales.size(); ++plane)
		{
			content.U8(3);
			uint32_t last = 0;
			for (const std::vector<uint32_t> &point : pool.points)
			{
				content.U8(0x81);	// A run of one
				const uint32_t difference = point[plane] - last;
				if (pool.wide)
					content.U32(difference);
				else
					content.U16(difference & 0xFFFF);
				last = point[plane];
			}
			scales.F32(pool.scales[plane].first).F32(pool.scales[plane].second);
		}
		out.Atom(pool.wide ? "PO32" : "POOL", content).Atom(pool.wide ? "SC32" : "SCAL", scales);
	}

	constexpr std::pair<float, float> ELEVATION{ 65535.0f, -32768.0f }, NORMAL{ 2.0f, -1.0f }, ST{ 1.0f, 0.0f };

	struct TileParts
	{
		Bytes properties, commands, rasters, rasterNames;
		std::vector<RawPool> pools;
		Bytes extraAtom;		// Appended after the known ones
	};

	Bytes Commands16(const std::initializer_list<uint32_t> values)
	{
		Bytes bytes;
		for (const uint32_t value : values)
			bytes.U16(value);
		return bytes;
	}

	void Append(Bytes &out, const Bytes &more) { out.data.insert(out.data.end(), more.data.begin(), more.data.end()); }

	/**
	 * @brief Tile +47-123 the way X-Plane's Global Scenery is put together: terrain in 1/8 degree cells (two of them, and an
	 * overlay patch's pool with border s / t), strips, fans, ranges and triangles across pools, flags and LOD ranges that
	 * carry over, a forest, a curved draped polygon, two roads through a junction, an object heading 360, and rasters of
	 * every cell type, one of them empty.
	 */
	TileParts MakeTile()
	{
		TileParts tile;
		for (const char *text : { "sim/planet", "earth", "sim/creation_agent", "X-Plane Scenery Creator 0.9a", "sim/west", "-123", "sim/east", "-122",
								  "sim/north", "48", "sim/south", "47", "laminar/internal_revision", "1" })
			tile.properties.Text(text);

		// Pools 0 and 1: neighboring cells; their points along -122.5 are the same places, at one cell's end and the other's start
		RawPool west{ { { 0.125f, -122.625f }, { 0.125f, 47.5f }, ELEVATION, NORMAL, NORMAL }, {}, false };
		west.points = { { 60001, 1003, 32768 + 120, 32768, 32767 }, { 65535, 1007, 32768 + 133, 30000, 35011 }, { 65535, 9001, 0, 32768, 32768 }, { 60007, 9011, 32768 + 90, 32000, 32000 } };
		RawPool east{ { { 0.125f, -122.5f }, { 0.125f, 47.5f }, ELEVATION, NORMAL, NORMAL }, {}, false };
		east.points = { { 0, 1007, 32768 + 133, 30000, 35011 }, { 7013, 1009, 32768 + 140, 32768, 32768 }, { 7019, 9013, 32768 + 151, 32768, 32768 }, { 0, 9001, 0, 32768, 32768 } };
		RawPool border = east;
		border.scales.insert(border.scales.end(), { ST, ST });
		const uint32_t st[4][2] = { { 0, 0 }, { 65535, 3 }, { 65535, 65535 }, { 7, 65535 } };
		for (size_t i = 0; i < 4; ++i)
			border.points[i].insert(border.points[i].end(), { st[i][0], st[i][1] });
		// Polygons: a forest's points with their ring number stored as it is (scale 0), and a curve with its control points
		RawPool forest{ { { 0.25f, -122.75f }, { 0.25f, 47.25f }, { 0.0f, 0.0f } }, { { 1001, 2003, 0 }, { 3001, 2011, 0 }, { 3011, 4001, 1 }, { 1009, 4003, 7 } }, false };
		RawPool curve{ { { 0.125f, -122.75f }, { 0.125f, 47.25f }, { 0.125f, -122.75f }, { 0.125f, 47.25f } }, { { 11, 21, 31, 41 }, { 5001, 23, 5011, 53 }, { 5021, 6001, 5023, 6011 } }, false };
		RawPool object{ { { 0.125f, -122.75f }, { 0.125f, 47.25f }, { 360.0f, 0.0f } }, { { 1234, 4321, 65535 }, { 1235, 4322, 12345 } }, false };
		RawPool roads{ { { 1.0f, -123.0f }, { 1.0f, 47.0f }, { 65535.0f, -32768.0f }, { 0.0f, 0.0f } }, {}, true };
		const uint32_t ground = 32768u * 65537u, up = 32769u * 65537u;		// Levels 0 and 1 on that scale
		roads.points = { { 2000000001u, 2000000011u, ground, 1 }, { 2000100003u, 2000000017u, ground, 0 }, { 2000200003u, 2000300017u, up, 2 },
						 { 2000200003u, 2000300017u, up, 2 }, { 2000250007u, 2000350019u, up, 0 }, { 2000300011u, 2000400023u, ground, 3 } };
		tile.pools = { west, east, border, forest, curve, object, roads, RawPool{ roads.scales, {}, true } };

		Bytes &c = tile.commands;
		c.U8(1).U16(3).U8(3).U8(0).U8(13).U16(128).U16(0).U16(4);				// The forest: POLYGON_RANGE
		c.U8(1).U16(4).U8(3).U8(1).U8(12).U16(270).U8(3).U16(0).U16(1).U16(2);	// The curve: POLYGON
		c.U8(1).U16(5).U8(3).U8(0).U8(8).U16(0).U16(2);							// OBJECT_RANGE
		c.U8(3).U8(1).U8(18).U8(1).F32(0.0f).F32(-1.0f);						// A hard patch at any distance
		c.U8(1).U16(0).U8(26).U8(4).U16(0).U16(1).U16(3).U16(2);				// Strip
		c.U8(24).U8(3);
		Append(c, Commands16({ 0, 1, 1, 1, 0, 2 }));							// A triangle of both cells
		c.U8(16).U8(1).U16(1).U8(25).U16(0).U16(3);								// The next patch, same flags: TRIANGLE_RANGE
		c.U8(23).U8(3).U16(0).U16(2).U16(3);
		c.U8(3).U8(2).U8(18).U8(2).F32(0.0f).F32(40000.0f);						// An overlay patch up to 40 km
		c.U8(1).U16(2).U8(29).U8(4).U16(0).U16(1).U16(2).U16(3);				// Fan
		c.U8(17).U8(1).U8(23).U8(3).U16(0).U16(1).U16(2);						// Flags alone: the 40 km stay
		c.U8(1).U16(0).U8(3).U8(0).U8(2).U32(0).U8(6).U8(12).U8(10).U16(0).U16(3);	// Roads: definition, junction offset, type, CHAIN_RANGE
		c.U8(2).U32(3).U8(9).U8(3).U16(0).U16(1).U16(2);						// CHAIN from an offset of 3

		for (const char *name : { "elevation", "sea_level", "soundscape", "spr1", "depth" })
			tile.rasterNames.Text(name);
		const auto raster = [&tile](const uint32_t bytes, const uint32_t flags, const uint32_t width, const uint32_t height, const float scale, const float offset, const Bytes &cells)
		{
			tile.rasters.Atom("DEMI", Bytes().U8(1).U8(bytes).U16(flags).U32(width).U32(height).F32(scale).F32(offset)).Atom("DEMD", cells);
		};
		raster(2, 5, 3, 2, 1.0f, 0.0f, Commands16({ 100, 200, 65535, 0, 32767, 32768 }));	// Signed: -1 and -32768 too
		raster(2, 6, 2, 2, 0.05f, -500.0f, Commands16({ 0, 1, 40000, 65535 }));
		raster(1, 6, 0, 0, 1.0f, 0.0f, Bytes());
		raster(1, 6, 3, 1, 1.9945f, 0.0f, Bytes().U8(0).U8(77).U8(255));
		raster(4, 4, 2, 1, 1.0f, 0.0f, Bytes().F32(-12.3456f).F32(1.0e7f));
		return tile;
	}

	std::vector<uint8_t> Encode(const TileParts &tile)
	{
		Bytes terrain, objects, polygons, networks, pools;
		terrain.Text("terrain_Water").Text("lib/g10/terrain10/apt_tmp_wet.ter").Text("lib/g10/terrain10/grass.ter");
		objects.Text("lib/airport/windsock.obj");
		polygons.Text("lib/g8/autogen/forest.for").Text("lib/airport/ground/concrete.pol");
		networks.Text("lib/g10/roads.net");
		for (const RawPool &pool : tile.pools)
			PutPool(pools, pool);
		Bytes file;
		for (const char c : std::string("XPLNEDSF"))
			file.U8(static_cast<uint8_t>(c));
		file.U32(1);
		file.Atom("HEAD", Bytes().Atom("PROP", tile.properties));
		file.Atom("DEFN", Bytes().Atom("TERT", terrain).Atom("OBJT", objects).Atom("POLY", polygons).Atom("NETW", networks).Atom("DEMN", tile.rasterNames));
		file.Atom("GEOD", pools).Atom("CMDS", tile.commands);
		if (!tile.rasters.data.empty())
			file.Atom("DEMS", tile.rasters);
		Append(file, tile.extraAtom);
		const auto digest = Md5(file.data.data(), file.data.size());
		file.data.insert(file.data.end(), digest.begin(), digest.end());
		return file.data;
	}

	/**
	 * @brief The planes of the point pool selected where each terrain patch starts, from the bytes of a DSF WriteDsf wrote.
	 * A reader may take a patch's values per point from there (DSFTool does), before it sees any of the patch's corners.
	 */
	std::vector<uint32_t> GetPlanesAtPatchStarts(const std::vector<uint8_t> &file)
	{
		const auto number = [&file](const size_t at, const size_t bytes)
		{
			uint32_t value = 0;
			for (size_t i = 0; i < bytes; ++i)
				value |= static_cast<uint32_t>(file[at + i]) << (8 * i);
			return value;
		};
		std::vector<uint32_t> pools, planes;
		size_t from = 0, to = 0;
		const auto atoms = [&](const auto &self, size_t at, const size_t end) -> void
		{
			while (at + 8 <= end)
			{
				const std::string id{ static_cast<char>(file[at + 3]), static_cast<char>(file[at + 2]), static_cast<char>(file[at + 1]), static_cast<char>(file[at]) };
				const size_t size = number(at + 4, 4);
				if (id == "GEOD")
					self(self, at + 8, at + size);
				else if (id == "POOL")
					pools.push_back(number(at + 12, 1));
				else if (id == "CMDS")
				{
					from = at + 8;
					to = at + size;
				}
				at += size;
			}
		};
		atoms(atoms, 12, file.size() - 16);
		uint32_t pool = 0;
		for (size_t at = from; at < to;)
		{
			const uint32_t command = number(at++, 1);
			if (command >= 16 && command <= 18)
				planes.push_back(pools.at(pool));
			switch (command)
			{
				case 1: pool = number(at, 2); at += 2; break;
				case 2: case 5: case 8: case 10: case 25: at += 4; break;
				case 3: case 6: case 17: at += 1; break;
				case 4: case 7: at += 2; break;
				case 9: case 23: at += 1 + 2 * number(at, 1); break;
				case 12: at += 3 + 2 * number(at + 2, 1); break;
				case 13: at += 6; break;
				case 15: at += 5 + 2 * number(at + 2, 1); break;
				case 16: break;
				case 18: at += 9; break;
				case 24: at += 1 + 4 * number(at, 1); break;
				case 32: at += 1 + number(at, 1); break;
				default: FAIL("command " << command << " isn't one WriteDsf uses"); return planes;
			}
		}
		return planes;
	}

	DsfReadOptions Everything()
	{
		DsfReadOptions options;
		options.terrain = true;
		options.rasters = true;
		return options;
	}

	DsfFile Read(const std::vector<uint8_t> &bytes, const DsfReadOptions &options = Everything())
	{
		DsfFile dsf;
		std::string error;
		REQUIRE(ReadDsf(bytes.data(), bytes.size(), dsf, options, &error));
		CHECK(error.empty());
		return dsf;
	}

	std::vector<uint8_t> Write(const DsfFile &dsf)
	{
		std::vector<uint8_t> bytes;
		std::string error;
		const bool written = WriteDsf(dsf, bytes, &error);
		INFO(error);
		REQUIRE(written);
		return bytes;
	}

	std::string Refusal(const DsfFile &dsf)
	{
		std::vector<uint8_t> bytes;
		std::string error;
		CHECK_FALSE(WriteDsf(dsf, bytes, &error));
		CHECK(bytes.empty());
		return error;
	}

	bool Mentions(const std::vector<std::string> &parts, const std::string &text)
	{
		return std::ranges::any_of(parts, [&text](const std::string &part) { return part.find(text) != std::string::npos; });
	}

	/* @brief An X-Plane 12 install on this machine, or an empty path. */
	fs::path FindXPlane()
	{
		for (const fs::path &root : SceneryEditorX::VFS::FindXPlaneInstalls(12))
		{
			if (fs::exists(root / "Resources" / "default scenery"))
				return root;
		}
		return {};
	}

	/* @brief A flat tile +47-123 with nothing read behind it: one patch, a square of two triangles 100 m up. */
	DsfFile MakeNewTile()
	{
		DsfFile dsf;
		dsf.properties = { { "sim/west", "-123" }, { "sim/east", "-122" }, { "sim/south", "47" }, { "sim/north", "48" } };
		dsf.west = -123.0;
		dsf.east = -122.0;
		dsf.south = 47.0;
		dsf.north = 48.0;
		dsf.terrainDefinitions = { "lib/g10/terrain10/grass.ter" };
		DsfTerrainPatch &patch = dsf.terrainPatches.emplace_back();
		patch.planes = 5;
		for (const auto &[longitude, latitude] : { std::pair{ -123.0, 47.0 }, std::pair{ -122.0, 47.0 }, std::pair{ -122.0, 48.0 }, std::pair{ -123.0, 48.0 } })
			patch.points.insert(patch.points.end(), { longitude, latitude, 100.0, 0.0, 0.0 });
		patch.indices = { 0, 2, 1, 0, 3, 2 };
		return dsf;
	}
}

// -------------------------------------------------------

TEST_CASE("A base mesh tile read whole is written back the same", "[dsf][write][terrain]")
{
	const DsfFile read = Read(Encode(MakeTile()));
	CHECK(read.leftOut.empty());
	REQUIRE(read.terrainPatches.size() == 4);
	CHECK(read.terrainTriangleCount == 2 + 1 + 1 + 1 + 2 + 1);
	REQUIRE(read.rasters.size() == 5);
	CHECK(read.rasters[2].width == 0);
	CHECK(read.rasters[2].values.empty());
	REQUIRE(read.objects.size() == 2);
	CHECK(read.objects[0].heading == 360.0);
	REQUIRE(read.roads.size() == 2);
	CHECK(read.roads[0].endLevel == 1);

	const std::vector<uint8_t> bytes = Write(read);
	const auto digest = Md5(bytes.data(), bytes.size() - 16);
	CHECK(std::equal(digest.begin(), digest.end(), bytes.end() - 16));
	const DsfFile again = Read(bytes);
	CHECK(again.leftOut.empty());
	CHECK(FindDsfDifference(read, again) == "");

	// Not only close: the very same numbers, or triangles would no longer meet
	for (size_t p = 0; p < read.terrainPatches.size(); ++p)
	{
		const DsfTerrainPatch &a = read.terrainPatches[p], &b = again.terrainPatches[p];
		REQUIRE(a.indices.size() == b.indices.size());
		for (size_t c = 0; c < a.indices.size(); ++c)
			CHECK(std::equal(a.GetPoint(a.indices[c]), a.GetPoint(a.indices[c]) + a.planes, b.GetPoint(b.indices[c])));
	}
	for (size_t i = 0; i < read.objects.size(); ++i)
	{
		CHECK(read.objects[i].longitude == again.objects[i].longitude);
		CHECK(read.objects[i].heading == again.objects[i].heading);
	}
	for (size_t i = 0; i < read.polygons.size(); ++i)
		CHECK(read.polygons[i].windings[0][1].v == again.polygons[i].windings[0][1].v);
	for (size_t i = 0; i < read.roads.size(); ++i)
		CHECK(read.roads[i].points[1].longitude == again.roads[i].points[1].longitude);

	// The same bytes every time, and the next generation is no coarser either
	CHECK(Write(read) == bytes);
	CHECK(FindDsfDifference(read, Read(Write(again))) == "");
}

TEST_CASE("Corners at one place are stored alike in every patch that has them", "[dsf][write][terrain]")
{
	// The points at -122.5 are in two pools of the source, as the last column of one and the first of the other: written,
	// each place has one pair of raw values however many patches and plane counts use it
	const DsfFile again = Read(Write(Read(Encode(MakeTile()))));
	std::map<std::pair<int64_t, int64_t>, std::tuple<double, double, double>> places;
	size_t shared = 0;
	for (const DsfTerrainPatch &patch : again.terrainPatches)
	{
		for (uint32_t i = 0; i < patch.GetPointCount(); ++i)
		{
			const double *point = patch.GetPoint(i);
			const std::tuple exact(point[0], point[1], point[2]);
			const auto [it, added] = places.try_emplace({ std::llround(point[0] * 1e9), std::llround(point[1] * 1e9) }, exact);
			CHECK(it->second == exact);
			shared += added ? 0 : 1;
		}
	}
	CHECK(places.size() == 6);
	CHECK(shared >= 8);
}

TEST_CASE("A patch starts with a pool of its own planes selected", "[dsf][write][terrain]")
{
	// The forest and the object before the terrain have three planes, and the overlay patch two more than the others
	const DsfFile read = Read(Encode(MakeTile()));
	std::vector<uint32_t> expected;
	for (const DsfTerrainPatch &patch : read.terrainPatches)
		expected.push_back(patch.planes);
	CHECK(expected == std::vector<uint32_t>{ 5, 5, 7, 7 });
	CHECK(GetPlanesAtPatchStarts(Write(read)) == expected);
}

TEST_CASE("Heights keep their steps where cells with different ones meet", "[dsf][write][terrain]")
{
	// Custom meshes give each cell elevation steps of its own. The two cells share the places at -122.5: here the second
	// one's heights are in 1/15 m (scale 4369), which the first one's 1/85 m (scale 771) can't hold
	TileParts tile = MakeTile();
	RawPool &west = tile.pools[0], &east = tile.pools[1];
	west.scales[2] = { 771.0f, 0.0f };
	east.scales[2] = { 4369.0f, 100.0f };
	for (RawPool *pool : { &west, &east })
	{
		for (size_t i = 0; i < pool->points.size(); ++i)
			pool->points[i][2] = static_cast<uint32_t>(1001 + 7 * i);
	}
	const DsfFile read = Read(Encode(tile));
	const DsfFile again = Read(Write(read));
	CHECK(FindDsfDifference(read, again) == "");
	size_t exact = 0;
	for (size_t p = 0; p < read.terrainPatches.size(); ++p)
	{
		const DsfTerrainPatch &a = read.terrainPatches[p], &b = again.terrainPatches[p];
		for (size_t c = 0; c < a.indices.size(); ++c)
			exact += std::equal(a.GetPoint(a.indices[c]), a.GetPoint(a.indices[c]) + a.planes, b.GetPoint(b.indices[c])) ? 1 : 0;
	}
	CHECK(exact == read.terrainTriangleCount * 3);
}

TEST_CASE("A read says what it left out, and such a DSF isn't written", "[dsf][write][terrain]")
{
	const std::vector<uint8_t> bytes = Encode(MakeTile());
	DsfReadOptions options = Everything();
	std::string expected;
	SECTION("no terrain") { options.terrain = false; expected = "terrain patches (4)"; }
	SECTION("no rasters") { options.rasters = false; expected = "raster layers (5)"; }
	SECTION("some rasters") { options.rasterNames = { "elevation", "soundscape", "spr1", "depth" }; expected = "raster layer 'sea_level'"; }
	SECTION("no overlays") { options.overlays = false; expected = "objects, polygons and roads (5)"; }
	SECTION("an area")
	{
		options.areaWest = -122.6;
		options.areaSouth = 47.4;
		options.areaEast = -122.4;
		options.areaNorth = 47.6;
		expected = "everything outside the area read";
	}
	const DsfFile part = Read(bytes, options);
	CHECK(part.leftOut == std::vector<std::string>{ expected });
	const std::string refusal = Refusal(part);
	CHECK(refusal.find(expected) != std::string::npos);
}

TEST_CASE("A read says what is damaged or unknown to the editor", "[dsf][write][terrain]")
{
	TileParts tile = MakeTile();
	std::string expected;
	SECTION("an atom") { tile.extraAtom.Atom("NEWS", Bytes().U32(5)); expected = "atoms the editor doesn't know: NEWS"; }
	SECTION("a comment") { tile.commands.U8(32).U8(4).U16(9).U16(1); expected = "comments the editor doesn't know"; }
	SECTION("a property") { tile.properties.Text("sim/odd"); expected = "a property without a value"; }
	SECTION("a point past its pool's end") { tile.commands.U8(3).U8(1).U8(16).U8(1).U16(0).U8(23).U8(3).U16(0).U16(1).U16(9); expected = "terrain triangles with a corner the file doesn't have"; }
	SECTION("a polygon point past its pool's end") { tile.commands.U8(1).U16(3).U8(3).U8(0).U8(12).U16(0).U8(3).U16(0).U16(1).U16(9); expected = "polygon points the file doesn't have"; }
	SECTION("corners left over") { tile.commands.U8(3).U8(1).U8(16).U8(1).U16(0).U8(23).U8(4).U16(0).U16(1).U16(2).U16(3); expected = "terrain corners without a triangle"; }
	SECTION("patches of mixed planes") { tile.commands.U8(3).U8(1).U8(16).U8(24).U8(3).U16(0).U16(0).U16(0).U16(1).U16(2).U16(2); expected = "terrain corners with other planes than the rest of their patch"; }
	SECTION("terrain points without a place")
	{
		RawPool pool;
		pool.points = { { 1 }, { 2 }, { 3 } };
		SECTION("no planes") {}
		SECTION("one plane") { pool.scales = { { 0.125f, -122.625f } }; }
		tile.pools.push_back(pool);
		tile.commands.U8(3).U8(1).U8(16).U8(1).U16(6).U8(23).U8(3).U16(0).U16(1).U16(2);
		expected = "terrain triangles with a corner the file doesn't have";
		DsfReadOptions area = Everything();	// Its corners are looked at to place each triangle
		area.areaWest = -122.6;
		area.areaSouth = 47.4;
		area.areaEast = -122.4;
		area.areaNorth = 47.6;
		CHECK(FindDsfDifference(Read(Encode(MakeTile()), area), Read(Encode(tile), area)) == "");
	}
	SECTION("a chain range past its pool's end") { tile.commands.U8(1).U16(0).U8(3).U8(0).U8(2).U32(0).U8(10).U16(3).U16(9); expected = "road points the file doesn't have (3)"; }
	SECTION("a chain range past every number") { tile.commands.U8(1).U16(0).U8(3).U8(0).U8(2).U32(0xFFFFFFF0u).U8(10).U16(0).U16(0x20); expected = "road points the file doesn't have (32)"; }
	SECTION("a chain without a junction at its end") { tile.commands.U8(1).U16(0).U8(3).U8(0).U8(2).U32(0).U8(9).U8(2).U16(0).U16(1); expected = "road points outside two junctions"; }
	SECTION("a raster nobody named") { tile.rasters.Atom("DEMI", Bytes().U8(1).U8(1).U16(6).U32(1).U32(1).F32(1.0f).F32(0.0f)).Atom("DEMD", Bytes().U8(3)); expected = "raster layers without a name or without data"; }
	SECTION("a raster with more digits than a float has")
	{
		tile.rasterNames.Text("fine");
		tile.rasters.Atom("DEMI", Bytes().U8(1).U8(4).U16(5).U32(1).U32(1).F32(1.0f).F32(0.0f)).Atom("DEMD", Bytes().U32(123456789));
		expected = "digits of raster layer 'fine' a float can't hold";
	}
	const DsfFile dsf = Read(Encode(tile));
	INFO((dsf.leftOut.empty() ? std::string("nothing") : dsf.leftOut[0]));
	CHECK(Mentions(dsf.leftOut, expected));
	CHECK(dsf.leftOut.size() == 1);
	Refusal(dsf);
}

TEST_CASE("Damaged numbers don't ask for more than the file can hold", "[dsf][write][terrain]")
{
	TileParts tile = MakeTile();
	SECTION("a chain range that runs backwards past every number")
	{
		tile.commands.U8(1).U16(0).U8(3).U8(0).U8(2).U32(0xFFFFFFF0u).U8(10).U16(0x20).U16(0);
		const DsfFile dsf = Read(Encode(tile));
		CHECK(dsf.roads.size() == Read(Encode(MakeTile())).roads.size());
		CHECK(dsf.leftOut.empty());
	}
	SECTION("a pool of 50 million points without their values")
	{
		tile.pools[0].claimed = 50'000'000;
		const std::vector<uint8_t> bytes = Encode(tile);
		DsfFile dsf;
		std::string error;
		CHECK_FALSE(ReadDsf(bytes.data(), bytes.size(), dsf, Everything(), &error));
		CHECK(error == "Corrupt 16-bit point pool 0");
	}
	SECTION("a crowd of atoms the editor doesn't know")
	{
		for (int i = 0; i < 40; ++i)
			tile.extraAtom.Atom(("N" + std::to_string(100 + i)).c_str(), Bytes().U32(5));
		const DsfFile dsf = Read(Encode(tile));
		REQUIRE(dsf.leftOut.size() == 33);
		CHECK(dsf.leftOut.front() == "atoms the editor doesn't know: N100");
		CHECK(dsf.leftOut.back() == "other parts (8)");
		Refusal(dsf);
	}
}

TEST_CASE("Terrain that was moved still meets, and the rest stays where it was", "[dsf][write][terrain]")
{
	const DsfFile source = Read(Encode(MakeTile()));
	DsfFile edited = source;
	// Raise the corner the first three patches share (-122.5, second row) by a height the tile's 1 m steps can't hold, and
	// give another one a slightly different place
	const double *shared = source.terrainPatches[1].GetPoint(source.terrainPatches[1].indices[0]);
	const double longitude = shared[0], latitude = shared[1], before = shared[2];
	const double raised = before + 12.3456;
	size_t moved = 0;
	for (DsfTerrainPatch &patch : edited.terrainPatches)
	{
		for (uint32_t i = 0; i < patch.GetPointCount(); ++i)
		{
			double *point = patch.points.data() + static_cast<size_t>(i) * patch.planes;
			if (std::abs(point[0] - longitude) < 1e-9 && std::abs(point[1] - latitude) < 1e-9)
			{
				point[2] = raised;
				++moved;
			}
		}
	}
	CHECK(moved >= 4);
	double *place = edited.terrainPatches[0].points.data();
	place[0] += 0.0000123;
	const double newPlace = place[0];

	const DsfFile again = Read(Write(edited));
	REQUIRE(again.terrainPatches.size() == edited.terrainPatches.size());
	std::vector<double> heights;
	for (size_t p = 0; p < edited.terrainPatches.size(); ++p)
	{
		const DsfTerrainPatch &a = edited.terrainPatches[p], &b = again.terrainPatches[p];
		REQUIRE(a.indices.size() == b.indices.size());
		for (size_t c = 0; c < a.indices.size(); ++c)
		{
			const double *want = a.GetPoint(a.indices[c]), *got = b.GetPoint(b.indices[c]);
			if (want[2] == raised)
			{
				CHECK(got[0] == want[0]);	// Only its height changed
				CHECK(got[1] == want[1]);
				CHECK_THAT(got[2], WithinAbs(raised, 0.5 / 85.0 + 1e-9));
				heights.push_back(got[2]);
			}
			else if (want[0] == newPlace)
			{
				CHECK_THAT(got[0], WithinAbs(newPlace, 0.5 / 64.0 / 65535.0 + 1e-12));
				CHECK(got[2] == want[2]);
			}
			else
				CHECK(std::equal(want, want + a.planes, got));
		}
	}
	CHECK(FindDsfDifference(edited, again, DsfMatch::Written) == "");
	CHECK(FindDsfDifference(edited, again) != "");
	CHECK(heights.size() >= 4);
	CHECK(std::ranges::all_of(heights, [&heights](const double height) { return height == heights[0]; }));
}

TEST_CASE("Corners a last digit apart don't come apart when they are rounded", "[dsf][write][terrain]")
{
	// Three patches over the same 20 x 20 places, their heights a last digit apart, as pools of other offsets give them.
	// Raised by half a meter every height lies halfway between two of the 1/85 m steps
	DsfFile dsf = MakeNewTile();
	dsf.terrainPatches.clear();
	constexpr uint32_t SIDE = 20;
	for (int digit = -1; digit <= 1; ++digit)
	{
		DsfTerrainPatch &patch = dsf.terrainPatches.emplace_back();
		patch.planes = 5;
		for (uint32_t y = 0; y < SIDE; ++y)
		{
			for (uint32_t x = 0; x < SIDE; ++x)
			{
				const double height = 100.0 + (y * SIDE + x) * 7.0 / 85.0 + 0.5;
				patch.points.insert(patch.points.end(), { -122.9 + x * 0.01, 47.1 + y * 0.01, digit == 0 ? height : std::nextafter(height, digit * 1e9), 0.0, 0.0 });
			}
		}
		for (uint32_t y = 0; y + 1 < SIDE; ++y)
		{
			for (uint32_t x = 0; x + 1 < SIDE; ++x)
				patch.indices.insert(patch.indices.end(), { y * SIDE + x, y * SIDE + x + SIDE, y * SIDE + x + 1 });
		}
	}
	const DsfFile again = Read(Write(dsf));
	REQUIRE(again.terrainPatches.size() == 3);
	size_t apart = 0;
	for (size_t c = 0; c < again.terrainPatches[0].indices.size(); ++c)
	{
		const double *first = again.terrainPatches[0].GetPoint(again.terrainPatches[0].indices[c]);
		for (size_t p = 1; p < 3; ++p)
			apart += std::equal(first, first + 3, again.terrainPatches[p].GetPoint(again.terrainPatches[p].indices[c])) ? 0 : 1;
	}
	CHECK(apart == 0);
	CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");
}

TEST_CASE("Patches with nine planes are written to their last one", "[dsf][write][terrain]")
{
	// Ortho4XP's overlay patches: the photo's s / t, then the border's
	DsfFile dsf = MakeNewTile();
	DsfTerrainPatch &patch = dsf.terrainPatches[0];
	patch.planes = 9;
	patch.points.clear();
	for (const auto &[longitude, latitude] : { std::pair{ -123.0, 47.0 }, std::pair{ -122.0, 47.0 }, std::pair{ -122.0, 48.0 }, std::pair{ -123.0, 48.0 } })
		patch.points.insert(patch.points.end(), { longitude, latitude, 100.0, 0.0, 0.0, longitude + 123.0, latitude - 47.0, 0.37843, 0.30001 });
	const DsfFile again = Read(Write(dsf));
	CHECK(again.leftOut.empty());
	REQUIRE(again.terrainPatches.size() == 1);
	CHECK(again.terrainPatches[0].planes == 9);
	CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");
	CHECK(FindDsfDifference(dsf, again) != "");
	DsfFile off = again;
	off.terrainPatches[0].points[8] += 1.02 / 65535.0;
	CHECK(FindDsfDifference(dsf, off, DsfMatch::Written).find("plane 8") != std::string::npos);
	CHECK(FindDsfDifference(again, Read(Write(again))) == "");
}

TEST_CASE("Edited roads keep meeting at their junctions", "[dsf][write][network]")
{
	// Two more pools of roads, half a degree wide on one scale: two roads through junction 11, and one of its own
	TileParts tile = MakeTile();
	const uint32_t ground = 32768u * 65537u;
	const std::vector<std::pair<float, float>> half = { { 0.5f, -122.75f }, { 0.5f, 47.25f }, { 65535.0f, -32768.0f }, { 0.0f, 0.0f } };
	tile.pools.push_back({ half, { { 1000000007u, 1100000009u, ground, 10 }, { 1000100019u, 1100100023u, ground, 0 }, { 1000200029u, 1100200031u, ground, 11 },
		{ 1000200029u, 1100200031u, ground, 11 }, { 1000300041u, 1100300043u, ground, 12 } }, true });
	tile.pools.push_back({ half, { { 2000000003u, 2100000017u, ground, 20 }, { 2000100021u, 2100100033u, ground, 21 } }, true });
	tile.commands.U8(1).U16(2).U8(2).U32(0).U8(10).U16(0).U16(3).U8(10).U16(3).U16(5);
	tile.commands.U8(1).U16(3).U8(10).U16(0).U16(2);
	const DsfFile source = Read(Encode(tile));
	CHECK(source.leftOut.empty());
	REQUIRE(source.roads.size() == 5);
	CHECK(std::ranges::count(source.poolScales, DsfPoolScale::Content::Road, &DsfPoolScale::content) == 2);
	CHECK(FindDsfDifference(source, Read(Write(source))) == "");

	DsfFile edited = source;
	const auto move = [&edited](const uint32_t junction, const double longitude, const double latitude)
	{
		for (DsfRoadSegment &road : edited.roads)
		{
			if (road.startJunction == junction)
				road.points.front() = { road.points.front().longitude + longitude, road.points.front().latitude + latitude, false };
			if (road.endJunction == junction)
				road.points.back() = { road.points.back().longitude + longitude, road.points.back().latitude + latitude, false };
		}
	};
	SECTION("a point between two") { edited.roads[2].points[1].longitude += 0.0000123; }
	SECTION("a junction") { move(11, 0.0000123, -0.0000456); }
	SECTION("a junction and a point")
	{
		move(11, -0.0000321, 0.0000654);
		edited.roads[2].points[1].latitude += 0.0000123;
	}
	SECTION("a road that ends in the open now") { move(12, 0.1234567, 0.1); }

	const DsfFile again = Read(Write(edited));
	REQUIRE(again.roads.size() == edited.roads.size());
	std::map<uint32_t, std::pair<double, double>> places;
	for (const DsfRoadSegment &road : again.roads)
	{
		for (const auto &[junction, point] : { std::pair{ road.startJunction, road.points.front() }, std::pair{ road.endJunction, road.points.back() } })
		{
			const auto [place, first] = places.try_emplace(junction, point.longitude, point.latitude);
			INFO("junction " << junction);
			CHECK(place->second == std::pair{ point.longitude, point.latitude });
		}
	}
	CHECK(FindDsfDifference(edited, again, DsfMatch::Written) == "");
}

TEST_CASE("Moved objects may have any heading", "[dsf][write]")
{
	const DsfFile source = Read(Encode(MakeTile()));
	DsfFile edited = source;
	REQUIRE(edited.objects.size() == 2);
	const auto [heading, stored] = GENERATE(std::pair{ 360.0, 0.0 }, std::pair{ -90.0, 270.0 }, std::pair{ 725.0, 5.0 }, std::pair{ 359.9999, 0.0 });
	for (DsfObjectPlacement &object : edited.objects)
	{
		object.longitude += 0.0000123;
		object.heading = heading;
	}
	const DsfFile again = Read(Write(edited));
	REQUIRE(again.objects.size() == 2);
	CHECK(std::abs(std::remainder(again.objects[0].heading - stored, 360.0)) <= 360.0 / 65535.0);
	CHECK(FindDsfDifference(edited, again, DsfMatch::Written) == "");
	DsfFile off = again;
	off.objects[1].heading += 0.02;
	CHECK(FindDsfDifference(edited, off, DsfMatch::Written) == "object 1: another place, heading or elevation");
}

TEST_CASE("Objects and polygons on whole numbers move like the others", "[dsf][write]")
{
	// All of them on longitude 139: whole numbers, which are stored in steps of one
	DsfFile dsf = MakeNewTile();
	dsf.objectDefinitions = { "house.obj" };
	dsf.polygonDefinitions = { "wood.for" };
	for (const double latitude : { 35.25, 35.5 })
		dsf.objects.push_back({ .definition = 0, .longitude = 139.0, .latitude = latitude, .heading = 90.0 });
	DsfPolygonPlacement polygon;
	polygon.planes = 2;
	polygon.windings.resize(1);
	for (const double latitude : { 35.25, 35.3, 35.35 })
		polygon.windings[0].push_back({ { 139.0, latitude }, 2 });
	dsf.polygons.push_back(polygon);
	const DsfFile source = Read(Write(dsf));
	REQUIRE(std::ranges::any_of(source.poolScales, [](const DsfPoolScale &scale) { return scale.planes[0].scale == 65535.0f; }));

	DsfFile edited = source;
	const double by = GENERATE(0.0001, 0.0009, 0.0011, -0.0005);
	edited.objects[1].longitude += by;
	edited.objects[1].heading += by;
	edited.polygons[0].windings[0][1].v[0] += by;
	const DsfFile again = Read(Write(edited));
	CHECK_THAT(again.objects[1].longitude, WithinAbs(139.0 + by, 1e-7));
	CHECK_THAT(again.objects[1].heading, WithinAbs(90.0 + by, 1e-7));
	CHECK_THAT(again.polygons[0].windings[0][1].v[0], WithinAbs(139.0 + by, 1e-7));
	CHECK(again.objects[0].longitude == 139.0);
	CHECK(FindDsfDifference(edited, again, DsfMatch::Written) == "");
	CHECK(FindDsfDifference(source, again, DsfMatch::Written) == "object 1: another place, heading or elevation");
	DsfFile off = again;
	off.objects = source.objects;
	CHECK(FindDsfDifference(source, off, DsfMatch::Written) == "polygon 0: point 1 of winding 0 differs in plane 0");
}

TEST_CASE("Headings stored as they are keep to whole degrees only", "[dsf][write]")
{
	DsfFile dsf = MakeNewTile();
	dsf.objectDefinitions = { "house.obj" };
	dsf.poolScales = { { DsfPoolScale::Content::Overlay, { { 1.0f, -123.0f }, { 1.0f, 47.0f }, { 0.0f, 0.0f } } } };
	const double heading = GENERATE(90.0, 90.00000001, 89.9999, 90.0009, 90.4);
	dsf.objects.push_back({ .definition = 0, .longitude = -122.0 - 1.0 / 65535.0, .latitude = 47.0, .heading = heading });
	const DsfFile again = Read(Write(dsf));
	REQUIRE(again.objects.size() == 1);
	CHECK_THAT(again.objects[0].heading, WithinAbs(heading, 1e-5));
	CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");
}

TEST_CASE("Every placement is held to the steps of its own pool", "[dsf][write]")
{
	// Objects with headings and heights beside a polygon with bezier control points, all in pools of four planes
	DsfFile dsf = MakeNewTile();
	dsf.objectDefinitions = { "mast.obj" };
	dsf.polygonDefinitions = { "apron.pol" };
	for (int i = 0; i < 50; ++i)
	{
		dsf.objects.push_back({ .definition = 0, .longitude = -122.51 + 0.0001 * i, .latitude = 47.51, .heading = 7.3 * i, .elevation = 61.7 * i,
			.mode = DsfObjectPlacement::Mode::Msl });
	}
	DsfPolygonPlacement polygon;
	polygon.planes = 4;
	polygon.windings.resize(1);
	for (const auto &[lon, lat] : { std::pair{ 0.0, 0.0 }, { 0.0011, 0.0003 }, { 0.0007, 0.0013 } })
		polygon.windings[0].push_back({ { -122.5 + lon, 47.5 + lat, -122.4999 + lon, 47.5001 + lat }, 4 });
	dsf.polygons.push_back(polygon);
	const DsfFile again = Read(Write(dsf));
	CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");

	DsfFile off = again;
	const size_t plane = GENERATE(0u, 1u, 2u, 3u);
	off.polygons[0].windings[0][1].v[plane] += 1e-6;	// 4 inches
	CHECK(FindDsfDifference(dsf, off, DsfMatch::Written) == "polygon 0: point 1 of winding 0 differs in plane " + std::to_string(plane));
}

TEST_CASE("A new mesh is written within half an inch", "[dsf][write][terrain]")
{
	// 300 x 300 points over the whole tile from below sea level to 9,000 m, more than one pool holds; as seven planes with
	// repeating texture coordinates, and once more as a five-plane patch that has to meet the first
	DsfFile dsf = MakeNewTile();
	dsf.terrainPatches.clear();
	constexpr uint32_t SIDE = 300;
	for (const uint8_t planes : { uint8_t(7), uint8_t(5) })
	{
		DsfTerrainPatch &patch = dsf.terrainPatches.emplace_back();
		patch.planes = planes;
		patch.flags = planes == 7 ? DsfTerrainPatch::Physical : DsfTerrainPatch::Overlay;
		for (uint32_t y = 0; y < SIDE; ++y)
		{
			for (uint32_t x = 0; x < SIDE; ++x)
			{
				const double u = static_cast<double>(x) / (SIDE - 1), v = static_cast<double>(y) / (SIDE - 1);
				patch.points.insert(patch.points.end(), { -123.0 + u, 47.0 + v, -400.0 + 9400.0 * u * v, std::sin(u * 9.0), std::cos(v * 7.0) * 0.5 });
				if (planes == 7)
					patch.points.insert(patch.points.end(), { u * 40.0 - 20.0, v });
			}
		}
		for (uint32_t y = 0; y + 1 < SIDE; ++y)
		{
			for (uint32_t x = 0; x + 1 < SIDE; ++x)
			{
				const uint32_t at = y * SIDE + x;
				patch.indices.insert(patch.indices.end(), { at, at + SIDE, at + 1, at + 1, at + SIDE, at + SIDE + 1 });
			}
		}
	}

	const DsfFile again = Read(Write(dsf));
	CHECK(again.leftOut.empty());
	REQUIRE(again.terrainPatches.size() == 2);
	const double limits[7] = { 0.5 / 64.0 / 65535.0, 0.5 / 64.0 / 65535.0, 0.5 / 85.0, 1.0 / 65535.0, 1.0 / 65535.0, 0.5 / 65535.0, 0.5 / 65535.0 };
	double worst[7] = {};
	size_t apart = 0;
	for (size_t p = 0; p < 2; ++p)
	{
		const DsfTerrainPatch &a = dsf.terrainPatches[p], &b = again.terrainPatches[p];
		CHECK(b.planes == a.planes);
		REQUIRE(a.indices.size() == b.indices.size());
		for (size_t c = 0; c < a.indices.size(); ++c)
		{
			const double *want = a.GetPoint(a.indices[c]), *got = b.GetPoint(b.indices[c]);
			for (uint8_t plane = 0; plane < a.planes; ++plane)
				worst[plane] = std::max(worst[plane], std::abs(want[plane] - got[plane]));
			const double *first = again.terrainPatches[0].GetPoint(again.terrainPatches[0].indices[c]);
			apart += std::equal(first, first + 3, got) ? 0 : 1;
		}
	}
	for (int plane = 0; plane < 7; ++plane)
	{
		INFO("plane " << plane);
		CHECK(worst[plane] <= limits[plane] * 1.0001 + 1e-12);
	}
	CHECK(apart == 0);
	CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");
	DsfFile off = again;
	off.terrainPatches[1].points[2] += 1.02 / 85.0;	// Two roundings off: more than writing does
	CHECK(FindDsfDifference(dsf, off, DsfMatch::Written).find("terrain patch 1") != std::string::npos);

	// Written once, it lies on the grid: nothing moves the next time
	CHECK(FindDsfDifference(again, Read(Write(again))) == "");
}

TEST_CASE("More terrain points at one height than a pool holds", "[dsf][write][terrain]")
{
	// 280 x 280 points inside one 1/64 degree cell: two pools of the same scale, with triangles across them
	DsfFile dsf = MakeNewTile();
	DsfTerrainPatch &patch = dsf.terrainPatches[0];
	patch.points.clear();
	patch.indices.clear();
	constexpr uint32_t SIDE = 280;
	for (uint32_t y = 0; y < SIDE; ++y)
	{
		for (uint32_t x = 0; x < SIDE; ++x)
			patch.points.insert(patch.points.end(), { -122.5 + x * 5e-5, 47.5 + y * 5e-5, DSF_ELEVATION_FROM_RASTER, 0.0, 0.0 });
	}
	for (uint32_t y = 0; y + 1 < SIDE; ++y)
	{
		for (uint32_t x = 0; x + 1 < SIDE; ++x)
			patch.indices.insert(patch.indices.end(), { y * SIDE + x, y * SIDE + x + SIDE, y * SIDE + x + 1 });
	}
	const DsfFile again = Read(Write(dsf));
	CHECK(again.leftOut.empty());
	REQUIRE(again.terrainPatches.size() == 1);
	REQUIRE(again.terrainPatches[0].indices.size() == patch.indices.size());
	double worst = 0.0;
	bool fromRaster = true;
	for (size_t c = 0; c < patch.indices.size(); ++c)
	{
		const double *want = patch.GetPoint(patch.indices[c]), *got = again.terrainPatches[0].GetPoint(again.terrainPatches[0].indices[c]);
		worst = std::max({ worst, std::abs(want[0] - got[0]), std::abs(want[1] - got[1]) });
		fromRaster = fromRaster && got[2] == DSF_ELEVATION_FROM_RASTER;
	}
	CHECK(worst <= 0.5001 / 64.0 / 65535.0);
	CHECK(fromRaster);
}

TEST_CASE("Terrain no DSF can hold is refused with the reason", "[dsf][write][terrain]")
{
	DsfFile dsf = MakeNewTile();
	{
		std::vector<uint8_t> bytes;
		REQUIRE(WriteDsf(dsf, bytes));
	}
	DsfTerrainPatch &patch = dsf.terrainPatches[0];
	std::string expected;
	SECTION("definition") { patch.definition = 1; expected = "definition 1"; }
	SECTION("planes") { patch.planes = 4; expected = "4 planes"; }
	SECTION("points cut short") { patch.points.pop_back(); expected = "cut short"; }
	SECTION("triangles cut short") { patch.indices.pop_back(); expected = "cut short"; }
	SECTION("index") { patch.indices[2] = 4; expected = "isn't among its points"; }
	SECTION("place") { patch.points[0] = -123.01; expected = "outside the tile"; }
	SECTION("no place") { patch.points[1] = std::numeric_limits<double>::quiet_NaN(); expected = "outside the tile"; }
	SECTION("height") { patch.points[2] = std::numeric_limits<double>::quiet_NaN(); expected = "an elevation of"; }
	SECTION("too high") { patch.points[2] = 40000.0; expected = "an elevation of 40000"; }
	SECTION("normal") { patch.points[3] = 1.5; expected = "a normal of 1.5"; }
	SECTION("LOD") { patch.lodEnd = std::numeric_limits<float>::infinity(); expected = "LOD"; }
	SECTION("overlay") { dsf.properties.emplace_back("sim/overlay", "1"); expected = "overlay"; }
	SECTION("bounds") { dsf.properties.erase(dsf.properties.begin()); expected = "bounds"; }
	const std::string refusal = Refusal(dsf);
	INFO(refusal);
	CHECK(refusal.find(expected) != std::string::npos);
}

TEST_CASE("Raster layers are written with their cells", "[dsf][write][raster]")
{
	DsfFile dsf = MakeNewTile();
	DsfRaster raster;
	raster.name = "elevation";
	raster.version = 1;
	raster.bytesPerPixel = 2;
	raster.flags = 5;
	raster.width = 2;
	raster.height = 2;
	raster.values = { -32768.0f, 32767.0f, 0.0f, 12.4f };
	dsf.rasters = { raster };
	dsf.rasterDefinitions = { "elevation" };

	SECTION("values are rounded to the cells' steps")
	{
		const DsfFile again = Read(Write(dsf));
		REQUIRE(again.rasters.size() == 1);
		CHECK(again.rasters[0].values == std::vector<float>{ -32768.0f, 32767.0f, 0.0f, 12.0f });
		CHECK(again.rasters[0].IsPostCentric());
		CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");
		DsfFile off = again;
		off.rasters[0].values[3] = 12.4f;
		CHECK(FindDsfDifference(off, again) == "raster layer 'elevation': cell 3 is 12.400000 against 12.000000");
		off.rasters[0].values[3] = 13.0f;
		CHECK(FindDsfDifference(dsf, off, DsfMatch::Written) == "raster layer 'elevation': cell 3 is 12.400000 against 13.000000");
	}
	SECTION("so are values between fine steps")
	{
		dsf.rasters[0].scale = 0.00967422f;	// As in one installed mesh
		dsf.rasters[0].offset = -4.0f;
		dsf.rasters[0].values = { -4.0f, 0.3048f, 123.4f, 300.0f };
		const DsfFile again = Read(Write(dsf));
		REQUIRE(again.rasters.size() == 1);
		CHECK_THAT(again.rasters[0].values[2], WithinAbs(123.4, 0.005));
		CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");
		DsfFile off = again;
		off.rasters[0].values[2] += 0.01f;
		CHECK(FindDsfDifference(dsf, off, DsfMatch::Written).find("cell 2") != std::string::npos);
	}
	SECTION("large whole numbers are told apart as far as a float holds them")
	{
		dsf.rasters[0].bytesPerPixel = 4;
		dsf.rasters[0].flags = GENERATE(uint16_t{ 5 }, uint16_t{ 6 });	// Signed and unsigned
		dsf.rasters[0].values = { 0.0f, 1.0e6f, 2.0e6f, 4.0e6f };
		const DsfFile again = Read(Write(dsf));
		CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");
		const size_t cell = GENERATE(1u, 2u, 3u);
		DsfFile off = again;
		off.rasters[0].values[cell] += 1.0f;
		CHECK(FindDsfDifference(dsf, off, DsfMatch::Written).find("cell " + std::to_string(cell)) != std::string::npos);
	}
	SECTION("cells that hold any number keep it")
	{
		dsf.rasters[0].bytesPerPixel = 4;
		dsf.rasters[0].flags = 4;
		dsf.rasters[0].scale = 0.1f;
		dsf.rasters[0].offset = 7.0f;
		dsf.rasters[0].values = { -12.3456f, 1.0e7f, 7.0f, 12.4f };
		const DsfFile again = Read(Write(dsf));
		CHECK(FindDsfDifference(dsf, again, DsfMatch::Written) == "");
		DsfFile off = again;
		off.rasters[0].values[3] += 0.001f;
		CHECK(FindDsfDifference(dsf, off, DsfMatch::Written).find("cell 3") != std::string::npos);
	}
	SECTION("what the cells can't hold is refused")
	{
		std::string expected;
		SECTION("a value") { dsf.rasters[0].values[1] = 32768.0f; expected = "32768"; }
		SECTION("no value") { dsf.rasters[0].values[1] = std::numeric_limits<float>::quiet_NaN(); expected = "nan"; }
		SECTION("size") { dsf.rasters[0].width = 3; expected = "3 x 2"; }
		SECTION("cells") { dsf.rasters[0].bytesPerPixel = 3; expected = "3 bytes"; }
		SECTION("scale") { dsf.rasters[0].scale = 0.0f; expected = "scale"; }
		SECTION("name") { dsf.rasters[0].name = "sea_level"; expected = "in the place of 'elevation'"; }
		SECTION("names without layers") { dsf.rasterDefinitions.push_back("sea_level"); expected = "names 2 raster layers and has 1"; }
		const std::string refusal = Refusal(dsf);
		INFO(refusal);
		CHECK(refusal.find(expected) != std::string::npos);
	}
}

TEST_CASE("Differences between two DSFs are found and named", "[dsf][write][terrain]")
{
	const DsfFile dsf = Read(Encode(MakeTile()));
	CHECK(FindDsfDifference(dsf, dsf) == "");
	DsfFile other = dsf;
	std::string expected;
	SECTION("property") { other.properties[1].second = "x"; expected = "property sim/creation_agent"; }
	SECTION("definition") { other.terrainDefinitions[2] = "x"; expected = "terrain definitions"; }
	SECTION("object") { other.objects[1].heading += 0.01; expected = "object 1"; }
	SECTION("polygon") { other.polygons[1].windings[0][2].v[3] += 1e-6; expected = "polygon 1: point 2 of winding 0 differs in plane 3"; }
	SECTION("road") { other.roads[1].points[1].control = !other.roads[1].points[1].control; expected = "road 1: other points"; }
	SECTION("junction") { other.roads[0].endJunction = 9; expected = "road 0: other junctions"; }
	SECTION("patch") { other.terrainPatches[2].lodEnd = 1.0f; expected = "terrain patch 2: another"; }
	SECTION("triangle") { std::swap(other.terrainPatches[1].indices[0], other.terrainPatches[1].indices[1]); expected = "terrain patch 1: triangle 0"; }
	SECTION("corner") { other.terrainPatches[3].points[2] += 1.0; expected = "terrain patch 3: triangle 0 differs in plane 2"; }
	SECTION("raster") { other.rasters[1].values[3] += 1.0f; expected = "raster layer 'sea_level': cell 3 is"; }
	SECTION("patches") { other.terrainPatches.pop_back(); expected = "4 terrain patches against 3"; }
	SECTION("numbering doesn't count")
	{
		DsfTerrainPatch &patch = other.terrainPatches[1];
		patch.points.insert(patch.points.begin(), patch.planes, 0.0);
		for (uint32_t &index : patch.indices)
			++index;
		CHECK(FindDsfDifference(dsf, other) == "");
		return;
	}
	const std::string difference = FindDsfDifference(dsf, other);
	INFO(difference);
	CHECK(difference.find(expected) != std::string::npos);
}

TEST_CASE("Splitting a base mesh into overlay tiles doesn't lose its terrain silently", "[dsf][write][terrain]")
{
	const std::vector<DsfFile> tiles = SplitDsfByTile(Read(Encode(MakeTile())));
	REQUIRE(tiles.size() == 1);
	CHECK(tiles[0].leftOut == std::vector<std::string>{ "terrain patches (4)", "raster layers (5)" });
	Refusal(tiles[0]);
}

TEST_CASE("X-Plane 12's Global Scenery tiles are written back the same", "[dsf][write][terrain][xplane-install]")
{
	const fs::path xplane = FindXPlane();
	const fs::path tiles = xplane / "Global Scenery" / "X-Plane 12 Global Scenery" / "Earth nav data";
	size_t checked = 0;
	// KSEA (coast, mountains, 16,427 patches), KGON, and Greenland's coast, whose soundscape is 0 x 0
	for (const char *name : { "+40-130/+47-123.dsf", "+40-080/+41-073.dsf", "+60-040/+68-039.dsf" })
	{
		const fs::path path = tiles / name;
		if (xplane.empty() || !fs::exists(path))
			continue;
		INFO(name);
		DsfFile dsf;
		std::string error;
		REQUIRE(LoadDsf(path, dsf, Everything(), &error));
		CHECK(dsf.leftOut == std::vector<std::string>{});
		CHECK(!dsf.terrainPatches.empty());
		const DsfFile again = Read(Write(dsf));
		CHECK(again.leftOut == std::vector<std::string>{});
		CHECK(FindDsfDifference(dsf, again) == "");
		++checked;
	}
	if (checked == 0)
		WARN("No X-Plane 12 Global Scenery found: skipped");
}

// -------------------------------------------------------
