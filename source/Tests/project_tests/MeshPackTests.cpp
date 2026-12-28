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
 * MeshPackTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/project/mesh_pack.h>
#include <SceneryEditorX/project/pack_art.h>
#include <SceneryEditorX/project/scenery_project.h>
#include <SceneryEditorX/xplane/xp_airport_document.h>
#include <SceneryEditorX/xplane/xp_base_mesh.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <filesystem>
#include <fstream>
#include <iterator>

// -------------------------------------------------------

using namespace SceneryEditorX;
using namespace SceneryEditorX::ProjectFile;
using namespace SceneryEditorX::XPlane;
namespace fs = std::filesystem;

namespace
{
	struct Scratch
	{
		fs::path path;

		Scratch()
		{
			path = fs::temp_directory_path() / ("sedx_mesh_tests_" + MakeItemId());
			fs::create_directories(path);
		}

		~Scratch()
		{
			std::error_code ec;
			fs::remove_all(path, ec);
		}
	};

	void WriteText(const fs::path &path, const std::string &text)
	{
		fs::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << text;
	}

	std::string ReadText(const fs::path &path)
	{
		std::ifstream file(path, std::ios::binary);
		return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
	}

	size_t CountFiles(const fs::path &folder)
	{
		return static_cast<size_t>(std::ranges::count_if(fs::recursive_directory_iterator(folder), [](const fs::directory_entry &entry) { return entry.is_regular_file(); }));
	}

	constexpr const char *TILE = "Earth nav data/+40-130/+47-123.dsf";
	constexpr const char *OTHER = "Earth nav data/+50+000/+51+000.dsf";
	constexpr const char *ORTHO = "terrain/ortho.ter";

	/* @brief Tile +47-123: one square of an orthophoto and one of library grass, an elevation raster, a house and a forest. */
	DsfFile MakeMesh(const double height = 120.0)
	{
		DsfFile dsf;
		dsf.properties = { { "sim/planet", "earth" }, { "sim/creation_agent", "X-Plane Scenery Creator 0.9a" }, { "sim/west", "-123" }, { "sim/east", "-122" },
						   { "sim/north", "48" }, { "sim/south", "47" } };
		dsf.west = -123.0;
		dsf.south = 47.0;
		dsf.east = -122.0;
		dsf.north = 48.0;
		dsf.terrainDefinitions = { "terrain_Water", ORTHO, "lib/g10/terrain10/grass.ter" };
		for (uint32_t i = 0; i < 2; ++i)
		{
			DsfTerrainPatch patch;
			patch.definition = i + 1;
			patch.planes = 5;
			for (const auto &[lon, lat] : { std::pair{ 0.0, 0.0 }, { 0.125, 0.0 }, { 0.125, 0.125 }, { 0.0, 0.125 } })
				patch.points.insert(patch.points.end(), { -122.5 + lon + 0.125 * i, 47.5 + lat, height, 0.0, 0.0 });
			patch.indices = { 0, 1, 2, 0, 2, 3 };
			dsf.terrainPatches.push_back(std::move(patch));
		}
		dsf.objectDefinitions = { "objects/house.obj", "lib/airport/windsock.obj" };
		dsf.objects = { { 0, -122.45, 47.55, 90.0 } };
		return dsf;
	}

	void WriteTile(const fs::path &file, const DsfFile &dsf)
	{
		std::vector<uint8_t> bytes;
		std::string error;
		REQUIRE(WriteDsf(dsf, bytes, &error));
		WriteText(file, std::string(bytes.begin(), bytes.end()));
	}

	DsfFile MakeOverlay()
	{
		DsfFile dsf = MakeMesh();
		dsf.properties.emplace_back("sim/overlay", "1");
		dsf.terrainDefinitions.clear();
		dsf.terrainPatches.clear();
		return dsf;
	}

	DsfFile LoadWhole(const fs::path &file)
	{
		DsfReadOptions options;
		options.terrain = true;
		options.rasters = true;
		DsfFile dsf;
		std::string error;
		REQUIRE(LoadDsf(file, dsf, options, &error));
		return dsf;
	}

	/* @brief A custom mesh pack with an orthophoto terrain and a house of its own, and a file no tile uses. */
	fs::path MakeSourcePack(const fs::path &root)
	{
		const fs::path pack = root / "Ortho Mesh";
		WriteTile(pack / TILE, MakeMesh());
		WriteText(pack / ORTHO, "A\n800\nTERRAIN\n\nBASE_TEX_NOWRAP ../textures/47_-123.dds\nBORDER_TEX ../textures/water mask.png\nNO_ALPHA\n");
		WriteText(pack / "textures/47_-123.dds", "ortho");
		WriteText(pack / "textures/water mask.png", "mask");
		WriteText(pack / "objects/house.obj", "A\n800\nOBJ\n\nTEXTURE house.png\n");
		WriteText(pack / "objects/house.dds", "house");
		WriteText(pack / "textures/unused.dds", "unused");
		return pack;
	}

	MeshPackOptions WithLibrary()
	{
		MeshPackOptions options;
		options.isLibraryPath = [](const std::string_view path) { return path.starts_with("lib/"); };
		return options;
	}
}

// -------------------------------------------------------

TEST_CASE("A tile becomes a mesh pack with the art of its own pack", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = MakeSourcePack(scratch.path), pack = scratch.path / "My Mesh";
	MeshPackReport report;
	std::string error;
	REQUIRE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));

	CHECK(report.tile == pack / TILE);
	CHECK(FindDsfDifference(LoadWhole(source / TILE), LoadWhole(pack / TILE)).empty());
	CHECK(ReadText(pack / ORTHO) == ReadText(source / ORTHO));
	CHECK(ReadText(pack / "textures/47_-123.dds") == "ortho");
	CHECK(ReadText(pack / "textures/water mask.png") == "mask");
	CHECK(ReadText(pack / "objects/house.dds") == "house");	// X-Plane loads it in place of the .png the object names
	CHECK(CountFiles(pack) == 6);							// Nothing else: not the unused texture, no apt.dat
	CHECK(report.written.size() == 6);
	CHECK(report.warnings.empty());
	CHECK(report.patches == 2);
	CHECK(report.triangles == 4);
	CHECK(report.objects == 1);
	CHECK(report.art == 5);
	CHECK(report.tileBytes == fs::file_size(pack / TILE));

	SECTION("Again: everything is there already")
	{
		const fs::file_time_type before = fs::last_write_time(pack / TILE);
		REQUIRE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
		CHECK(report.written.empty());
		CHECK(report.art == 5);
		const bool untouched = fs::last_write_time(pack / TILE) == before;	// (libc++'s file times can't be printed by CHECK)
		CHECK(untouched);
	}
	SECTION("A folder with a slash at its end is the same folder")
	{
		REQUIRE(ExportMeshPack(source / TILE, pack / "inner" / ".." / "", WithLibrary(), report, &error));
		CHECK(report.written.empty());
		CHECK(report.tile == pack / TILE);
	}
	SECTION("An edited tile doesn't replace the one that is there")
	{
		const std::string before = ReadText(pack / TILE);
		CHECK_FALSE(ExportMeshPack(MakeMesh(90.0), source / TILE, pack, WithLibrary(), report, &error));
		CHECK(error.find("other contents") != std::string::npos);
		CHECK(ReadText(pack / TILE) == before);
		CHECK(report.written.empty());

		// Heights and places between the file's steps
		DsfFile edited = MakeMesh(90.123456);
		edited.terrainPatches[0].points[0] += 0.000123456;
		edited.objects[0].longitude += 0.000123456;
		REQUIRE(ExportMeshPack(edited, source / TILE, scratch.path / "Lower", WithLibrary(), report, &error));
		const DsfFile written = LoadWhole(scratch.path / "Lower" / TILE);
		CHECK(std::abs(written.terrainPatches[0].points[2] - 90.123456) < 0.006);
		CHECK(FindDsfDifference(edited, written, DsfMatch::Written).empty());
		CHECK_FALSE(FindDsfDifference(edited, written).empty());
	}
	SECTION("Heights that come from the raster can be edited by less than its cells' steps")
	{
		DsfFile edited = MakeMesh(DSF_ELEVATION_FROM_RASTER);
		DsfRaster raster;
		raster.name = "elevation";
		raster.version = 1;
		raster.bytesPerPixel = 2;
		raster.flags = 5;	// Signed whole meters
		raster.width = raster.height = 2;
		raster.values = { 100.0f, 101.4f, 102.0f, 103.0f };
		edited.rasters = { raster };
		edited.rasterDefinitions = { raster.name };
		INFO(error);
		REQUIRE(ExportMeshPack(edited, source / TILE, scratch.path / "Sculpted", WithLibrary(), report, &error));
		CHECK(LoadWhole(scratch.path / "Sculpted" / TILE).rasters.at(0).values == std::vector<float>{ 100.0f, 101.0f, 102.0f, 103.0f });
	}
}

TEST_CASE("Art is followed as far as it goes, whichever way it is reached", "[mesh-pack]")
{
	// A chain of 40 pieces of art, each naming the next; the last one names the first again
	const Scratch scratch;
	const fs::path source = scratch.path / "Own Art";
	constexpr int CHAIN = 40;
	std::vector<std::string> expected = { "chain/end.png", "chain/shared.pol", "chain/shared.png" };
	for (int i = 0; i < CHAIN; ++i)
	{
		expected.push_back("chain/" + std::to_string(i) + ".agp");
		std::string text = "A\n1000\nAG_POINT\n\nOBJECT " + (i + 1 < CHAIN ? std::to_string(i + 1) + ".agp" : std::string("0.agp\nTEXTURE end.png")) + "\n";
		if (i == 8 || i == 20)
			text += "OBJECT shared.pol\n";
		WriteText(source / expected.back(), text);
	}
	WriteText(source / "chain/shared.pol", "A\n850\nDRAPED_POLYGON\n\nTEXTURE_NOWRAP shared.png\n");
	WriteText(source / "chain/shared.png", "shared");
	WriteText(source / "chain/end.png", "end");
	WriteText(source / "objects/house.obj", "I\n800\nOBJ\n");

	WriteText(source / ORTHO, "A\n800\nTERRAIN\n");

	// "shared.pol" is on the chain and in the tile itself, before and after it
	const std::vector<std::vector<std::string>> orders = { { "chain/0.agp", "chain/shared.pol" }, { "chain/shared.pol", "chain/0.agp" } };
	for (const std::vector<std::string> &definitions : orders)
	{
		INFO(definitions.front());
		const fs::path pack = scratch.path / ("Mesh from " + definitions.front().substr(6));
		DsfFile tile = MakeMesh();
		tile.polygonDefinitions = definitions;
		WriteTile(source / TILE, tile);
		MeshPackReport report;
		std::string error;
		REQUIRE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
		for (const std::string &file : expected)
		{
			INFO(file);
			CHECK(ReadText(pack / file) == ReadText(source / file));
		}
		CHECK(report.art == expected.size() + 2);		// And the terrain type and the object
		CHECK(report.warnings == std::vector<std::string>());
	}
}

TEST_CASE("Art is copied once however it is spelled, and twice where the disk has two files", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = scratch.path / "Own Art", pack = scratch.path / "My Mesh";
	WriteTile(source / TILE, MakeMesh());
	WriteText(source / ORTHO, "A\n800\nTERRAIN\n");
	WriteText(source / "objects/house.obj", "I\n800\nOBJ\n\nTEXTURE Wall.png\nTEXTURE_LIT wall.png\nTEXTURE_NORMAL ./WALL.png\n");
	WriteText(source / "objects/wall.png", "small letters");
	const bool twoFiles = !fs::exists(source / "objects/Wall.png");
	if (twoFiles)
		WriteText(source / "objects/Wall.png", "a capital");
	MeshPackReport report;
	std::string error;
	REQUIRE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	INFO(error);
	CHECK(report.art == (twoFiles ? 4 : 3));		// With the terrain type and the object
	CHECK(ReadText(pack / "objects/wall.png") == "small letters");
	CHECK(ReadText(pack / "objects/Wall.png") == (twoFiles ? "a capital" : "small letters"));
}

TEST_CASE("A mesh pack gets the art its art names", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = scratch.path / "Own Art", pack = scratch.path / "My Mesh";
	DsfFile tile = MakeMesh();
	tile.polygonDefinitions = { "ground/apron.pol" };
	WriteTile(source / TILE, tile);
	WriteText(source / ORTHO, "A\n800\nTERRAIN\n\nBASE_TEX ortho.dds\nDECAL_LIB ../decals/dirt.dcl\n");
	WriteText(source / "decals/dirt.dcl", "A\n1000\nDECAL\n\nDECAL_PARAMS_PROJ 8 8 0.8 0 0 0 0 0 0 1 0 0 0 0 0 dirt_RGBA.png\n");
	WriteText(source / "ground/apron.pol", "A\n850\nDRAPED_POLYGON\n\n# TEXTURE old.png\nTEXTURE_NOWRAP my apron.dds\nWEATHER ..\\masks\\apron_WXR.png\n"
		"NORMAL_DECAL_PARAMS 4.8 0.0 0.0 0.0 0.0 0.0 1.0 grit_NML.png 0.30234139\nRUNWAY_TILE 4 2 256 256 map.png\n");
	WriteText(source / "objects/house.obj", "I\n800\nOBJ\n\nTEXTURE 747 tail.png\nTEXTURE_MAP normal house wall.png\nPARTICLE_SYSTEM smoke.pss\n");
	WriteText(source / "objects/smoke.pss", "A\n1200\nPARTICLE_SYSTEM\n\nTEXTURE puff.png\n");
	std::vector<std::string> expected = { "decals/dirt_RGBA.png", "ground/my apron.dds", "masks/apron_WXR.png", "ground/grit_NML.png", "ground/map.png", "objects/747 tail.png",
		"objects/house wall.png", "objects/puff.png", "terrain/ortho.dds" };
	for (const std::string &file : expected)
		WriteText(source / file, file);
	WriteText(source / "ground/old.png", "nobody names it");

	MeshPackReport report;
	std::string error;
	REQUIRE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	for (const std::string &file : expected)
	{
		INFO(file);
		CHECK(ReadText(pack / file) == file);
	}
	CHECK(fs::exists(pack / "decals/dirt.dcl"));
	CHECK(fs::exists(pack / "objects/smoke.pss"));
	CHECK_FALSE(fs::exists(pack / "ground/old.png"));
	CHECK(report.warnings.empty());
}

TEST_CASE("A mesh pack never replaces files that are there", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = MakeSourcePack(scratch.path), pack = scratch.path / "Airport";
	MeshPackReport report;
	std::string error;

	SECTION("An airport's overlay tile")
	{
		WriteTile(pack / TILE, MakeOverlay());
	}
	SECTION("Art of the same name")
	{
		WriteText(pack / "textures/47_-123.dds", "other");
	}
	const size_t files = CountFiles(pack);
	CHECK_FALSE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	CHECK(error.find("other contents") != std::string::npos);
	CHECK(CountFiles(pack) == files);
}

TEST_CASE("A large tile that is there is compared to its end", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = MakeSourcePack(scratch.path), pack = scratch.path / "My Mesh";
	constexpr size_t BLOCK = 1 << 20;		// The export compares that much at a time
	DsfFile tile = MakeMesh();
	DsfRaster raster;
	raster.name = "elevation";
	raster.version = 1;
	raster.bytesPerPixel = 2;
	raster.flags = 1;
	raster.width = raster.height = 1201;
	raster.values.assign(static_cast<size_t>(raster.width) * raster.height, 120.0f);
	tile.rasterDefinitions = { raster.name };
	tile.rasters.push_back(std::move(raster));
	const bool wholeBlocks = GENERATE(false, true);
	if (wholeBlocks)
	{
		std::vector<uint8_t> bytes;
		tile.properties.emplace_back("padding", "x");
		REQUIRE(WriteDsf(tile, bytes));
		tile.properties.back().second.append(BLOCK - bytes.size() % BLOCK, 'x');
	}
	WriteTile(source / TILE, tile);
	const size_t size = static_cast<size_t>(fs::file_size(source / TILE));
	REQUIRE(size > 2 * BLOCK);
	CHECK((size % BLOCK == 0) == wholeBlocks);

	MeshPackReport report;
	std::string error;
	REQUIRE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	REQUIRE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	CHECK(report.written.empty());		// The same: it stays

	const size_t changed = BLOCK * GENERATE(size_t{ 0 }, size_t{ 1 }, size_t{ 1000 });		// The first byte, one further on, the last
	std::string other = ReadText(pack / TILE);
	other[std::min(changed, size - 1)] ^= 1;
	WriteText(pack / TILE, other);
	CHECK_FALSE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	CHECK(error.find("other contents") != std::string::npos);
	CHECK(ReadText(pack / TILE) == other);
}

TEST_CASE("Mesh pack exports that are refused", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = MakeSourcePack(scratch.path), pack = scratch.path / "My Mesh";
	MeshPackReport report;
	MeshPackOptions options = WithLibrary();
	std::string error;
	const auto refused = [&](const fs::path &tile, const fs::path &folder, const std::string &why)
	{
		const size_t files = CountFiles(scratch.path);
		error.clear();
		CHECK_FALSE(ExportMeshPack(tile, folder, options, report, &error));
		INFO(error);
		CHECK(error.find(why) != std::string::npos);
		CHECK(CountFiles(scratch.path) == files);
		CHECK_FALSE(fs::exists(pack));
	};

	refused(source / TILE, {}, "Choose the folder");
	refused(source / TILE, source, "not over its source");
	refused(source / TILE, source / "inner", "not over its source");
	refused(source / TILE, scratch.path, "not over its source");

	WriteTile(scratch.path / "Loose" / "+47-123.dsf", MakeMesh());
	refused(scratch.path / "Loose" / "+47-123.dsf", pack, "isn't in a scenery pack");

	WriteTile(scratch.path / "Airport" / TILE, MakeOverlay());
	refused(scratch.path / "Airport" / TILE, pack, "is an overlay");

	WriteText(scratch.path / "Broken" / TILE, "XPLNEDSF" + std::string(100, '\0'));
	refused(scratch.path / "Broken" / TILE, pack, "can't be read");

	options.protectedFolders = { scratch.path / "Global Scenery" };
	refused(source / TILE, scratch.path / "Global Scenery" / "My Mesh", "belongs to X-Plane");
	options.protectedFolders.clear();

	// A tile read in part would lose the rest
	DsfReadOptions part;
	part.terrain = true;
	part.overlays = false;
	DsfFile tile;
	REQUIRE(LoadDsf(source / TILE, tile, part, &error));
	CHECK_FALSE(ExportMeshPack(tile, source / TILE, pack, options, report, &error));
	CHECK(error.find("objects") != std::string::npos);
	CHECK_FALSE(fs::exists(pack));

	const std::atomic<bool> cancel = true;
	options.cancel = &cancel;
	refused(source / TILE, pack, "Cancelled");
	refused(scratch.path / "Broken" / TILE, pack, "Cancelled");		// Not even read
	CHECK_FALSE(ExportMeshPack(MakeMesh(), source / TILE, pack, options, report, &error));	// One in memory already
	CHECK(error == "Cancelled");
	CHECK_FALSE(fs::exists(pack));

	// Halfway: while it looks for the tile's art
	std::atomic<bool> later = false;
	int asked = 0;
	options.cancel = &later;
	options.isLibraryPath = [&later, &asked](const std::string_view path) { later = true; ++asked; return path.starts_with("lib/"); };
	refused(source / TILE, pack, "Cancelled");
	CHECK(asked == 1);		// It stopped at the next one
}

TEST_CASE("A mesh pack export that fails halfway takes back what it wrote", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = MakeSourcePack(scratch.path), pack = scratch.path / "My Mesh";
	WriteText(pack / "objects", "a file where the folder has to go");
	WriteText(pack / "notes.txt", "mine");
	WriteText(source / ORTHO, "A\n800\nTERRAIN\n\nBASE_TEX_NOWRAP ../textures/47_-123.dds\nBORDER_TEX ../../Shared/border.png\n");	// One to copy, one to warn about
	fs::permissions(source / "textures/47_-123.dds", fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);	// So is its copy
	MeshPackReport report;
	report.tile = "from the export before";
	report.art = 7;
	std::string error;
	CHECK_FALSE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	fs::permissions(source / "textures/47_-123.dds", fs::perms::owner_write, fs::perm_options::add);
	CHECK_FALSE(error.empty());
	CHECK(error.find("couldn't be removed") == std::string::npos);
	CHECK(report.written.empty());		// Removed again
	CHECK(report.warnings.empty());
	CHECK(report.tile.empty());
	CHECK(report.art == 0);
	CHECK(CountFiles(pack) == 2);
	CHECK(ReadText(pack / "notes.txt") == "mine");
	CHECK_FALSE(fs::exists(pack / "textures"));
	CHECK_FALSE(fs::exists(pack / "Earth nav data"));
}

TEST_CASE("A mesh pack export says what X-Plane will miss", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = MakeSourcePack(scratch.path);
	WriteText(source / ORTHO, "A\n800\nTERRAIN\n\nBASE_TEX_NOWRAP ../../Shared/47_-123.dds\n");
	fs::remove(source / "objects/house.obj");
	MeshPackReport report;
	std::string error;
	REQUIRE(ExportMeshPack(source / TILE, scratch.path / "My Mesh", WithLibrary(), report, &error));
	REQUIRE(report.warnings.size() == 2);
	CHECK(report.warnings[0].find("Shared/47_-123.dds") != std::string::npos);
	CHECK(report.warnings[0].find("won't find it") != std::string::npos);
	CHECK(report.warnings[1].find("objects/house.obj") != std::string::npos);

	SECTION("Each file once, however many name it and however they spell it")
	{
		DsfFile tile = MakeMesh();
		tile.terrainDefinitions = { "terrain_Water", ORTHO, "lib/g10/terrain10/grass.ter", "terrain/sub/more.ter" };
		WriteTile(source / TILE, tile);
		WriteText(source / "terrain/sub/more.ter", "A\n800\nTERRAIN\n\nBASE_TEX_NOWRAP ../../..\\SHARED/47_-123.dds\n");
		REQUIRE(ExportMeshPack(source / TILE, scratch.path / "Twice", WithLibrary(), report, &error));
		CHECK(report.warnings.size() == 2);
	}
	SECTION("A pack beside the source still finds what lies beside both")
	{
		WriteText(scratch.path / "Shared/47_-123.png", "shared");	// In the other spelling X-Plane loads
		REQUIRE(ExportMeshPack(source / TILE, scratch.path / "Beside", WithLibrary(), report, &error));
		REQUIRE(report.warnings.size() == 2);
		CHECK(report.warnings[0].find("objects/house.obj") != std::string::npos);
		CHECK(report.warnings[1].find("needs it where it is") != std::string::npos);
		REQUIRE(ExportMeshPack(source / TILE, scratch.path / "Elsewhere" / "Mesh", WithLibrary(), report, &error));
		REQUIRE(report.warnings.size() == 2);
		CHECK(report.warnings[0].find("won't find it") != std::string::npos);

		WriteText(source / ORTHO, "A\n800\nTERRAIN\n\nBASE_TEX_NOWRAP ../../Shared/47_-123.Dds\n");
		REQUIRE(ExportMeshPack(source / TILE, scratch.path / "Mixed Case", WithLibrary(), report, &error));
		REQUIRE(report.warnings.size() == 2);
		CHECK(report.warnings[1].find("needs it where it is") != std::string::npos);
	}
}

TEST_CASE("A failed mesh pack export leaves a link to a missing folder alone", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = scratch.path / "Source", pack = scratch.path / "My Mesh";
	WriteTile(source / TILE, MakeMesh());
	WriteText(source / ORTHO, "A\n800\nTERRAIN\n\nBASE_TEX_NOWRAP ortho.dds\n");
	std::error_code ec;
	fs::create_directory_symlink(scratch.path / "Unplugged Drive", pack, ec);
	if (ec)
		SKIP("This account can't make symbolic links");

	MeshPackReport report;
	std::string error;
	CHECK_FALSE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	CHECK(report.written.empty());
	CHECK(fs::is_symlink(fs::symlink_status(pack)));
}

TEST_CASE("A mesh pack export writes neither through nor over a link to a missing file", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path source = MakeSourcePack(scratch.path), pack = scratch.path / "My Mesh", elsewhere = scratch.path / "Elsewhere";
	fs::create_directories(elsewhere);
	const fs::path link = pack / GENERATE(as<std::string>{}, "textures/47_-123.dds", TILE);
	const bool blocked = GENERATE(false, true);		// The folder of another file: an export that got that far would fail halfway
	INFO(VFS::ToUtf8(link.filename()) << (blocked ? ", objects blocked" : ""));
	fs::create_directories(link.parent_path());
	std::error_code ec;
	fs::create_symlink(elsewhere / "missing", link, ec);
	if (ec)
		SKIP("This account can't make symbolic links");
	if (blocked)
		WriteText(pack / "objects", "a file where the folder has to go");

	MeshPackReport report;
	std::string error;
	CHECK_FALSE(ExportMeshPack(source / TILE, pack, WithLibrary(), report, &error));
	CHECK(error.find("other contents") != std::string::npos);
	CHECK(report.written.empty());
	CHECK(fs::is_symlink(fs::symlink_status(link)));
	CHECK(fs::is_empty(elsewhere));
	CHECK(CountFiles(pack) == (blocked ? size_t{ 1 } : size_t{ 0 }));
}

// -------------------------------------------------------

TEST_CASE("The files a terrain type names", "[mesh-pack]")
{
	const std::string text = "I\r\n800\r\nTERRAIN\r\n\r\nBASE_TEX ../tex/grass 1.dds\r\nPROJECTED 1000 1000\r\nNORMAL_TEX 1.0 ../tex/grass_NML.png\r\n"
		"COMPOSITE_TEX rock.dds\r\nLIT_TEX lit.dds\r\nBORDER_TEX border.png\r\nDECAL_LIB lib/g10/decals/grass.dcl\r\n";
	std::vector<std::string> files = FindArtReferences("Terrain/GRASS.TER", text);
	std::ranges::sort(files);
	CHECK(files == std::vector<std::string>{ "../tex/grass 1.dds", "../tex/grass_NML.png", "border.png", "lib/g10/decals/grass.dcl", "lit.dds", "rock.dds" });
	CHECK(FindArtReferences("grass.ter", "not a terrain file").empty());
}

TEST_CASE("The files other art names", "[mesh-pack]")
{
	using Names = std::vector<std::string>;
	CHECK(FindArtReferences("a.net", "TEXTURE 1 \ttextures/rail 2.png\nOBJECT_DRAPED CENTER lib/roads/pole.obj 0.0 1 2\n") == Names{ "textures/rail 2.png", "lib/roads/pole.obj" });
	CHECK(FindArtReferences("a.str", "OBJECT 0 0 big bollard.obj\r\n") == Names{ "big bollard.obj" });
	CHECK(FindArtReferences("a.fac", "OBJ Cars/Car_Random.obj\t\t#0\nDECAL_LIB lib/g10/decals/apt.dcl\n") == Names{ "Cars/Car_Random.obj", "lib/g10/decals/apt.dcl" });
	CHECK(FindArtReferences("a.agp", "TEXTURE_TERRAIN 1.0 1.0 texture/blank.PNG\nVEGETATION trees.for\nTILE 0 0 1 1\n") == Names{ "texture/blank.PNG", "trees.for" });
	CHECK(FindArtReferences("a.obj", "TEXTURE\nTEXTURE none\n# TEXTURE a.png\nVT 1 2 3 0 1 0 0 0\n").empty());
	CHECK(FindArtReferences("a.obj", "EXPORT lib/cars/car.obj cars/car.obj\nTEXTURE_NORMAL 1,000000 car_NML.png\n") == Names{ "car_NML.png" });

	// Numbers that belong to the name, and numbers that belong to the row
	CHECK(FindArtReferences("747.obj", "TEXTURE 747 tail.png\nTEXTURE_LIT 747 tail_LIT.png\nTEXTURE_NORMAL 0.5 747 tail_NML.png\nTEXTURE_MAP gloss 747 gloss.png\n") ==
		Names{ "747 tail.png", "747 tail_LIT.png", "747 tail_NML.png", "747 gloss.png" });
	CHECK(FindArtReferences("a.agp", "OBJECT 10 ft fence.obj\nFACADE 2 story house.fac\nTEXTURE_TERRAIN 1 1 2 lawns.png\n") ==
		Names{ "10 ft fence.obj", "2 story house.fac", "2 lawns.png" });
	CHECK(FindArtReferences("a.str", "OBJECT 0 90 10 ft pole.obj\n") == Names{ "10 ft pole.obj" });
	CHECK(FindArtReferences("a.bch", "BASE_TEX my sand.png\nDECAL_PARAMS 4 0.8 22 -28.6 0 0 0 2.5 -50 82 -5 0.0 0 -8.5 3 shells.png\n") == Names{ "my sand.png", "3 shells.png" });
	CHECK(FindArtReferences("a.dcl", "NORMAL_DECAL_PARAMS 8.0 0 0 0 0 0 1 2 gravel.png 1.0\n") == Names{ "2 gravel.png" });

	// Two objects in a row, and the line ends of an old exporter
	CHECK(FindArtReferences("a.fac", "FACADE_SCRAPER_MODEL base.obj ../tower.obj -14.7 2.1\nFACADE_SCRAPER_MODEL_OFFSET 0 0 0 base2.obj 1 1 0 0 0 tower2.obj 1 1\n") ==
		Names{ "base.obj", "../tower.obj", "base2.obj", "tower2.obj" });
	CHECK(FindArtReferences("a.obj", "A\r800\rOBJ\r\rTEXTURE old.png\rTEXTURE_LIT old_LIT.png\r") == Names{ "old.png", "old_LIT.png" });
}

TEST_CASE("The base mesh X-Plane draws for a tile", "[mesh-pack]")
{
	const Scratch scratch;
	std::vector<LibraryPackage> packages;
	const auto add = [&](const std::string &name, const PackageSource source, const int priority, const DsfFile *tile)
	{
		LibraryPackage package;
		package.name = name;
		package.path = scratch.path / name;
		package.source = source;
		package.priority = priority;
		packages.push_back(package);
		if (tile)
			WriteTile(package.path / TILE, *tile);
	};
	const DsfFile mesh = MakeMesh(), overlay = MakeOverlay();
	add("X-Plane 12 Demo Areas", PackageSource::GlobalScenery, 0, &mesh);
	add("X-Plane 12 Global Scenery", PackageSource::GlobalScenery, 9, &mesh);
	add("Export", PackageSource::CustomScenery, 1, &mesh);
	add("Airport", PackageSource::CustomScenery, 2, &overlay);
	add("Mesh", PackageSource::CustomScenery, 3, &mesh);
	add("Library", PackageSource::CustomScenery, 4, nullptr);
	add("Default", PackageSource::DefaultScenery, 5, &mesh);

	const auto find = [&](const fs::path &except = {})
	{
		fs::path file;
		std::string error;
		return FindBaseMesh(packages, 47, -123, except, file, &error) ? VFS::ToUtf8(GetTilePack(file).filename()) : error;
	};
	CHECK(find() == "Export");
	CHECK(find(scratch.path / "Export") == "Mesh");
	packages[2].enabledInSim = packages[4].enabledInSim = false;
	CHECK(find() == "X-Plane 12 Global Scenery");	// Not the demo areas' part of it
	packages[1].enabledInSim = false;
	CHECK(find() == "X-Plane 12 Demo Areas");
	packages[0].enabledInSim = false;
	CHECK(find() == "No scenery pack has terrain for the tile +47-123");

	// Not the next one down: that would be other terrain than X-Plane's
	packages[1].enabledInSim = packages[4].enabledInSim = true;
	WriteText(scratch.path / "Mesh" / TILE, "damaged");
	CHECK(find().find("can't be read") != std::string::npos);

	CHECK(GetTilePack("Packs/A/earth NAV data/+40-130/+47-123.dsf") == fs::path("Packs/A"));
	CHECK(GetTilePack("Packs/A/Backup/+40-130/+47-123.dsf").empty());
	CHECK(GetTilePack("+47-123.dsf").empty());
}

TEST_CASE("A mesh pack is listed below the airports and above the terrain it replaces", "[mesh-pack]")
{
	const Scratch scratch;
	const fs::path custom = scratch.path / "Custom Scenery", ini = custom / "scenery_packs.ini";
	WriteTile(custom / "New Mesh" / TILE, MakeMesh());
	WriteTile(custom / "Airport" / TILE, MakeOverlay());
	WriteTile(custom / "zOrtho" / TILE, MakeMesh());
	WriteTile(custom / "Other Tile" / OTHER, MakeMesh());
	WriteTile(scratch.path / "Global Scenery/Global Airports" / TILE, MakeOverlay());
	std::string error;
	MeshPackListing listing;
	const auto clash = [](const MeshPackListing::Clash &found) { return found.pack + found.tile; };
	fs::path folder = custom / "New Mesh";
	size_t read = 0;	// Tiles read ahead: the ones the pack's place depends on, no others
	const auto registered = [&](const std::string &text)
	{
		WriteText(ini, text);
		INFO(error);
		const TileKinds kinds = ReadTileKinds(scratch.path, folder);	// Changes nothing
		CHECK(ReadText(ini) == text);
		read = kinds.size();
		REQUIRE(RegisterMeshPack(scratch.path, folder, &error, &listing));
		const std::string list = ReadText(ini);
		const MeshPackListing alone = listing;

		// The same with the tiles read ahead
		WriteText(ini, text);
		REQUIRE(RegisterMeshPack(scratch.path, folder, &error, &listing, kinds));
		CHECK(ReadText(ini) == list);
		CHECK(listing.added == alone.added);
		CHECK(listing.enabled == alone.enabled);
		CHECK(clash(listing.hides) == clash(alone.hides));
		CHECK(clash(listing.hiddenBy) == clash(alone.hiddenBy));
		return list;
	};
	const std::string head = "I\n1000 Version\nSCENERY\n\n", mine = "SCENERY_PACK Custom Scenery/New Mesh/\n";
	const std::string airports = "SCENERY_PACK Custom Scenery/Airport/\nSCENERY_PACK *GLOBAL_AIRPORTS*\nSCENERY_PACK Custom Scenery/Other Tile/\n";
	const std::string ortho = "SCENERY_PACK Custom Scenery/zOrtho/\n", off = "SCENERY_PACK_DISABLED Custom Scenery/zOrtho/\n";

	CHECK(registered(head + airports + ortho) == head + airports + mine + ortho);
	CHECK(listing.added);
	CHECK(clash(listing.hides) == "");
	CHECK(clash(listing.hiddenBy) == "");
	CHECK(registered(head + ortho + airports) == head + mine + ortho + airports);			// The terrain replaced hid the airport before
	CHECK(listing.added);
	CHECK(clash(listing.hides) == "Airport+47-123");
	CHECK(registered(head + airports + off) == head + airports + mine + off);
	CHECK(registered(head + off + airports) == head + off + airports + mine);				// Switched off, at the top where X-Plane puts new packs
	CHECK(read == 2);			// The airport's and Global Airports', not the one switched off
	CHECK(registered(head + off + airports + ortho) == head + off + airports + mine + ortho);
	folder = custom / "New Mesh" / "";
	CHECK(registered(head + airports + ortho) == head + airports + mine + ortho);
	CHECK(registered(head + airports + mine + ortho) == head + airports + mine + ortho);
	CHECK_FALSE(listing.added);
	CHECK(listing.enabled);
	CHECK(clash(listing.hides) == "");
	CHECK(clash(listing.hiddenBy) == "");
	CHECK(registered(head + airports + ortho + mine) == head + airports + ortho + mine);
	CHECK(clash(listing.hiddenBy) == "zOrtho+47-123");		// X-Plane draws that one
	CHECK(registered(head + airports + off + mine) == head + airports + off + mine);
	CHECK(clash(listing.hiddenBy) == "");
	CHECK(registered(head + airports) == head + airports + mine);
	CHECK(registered(head) == head + mine);
	const std::string mark = "\xEF\xBB\xBF";		// A byte order mark, as Notepad can write it
	CHECK(registered(mark + head + airports + ortho) == mark + head + airports + mine + ortho);
	CHECK(registered(mark + head) == mark + head + mine);
	CHECK(registered(head + airports.substr(0, airports.size() - 1)) == head + airports + mine);
	const std::string unknown = "SCENERY_PACKS Custom Scenery/zOrtho/\n# SCENERY_PACK Custom Scenery/zOrtho/\n\n";		// No pack's line: it stays as it is
	CHECK(registered(head + unknown + airports + unknown + ortho) == head + unknown + airports + unknown + mine + ortho);
	CHECK(registered(head + airports + unknown) == head + airports + mine + unknown);
	CHECK(registered("I\r1000 Version\rSCENERY\r\rSCENERY_PACK Custom Scenery/zOrtho/\r") == "I\r1000 Version\rSCENERY\r\r\n" + mine + "SCENERY_PACK Custom Scenery/zOrtho/\r");
	CHECK(registered(head + mine + airports + ortho) == head + mine + airports + ortho);	// Where the user put it
	CHECK_FALSE(listing.added);
	CHECK(clash(listing.hides) == "Airport+47-123");
	CHECK(clash(listing.hiddenBy) == "");
	const std::string switchedOff = "SCENERY_PACK_DISABLED Custom Scenery/New Mesh/\n";
	CHECK(registered(head + switchedOff + airports + ortho) == head + switchedOff + airports + ortho);
	CHECK_FALSE(listing.enabled);
	CHECK(clash(listing.hides) == "");
	CHECK(read == 0);

	// The folder typed in other letters, where the disk takes them: X-Plane lists its packs as the disk spells them, and
	// would list the pack again, above the airports, if its line said anything else
	std::string typed = VFS::ToUtf8(custom / "New Mesh");
	std::ranges::transform(typed, typed.begin(), [](const char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
	if (fs::exists(VFS::FromUtf8(typed)))
	{
		folder = VFS::FromUtf8(typed);
		CHECK(registered(head + airports + ortho) == head + airports + mine + ortho);
		CHECK(listing.added);
		CHECK(registered(head + airports + mine + ortho) == head + airports + mine + ortho);
		CHECK_FALSE(listing.added);
		folder = custom / "New Mesh";
	}

	// A pack with two tiles: the clash names the one it is about
	WriteTile(custom / "New Mesh" / OTHER, MakeMesh());
	CHECK(registered(head + airports + mine + ortho) == head + airports + mine + ortho);
	CHECK(clash(listing.hiddenBy) == "Other Tile+51+000");

	// The same with that tile and its folder spelled another way
	fs::rename(custom / "New Mesh" / OTHER, (custom / "New Mesh" / OTHER).replace_extension(".DSF"));
	fs::rename(custom / "New Mesh/Earth nav data", custom / "New Mesh/earth NAV data");
	CHECK(registered(head + airports + mine + ortho) == head + airports + mine + ortho);
	CHECK(clash(listing.hiddenBy) == "Other Tile+51+000");
	fs::rename(custom / "New Mesh/earth NAV data", custom / "New Mesh/Earth nav data");
	fs::remove((custom / "New Mesh" / OTHER).replace_extension(".DSF"));

	std::string windows = head + airports + ortho, expected = head + airports + mine + ortho;
	for (std::string *text : { &windows, &expected })
	{
		for (size_t at = 0; (at = text->find('\n', at)) != std::string::npos; at += 2)
			text->replace(at, 1, "\r\n");
	}
	CHECK(registered(windows) == expected);

	// What was read ahead isn't read again: here the ortho pack's tile is said to be an overlay
	WriteText(ini, head + airports + ortho);
	TileKinds kinds = ReadTileKinds(scratch.path, custom / "New Mesh");
	REQUIRE(kinds.size() == 3);
	CHECK(kinds.at(custom / "Airport" / TILE) == true);
	CHECK(kinds.at(custom / "zOrtho" / TILE) == false);
	kinds.at(custom / "zOrtho" / TILE) = true;
	REQUIRE(RegisterMeshPack(scratch.path, custom / "New Mesh", &error, &listing, kinds));
	CHECK(ReadText(ini) == head + airports + ortho + mine);

	fs::remove(ini);
	CHECK(ReadTileKinds(scratch.path, custom / "New Mesh").empty());
	CHECK_FALSE(RegisterMeshPack(scratch.path, custom / "New Mesh", &error));

	// The project's own packs still go to the top
	WriteText(ini, head + airports);
	REQUIRE(RegisterSceneryPack(scratch.path, custom / "New Mesh", &error));
	CHECK(ReadText(ini) == head + mine + airports);
}

namespace
{
	/** @brief Every folder of a "Custom Scenery" as X-Plane's packs, in the order given, and the Global Scenery below them. */
	std::vector<LibraryPackage> MakePackages(const fs::path &root, const std::vector<std::string> &custom)
	{
		std::vector<LibraryPackage> packages;
		for (const std::string &name : custom)
		{
			LibraryPackage &package = packages.emplace_back();
			package.name = name;
			package.path = root / name;
			package.priority = static_cast<int>(packages.size());
		}
		return packages;
	}

	/** @brief Ground raised by so many meters over all of MakeMesh()'s first square and beyond. */
	TerrainHeightStack MakeRaise(const double meters)
	{
		TerrainHeights heights;
		TerrainFill fill;
		fill.meters = meters;
		REQUIRE(FillTerrainHeights(heights, { { 47.45, -122.55 }, { 47.45, -122.45 }, { 47.65, -122.45 }, { 47.65, -122.55 } }, fill) == TerrainFillResult::Done);
		TerrainHeightStack stack;
		stack.Add(std::move(heights));
		return stack;
	}

	/** @brief Height of a tile's first corner, which the edits above reach, and of one they don't. */
	std::pair<double, double> GetHeights(const fs::path &file)
	{
		const DsfFile tile = LoadWhole(file);
		return { tile.terrainPatches.at(0).points.at(2), tile.terrainPatches.at(1).points.at(5 + 2) };
	}
}

TEST_CASE("A project's edits are written into a copy of the tile X-Plane draws", "[mesh-pack][terrain]")
{
	const Scratch scratch;
	MakeSourcePack(scratch.path);
	const fs::path pack = scratch.path / "My Mesh";
	const std::vector<LibraryPackage> packages = MakePackages(scratch.path, { "My Mesh", "Ortho Mesh" });
	MeshPackOptions options = WithLibrary();
	options.project = "project-a";
	MeshPackReport report;
	std::string error;
	REQUIRE(ExportEditedTile(packages, 47, -123, MakeRaise(10.0), pack, options, report, &error));

	CHECK(report.source == scratch.path / "Ortho Mesh" / TILE);
	CHECK(report.tile == pack / TILE);
	CHECK_FALSE(report.replaced);
	CHECK(report.heights.corners == 2);			// The first square's western side
	CHECK(std::abs(report.heights.highestChange - 10.0) < 0.01);
	CHECK(report.art == 5);
	CHECK(std::abs(GetHeights(pack / TILE).first - 130.0) < 0.01);
	CHECK(GetHeights(pack / TILE).second == 120.0);
	const DsfFile written = LoadWhole(pack / TILE);
	CHECK(GetTerrainProject(written) == "project-a");
	CHECK(written.objects.size() == 1);
	CHECK(GetTerrainProject(LoadWhole(report.source)).empty());

	SECTION("Exported again, it replaces its own tile and starts from the original one, not from its own")
	{
		REQUIRE(ExportEditedTile(packages, 47, -123, MakeRaise(25.0), pack, options, report, &error));
		CHECK(report.replaced);
		CHECK(report.source == scratch.path / "Ortho Mesh" / TILE);
		CHECK(report.written == std::vector<fs::path>{ pack / TILE });
		CHECK(std::abs(GetHeights(pack / TILE).first - 145.0) < 0.01);

		// The same once more leaves the file alone
		const std::string before = ReadText(pack / TILE);
		REQUIRE(ExportEditedTile(packages, 47, -123, MakeRaise(25.0), pack, options, report, &error));
		CHECK_FALSE(report.replaced);
		CHECK(report.written.empty());
		CHECK(ReadText(pack / TILE) == before);
	}
	SECTION("Into another folder: the tile exported before is still not the source")
	{
		REQUIRE(ExportEditedTile(packages, 47, -123, MakeRaise(10.0), scratch.path / "Second", options, report, &error));
		CHECK(report.source == scratch.path / "Ortho Mesh" / TILE);
		CHECK(std::abs(GetHeights(scratch.path / "Second" / TILE).first - 130.0) < 0.01);
	}
	SECTION("Another project doesn't replace it")
	{
		const std::string before = ReadText(pack / TILE);
		options.project = "project-b";
		CHECK_FALSE(ExportEditedTile(packages, 47, -123, MakeRaise(5.0), pack, options, report, &error));
		CHECK(error.find("other contents") != std::string::npos);
		CHECK(ReadText(pack / TILE) == before);
		CHECK(report.written.empty());
	}
	SECTION("Another project builds on it, and the first one passes over both")
	{
		MeshPackOptions other = WithLibrary();
		other.project = "project-b";
		const fs::path second = scratch.path / "Second Mesh";
		const std::vector<LibraryPackage> both = MakePackages(scratch.path, { "Second Mesh", "My Mesh", "Ortho Mesh" });
		REQUIRE(ExportEditedTile(both, 47, -123, MakeRaise(5.0), second, other, report, &error));
		CHECK(report.source == pack / TILE);
		CHECK(std::abs(GetHeights(second / TILE).first - 135.0) < 0.01);
		CHECK(HasTerrainOfProject(LoadWhole(second / TILE), "project-a"));
		CHECK(GetTerrainProject(LoadWhole(second / TILE)) == "project-b");

		REQUIRE(ExportEditedTile(both, 47, -123, MakeRaise(20.0), pack, options, report, &error));
		CHECK(report.source == scratch.path / "Ortho Mesh" / TILE);
		CHECK(std::abs(GetHeights(pack / TILE).first - 140.0) < 0.01);
		CHECK_FALSE(ExportEditedTile(both, 47, -123, MakeRaise(20.0), second, options, report, &error));	// The other project's
	}
	SECTION("Without the project's id nothing is replaced, not even its own tile")
	{
		CHECK_FALSE(ExportMeshPack(MakeMesh(90.0), scratch.path / "Ortho Mesh" / TILE, pack, WithLibrary(), report, &error));
		CHECK(error.find("other contents") != std::string::npos);
		options.project.clear();
		CHECK_FALSE(ExportEditedTile(packages, 47, -123, MakeRaise(5.0), scratch.path / "Nameless", options, report, &error));
		CHECK_FALSE(fs::exists(scratch.path / "Nameless"));
	}
	SECTION("Changed by another program since, it is left alone, properties and all")
	{
		DsfFile changed = LoadWhole(pack / TILE);
		changed.terrainPatches[1].points[2] += 3.0;
		WriteTile(pack / TILE, changed);
		const std::string before = ReadText(pack / TILE);
		CHECK_FALSE(ExportEditedTile(packages, 47, -123, MakeRaise(25.0), pack, options, report, &error));
		CHECK(error.find("was changed by another program") != std::string::npos);
		CHECK(ReadText(pack / TILE) == before);
		CHECK(report.written.empty());

		// Written again as it is: the very same file, which is the project's
		fs::remove(pack / TILE);
		REQUIRE(ExportEditedTile(packages, 47, -123, MakeRaise(10.0), pack, options, report, &error));
		WriteTile(pack / TILE, LoadWhole(pack / TILE));
		CHECK(ExportEditedTile(packages, 47, -123, MakeRaise(25.0), pack, options, report, &error));
	}
	SECTION("Its copy without a project is nobody's: never replaced, but still known to have the edits")
	{
		const fs::path copy = scratch.path / "Copy";
		REQUIRE(ExportMeshPack(pack / TILE, copy, WithLibrary(), report, &error));
		CHECK(HasTerrainOfProject(LoadWhole(copy / TILE), "project-a"));
		const std::string before = ReadText(copy / TILE);
		CHECK_FALSE(ExportEditedTile(packages, 47, -123, MakeRaise(25.0), copy, options, report, &error));
		CHECK(ReadText(copy / TILE) == before);
	}
	SECTION("The pack's tiles of the project are found, to be written without edits that are gone")
	{
		using Tiles = std::vector<std::pair<int, int>>;
		CHECK(FindExportedTiles(pack, "project-a") == Tiles{ { 47, -123 } });
		CHECK(FindExportedTiles(pack, "project-b").empty());
		CHECK(FindExportedTiles(pack, "").empty());
		CHECK(FindExportedTiles(scratch.path / "Nowhere", "project-a").empty());
		WriteText(pack / "Earth nav data/+40-130/+47-122.dsf", "not a tile");
		WriteText(pack / "Earth nav data/+40-130/notes.txt", "sedx/project");
		fs::copy_file(pack / TILE, pack / "Earth nav data/+40-130/+46-123.dsf");
		CHECK(FindExportedTiles(pack, "project-a") == Tiles{ { 46, -123 }, { 47, -123 } });

		REQUIRE(ExportEditedTile(packages, 47, -123, TerrainHeightStack(), pack, options, report, &error));
		CHECK(report.replaced);
		CHECK(report.heights.corners == 0);
		CHECK(GetHeights(pack / TILE) == std::pair(120.0, 120.0));
		CHECK(GetTerrainProject(LoadWhole(pack / TILE)) == "project-a");
	}
	SECTION("Without terrain other than its own there is nothing to edit")
	{
		CHECK_FALSE(ExportEditedTile(MakePackages(scratch.path, { "My Mesh" }), 47, -123, MakeRaise(5.0), scratch.path / "Third", options, report, &error));
		CHECK(error.find("No scenery pack has terrain") != std::string::npos);
		CHECK(report.missing);
		CHECK_FALSE(fs::exists(scratch.path / "Third"));

		// One that can't be read is another matter
		WriteText(scratch.path / "Broken Mesh" / TILE, "not a tile");
		CHECK_FALSE(ExportEditedTile(MakePackages(scratch.path, { "Broken Mesh", "Ortho Mesh" }), 47, -123, MakeRaise(5.0), scratch.path / "Third", options, report, &error));
		CHECK_FALSE(report.missing);
	}
	SECTION("Cancelled, the old tile stays")
	{
		const std::string before = ReadText(pack / TILE);
		const std::atomic<bool> cancel = true;
		options.cancel = &cancel;
		CHECK_FALSE(ExportEditedTile(packages, 47, -123, MakeRaise(25.0), pack, options, report, &error));
		CHECK(ReadText(pack / TILE) == before);
	}
}

TEST_CASE("Two exported tiles meet where one of them has the water's edge", "[mesh-pack][terrain]")
{
	const Scratch scratch;
	const fs::path source = scratch.path / "Coast Mesh", pack = scratch.path / "My Mesh";
	constexpr const char *EAST = "Earth nav data/+40-130/+47-122.dsf";
	DsfFile west = MakeMesh(), east = MakeMesh();
	const auto square = [](DsfFile &tile, const size_t patch, const double lon, const double height)
	{
		std::vector<double> &points = tile.terrainPatches[patch].points;
		points.clear();
		for (const auto &[x, y] : { std::pair{ 0.0, 0.0 }, { 0.125, 0.0 }, { 0.125, 0.125 }, { 0.0, 0.125 } })
			points.insert(points.end(), { lon + x, 47.5 + y, height, 0.0, 0.0 });
	};
	// Water up to the border in the west, land on both sides of it north of that ...
	square(west, 0, -122.125, 5.0);
	west.terrainPatches[0].definition = 0;
	square(west, 1, -122.125, 5.0);
	for (size_t corner = 0; corner < 4; ++corner)
		west.terrainPatches[1].points[corner * 5 + 1] += 0.125;
	// ... and nothing but land in the east
	for (auto &[key, value] : east.properties)
		value = key == "sim/west" ? "-122" : key == "sim/east" ? "-121" : value;
	east.west = -122.0;
	east.east = -121.0;
	east.objects.clear();
	square(east, 0, -122.0, 5.0);
	square(east, 1, -122.0, 5.0);
	for (size_t corner = 0; corner < 4; ++corner)
		east.terrainPatches[1].points[corner * 5 + 1] += 0.125;
	east.terrainPatches[0].definition = east.terrainPatches[1].definition = 2;
	west.terrainPatches[1].definition = 2;
	WriteTile(source / TILE, west);
	WriteTile(source / EAST, east);

	TerrainHeights heights;
	REQUIRE(FillTerrainHeights(heights, { { 47.45, -122.05 }, { 47.45, -121.95 }, { 47.8, -121.95 }, { 47.8, -122.05 } }, { TerrainFill::Mode::Raise, 40.0, 0.0 }) == TerrainFillResult::Done);
	TerrainHeightStack stack;
	stack.Add(heights);
	REQUIRE(stack.GetTiles() == std::vector<std::pair<int, int>>{ { 47, -123 }, { 47, -122 } });
	MeshPackOptions options = WithLibrary();
	options.project = "project-a";
	MeshPackReport report;
	std::string error;
	const std::vector<LibraryPackage> packages = MakePackages(scratch.path, { "My Mesh", "Coast Mesh" });
	const auto heightsAtBorder = [&](const char *file)
	{
		std::map<long, std::set<long>> found;		// By latitude, thousandths of a degree; millimeters
		const DsfFile tile = LoadWhole(pack / file);
		for (const DsfTerrainPatch &patch : tile.terrainPatches)
			for (uint32_t i = 0; i < patch.GetPointCount(); ++i)
				if (std::abs(patch.GetPoint(i)[0] + 122.0) < 1e-4)
					found[std::lround(patch.GetPoint(i)[1] * 1000.0)].insert(std::lround(patch.GetPoint(i)[2] * 100.0));
		return found;
	};
	const std::map<long, std::set<long>> expected = { { 47500, { 500 } }, { 47625, { 500 } }, { 47750, { 4500 } } };
	REQUIRE(ExportEditedTile(packages, 47, -123, stack, pack, options, report, &error));
	CHECK(heightsAtBorder(TILE) == expected);
	REQUIRE(ExportEditedTile(packages, 47, -122, stack, pack, options, report, &error));
	CHECK(heightsAtBorder(EAST) == expected);
	CHECK(report.heights.shoreCorners == 2);

	// The neighbor's file is damaged: writing this tile might leave a gap
	fs::resize_file(source / TILE, fs::file_size(source / TILE) / 2);
	CHECK_FALSE(ExportEditedTile(packages, 47, -122, stack, scratch.path / "Other", options, report, &error));
	CHECK_FALSE(report.missing);
	// Not there at all: open sea
	fs::remove(source / TILE);
	CHECK(ExportEditedTile(packages, 47, -122, stack, scratch.path / "Other", options, report, &error));
}

// -------------------------------------------------------
