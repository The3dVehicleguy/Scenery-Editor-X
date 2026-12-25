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
 * TerrainProjectTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/project/project_archive.h>
#include <SceneryEditorX/project/project_cache.h>
#include <SceneryEditorX/project/project_document.h>
#include <SceneryEditorX/project/project_edx.h>
#include <SceneryEditorX/project/project_io.h>
#include <SceneryEditorX/project/project_sex.h>
#include <SceneryEditorX/project/project_wed.h>
#include <SceneryEditorX/project/scenery_project.h>
#include <SceneryEditorX/xplane/xp_terrain_edit.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace SceneryEditorX;
using namespace SceneryEditorX::ProjectFile;
using Catch::Matchers::ContainsSubstring;

// -------------------------------------------------------

namespace
{
	/** @brief MakeFlatProject() as the editor saved it in .edX before terrain areas. */
	constexpr const char *EDX_BEFORE_TERRAIN = R"({
	"Project": {
		"name": "Terrain golden",
		"uuid": "0b7e4a52-91c3-4f0d-8a16-7d2c5e9b3f48",
		"kind": "scenery",
		"format-version": 1,
		"editor-version": "0.2.255.757",
		"XPlaneVersion": "12.4.4",
		"created": "2026-12-24T12:00:00Z",
		"editdate": "2026-12-24T12:00:00Z",
		"author": "Unit Test",
		"description": "",
		"package": ""
	},
	"Datum": {
		"latitude": 41.33,
		"longitude": -72.045,
		"elevation": 2.75
	},
	"Libraries": [
		{"Library": "Test Library", "local-path": "./Custom Scenery/Test Library/library.txt", "entry-count": 12, "uuid": "", "short-id": "a1b2c3d4"}
	],
	"SignKits": [
		{"id": "plain", "name": "Plain signs", "folder": "kits/plain"}
	],
	"Assets": [
		{"type": "object", "id": "a1b2c3d4e5f6", "name": "Hangar", "resource": "objects/hangar.obj", "latitude": 41.3301, "longitude": -72.0451, "altitude": 0.0, "heading": 90.5, "elevation-mode": "ground", "show-level": 1},
		{
			"type": "polygon",
			"id": "0f1e2d3c4b5a",
			"name": "Apron",
			"resource": "lib/airport/ground/pavement/asphalt/plain.pol",
			"associated-library": "a1b2c3d4",
			"texture-heading": 0.0,
			"rings": [
				[[41.33, -72.045], [41.33, -72.044], [41.331, -72.0445]]
			]
		}
	],
	"LibraryFilters": [
		{"name": "Hangars", "search": "hangar", "types": ["obj"]}
	],
	"View": {
		"hidden": ["item/a1b2c3d4e5f6"]
	},
	"WED": {
		"prefs": {"doc/export_target": "gateway"}
	},
	"other-properties": {
		"ticket": 146
	}
}
)";

	/** @brief MakeFlatProject() as the editor saved it in .sex before terrain areas, as hex. */
	constexpr const char *SEX_BEFORE_TERRAIN =
		"895345580d0a1a0a0100000000000000060000008c019cdb8704000000000000494e464f01000000e000000000000000fe00"
		"00000000000006841431000000004c49425301000000de010000000000005900000000000000d35ce52800000000534b4954"
		"0100000037020000000000002e000000000000006f17b992000000004954454d010000006502000000000000d30100000000"
		"000038b2a540000000004c464c540100000038040000000000002e00000000000000253d689c000000005649455701000000"
		"660400000000000021000000000000009a10727200000000fa000000a00000000e0000005465727261696e20676f6c64656e"
		"2400000030623765346135322d393163332d346630642d386131362d37643263356539623366343800000000010000000b00"
		"0000302e322e3235352e3735370600000031322e342e3414000000323032362d31322d32345431323a30303a30305a140000"
		"00323032362d31322d32345431323a30303a30305a09000000556e697420546573740000000000000000190000000ad7a370"
		"3daa44407b14ae47e10252c00000000000000640010100000011000000646f632f6578706f72745f74617267657407000000"
		"6761746577617901000000060000007469636b65740300000031343601000000510000000c00000054657374204c69627261"
		"7279290000002e2f437573746f6d205363656e6572792f54657374204c6962726172792f6c6962726172792e7478740c0000"
		"0000000000080000006131623263336434010000002600000005000000706c61696e0b000000506c61696e207369676e730a"
		"0000006b6974732f706c61696e0200000062000000020000000c0000006131623263336434653566360600000048616e6761"
		"720000120000006f626a656374732f68616e6761722e6f626a000000006e3480b740aa44402d431cebe20252c00000000000"
		"0000000000b54200000000010000000000000065010000030000000c00000030663165326433633462356105000000417072"
		"6f6e00002d0000006c69622f616972706f72742f67726f756e642f706176656d656e742f61737068616c742f706c61696e2e"
		"706f6c0800000061316232633364340000000001000000030000004f0000000ad7a3703daa44407b14ae47e10252c0000000"
		"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
		"000000000000000000014f0000000ad7a3703daa4440894160e5d00252c00000000000000000000000000000000000000000"
		"000000000000000000000000000000000000000000000000000000000000000000000000000000000000014f000000ee7c3f"
		"355eaa4440022b8716d90252c000000000000000000000000000000000000000000000000000000000000000000000000000"
		"00000000000000000000000000000000000000000000000000010000000001000000260000000700000048616e6761727306"
		"00000068616e67617201000000030000006f626a0000000000001d00000001000000110000006974656d2f61316232633364"
		"346535663600000000";

	/** @brief The text of a raw string literal, whatever line endings the checkout gave this file. */
	std::string Text(const char *literal)
	{
		std::string text(literal);
		std::erase(text, '\r');
		return text;
	}

	std::string FromHex(const std::string_view hex)
	{
		const auto nibble = [](const char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
		std::string bytes;
		for (size_t i = 0; i + 1 < hex.size(); i += 2)
			bytes.push_back(static_cast<char>(nibble(hex[i]) * 16 + nibble(hex[i + 1])));
		return bytes;
	}

	/** @brief The binary encoding: a canonical form of every field, so equal bytes mean equal values. */
	template<typename T>
	std::string Canonical(const T &value)
	{
		std::string bytes;
		BinaryWriter writer(bytes);
		writer.Write(value);
		return bytes;
	}

	template<typename T>
	bool Decode(const std::string &bytes, T &value)
	{
		BinaryReader reader(bytes.data(), bytes.size());
		reader.Read(value);
		return reader.Ok() && reader.Remaining() == 0;
	}

	std::vector<SexChunkInfo> Chunks(const std::string &bytes)
	{
		std::vector<SexChunkInfo> chunks;
		REQUIRE(ReadSexChunkTable(bytes.data(), bytes.size(), chunks));
		return chunks;
	}

	std::vector<std::string> ChunkTags(const std::string &bytes)
	{
		std::vector<std::string> tags;
		for (const SexChunkInfo &chunk : Chunks(bytes))
			tags.push_back(chunk.tag);
		return tags;
	}

	/** @brief Flips a bit in the middle of the nth chunk with a tag. */
	std::string DamageChunk(std::string bytes, const std::string_view tag, size_t n = 0)
	{
		for (const SexChunkInfo &chunk : Chunks(bytes))
		{
			if (chunk.tag == tag && n-- == 0)
			{
				bytes[static_cast<size_t>(chunk.offset + chunk.size / 2)] ^= 0x40;
				return bytes;
			}
		}
		FAIL("No such chunk");
		return bytes;
	}

	std::vector<std::string> Lines(const std::string &text)
	{
		std::vector<std::string> lines;
		size_t start = 0;
		for (size_t end; (end = text.find('\n', start)) != std::string::npos; start = end + 1)
			lines.push_back(text.substr(start, end - start));
		return lines;
	}

	/** @brief A project with a bit of everything around the terrain areas, and nothing random in it. */
	SceneryProject MakeFlatProject()
	{
		SceneryProject project;
		project.info.name = "Terrain golden";
		project.info.uuid = "0b7e4a52-91c3-4f0d-8a16-7d2c5e9b3f48";
		project.info.editorVersion = "0.2.255.757";
		project.info.xplaneVersion = "12.4.4";
		project.info.created = "2026-12-24T12:00:00Z";
		project.info.modified = "2026-12-24T12:00:00Z";
		project.info.author = "Unit Test";
		project.datum = { 41.33, -72.045, 2.75, true };
		project.libraries.push_back({ "Test Library", "./Custom Scenery/Test Library/library.txt", 12, "", "a1b2c3d4" });
		project.signKits.push_back({ "plain", "Plain signs", "kits/plain" });
		SceneryItem hangar;
		hangar.kind = ItemKind::Object;
		hangar.id = "a1b2c3d4e5f6";
		hangar.name = "Hangar";
		hangar.resource = "objects/hangar.obj";
		hangar.latitude = 41.3301;
		hangar.longitude = -72.0451;
		hangar.heading = 90.5f;
		project.items.push_back(hangar);
		SceneryItem apron;
		apron.kind = ItemKind::Polygon;
		apron.id = "0f1e2d3c4b5a";
		apron.name = "Apron";
		apron.resource = "lib/airport/ground/pavement/asphalt/plain.pol";
		apron.library = "a1b2c3d4";
		apron.rings = { { { 41.33, -72.045 }, { 41.33, -72.044 }, { 41.331, -72.0445 } } };
		project.items.push_back(apron);
		project.libraryFilters.push_back({ "Hangars", "hangar", { "obj" }, {}, false, false });
		project.view.hidden = { "item/a1b2c3d4e5f6" };
		project.wedPreferences.emplace_back("doc/export_target", "gateway");
		project.properties.emplace_back("ticket", "146");
		REQUIRE(NormalizeProject(project).empty());
		return project;
	}

	/** @brief A block whose posts all differ, so a value that moved shows. */
	XPlane::TerrainHeightBlock MakeBlock(const int32_t x, const int32_t y, const int32_t seed, const bool level = false)
	{
		XPlane::TerrainHeightBlock block;
		block.x = x;
		block.y = y;
		for (int row = 0; row < XPlane::TERRAIN_EDIT_BLOCK_POSTS; ++row)
		{
			for (int column = 0; column < XPlane::TERRAIN_EDIT_BLOCK_POSTS; ++column)
			{
				block.add[row][column] = seed + row * 100 + column;
				if (level)
					block.cover[row][column] = XPlane::TERRAIN_EDIT_FULL_COVER - row * 100 - column;
			}
		}
		return block;
	}

	TerrainLayer MakeLayer(std::string id, std::string name, XPlane::TerrainHeights heights = {})
	{
		TerrainLayer layer;
		layer.id = std::move(id);
		layer.name = std::move(name);
		layer.heights = std::move(heights);
		return layer;
	}

	/** @brief Two areas: "Quarry" with a raised, a leveled (hidden) and an empty (locked) layer, "Dam" with one raised one. */
	std::vector<TerrainEditArea> MakeAreas()
	{
		TerrainEditArea quarry;
		quarry.id = "a00000000001";
		quarry.name = "Quarry";
		quarry.ring = { { 41.5, -72.25 }, { 41.5, -72.2 }, { 41.5501, -72.2 }, { 41.55, -72.25 } };
		quarry.tiles.push_back({ 41, -73, "Global Scenery/X-Plane 12 Global Scenery", 98765432109ull, "crc32:89abcdef" });
		quarry.tiles.push_back({ 41, -72, "Custom Scenery/zzz Mesh", 1234, "md5:0123456789abcdef0123456789abcdef" });
		quarry.layers.push_back(MakeLayer("b00000000001", "Fill", { MakeBlock(-8128, 4668, 1000), MakeBlock(-8127, 4668, -5000) }));
		quarry.layers.push_back(MakeLayer("b00000000002", "Pad", { MakeBlock(-8128, 4668, 25000, true) }));
		quarry.layers.back().hidden = true;
		quarry.layers.push_back(MakeLayer("b00000000003", "Nothing yet"));
		quarry.layers.back().locked = true;
		TerrainEditArea dam;
		dam.id = "a00000000002";
		dam.name = "Dam";
		dam.ring = { { 41.6, -72.25 }, { 41.6, -72.2 }, { 41.65, -72.2 } };
		dam.layers.push_back(MakeLayer("b00000000004", "Crest", { MakeBlock(-8120, 4680, 7) }));
		return { quarry, dam };
	}

	SceneryProject MakeTerrainProject()
	{
		SceneryProject project = MakeFlatProject();
		project.terrainAreas = MakeAreas();
		REQUIRE(NormalizeProject(project).empty());
		return project;
	}

	/** @brief A folder under the temp directory, removed afterwards. */
	struct TempFolder
	{
		std::filesystem::path path = std::filesystem::temp_directory_path() / ("sedx_terrain_tests_" + MakeItemId());

		TempFolder() { std::filesystem::create_directories(path); }

		~TempFolder()
		{
			std::error_code ec;
			std::filesystem::remove_all(path, ec);
		}
	};

	// Stand-ins for the records of editors that know fewer or more fields

	struct TileBefore
	{
		int latitude = 0;
		int longitude = 0;
		std::string pack;
	};

	template<typename A> void Visit(A &a, TileBefore &v)
	{
		a.Field("latitude", v.latitude);
		a.Field("longitude", v.longitude);
		a.Field("pack", v.pack);
	}

	struct LayerAfter
	{
		TerrainLayer layer;
		float opacity = 0.5f;
	};

	template<typename A> void Visit(A &a, LayerAfter &v)
	{
		Visit(a, v.layer);
		a.Field("opacity", v.opacity);
	}

	/** @brief project_cache.h's SourceStamp as snapshots had it before data versions. */
	struct StampBefore
	{
		std::string path;
		uint64_t size = 0;
		int64_t modified = 0;
		uint64_t contentHash = 0;
	};

	template<typename A> void Visit(A &a, StampBefore &v)
	{
		a.Field("path", v.path);
		a.Field("size", v.size);
		a.Field("modified", v.modified);
		a.Field("hash", v.contentHash);
	}
}

// -------------------------------------------------------
// File formats

TEST_CASE("A project without terrain areas saves and loads as before them", "[project][edx][sex][terrain]")
{
	const SceneryProject project = MakeFlatProject();
	const std::string golden = Text(EDX_BEFORE_TERRAIN);
	const std::string goldenSex = FromHex(SEX_BEFORE_TERRAIN);
	CHECK(WriteEdx(project) == golden);
	CHECK(WriteSex(project) == goldenSex);

	SceneryProject read;
	std::vector<std::string> warnings;
	std::string error;
	REQUIRE(ParseEdx(golden, read, &warnings, &error));
	CHECK(warnings.empty());
	CHECK(read.terrainAreas.empty());
	CHECK(WriteEdx(read) == golden);

	SceneryProject binary;
	REQUIRE(ParseSex(goldenSex.data(), goldenSex.size(), binary, &warnings, &error));
	CHECK(warnings.empty());
	CHECK(binary.terrainAreas.empty());
	CHECK(WriteSex(binary) == goldenSex);
}

TEST_CASE("Terrain areas round trip in .edX and .sex", "[project][edx][sex][terrain]")
{
	const SceneryProject project = MakeTerrainProject();
	std::vector<std::string> warnings;
	std::string error;

	const std::string text = WriteEdx(project);
	SceneryProject read;
	REQUIRE(ParseEdx(text, read, &warnings, &error));
	CHECK(warnings.empty());
	CHECK(read.terrainAreas == project.terrainAreas);
	CHECK(WriteEdx(read) == text);

	// The areas' chunk, then one for each layer that has heights
	const std::string bytes = WriteSex(project);
	const std::vector<std::string> flat = ChunkTags(FromHex(SEX_BEFORE_TERRAIN));
	std::vector<std::string> expected = flat;
	expected.insert(expected.end(), { "TERR", "THGT", "THGT", "THGT" });
	CHECK(ChunkTags(bytes) == expected);
	SceneryProject binary;
	REQUIRE(ParseSex(bytes.data(), bytes.size(), binary, &warnings, &error));
	CHECK(warnings.empty());
	CHECK(binary.terrainAreas == project.terrainAreas);
	CHECK(WriteSex(binary) == bytes);
	CHECK(WriteEdx(binary) == text);

	// The rest of the file is what it is without the areas
	SceneryProject flatAgain = binary;
	flatAgain.terrainAreas.clear();
	CHECK(WriteSex(flatAgain) == FromHex(SEX_BEFORE_TERRAIN));
	CHECK(WriteEdx(flatAgain) == Text(EDX_BEFORE_TERRAIN));

	// An area with nothing in it yet
	SceneryProject bare = MakeFlatProject();
	bare.terrainAreas.push_back({ "a00000000009", "", {}, {}, {} });
	SceneryProject bareRead;
	REQUIRE(ParseEdx(WriteEdx(bare), bareRead, &warnings, &error));
	CHECK(bareRead.terrainAreas == bare.terrainAreas);
	const std::string bareBytes = WriteSex(bare);
	expected = flat;
	expected.push_back("TERR");
	CHECK(ChunkTags(bareBytes) == expected);
	REQUIRE(ParseSex(bareBytes.data(), bareBytes.size(), bareRead, &warnings, &error));
	CHECK(bareRead.terrainAreas == bare.terrainAreas);
	CHECK(warnings.empty());
}

TEST_CASE("The .edX layout of terrain heights suits version control", "[project][edx][terrain]")
{
	SceneryProject project = MakeTerrainProject();
	const std::string text = WriteEdx(project);
	const std::vector<std::string> lines = Lines(text);

	// A row of 32 posts is a line; what is all zeros or as usual isn't written
	CHECK_THAT(text, ContainsSubstring("\n\t\t\t\"ring\": [[41.5, -72.25], [41.5, -72.2], [41.5501, -72.2], [41.55, -72.25]],\n"));
	const std::string row = "[1000, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009, 1010, 1011, 1012, 1013, 1014, 1015, 1016, 1017, 1018, 1019, "
		"1020, 1021, 1022, 1023, 1024, 1025, 1026, 1027, 1028, 1029, 1030, 1031],";
	CHECK(std::ranges::count_if(lines, [&row](const std::string &line) { return line.substr((std::min)(line.find_first_not_of('\t'), line.size())) == row; }) == 1);
	const auto count = [&text](const std::string_view what)
	{
		size_t found = 0;
		for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1))
			++found;
		return found;
	};
	CHECK(count("\"add\": [") == 4);
	CHECK(count("\"cover\": [") == 1);
	CHECK(count("\"hidden\": true") == 1);
	CHECK(count("\"locked\": true") == 1);
	CHECK_THAT(text, ContainsSubstring("{\"id\": \"b00000000003\", \"name\": \"Nothing yet\", \"kind\": \"heights\", \"locked\": true}\n"));

	// The widest numbers a post can have still fit their row on a line
	SceneryProject wide = project;
	XPlane::TerrainHeightBlock &block = wide.terrainAreas[0].layers[0].heights[0];
	for (auto &posts : block.add)
		posts.fill(-20000000);
	for (auto &posts : block.cover)
		posts.fill(XPlane::TERRAIN_EDIT_FULL_COVER);
	CHECK(Lines(WriteEdx(wide)).size() == lines.size() + 32 + 2);	// The cover's rows and its brackets

	// One edited post is one changed line
	project.terrainAreas[0].layers[0].heights[1].add[17][30] += 305;
	const std::vector<std::string> edited = Lines(WriteEdx(project));
	REQUIRE(edited.size() == lines.size());
	size_t changed = 0;
	for (size_t i = 0; i < lines.size(); ++i)
		changed += edited[i] != lines[i];
	CHECK(changed == 1);

	// Leveling to sea level is a cover without anything to add
	project.terrainAreas[0].layers[1].heights[0].add = {};
	SceneryProject read;
	std::vector<std::string> warnings;
	REQUIRE(ParseEdx(WriteEdx(project), read, &warnings));
	CHECK(warnings.empty());
	CHECK(read.terrainAreas == project.terrainAreas);
}

TEST_CASE("Hand-edited terrain heights lose the block they break, never shift others", "[project][edx][terrain]")
{
	const SceneryProject project = MakeTerrainProject();
	const std::string text = WriteEdx(project);
	const std::string block = "TerrainAreas[0].layers[0].heights[0]";
	const std::string gone = "; the block at x -8128, y 4668 was left out";
	const std::string row = "[1000, 1001, 1002, ";
	const std::string placeLine = "\"y\": 4668,\n";

	struct Edit
	{
		const char *name;
		std::string from, to, warning;
	};
	const Edit edits[] =
	{
		{ "a number missing", row, "[1000, 1002, ", block + ".add[0]: expected 32 numbers, found 31" + gone },
		{ "a number too many", row, "[1000, 1001, 1002, 5, ", block + ".add[0]: expected 32 numbers, found 33" + gone },
		{ "a row too many", row, "[1],\n" + row, block + ".add: expected 32 rows, found 33" + gone },
		{ "a row that is a number", "[1100, ", "7, [1100, ", block + ".add: expected 32 rows, found 33" + gone },
		{ "text for a number", row, "[1000, \"1001\", 1002, ", block + ".add[0][1]: expected a whole number, found string" + gone },
		{ "a number too big", row, "[1000, 3000000000, 1002, ", block + ".add[0][1]: number out of range" + gone },
		{ "a place that isn't one", "\"x\": -8128,", "\"x\": -8128.5,", block + ": expected its place, whole numbers x and y; the block was left out" },
		{ "no place", "\"x\": -8128,", "", block + ": expected its place, whole numbers x and y; the block was left out" },
		{ "a place off the globe", "\"x\": -8128,", "\"x\": -812800000,", block + ": its place isn't on the globe; the block at x -812800000, y 4668 was left out" },
		{ "a grid that isn't one", placeLine, placeLine + "\"cover\": 0,\n", block + ".cover: expected 32 rows, found number" + gone },
	};
	for (const Edit &edit : edits)
	{
		INFO(edit.name);
		std::string edited = text;
		const size_t at = edited.find(edit.from);
		REQUIRE(at != std::string::npos);
		edited.replace(at, edit.from.size(), edit.to);
		SceneryProject read;
		std::vector<std::string> warnings;
		std::string error;
		REQUIRE(ParseEdx(edited, read, &warnings, &error));
		CHECK(warnings == std::vector<std::string>{ edit.warning });

		// Everything but that block is as it was
		SceneryProject expected = project;
		XPlane::TerrainHeights &heights = expected.terrainAreas[0].layers[0].heights;
		heights.erase(heights.begin());
		CHECK(read.terrainAreas == expected.terrainAreas);
	}

	SECTION("A fraction is rounded, an unknown key left out")
	{
		std::string edited = text;
		edited.replace(edited.find(row), row.size(), "[1000, 1001.75, 1002, ");
		const size_t at = edited.find(placeLine);
		REQUIRE(at != std::string::npos);
		edited.insert(at, "\"note\": \"here\", ");
		SceneryProject read;
		std::vector<std::string> warnings;
		REQUIRE(ParseEdx(edited, read, &warnings));
		REQUIRE(warnings.size() == 2);
		CHECK_THAT(warnings[0], ContainsSubstring(block + ".add[0][1]: "));
		CHECK_THAT(warnings[1], ContainsSubstring(block));
		CHECK_THAT(warnings[1], ContainsSubstring("note"));
		SceneryProject expected = project;
		expected.terrainAreas[0].layers[0].heights[0].add[0][1] = 1002;
		CHECK(read.terrainAreas == expected.terrainAreas);
	}
}

TEST_CASE("Hand-edited terrain areas warn and keep the rest", "[project][edx][terrain]")
{
	const SceneryProject project = MakeTerrainProject();
	const auto read = [&project](const std::string_view from, const std::string_view to, SceneryProject &out)
	{
		std::string text = WriteEdx(project);
		const size_t at = text.find(from);
		REQUIRE(at != std::string::npos);
		text.replace(at, from.size(), to);
		std::vector<std::string> warnings;
		std::string error;
		REQUIRE(ParseEdx(text, out, &warnings, &error));
		return warnings;
	};
	SceneryProject out;
	SceneryProject expected = project;

	// A point that can't be read is left out, not put at 0, 0
	expected.terrainAreas[0].ring.erase(expected.terrainAreas[0].ring.begin() + 1);
	CHECK(read("[41.5, -72.2],", "[41.5],", out) ==
		std::vector<std::string>{ "TerrainAreas[0].ring[1]: a point needs [latitude, longitude]; it was left out" });
	CHECK(out.terrainAreas == expected.terrainAreas);
	CHECK(read("\"ring\": [[41.6, -72.25], [41.6, -72.2], [41.65, -72.2]]", "\"ring\": true", out) ==
		std::vector<std::string>{ "TerrainAreas[1].ring: expected a list of points, found boolean" });
	CHECK(out.terrainAreas[1].ring.empty());
	CHECK(out.terrainAreas[1].layers == project.terrainAreas[1].layers);

	// Layers: an unknown kind is read as heights, heights of another shape are none
	CHECK(read("\"kind\": \"heights\"", "\"kind\": \"heigths\"", out) ==
		std::vector<std::string>{ "TerrainAreas[0].layers[0].kind: unknown value 'heigths' (expected heights)" });
	CHECK(out.terrainAreas == project.terrainAreas);
	CHECK(read("\"kind\": \"heights\", \"locked\": true}", "\"kind\": \"heights\", \"locked\": true, \"heights\": 3}", out) ==
		std::vector<std::string>{ "TerrainAreas[0].layers[2].heights: expected a list of blocks, found number" });
	CHECK(out.terrainAreas == project.terrainAreas);
	CHECK(read("\"kind\": \"heights\", \"locked\": true}", "\"kind\": \"heights\", \"locked\": true, \"heights\": [3]}", out) ==
		std::vector<std::string>{ "TerrainAreas[0].layers[2].heights[0]: expected a block of heights, found number; it was left out" });
	CHECK(out.terrainAreas == project.terrainAreas);

	std::string text = Text(EDX_BEFORE_TERRAIN);
	text.insert(text.find('{') + 1, "\"TerrainAreas\": {},");
	std::vector<std::string> warnings;
	REQUIRE(ParseEdx(text, out, &warnings));
	CHECK(warnings == std::vector<std::string>{ "TerrainAreas: expected a list of terrain areas" });
	CHECK(out.terrainAreas.empty());
	CHECK(WriteEdx(out) == Text(EDX_BEFORE_TERRAIN));
}

TEST_CASE("Terrain records of older and newer editors load", "[project][sex][terrain]")
{
	const std::vector<TerrainEditArea> areas = MakeAreas();

	// A record with fewer fields keeps the defaults of the others; one with more is read up to what is known
	std::vector<TerrainTileRecord> tiles;
	REQUIRE(Decode(Canonical(std::vector<TileBefore>{ { 41, -73, "Custom Scenery/Mesh" }, { -5, 7, "Other" } }), tiles));
	CHECK(tiles == std::vector<TerrainTileRecord>{ { 41, -73, "Custom Scenery/Mesh", 0, "" }, { -5, 7, "Other", 0, "" } });
	std::vector<TileBefore> older;
	REQUIRE(Decode(Canonical(areas[0].tiles), older));
	REQUIRE(older.size() == 2);
	CHECK(older[1].pack == "Custom Scenery/zzz Mesh");
	CHECK(older[1].longitude == -72);

	std::vector<LayerAfter> newer(2);
	newer[0].layer = areas[0].layers[1];
	newer[1].layer = areas[0].layers[2];
	std::vector<TerrainLayer> layers;
	REQUIRE(Decode(Canonical(newer), layers));
	REQUIRE(layers.size() == 2);
	CHECK(layers[0].hidden);
	CHECK(layers[0].heights.empty());		// In chunks of their own
	CHECK(layers[1] == areas[0].layers[2]);
}

TEST_CASE("Terrain height blocks in binary leave out empty grids and survive damage", "[project][sex][terrain][robustness]")
{
	XPlane::TerrainHeights heights = { MakeBlock(-8128, 4668, 1000), MakeBlock(3, -4, 9, true) };
	XPlane::TerrainHeightBlock leveled = MakeBlock(1, 2, 0, true);
	leveled.add = {};
	heights.push_back(leveled);
	const std::string bytes = Canonical(heights);
	constexpr size_t grid = sizeof(XPlane::TerrainPostGrid);
	CHECK(bytes.size() == 4 + 3 * 14 + 4 * grid);
	XPlane::TerrainHeights read;
	REQUIRE(Decode(bytes, read));
	CHECK(read == heights);

	// One without a change isn't written: a file of them would take a hundred times its size in memory
	XPlane::TerrainHeights withEmpty = heights;
	withEmpty.insert(withEmpty.begin() + 1, XPlane::TerrainHeightBlock{});
	CHECK(Canonical(withEmpty) == bytes);

	// A count the data can't hold is refused before any memory is taken for it
	constexpr size_t smallest = 14 + grid;
	std::string counted = bytes;
	const uint32_t count = static_cast<uint32_t>(bytes.size() / smallest + 1);
	for (int i = 0; i < 4; ++i)
		counted[i] = static_cast<char>(count >> (8 * i));
	CHECK_FALSE(Decode(counted, read));
	CHECK(read.size() <= bytes.size() / smallest);

	// Cut short or changed anywhere, it loads or is refused, and never reads past its end
	for (size_t size = 0; size < bytes.size(); size += 97)
		CHECK_FALSE(Decode(bytes.substr(0, size), read));
	std::mt19937 random(146);
	for (int i = 0; i < 300; ++i)
	{
		std::string damaged = bytes;
		for (int n = 0; n < 3; ++n)
			damaged[random() % (i % 2 ? damaged.size() : 40)] = static_cast<char>(random());
		Decode(damaged, read);
		CHECK(read.size() <= bytes.size() / smallest);
	}
}

TEST_CASE("A project file can't take much more memory than it has bytes", "[project][edx][sex][terrain][robustness]")
{
	SceneryProject project = MakeTerrainProject();
	XPlane::TerrainHeights &heights = project.terrainAreas[0].layers[2].heights;
	REQUIRE(heights.empty());
	const std::string locked = "\"kind\": \"heights\", \"locked\": true}";
	const auto withHeights = [&](const std::string &list)
	{
		std::string text = WriteEdx(project);
		const size_t at = text.find(locked);
		REQUIRE(at != std::string::npos);
		return text.replace(at, locked.size(), "\"kind\": \"heights\", \"locked\": true, \"heights\": [" + list + "]}");
	};
	const auto repeated = [](const std::string &entry, const int times)
	{
		std::string list;
		for (int i = 0; i < times; ++i)
			list += (i ? "," : "") + entry;
		return list;
	};
	SceneryProject read;
	REQUIRE(ParseEdx(withHeights(repeated("0", 20000)), read));
	CHECK(read.terrainAreas[0].layers[2].heights.capacity() < 100);
	REQUIRE(ParseEdx(withHeights(repeated("{\"x\":1,\"y\":2}", 20000)), read));
	CHECK(read.terrainAreas[0].layers[2].heights.capacity() < 100);

	// A block somewhere else than on the globe, from an editor that didn't look
	heights = { MakeBlock(100000000, 5, 7), MakeBlock(-8128, 4668, 1000) };
	const std::string bytes = WriteSex(project);
	std::vector<std::string> warnings;
	std::string error;
	REQUIRE(ParseSex(bytes.data(), bytes.size(), read, &warnings, &error));
	REQUIRE(read.terrainAreas[0].layers[2].heights.size() == 1);
	CHECK(read.terrainAreas[0].layers[2].heights[0].x == -8128);
	REQUIRE(warnings.size() == 1);
	CHECK_THAT(warnings[0], ContainsSubstring("1 height blocks"));
}

TEST_CASE("Damage to one layer's heights costs only those", "[project][sex][terrain]")
{
	const SceneryProject project = MakeTerrainProject();
	const std::string bytes = WriteSex(project);
	SexReadOptions partial;
	partial.allowPartial = true;
	std::vector<std::string> warnings;
	std::string error;
	SceneryProject read;

	SECTION("One heights chunk")
	{
		const std::string damaged = DamageChunk(bytes, "THGT", 1);
		CHECK_FALSE(ParseSex(damaged.data(), damaged.size(), read, nullptr, &error));
		CHECK_THAT(error, ContainsSubstring("THGT 1 is damaged"));

		REQUIRE(ParseSex(damaged.data(), damaged.size(), read, &warnings, &error, partial));
		SceneryProject expected = project;
		expected.terrainAreas[0].layers[1].heights.clear();
		CHECK(read.terrainAreas == expected.terrainAreas);
		CHECK(read.items.size() == project.items.size());
		CHECK(read.view.hidden == project.view.hidden);
		REQUIRE(warnings.size() == 2);
		CHECK_THAT(warnings[0], ContainsSubstring("THGT 1 is damaged"));
		CHECK(warnings[1] == "Terrain layer 'Pad' of area 'Quarry' lost its heights");
	}
	SECTION("The areas' chunk")
	{
		const std::string damaged = DamageChunk(bytes, "TERR");
		CHECK_FALSE(ParseSex(damaged.data(), damaged.size(), read, nullptr, &error));
		CHECK_THAT(error, ContainsSubstring("TERR is damaged"));

		REQUIRE(ParseSex(damaged.data(), damaged.size(), read, &warnings, &error, partial));
		CHECK(read.terrainAreas.empty());
		CHECK(read.items.size() == project.items.size());
		REQUIRE(warnings.size() == 4);
		CHECK_THAT(warnings[0], ContainsSubstring("TERR is damaged"));
		CHECK(warnings[1] == "The heights of the terrain layer b00000000001 were left out: the layer itself was lost");
		CHECK(warnings[3] == "The heights of the terrain layer b00000000004 were left out: the layer itself was lost");
	}
	SECTION("Another chunk")
	{
		const std::string damaged = DamageChunk(bytes, "VIEW");
		REQUIRE(ParseSex(damaged.data(), damaged.size(), read, &warnings, &error, partial));
		CHECK(read.terrainAreas == project.terrainAreas);
		CHECK(warnings.size() == 1);
	}
}

TEST_CASE("Terrain layers sharing an id keep their own heights", "[project][sex][terrain][cache]")
{
	// A bad merge before anything normalized it, written twice through the encode cache
	SceneryProject project = MakeTerrainProject();
	project.terrainAreas[0].layers[1].id = "b00000000001";
	SexEncodeCache cache;
	SexSectionRevisions revisions;
	revisions.terrainHeights = { { "b00000000001", 3 }, { "b00000000004", 1 } };
	SexWriteOptions options;
	options.cache = &cache;
	options.revisions = &revisions;
	const std::string first = WriteSex(project, options);
	CHECK(WriteSex(project, options) == first);
	CHECK(cache.GetHits() == 2);		// The first layer with the id and the one of "Dam"; the second is always encoded
	CHECK(cache.GetMisses() == 2);

	SceneryProject read;
	std::vector<std::string> warnings;
	REQUIRE(ParseSex(first.data(), first.size(), read, &warnings));
	REQUIRE(read.terrainAreas[0].layers.size() == 3);
	CHECK(read.terrainAreas[0].layers[0] == project.terrainAreas[0].layers[0]);
	CHECK(read.terrainAreas[0].layers[1].heights == project.terrainAreas[0].layers[1].heights);
	CHECK(read.terrainAreas[0].layers[1].id != "b00000000001");
	REQUIRE(warnings.size() == 1);
	CHECK_THAT(warnings[0], ContainsSubstring("Terrain layer id b00000000001 was used twice; the second 'Pad' is now "));
}

// -------------------------------------------------------
// The model

TEST_CASE("Terrain areas and layers are found by id", "[project][model][terrain]")
{
	SceneryProject project = MakeTerrainProject();
	const SceneryProject &constant = project;
	TerrainEditArea *area = project.FindTerrainArea("a00000000002");
	REQUIRE(area == &project.terrainAreas[1]);
	CHECK(constant.FindTerrainArea("a00000000001") == &project.terrainAreas[0]);
	CHECK(constant.FindTerrainArea("b00000000001") == nullptr);
	CHECK(area->FindLayer("b00000000004") == &area->layers[0]);
	CHECK(area->FindLayer("b00000000001") == nullptr);		// The other area's
	CHECK(constant.terrainAreas[0].FindLayer("b00000000003") == &project.terrainAreas[0].layers[2]);
}

TEST_CASE("NormalizeProject gives terrain areas and layers ids of their own", "[project][model][terrain]")
{
	SceneryProject project = MakeTerrainProject();
	const std::vector<TerrainEditArea> before = project.terrainAreas;
	project.terrainAreas[1].id = "a00000000001";
	project.terrainAreas[0].layers[2].id.clear();
	project.terrainAreas[1].layers[0].id = "b00000000002";		// Unique across the areas, not only in one
	const std::vector<std::string> changes = NormalizeProject(project);
	const std::string areaId = project.terrainAreas[1].id, emptyId = project.terrainAreas[0].layers[2].id, layerId = project.terrainAreas[1].layers[0].id;
	CHECK(changes == std::vector<std::string>{ "Terrain layer 'Nothing yet' had no id; it is now " + emptyId,
						 "Terrain area id a00000000001 was used twice; the second 'Dam' is now " + areaId,
						 "Terrain layer id b00000000002 was used twice; the second 'Crest' is now " + layerId });
	CHECK(areaId != "a00000000001");
	CHECK(emptyId.size() == 12);
	CHECK(layerId != "b00000000002");
	CHECK(NormalizeProject(project).empty());

	// Nothing but the ids changed
	std::vector<TerrainEditArea> after = project.terrainAreas;
	after[1].id = before[1].id;
	after[0].layers[2].id = before[0].layers[2].id;
	after[1].layers[0].id = before[1].layers[0].id;
	CHECK(after == before);

	// What can't be used stays as it is: ValidateProject says so
	SceneryProject odd = MakeFlatProject();
	odd.terrainAreas.push_back({ "a00000000001", "", { { 95.0, 0.0 } }, {}, {} });
	const std::vector<TerrainEditArea> oddAreas = odd.terrainAreas;
	CHECK(NormalizeProject(odd).empty());
	CHECK(odd.terrainAreas == oddAreas);
}

TEST_CASE("ValidateProject reports terrain areas that can't be used", "[project][model][terrain]")
{
	const std::vector<std::string> usual = ValidateProject(MakeFlatProject());
	CHECK(ValidateProject(MakeTerrainProject()) == usual);
	const auto problems = [&usual](const auto &edit)
	{
		SceneryProject project = MakeTerrainProject();
		edit(project.terrainAreas);
		std::vector<std::string> found = ValidateProject(project);
		for (const std::string &problem : usual)
			found.erase(std::ranges::find(found, problem));
		return found;
	};
	using Areas = std::vector<TerrainEditArea>;
	using Problems = std::vector<std::string>;

	CHECK(problems([](Areas &areas) { areas[1].ring.pop_back(); }) == Problems{ "terrain area 'Dam' needs at least 3 points" });
	CHECK(problems([](Areas &areas) { areas[1].ring.clear(); areas[1].name.clear(); }) == Problems{ "terrain area 'a00000000002' needs at least 3 points" });
	CHECK(problems([](Areas &areas) { areas[0].ring[2].first = 91.0; }) == Problems{ "terrain area 'Quarry' has a point outside -90..90 / -180..180" });
	CHECK(problems([](Areas &areas) { areas[0].ring[2].second = -181.0; }) == Problems{ "terrain area 'Quarry' has a point outside -90..90 / -180..180" });
	CHECK(problems([](Areas &areas) { std::swap(areas[0].ring[1], areas[0].ring[2]); }) ==
		Problems{ "terrain area 'Quarry' has an outline that crosses or touches itself" });
	CHECK(problems([](Areas &areas) { areas[0].layers[0].heights[1] = areas[0].layers[0].heights[0]; }) ==
		Problems{ "terrain area 'Quarry', layer 'Fill': block -8128, 4668 is there twice" });
	CHECK(problems([](Areas &areas) { areas[0].layers[1].heights[0].cover[31][31] = -1; }).size() == 1);
	CHECK(problems([](Areas &areas) { areas[1].layers[0].heights[0].add[0][0] = 20000001; areas[1].layers[0].name.clear(); }).size() == 1);
	CHECK_THAT(problems([](Areas &areas) { areas[1].layers[0].heights[0].add[0][0] = 20000001; areas[1].layers[0].name.clear(); }).front(),
		ContainsSubstring("terrain area 'Dam', layer 'b00000000004': block -8120, 4680 has a height of 20000001 mm"));
}

TEST_CASE("Terrain areas count in a project's bounds and center", "[project][model][terrain]")
{
	SceneryProject project = MakeNewProject("Terrain only");
	project.terrainAreas = MakeAreas();
	double south = 0.0, west = 0.0, north = 0.0, east = 0.0;
	REQUIRE(GetProjectBounds(project, south, west, north, east));
	CHECK(south == 41.5);
	CHECK(west == -72.25);
	CHECK(north == 41.65);
	CHECK(east == -72.2);
	double latitude = 0.0, longitude = 0.0;
	REQUIRE(GetProjectCenter(project, latitude, longitude));
	CHECK(latitude == Catch::Approx(41.575));
	CHECK(longitude == Catch::Approx(-72.225));

	project.terrainAreas = { TerrainEditArea{} };
	CHECK_FALSE(GetProjectBounds(project, south, west, north, east));
}

TEST_CASE("WorldEditor gets no terrain areas, with one warning", "[project][wed][terrain]")
{
	SceneryProject project = MakeFlatProject();
	project.signKits.clear();
	std::vector<std::string> flat;
	const std::string xml = WriteWed(project, &flat);
	const auto first = [&flat](const std::string &warning)
	{
		std::vector<std::string> all = { warning };
		all.insert(all.end(), flat.begin(), flat.end());
		return all;
	};

	project.terrainAreas = MakeAreas();
	project.terrainAreas[1].name.clear();
	std::vector<std::string> warnings;
	CHECK(WriteWed(project, &warnings) == xml);
	CHECK(warnings == first("WED has no terrain edits: the project's terrain areas (Quarry, a00000000002) aren't kept in "
		"earth.wed.xml (a .edX or .sex project keeps them)"));
	project.terrainAreas.pop_back();
	warnings.clear();
	CHECK(WriteWed(project, &warnings) == xml);
	CHECK(warnings == first("WED has no terrain edits: the project's terrain area (Quarry) isn't kept in "
		"earth.wed.xml (a .edX or .sex project keeps them)"));
}

// -------------------------------------------------------
// The open document and its cache

TEST_CASE("Autosave encodes only the terrain layers whose heights changed", "[project][document][cache][terrain]")
{
	using Section = ProjectDocument::Section;
	TempFolder temp;
	const ProjectCache cache(temp.path / "cache");
	ProjectDocument document;
	document.SetCache(&cache);
	document.Adopt(MakeTerrainProject());
	std::string error;
	const std::filesystem::path file = temp.path / "Terrain.edX";
	REQUIRE(document.SaveAs(file, ProjectFormat::Unknown, &error));
	std::vector<TerrainEditArea> &areas = document.GetProject().terrainAreas;

	// Autosaves, checks that what was written is what the document holds, and tells how many sections were encoded and reused
	const auto autosave = [&]
	{
		const size_t misses = document.GetEncodeCache().GetMisses(), hits = document.GetEncodeCache().GetHits();
		REQUIRE(document.Autosave(&error));
		SceneryProject recovered;
		REQUIRE(cache.LoadRecovery(file, recovered));
		CHECK(recovered.terrainAreas == areas);
		return std::pair(document.GetEncodeCache().GetMisses() - misses, document.GetEncodeCache().GetHits() - hits);
	};
	using Counts = std::pair<size_t, size_t>;		// Encoded, reused: INFO, LIBS, ITEM and the heights

	document.Mark(Section::Info);
	autosave();
	const uint64_t items = document.GetItemsRevision(), structure = document.GetStructureRevision();

	// A stroke on one layer
	const XPlane::TerrainHeights original = areas[0].layers[0].heights;
	areas[0].layers[0].heights[0].add[5][6] = 77;
	uint64_t terrain = document.GetTerrainRevision(), revision = document.GetRevision();
	document.MarkTerrainLayer("b00000000001");
	CHECK(document.GetTerrainRevision() > terrain);
	CHECK(document.GetRevision() > revision);
	CHECK(autosave() == Counts(1, 5));
	areas[0].layers[0].heights.push_back(MakeBlock(-8126, 4668, 3));
	document.MarkTerrainLayer("b00000000001");
	CHECK(autosave() == Counts(1, 5));

	// Names, order, hide, lock, outline, tiles: no heights
	areas[0].layers[0].name = "Fill north";
	areas[0].layers[1].hidden = false;
	areas[0].layers[0].locked = true;
	areas[0].ring[0].first = 41.49;
	areas[0].tiles.pop_back();
	std::swap(areas[0].layers[0], areas[0].layers[1]);
	std::swap(areas[0], areas[1]);
	terrain = document.GetTerrainRevision();
	document.Mark(Section::Terrain);
	CHECK(document.GetTerrainRevision() > terrain);
	CHECK(autosave() == Counts(0, 6));
	std::swap(areas[0], areas[1]);
	std::swap(areas[0].layers[0], areas[0].layers[1]);

	// An undo puts back the heights before both strokes
	areas[0].layers[0].heights = original;
	document.Mark(Section::Terrain);
	CHECK(autosave() == Counts(1, 5));

	// A layer removed and put back is still encoded; put back with other heights, or edited while it was away, it isn't
	const TerrainLayer removed = areas[0].layers[1];
	areas[0].layers.erase(areas[0].layers.begin() + 1);
	document.Mark(Section::Terrain);
	CHECK(autosave() == Counts(0, 5));
	areas[0].layers.insert(areas[0].layers.begin() + 1, removed);
	document.Mark(Section::Terrain);
	CHECK(autosave() == Counts(0, 6));
	areas[0].layers.erase(areas[0].layers.begin() + 1);
	document.Mark(Section::Terrain);
	autosave();
	areas[0].layers.insert(areas[0].layers.begin() + 1, removed);
	areas[0].layers[1].heights[0].cover[0][0] = 1;
	document.Mark(Section::Terrain);
	CHECK(autosave() == Counts(1, 5));

	// Added; swapped between layers; a stroke and a rename in one go; emptied and filled again
	areas[1].layers.push_back(MakeLayer("b00000000005", "More", { MakeBlock(-8119, 4680, 40) }));
	document.Mark(Section::Terrain);
	CHECK(autosave() == Counts(1, 6));
	std::swap(areas[1].layers[0].heights, areas[1].layers[1].heights);
	document.Mark(Section::Terrain);
	CHECK(autosave() == Counts(2, 5));
	areas[1].layers[0].heights[0].add[1][1] = -1;
	document.MarkTerrainLayer("b00000000004");
	areas[1].layers[0].name = "Crest north";
	document.Mark(Section::Terrain);
	CHECK(autosave() == Counts(1, 6));
	const XPlane::TerrainHeights filled = std::exchange(areas[1].layers[0].heights, {});
	document.MarkTerrainLayer("b00000000004");
	CHECK(autosave() == Counts(0, 6));
	areas[1].layers[0].heights = filled;
	document.Mark(Section::Terrain);
	CHECK(autosave() == Counts(1, 6));

	// Terrain edits never told anyone to rebuild the project's scenery
	CHECK(document.GetItemsRevision() == items);
	CHECK(document.GetStructureRevision() == structure);

	// Everything marked: the heights are still the same
	terrain = document.GetTerrainRevision();
	document.Mark(Section::All);
	CHECK(document.GetTerrainRevision() > terrain);
	CHECK(autosave() == Counts(3, 4));

	// Another edit leaves the terrain alone; another project doesn't
	terrain = document.GetTerrainRevision();
	document.Mark(Section::Items);
	CHECK(document.GetTerrainRevision() == terrain);
	CHECK(autosave() == Counts(1, 6));
	document.Adopt(MakeTerrainProject());
	CHECK(document.GetTerrainRevision() > terrain);
}

TEST_CASE("A .sex saved through the encode cache has the terrain as edited", "[project][document][cache][terrain]")
{
	TempFolder temp;
	ProjectDocument document;
	document.GetSaveSettings().useEncodeCache = true;
	document.Adopt(MakeTerrainProject());
	const std::filesystem::path file = temp.path / "Terrain.sex";
	std::string error;
	REQUIRE(document.SaveAs(file, ProjectFormat::Unknown, &error));
	CHECK_FALSE(document.IsDirty());

	TerrainLayer &layer = document.GetProject().terrainAreas[0].layers[0];
	layer.heights[0].add[0][0] = 42;
	document.MarkTerrainLayer(layer.id);
	CHECK(document.IsDirty());
	REQUIRE(document.Save(&error));
	CHECK_FALSE(document.IsDirty());

	SceneryProject read;
	REQUIRE(LoadProjectFile(file, read, nullptr, nullptr, &error));
	CHECK(read.terrainAreas == document.GetProject().terrainAreas);
	CHECK(read.terrainAreas[0].layers[0].heights[0].add[0][0] == 42);

	// Nothing open: nothing to mark
	document.Close();
	const uint64_t terrain = document.GetTerrainRevision();
	document.MarkTerrainLayer("b00000000001");
	CHECK(document.GetTerrainRevision() == terrain);
}

TEST_CASE("A snapshot of an editor that drops data is never read for the project", "[project][cache][terrain]")
{
	TempFolder temp;
	const ProjectCache cache(temp.path / "cache");
	const std::filesystem::path file = temp.path / "Terrain.edX";
	const SceneryProject project = MakeTerrainProject();
	std::string error;
	REQUIRE(WriteFileAtomic(file, WriteEdx(project), &error));

	// This editor's own snapshot is used while the file stays as it is
	REQUIRE(cache.StoreSnapshot(file, project, &error));
	SceneryProject read;
	REQUIRE(cache.LoadSnapshot(file, read, &error));
	CHECK(read.terrainAreas == project.terrainAreas);

	// An editor without terrain areas opened the project and left its snapshot of it: the file is unchanged, the areas are gone
	SourceStamp stamp;
	REQUIRE(GetSourceStamp(file, stamp));
	SceneryProject dropped = project;
	dropped.terrainAreas.clear();
	const std::filesystem::path snapshot = cache.GetEntryFolder(file) / "snapshot.sex";
	SexWriteOptions options;
	options.extraChunks.push_back({ "STMP", Canonical(StampBefore{ stamp.path, stamp.size, stamp.modified, 0 }) });
	REQUIRE(WriteFileAtomic(snapshot, WriteSex(dropped, options), &error));
	CHECK_FALSE(cache.LoadSnapshot(file, read, &error));

	// The document reads the file itself, and leaves a snapshot that has the areas
	ProjectDocument document;
	document.SetCache(&cache);
	REQUIRE(document.Open(file, &error));
	CHECK_FALSE(document.WasLoadedFromSnapshot());
	CHECK(document.GetProject().terrainAreas == project.terrainAreas);
	REQUIRE(document.Open(file, &error));
	CHECK(document.WasLoadedFromSnapshot());
	CHECK(document.GetProject().terrainAreas == project.terrainAreas);
}

// -------------------------------------------------------

TEST_CASE("Terrain layers of 200,000 posts load and save quickly", "[project][performance][terrain]")
{
	using Clock = std::chrono::steady_clock;
	const auto measure = [](const auto &work)
	{
		const Clock::time_point start = Clock::now();
		work();
		return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
	};

	for (const bool level : { false, true })
	{
		SceneryProject project = MakeTerrainProject();
		TerrainLayer &layer = project.terrainAreas[0].layers[0];
		layer.heights.clear();
		std::mt19937 random(146);
		for (int32_t y = 0; y < 14; ++y)
		{
			for (int32_t x = 0; x < 14; ++x)
			{
				XPlane::TerrainHeightBlock &block = layer.heights.emplace_back();
				block.x = -8128 + x;
				block.y = 4668 + y;
				for (int row = 0; row < XPlane::TERRAIN_EDIT_BLOCK_POSTS; ++row)
				{
					for (int column = 0; column < XPlane::TERRAIN_EDIT_BLOCK_POSTS; ++column)
					{
						block.add[row][column] = 1000 + static_cast<int32_t>(random() % 60000);
						block.cover[row][column] = level ? static_cast<int32_t>(random() % (XPlane::TERRAIN_EDIT_FULL_COVER + 1)) : 0;
					}
				}
			}
		}

		std::string edx, sex;
		SceneryProject fromEdx, fromSex;
		const double edxWrite = measure([&] { edx = WriteEdx(project); });
		const double edxRead = measure([&] { REQUIRE(ParseEdx(edx, fromEdx)); });
		const double sexWrite = measure([&] { sex = WriteSex(project); });
		const double sexRead = measure([&] { REQUIRE(ParseSex(sex.data(), sex.size(), fromSex)); });
		size_t problems = 0;
		const double validate = measure([&] { problems = ValidateProject(project).size(); });
		CHECK(fromEdx.terrainAreas == project.terrainAreas);
		CHECK(fromSex.terrainAreas == project.terrainAreas);
		CHECK(problems == ValidateProject(MakeFlatProject()).size());

		TempFolder temp;
		const ProjectCache cache(temp.path / "cache");
		ProjectDocument document;
		document.SetCache(&cache);
		document.Adopt(project);
		REQUIRE(document.SaveAs(temp.path / "Big.edX"));
		document.Mark(ProjectDocument::Section::Info);
		REQUIRE(document.Autosave());
		document.MarkTerrainLayer("b00000000001");
		const double stroke = measure([&] { REQUIRE(document.Autosave()); });
		document.Mark(ProjectDocument::Section::Terrain);
		const double rename = measure([&] { REQUIRE(document.Autosave()); });

		WARN((level ? "Leveled" : "Raised") << " layer of " << layer.heights.size() * 1024 << " posts: .edX " << edx.size() / 1024 << " KiB write " << edxWrite
			<< " ms read " << edxRead << " ms; .sex " << sex.size() / 1024 << " KiB write " << sexWrite << " ms read " << sexRead << " ms; validate " << validate
			<< " ms; autosave after a stroke " << stroke << " ms, after a rename " << rename << " ms");
	}
}

// -------------------------------------------------------
