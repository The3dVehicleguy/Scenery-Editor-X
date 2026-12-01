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
 * SignKitExportTests.cpp
 * -------------------------------------------------------
 * Created: 30/11/2026
 * -------------------------------------------------------
 *
 * Signs drawn with sign kits in a scenery pack export (issue #116 part 4, scenery_pack.h): no apt.dat row, one
 * generated OBJ per distinct sign under objects/signs/<kit id>, the kit's textures and supports copied beside it, DSF
 * placements filtered to the airport; X-Plane's own signs (with a warning) for apt.dat-only exports and for kits that
 * can't show a sign. The kit is a made-up one the tests write (no kit art in the repository). With SEDX_AEP_SIGN_KIT
 * naming a converted AEP kit folder (never committed), a few AEP signs are exported into a temp folder too
 * ([sign-kit-aep]; SEDX_SIGN_KIT_EXPORT_DUMP=<folder> exports them there instead and keeps the pack).
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/project/project_io.h>
#include <SceneryEditorX/project/scenery_pack.h>
#include <SceneryEditorX/xplane/xp_apt.h>
#include <SceneryEditorX/xplane/xp_apt_geometry.h>
#include <SceneryEditorX/xplane/xp_dsf.h>
#include <SceneryEditorX/xplane/xp_obj8.h>
#include <SceneryEditorX/xplane/xp_obj8_writer.h>
#include <SceneryEditorX/xplane/xp_sign.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace SceneryEditorX;
using namespace SceneryEditorX::ProjectFile;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

// -------------------------------------------------------

namespace
{
	struct Scratch
	{
		fs::path path;

		Scratch()
		{
			path = fs::temp_directory_path() / ("sedx_kit_export_" + MakeItemId());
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
		std::ifstream in(path, std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		return text.str();
	}

	/*
	 * A made-up kit (none of it AEP's): sizes 1 ("S", 1 cm units) and 2 ("W", 2 cm); yellow and location runs from one
	 * glyph table with a kit glyph "logo"; no red; 4 / 1 unit fillers; an 8 + 1 unit frame with end caps; posts at most
	 * 40 units apart. Every piece names sign.png / sign_LIT.png at the kit's root (only sign.dds is there: X-Plane
	 * loads the .dds of a .png name), posts name post.png.
	 */
	const char *const kExportKit = R"({
		"format": 1, "id": "test-kit", "name": "Export test kit", "kind": "modular",
		"sizes": { "1": { "folder": "S", "unit": 0.01 }, "2": { "folder": "W", "unit": 0.02 } },
		"shorterFace": "end",
		"fillers": { "gaps": [["Gap_4.obj", 4], ["Gap_1.obj", 1]] },
		"blank": { "folder": "", "fillers": "gaps" },
		"glyphs": { "plain": { "A": ["A.obj", 10], "B": ["B.obj", 12], "logo": ["Logo.obj", 30] } },
		"colors": {
			"yellow": { "folder": "Y", "glyphs": "plain", "fillers": "gaps", "startPad": 3, "endPad": 2, "gapBefore": 1,
				"gapAfter": 2 },
			"location": { "folder": "L", "glyphs": "plain", "fillers": "gaps", "startCap": ["Open.obj", 2],
				"endCap": ["Close.obj", 2], "innerPad": 1 }
		},
		"spacing": { "defaultGap": 3 },
		"frame": { "pieces": [["Rail_8.obj", 8], ["Rail_1.obj", 1]], "end": "Cap.obj" },
		"support": { "piece": "Post.obj", "spacing": 40, "inset": 5, "minCount": 2 },
		"pads": { "1": "lib/pad.obj" }
	})";

	/* @brief "../" per folder the piece is in: the way back to the kit folder. */
	std::string UpTo(const std::string &file)
	{
		std::string up;
		for (const char c : file)
		{
			if (c == '/')
				up += "../";
		}
		return up;
	}

	/* @brief One 0.1 x 0.2 m panel facing +z. */
	std::string Panel()
	{
		return "VT 0 0 0.05 0 0 1 0 0\nVT 0.1 0 0.05 0 0 1 1 0\nVT 0.1 0.2 0.05 0 0 1 1 1\nVT 0 0.2 0.05 0 0 1 0 1\n"
			"IDX 0\nIDX 1\nIDX 2\nIDX 0\nIDX 2\nIDX 3\n";
	}

	std::string KitPiece(const std::string &file)
	{
		const std::string up = UpTo(file);
		if (file.ends_with("/Post.obj"))
			return "I\n800\nOBJ\n\nTEXTURE " + up + "post.png\nPOINT_COUNTS 4 0 0 6\n" + Panel() + "TRIS 0 6\n";
		return "I\n800\nOBJ\n\nTEXTURE " + up + "sign.png\nTEXTURE_LIT " + up + "sign_LIT.png\nPOINT_COUNTS 4 0 0 6\n" +
			Panel() + "TRIS 0 6\n";
	}

	/* @brief Writes the kit, its pieces and textures (and a texture nothing names) into the folder. */
	void WriteExportKit(const fs::path &folder)
	{
		WriteText(folder / "signkit.json", kExportKit);
		for (const std::string size : { "S", "W" })
		{
			for (const std::string colour : { "Y", "L" })
			{
				for (const std::string piece : { "A", "B", "Logo", "Gap_1", "Gap_4", "Open", "Close" })
				{
					const std::string file = size + "/" + colour + "/" + piece + ".obj";
					WriteText(folder / file, KitPiece(file));
				}
			}
			for (const std::string piece : { "Gap_1", "Gap_4", "Rail_1", "Rail_8", "Cap", "Post" })
			{
				const std::string file = size + "/" + piece + ".obj";
				WriteText(folder / file, KitPiece(file));
			}
		}
		WriteText(folder / "sign.dds", "dds");
		WriteText(folder / "sign_LIT.png", "png");
		WriteText(folder / "post.png", "png");
		WriteText(folder / "unused.png", "png");
	}

	/* @brief KTST near Seattle, without a starter layout. */
	SceneryProject MakeSignProject(const fs::path &location)
	{
		NewAirportProject spec;
		spec.icao = "KTST";
		spec.name = "Test Field";
		spec.country = "USA United States";
		spec.latitude = 47.44898333;
		spec.longitude = -122.30916667;
		spec.elevationFeet = 433.0;
		spec.location = location;
		spec.starterLayout = false;
		return MakeAirportProject(spec);
	}

	XPlane::AptSign Sign(const double latitude, const double longitude, const float heading, const int size,
		const std::string &text, const std::string &kit = std::string(),
		const XPlane::AptSignKitPadding padding = XPlane::AptSignKitPadding::Default)
	{
		XPlane::AptSign sign;
		sign.latitude = latitude;
		sign.longitude = longitude;
		sign.heading = heading;
		sign.size = size;
		sign.text = text;
		sign.kit = kit;
		sign.kitPadding = padding;
		return sign;
	}

	/*
	 * Signs 0 (X-Plane's), 1 and 2 (same kit sign at two headings: one object), 3 (size 2, padded at its start), 4
	 * (X-Plane's by name), 5 (red: the kit has none), 6 (a kit the project doesn't list), 7 (a kit glyph).
	 */
	void AddSigns(SceneryProject &project)
	{
		project.signKits.push_back({ "test-kit", "Export test kit", "kits/test" });
		std::vector<XPlane::AptSign> &signs = project.airports.front().airport.signs;
		signs.push_back(Sign(47.4490, -122.3090, 45.0f, 2, "{@Y}A"));
		signs.push_back(Sign(47.4491, -122.3091, 90.0f, 1, "{@Y}A{@L}B", "test-kit"));
		signs.push_back(Sign(47.4492, -122.3092, 270.5f, 1, "{@Y}A{@L}B", "test-kit"));
		signs.push_back(Sign(47.4493, -122.3093, 0.0f, 2, "{@Y}B", "test-kit", XPlane::AptSignKitPadding::Start));
		signs.push_back(Sign(47.4494, -122.3094, 10.0f, 2, "{@R}A", "xplane"));
		signs.push_back(Sign(47.4495, -122.3095, 20.0f, 2, "{@R}A", "test-kit"));
		signs.push_back(Sign(47.4496, -122.3096, 30.0f, 2, "{@Y}A", "missing-kit"));
		signs.push_back(Sign(47.4497, -122.3097, 180.0f, 1, "{@Y}{logo}A", "test-kit"));
	}

	uint64_t Fnv1a64(const std::string_view text)
	{
		uint64_t hash = 14695981039346656037ull;
		for (const char c : text)
		{
			hash ^= static_cast<uint8_t>(c);
			hash *= 1099511628211ull;
		}
		return hash;
	}

	/* @brief A kit sign as the export makes it: its file name and its OBJ8 text. */
	struct ExpectedSign
	{
		std::string name;
		std::string obj;
		std::vector<float> supports;	// Metres along the sign
	};

	ExpectedSign Expect(const XPlane::SignKit &kit, const std::string &text, const int size,
		const XPlane::SignKitPadSide padding)
	{
		const XPlane::SignText parsed = XPlane::ParseSignText(text, kit.GetParseOptions());
		REQUIRE(parsed.IsValid());
		XPlane::SignKitLayoutOptions options;
		options.shorterFace = padding;
		const XPlane::SignKitLayout layout = XPlane::LayoutKitSign(kit, parsed, size, options);
		REQUIRE(layout.errors.empty());
		XPlane::SignKitPieceCache cache;
		XPlane::Obj8Data object;
		std::string error;
		REQUIRE(XPlane::BuildKitSignObject(kit, layout, cache, object, &error));
		ExpectedSign expected;
		REQUIRE(XPlane::WriteObj8(object, expected.obj, &error));
		char name[48];
		const std::string hashed = std::string(padding == XPlane::SignKitPadSide::Start ? "start" : "end") + "\n" +
			XPlane::WriteSignText(parsed);
		std::snprintf(name, sizeof(name), "sign-%d-%016llx.obj", size,
			static_cast<unsigned long long>(Fnv1a64(hashed)));
		expected.name = name;
		for (const XPlane::SignKitPlacement &placement : layout.pieces)
		{
			if (placement.part == XPlane::SignKitPart::Support)
				expected.supports.push_back(placement.x);
		}
		return expected;
	}

	/* @brief True when every texture an OBJ names (or its .dds / .png twin) is beside it at that path. */
	bool TexturesResolve(const fs::path &obj, std::string &missing)
	{
		std::istringstream lines(ReadText(obj));
		std::string line;
		while (std::getline(lines, line))
		{
			if (!line.starts_with("TEXTURE"))
				continue;
			std::istringstream tokens(line);
			std::string token, last;
			while (tokens >> token)
				last = token;
			const fs::path path = (obj.parent_path() / last).lexically_normal();
			fs::path twin = path;
			twin.replace_extension(path.extension() == ".png" ? ".dds" : ".png");
			if (!fs::is_regular_file(path) && !fs::is_regular_file(twin))
			{
				missing = VFS::ToUtf8(path);
				return false;
			}
		}
		return true;
	}

	bool AnyWarning(const ExportReport &report, const std::string &a, const std::string &b = std::string())
	{
		return std::ranges::any_of(report.warnings, [&](const std::string &warning)
		{
			return warning.find(a) != std::string::npos && (b.empty() || warning.find(b) != std::string::npos);
		});
	}

	/* @brief Every file an export wrote, with its bytes. */
	std::map<std::string, std::string> Snapshot(const ExportReport &report)
	{
		std::map<std::string, std::string> files;
		for (const fs::path &path : report.written)
			files[VFS::ToGenericUtf8(path)] = ReadText(path);
		return files;
	}
}

// -------------------------------------------------------

TEST_CASE("Kit signs export as generated objects placed in the DSF, not as apt.dat rows", "[pack][export][sign-kit]")
{
	Scratch scratch;
	const fs::path projectFolder = scratch.path / "KTST - Test Field";
	const fs::path kitFolder = projectFolder / "kits" / "test";
	WriteExportKit(kitFolder);
	SceneryProject project = MakeSignProject(scratch.path);
	AddSigns(project);
	const XPlane::SignKitLoadResult loaded = XPlane::LoadSignKit(kitFolder);
	INFO((loaded.errors.empty() ? std::string() : loaded.errors.front()));
	REQUIRE(loaded.kit);
	const XPlane::SignKit &kit = *loaded.kit;

	const fs::path pack = scratch.path / "Exported";
	ExportOptions options;
	ExportReport report;
	std::string error;
	REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
	CHECK(report.kitSigns == 4);
	CHECK(report.kitSignObjects == 3);
	CHECK(report.kitSignsAsXPlaneSigns == 2);

	SECTION("apt.dat keeps X-Plane's signs, byte for byte, and the kit signs that can't be placed")
	{
		XPlane::AptFile expected = BuildAptFile(project);
		std::vector<XPlane::AptSign> &signs = expected.airports.front().signs;
		for (const size_t placed : { 7, 3, 2, 1 })
			signs.erase(signs.begin() + static_cast<std::ptrdiff_t>(placed));
		CHECK(ReadText(pack / "Earth nav data" / "apt.dat") == XPlane::WriteAptDat(expected));
		REQUIRE(signs.size() == 4);
		CHECK(signs[0].text == "{@Y}A");
		CHECK(signs[1].kit == "xplane");
		CHECK(signs[2].text == "{@R}A");
		CHECK(signs[3].kit == "missing-kit");

		// What became of the two that couldn't be placed
		CHECK(AnyWarning(report, "KTST: sign 6 ({@R}A)", "kit 'test-kit' has no red colour"));
		CHECK(AnyWarning(report, "KTST: sign 7 ({@Y}A)", "kit 'missing-kit' isn't one of the project's sign kits"));
		CHECK(AnyWarning(report, "written as X-Plane's own sign"));
	}

	SECTION("One object per distinct sign, the kit's merged object; textures and supports copied beside it")
	{
		const fs::path signs = pack / "objects" / "signs" / "test-kit";
		const ExpectedSign shared = Expect(kit, "{@Y}A{@L}B", 1, XPlane::SignKitPadSide::End);
		const ExpectedSign start = Expect(kit, "{@Y}B", 2, XPlane::SignKitPadSide::Start);
		const ExpectedSign logo = Expect(kit, "{@Y}{logo}A", 1, XPlane::SignKitPadSide::End);
		for (const ExpectedSign *expected : { &shared, &start, &logo })
		{
			INFO(expected->name);
			REQUIRE(fs::is_regular_file(signs / expected->name));
			const std::string written = ReadText(signs / expected->name);
			CHECK(written == expected->obj);
			XPlane::Obj8Data parsed;
			CHECK(XPlane::ParseObj8(written, parsed, &error));
			std::string missing;
			CHECK(TexturesResolve(signs / expected->name, missing));
			INFO(missing);
		}
		size_t generated = 0;
		for (const fs::directory_entry &entry : fs::directory_iterator(signs))
			generated += entry.path().filename().string().starts_with("sign-") ? 1 : 0;
		CHECK(generated == 3);

		// The .dds twin of the named sign.png, the lit texture, the posts and their texture; nothing else
		CHECK(fs::is_regular_file(signs / "sign.dds"));
		CHECK_FALSE(fs::exists(signs / "sign.png"));
		CHECK(fs::is_regular_file(signs / "sign_LIT.png"));
		CHECK(fs::is_regular_file(signs / "S" / "Post.obj"));
		CHECK(fs::is_regular_file(signs / "W" / "Post.obj"));
		CHECK(ReadText(signs / "S" / "Post.obj") == ReadText(kitFolder / "S" / "Post.obj"));
		CHECK(fs::is_regular_file(signs / "post.png"));
		CHECK_FALSE(fs::exists(signs / "unused.png"));
		CHECK_FALSE(fs::exists(signs / "S" / "Y"));
		CHECK_FALSE(fs::exists(signs / "signkit.json"));
		CHECK(report.kitFiles == 5);
		std::string missing;
		CHECK(TexturesResolve(signs / "S" / "Post.obj", missing));
		INFO(missing);
	}

	SECTION("The DSF places each sign's object and its supports, filtered to the airport")
	{
		XPlane::DsfFile dsf;
		REQUIRE(XPlane::LoadDsf(pack / "Earth nav data" / "+40-130" / "+47-123.dsf", dsf, &error));
		CHECK(dsf.GetProperty("sim/filter/aptid") == "KTST");
		const ExpectedSign shared = Expect(kit, "{@Y}A{@L}B", 1, XPlane::SignKitPadSide::End);
		const ExpectedSign start = Expect(kit, "{@Y}B", 2, XPlane::SignKitPadSide::Start);
		const ExpectedSign logo = Expect(kit, "{@Y}{logo}A", 1, XPlane::SignKitPadSide::End);
		REQUIRE(shared.supports.size() >= 2);
		const size_t supports = 2 * shared.supports.size() + start.supports.size() + logo.supports.size();
		CHECK(report.kitSignSupports == supports);
		CHECK(dsf.objects.size() == 4 + supports);
		CHECK(report.objects == 4 + supports);

		const auto placements = [&dsf](const std::string &path)
		{
			std::vector<XPlane::DsfObjectPlacement> found;
			for (const XPlane::DsfObjectPlacement &object : dsf.objects)
			{
				if (dsf.objectDefinitions[object.definition] == path)
					found.push_back(object);
			}
			return found;
		};
		for (const XPlane::DsfObjectPlacement &object : dsf.objects)
			CHECK(object.filter == 0);

		// Signs 1 and 2 share their object
		const std::vector<XPlane::DsfObjectPlacement> pair = placements("objects/signs/test-kit/" + shared.name);
		REQUIRE(pair.size() == 2);
		CHECK(pair[0].latitude == Approx(47.4491).margin(1e-7));
		CHECK(pair[0].longitude == Approx(-122.3091).margin(1e-7));
		CHECK(pair[0].heading == Approx(90.0).margin(0.01));
		CHECK(pair[1].latitude == Approx(47.4492).margin(1e-7));
		CHECK(pair[1].heading == Approx(270.5).margin(0.01));
		REQUIRE(placements("objects/signs/test-kit/" + start.name).size() == 1);
		REQUIRE(placements("objects/signs/test-kit/" + logo.name).size() == 1);
		CHECK(placements("objects/signs/test-kit/" + logo.name)[0].heading == Approx(180.0).margin(0.01));

		// Supports at their offsets along the sign's +x turned by its heading: south of a sign facing east (90),
		// east of one facing north (0)
		const XPlane::GeoProjection around(47.4491, -122.3091);
		const std::vector<XPlane::DsfObjectPlacement> small = placements("objects/signs/test-kit/S/Post.obj");
		REQUIRE(small.size() == 2 * shared.supports.size() + logo.supports.size());
		for (const float x : shared.supports)
		{
			const double latitude = 47.4491 - static_cast<double>(x) / around.GetMetersPerDegreeLatitude();
			const bool found = std::ranges::any_of(small, [&](const XPlane::DsfObjectPlacement &post)
			{
				return std::abs(post.latitude - latitude) < 1e-7 && std::abs(post.longitude + 122.3091) < 1e-7 &&
					std::abs(post.heading - 90.0) < 0.01;
			});
			INFO("support at " << x << " m");
			CHECK(found);
		}
		const XPlane::GeoProjection north(47.4493, -122.3093);
		const std::vector<XPlane::DsfObjectPlacement> wide = placements("objects/signs/test-kit/W/Post.obj");
		REQUIRE(wide.size() == start.supports.size());
		for (const float x : start.supports)
		{
			const double longitude = -122.3093 + static_cast<double>(x) / north.GetMetersPerDegreeLongitude();
			const bool found = std::ranges::any_of(wide, [&](const XPlane::DsfObjectPlacement &post)
			{
				return std::abs(post.longitude - longitude) < 1e-7 && std::abs(post.latitude - 47.4493) < 1e-7 &&
					std::abs(post.heading) < 0.01;
			});
			INFO("support at " << x << " m");
			CHECK(found);
		}
	}

	SECTION("Exporting again writes the same bytes; generated objects no sign uses are reported, then removed")
	{
		const std::map<std::string, std::string> first = Snapshot(report);
		ExportReport again;
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, again, &error));
		CHECK(Snapshot(again) == first);
		CHECK(again.warnings == report.warnings);

		// A sign object an earlier export made (and a file of the user's that isn't one)
		const fs::path signs = pack / "objects" / "signs" / "test-kit";
		WriteText(signs / "sign-1-0123456789abcdef.obj", "I\n800\nOBJ\n");
		WriteText(signs / "notes.obj", "I\n800\nOBJ\n");
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, again, &error));
		CHECK(AnyWarning(again, "objects/signs/test-kit: 1 sign object is left from an earlier export"));
		CHECK(fs::exists(signs / "sign-1-0123456789abcdef.obj"));
		CHECK(again.removed.empty());

		options.removeStaleTiles = true;
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, again, &error));
		REQUIRE(again.removed.size() == 1);
		CHECK(again.removed.front().filename() == "sign-1-0123456789abcdef.obj");
		CHECK_FALSE(fs::exists(signs / "sign-1-0123456789abcdef.obj"));
		CHECK(fs::exists(signs / "notes.obj"));
		CHECK(Snapshot(again) == first);

		// Without the DSF tiles nothing there is touched (the old tiles still place them)
		WriteText(signs / "sign-2-fedcba9876543210.obj", "I\n800\nOBJ\n");
		options.dsf = false;
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, again, &error));
		CHECK(fs::exists(signs / "sign-2-fedcba9876543210.obj"));
	}

	SECTION("Exported into the project's own folder, the kit kept there is read in place")
	{
		ExportReport own;
		REQUIRE(ExportSceneryPack(project, projectFolder, projectFolder, options, own, &error));
		CHECK(own.kitSigns == 4);
		CHECK(fs::is_regular_file(projectFolder / "objects" / "signs" / "test-kit" / "sign.dds"));
		CHECK(fs::is_regular_file(kitFolder / "sign.dds"));
	}
}

TEST_CASE("Kit signs of several airports leave out the right apt.dat rows", "[pack][export][sign-kit]")
{
	// The apt.dat filter pairs BuildAptFile's airports with the planned kit signs by position: a hidden airport ahead
	// of them and an airport without kit signs between them must not shift which rows are left out
	Scratch scratch;
	const fs::path projectFolder = scratch.path / "KTST - Test Field";
	WriteExportKit(projectFolder / "kits" / "test");
	SceneryProject project = MakeSignProject(scratch.path);
	project.signKits.push_back({ "test-kit", "Export test kit", "kits/test" });

	ProjectAirport hidden = project.airports.front();
	hidden.airport.id = "KHID";
	hidden.airport.signs = { Sign(47.4490, -122.3090, 0.0f, 2, "{@Y}B", "test-kit") };
	ProjectAirport plain = project.airports.front();
	plain.airport.id = "KXPL";
	plain.airport.signs = { Sign(47.4491, -122.3091, 0.0f, 2, "{@Y}A"), Sign(47.4492, -122.3092, 0.0f, 2, "{@R}B") };
	project.airports.front().airport.signs = {
		Sign(47.4493, -122.3093, 0.0f, 2, "{@Y}A"),
		Sign(47.4494, -122.3094, 0.0f, 2, "{@Y}B", "test-kit"),
		Sign(47.4495, -122.3095, 0.0f, 2, "{@R}A", "xplane"),
		Sign(47.4496, -122.3096, 0.0f, 1, "{@Y}A{@L}B", "test-kit"),
	};
	project.airports.insert(project.airports.begin(), { hidden, plain });
	SceneryItem hiddenItem;
	hiddenItem.kind = ItemKind::Airport;
	hiddenItem.id = "hidden-airport";
	hiddenItem.name = "KHID";
	hiddenItem.airportId = "KHID";
	hiddenItem.hidden = true;
	project.items.push_back(hiddenItem);

	const fs::path pack = scratch.path / "Exported";
	ExportReport report;
	std::string error;
	REQUIRE(ExportSceneryPack(project, projectFolder, pack, ExportOptions(), report, &error));
	CHECK(report.kitSigns == 2);
	CHECK(report.kitSignsAsXPlaneSigns == 0);

	XPlane::AptFile expected = BuildAptFile(project);
	REQUIRE(expected.airports.size() == 2);
	CHECK(expected.airports[0].id == "KXPL");
	CHECK(expected.airports[1].id == "KTST");
	std::vector<XPlane::AptSign> &kitAirportSigns = expected.airports[1].signs;
	kitAirportSigns.erase(kitAirportSigns.begin() + 3);
	kitAirportSigns.erase(kitAirportSigns.begin() + 1);
	CHECK(ReadText(pack / "Earth nav data" / "apt.dat") == XPlane::WriteAptDat(expected));
	CHECK(expected.airports[0].signs.size() == 2);
	REQUIRE(kitAirportSigns.size() == 2);
	CHECK(kitAirportSigns[0].text == "{@Y}A");
	CHECK(kitAirportSigns[1].kit == "xplane");
}

TEST_CASE("An apt.dat without DSF tiles writes kit signs as X-Plane's own signs, with a warning",
	"[pack][export][sign-kit]")
{
	Scratch scratch;
	const fs::path projectFolder = scratch.path / "KTST - Test Field";
	WriteExportKit(projectFolder / "kits" / "test");
	SceneryProject project = MakeSignProject(scratch.path);
	AddSigns(project);

	// BuildAptFile (the editor's apt.dat export): every sign, one warning per airport with kit signs
	std::vector<std::string> warnings;
	const XPlane::AptFile apt = BuildAptFile(project, &warnings);
	REQUIRE(apt.airports.size() == 1);
	CHECK(apt.airports.front().signs.size() == 8);
	REQUIRE(warnings.size() == 1);
	CHECK_THAT(warnings.front(), ContainsSubstring("KTST: 6 signs drawn with sign kits were written as X-Plane's own"));
	CHECK(XPlane::CountKitSigns(apt.airports.front(), project.airports.front().defaultSignKit) == 6);
	CHECK(BuildAptFile(project).airports.front().signs.size() == 8);

	// The airport's default kit counts too
	project.airports.front().defaultSignKit = "test-kit";
	warnings.clear();
	BuildAptFile(project, &warnings);
	REQUIRE(warnings.size() == 1);
	CHECK_THAT(warnings.front(), ContainsSubstring("KTST: 7 signs"));
	project.airports.front().defaultSignKit.clear();

	const fs::path pack = scratch.path / "Exported";
	ExportOptions options;
	options.dsf = false;
	ExportReport report;
	std::string error;
	REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
	CHECK(ReadText(pack / "Earth nav data" / "apt.dat") == XPlane::WriteAptDat(BuildAptFile(project)));
	CHECK(report.kitSignsAsXPlaneSigns == 6);
	CHECK(report.kitSigns == 0);
	CHECK(AnyWarning(report, "KTST: 6 signs drawn with sign kits were written as X-Plane's own signs"));
	CHECK_FALSE(fs::exists(pack / "objects" / "signs"));

	// A kit-less project has no warning
	std::vector<std::string> none;
	SceneryProject plain = MakeSignProject(scratch.path);
	plain.airports.front().airport.signs.push_back(Sign(47.4490, -122.3090, 45.0f, 2, "{@Y}A"));
	BuildAptFile(plain, &none);
	CHECK(none.empty());
}

TEST_CASE("What a kit's pieces disagree on is one export warning per kit, with its signs", "[pack][export][sign-kit]")
{
	Scratch scratch;
	const fs::path projectFolder = scratch.path / "KTST - Test Field";
	const fs::path kitFolder = projectFolder / "kits" / "test";
	WriteExportKit(kitFolder);
	// The fillers (the runs' gaps and the shorter face's blank) lit brighter than the glyphs
	for (const std::string file : { "S/Y/Gap_1.obj", "S/Y/Gap_4.obj", "S/L/Gap_1.obj", "S/L/Gap_4.obj",
		"S/Gap_1.obj", "S/Gap_4.obj", "W/Y/Gap_1.obj", "W/Y/Gap_4.obj", "W/L/Gap_1.obj", "W/L/Gap_4.obj",
		"W/Gap_1.obj", "W/Gap_4.obj" })
	{
		std::string text = KitPiece(file);
		text.insert(text.find("POINT_COUNTS"), "GLOBAL_luminance 90\n");
		WriteText(kitFolder / file, text);
	}
	SceneryProject project = MakeSignProject(scratch.path);
	AddSigns(project);

	const fs::path pack = scratch.path / "Exported";
	ExportOptions options;
	ExportReport report;
	std::string error;
	REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
	REQUIRE(report.kitSigns == 4);

	// Signs 1 and 2 share an object, 3 and 7 have their own: one warning for the four signs, as the log words it
	const std::string expected = "kit 'test-kit': GLOBAL_luminance 0 for the whole sign (most of its glyphs have it), "
		"not 90 as its fillers and blank pieces have (4 signs)";
	INFO(report.warnings.size() << " warnings");
	CHECK(std::ranges::count(report.warnings, expected) == 1);
	CHECK(std::ranges::count_if(report.warnings,
		[](const std::string &warning) { return warning.find("GLOBAL_") != std::string::npos; }) == 1);

	// Not a validation finding: the signs are drawn and exported with the kit
	const std::vector<std::string> findings = ValidateProject(project, projectFolder);
	CHECK(std::ranges::none_of(findings, [](const std::string &f) { return f.find("GLOBAL_") != std::string::npos; }));
}

TEST_CASE("Kit signs whose kit can't be used stay X-Plane's signs, with the reason", "[pack][export][sign-kit]")
{
	Scratch scratch;
	const fs::path projectFolder = scratch.path / "KTST - Test Field";
	SceneryProject project = MakeSignProject(scratch.path);
	project.airports.front().airport.signs.push_back(Sign(47.4491, -122.3091, 90.0f, 1, "{@Y}A", "test-kit"));
	project.airports.front().airport.signs.push_back(Sign(47.4492, -122.3092, 90.0f, 1, "{@Y}B", "test-kit"));
	const fs::path pack = scratch.path / "Exported";
	ExportOptions options;
	ExportReport report;
	std::string error;

	const auto rowsWritten = [&pack]
	{
		XPlane::AptFile apt;
		std::string why;
		REQUIRE(XPlane::LoadAptDat(pack / "Earth nav data" / "apt.dat", apt, &why));
		return apt.airports.front().signs.size();
	};

	SECTION("Not in the project's list")
	{
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
		CHECK(rowsWritten() == 2);
		CHECK(report.kitSignsAsXPlaneSigns == 2);
		CHECK(AnyWarning(report, "KTST: 2 signs drawn with sign kits (sign 1 ({@Y}A) and 1 more) were written as "
			"X-Plane's own signs: kit 'test-kit' isn't one of the project's sign kits"));
	}

	SECTION("Its folder holds no kit")
	{
		project.signKits.push_back({ "test-kit", "Export test kit", "kits/nowhere" });
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
		CHECK(rowsWritten() == 2);
		CHECK(AnyWarning(report, "kit 'test-kit' could not be read from", "signkit.json"));
	}

	SECTION("The project has no folder yet")
	{
		WriteExportKit(projectFolder / "kits" / "test");
		project.signKits.push_back({ "test-kit", "Export test kit", "kits/test" });
		REQUIRE(ExportSceneryPack(project, fs::path(), pack, options, report, &error));
		CHECK(rowsWritten() == 2);
		CHECK(AnyWarning(report, "the project has no folder yet"));
	}

	SECTION("An id that can't name a folder, and two ids only letter case tells apart")
	{
		WriteExportKit(projectFolder / "kits" / "test");
		project.signKits.push_back({ "test:kit", "Bad id", "kits/test" });
		project.signKits.push_back({ "test-kit", "Export test kit", "kits/test" });
		project.signKits.push_back({ "TEST-KIT", "Shouting", "kits/test" });
		std::vector<XPlane::AptSign> &signs = project.airports.front().airport.signs;
		signs.push_back(Sign(47.4493, -122.3093, 90.0f, 1, "{@Y}A", "test:kit"));
		signs.push_back(Sign(47.4494, -122.3094, 90.0f, 1, "{@Y}A", "TEST-KIT"));
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
		CHECK(report.kitSigns == 2);
		CHECK(rowsWritten() == 2);
		CHECK(AnyWarning(report, "sign 3", "kit 'test:kit' can't name a folder"));
		CHECK(AnyWarning(report, "sign 4", "kit 'TEST-KIT' and kit 'test-kit' would share the folder"));
	}

	SECTION("A text error or a size the kit lacks")
	{
		WriteExportKit(projectFolder / "kits" / "test");
		project.signKits.push_back({ "test-kit", "Export test kit", "kits/test" });
		std::vector<XPlane::AptSign> &signs = project.airports.front().airport.signs;
		signs.push_back(Sign(47.4493, -122.3093, 90.0f, 1, "{@Y}A{nonsense", "test-kit"));
		signs.push_back(Sign(47.4494, -122.3094, 90.0f, 3, "{@Y}A", "test-kit"));
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
		CHECK(report.kitSigns == 2);
		CHECK(report.kitSignsAsXPlaneSigns == 2);
		CHECK(rowsWritten() == 2);
		CHECK(AnyWarning(report, "sign 3", "the sign text has errors"));
		CHECK(AnyWarning(report, "sign 4", "kit 'test-kit' has no size 3"));
	}

	SECTION("Without apt.dat, signs that can't be placed are left out, and said so")
	{
		options.aptDat = false;
		REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
		CHECK(report.kitSignsAsXPlaneSigns == 0);
		CHECK(AnyWarning(report, "were left out (apt.dat isn't written)"));
	}
}

TEST_CASE("AEP kit signs export as AEP-style merged objects", "[pack][export][sign-kit][sign-kit-aep]")
{
	const char *const kitEnv = std::getenv("SEDX_AEP_SIGN_KIT");
	if (!kitEnv || !*kitEnv)
		SKIP("SEDX_AEP_SIGN_KIT isn't set (a local converted AEP kit folder; never committed)");
	const fs::path kitFolder = VFS::FromUtf8(kitEnv);
	const XPlane::SignKitLoadResult loaded = XPlane::LoadSignKit(kitFolder);
	INFO((loaded.errors.empty() ? std::string() : loaded.errors.front()));
	REQUIRE(loaded.kit);
	const XPlane::SignKit &kit = *loaded.kit;

	// A project in a temp folder naming the kit where it is (an absolute folder works as the editor reads it)
	Scratch scratch;
	const fs::path projectFolder = scratch.path / "KTST - Test Field";
	fs::create_directories(projectFolder);
	SceneryProject project = MakeSignProject(scratch.path);
	project.signKits.push_back({ kit.id, kit.name, VFS::ToGenericUtf8(fs::absolute(kitFolder)) });
	project.airports.front().defaultSignKit = kit.id;
	const std::vector<std::pair<std::string, int>> texts = { { "{@Y}A{@L}B2", 2 }, { "{@R}22-4", 2 }, { "{@L}C", 1 },
		{ "{@Y}B{^r}", 3 }, { "{@Y}A{@L}B2", 3 }, { "{@Y}K{^l}{@@}{@L}K", 2 } };
	std::vector<XPlane::AptSign> &signs = project.airports.front().airport.signs;
	for (size_t i = 0; i < texts.size(); ++i)
	{
		signs.push_back(Sign(47.4491 + 0.0001 * static_cast<double>(i), -122.3091, 30.0f * static_cast<float>(i),
			texts[i].second, texts[i].first));
	}

	// SEDX_SIGN_KIT_EXPORT_DUMP=<folder> exports there and keeps it (to look at with DSFTool or in X-Plane)
	const char *const dump = std::getenv("SEDX_SIGN_KIT_EXPORT_DUMP");
	const fs::path pack = dump && *dump ? VFS::FromUtf8(dump) : scratch.path / "Exported";
	ExportOptions options;
	ExportReport report;
	std::string error;
	REQUIRE(ExportSceneryPack(project, projectFolder, pack, options, report, &error));
	for (const std::string &warning : report.warnings)
		UNSCOPED_INFO(warning);
	CHECK(report.kitSigns == texts.size());
	CHECK(report.kitSignObjects == texts.size());
	CHECK(report.kitSignsAsXPlaneSigns == 0);
	CHECK(report.kitSignSupports >= 2 * texts.size());

	const fs::path signsFolder = pack / "objects" / "signs" / VFS::FromUtf8(kit.id);
	for (const auto &[text, size] : texts)
	{
		const ExpectedSign expected = Expect(kit, text, size, kit.shorterFace);
		INFO(text << " size " << size << ": " << expected.name);
		REQUIRE(fs::is_regular_file(signsFolder / expected.name));
		const std::string written = ReadText(signsFolder / expected.name);
		CHECK(written == expected.obj);
		XPlane::Obj8Data parsed;
		CHECK(XPlane::ParseObj8(written, parsed, &error));
		std::string missing;
		CHECK(TexturesResolve(signsFolder / expected.name, missing));
		INFO(missing);
	}
	const XPlane::AptFile apt = [&pack]
	{
		XPlane::AptFile file;
		std::string why;
		REQUIRE(XPlane::LoadAptDat(pack / "Earth nav data" / "apt.dat", file, &why));
		return file;
	}();
	CHECK(apt.airports.front().signs.empty());
	WARN("AEP export: " << report.kitSigns << " signs, " << report.kitSignObjects << " objects, "
		<< report.kitSignSupports << " supports, " << report.kitFiles << " kit files copied");
}

// -------------------------------------------------------
// Validation (ValidateProject with the project's sign kits) and the Scenery Gateway's copy of an airport

namespace
{
	bool Has(const std::vector<std::string> &problems, const std::string &exact)
	{
		return std::ranges::find(problems, exact) != problems.end();
	}

	size_t CountMentioning(const std::vector<std::string> &problems, const std::string &text)
	{
		return static_cast<size_t>(std::ranges::count_if(problems, [&text](const std::string &problem)
		{
			return problem.find(text) != std::string::npos;
		}));
	}

	/* @brief The findings of after that before doesn't have (in order). */
	std::vector<std::string> Added(const std::vector<std::string> &before, const std::vector<std::string> &after)
	{
		std::vector<std::string> added;
		for (const std::string &problem : after)
		{
			if (std::ranges::find(before, problem) == before.end())
				added.push_back(problem);
		}
		return added;
	}

	/* @brief KTST in a scratch folder, with the made-up kit at kits/test listed as test-kit, and no signs. */
	struct KitProject
	{
		Scratch scratch;
		fs::path folder;
		SceneryProject project;
		std::vector<std::string> baseline;		// The findings of the project without kits or signs

		KitProject()
		{
			folder = scratch.path / "KTST - Test Field";
			WriteExportKit(folder / "kits" / "test");
			project = MakeSignProject(scratch.path);
			baseline = ValidateProject(project, folder);
			project.signKits.push_back({ "test-kit", "Export test kit", "kits/test" });
		}

		std::vector<XPlane::AptSign> &Signs() { return project.airports.front().airport.signs; }

		void Add(const int size, const std::string &text, const std::string &kit = std::string(),
			const XPlane::AptSignKitPadding padding = XPlane::AptSignKitPadding::Default)
		{
			const double offset = 0.0001 * static_cast<double>(Signs().size());
			Signs().push_back(Sign(47.4490 + offset, -122.3090, 90.0f, size, text, kit, padding));
		}

		/* @brief What validation finds beyond the baseline. */
		std::vector<std::string> Findings() const { return Added(baseline, ValidateProject(project, folder)); }
	};
}

TEST_CASE("A kit project whose signs all work with their kits has no sign kit findings",
	"[project][validation][sign-kit]")
{
	KitProject kits;
	kits.project.airports.front().defaultSignKit = "test-kit";
	kits.Add(1, "{@Y}A{@L}B", "test-kit");
	kits.Add(1, "{@Y}{logo}A", "test-kit");
	kits.Add(2, "{@Y}B");										// The airport's default
	kits.Add(2, "{@Y}B", "test-kit", XPlane::AptSignKitPadding::Start);
	kits.Add(2, "{@R}A", "xplane");								// X-Plane's own, valid row-20 text
	kits.Add(1, "{@Y}A{@L}B", "test-kit");						// The same sign again
	CHECK(kits.Findings().empty());

	// Kits read once and kept (the editor's way): each distinct sign checked once, the same findings every run
	ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
	REQUIRE(read.Find("test-kit"));
	CHECK(read.Find("test-kit")->kit);
	CHECK(read.Find("test-kit")->issue == SignKitIssue::None);
	CHECK_FALSE(read.Find("test-kit")->outsideProject);
	CHECK(read.Find("TEST-KIT") == nullptr);
	CHECK(read.GetUsableKits().size() == 1);
	const std::vector<std::string> first = ValidateProject(kits.project, read);
	CHECK(read.checked.size() == 4);
	CHECK(ValidateProject(kits.project, read) == first);
	CHECK(read.checked.size() == 4);
	CHECK(Added(kits.baseline, first).empty());
}

TEST_CASE("A project without sign kits has the findings it had before sign kits", "[project][validation][sign-kit]")
{
	KitProject kits;
	kits.project.signKits.clear();
	kits.Add(2, "{@Y}A");
	kits.Add(2, "{@Y}A B");
	kits.Add(3, "{@R}4-22");
	kits.Add(9, "{@L}C");
	// Row-20 findings as ValidateAptAirport has always worded them, whatever the folder
	const std::vector<std::string> expected = { "KTST: Sign {@Y}A B: Whitespace is not allowed (column 6)",
		"KTST: Sign {@L}C: unknown size code 9" };
	CHECK(kits.Findings() == expected);
	CHECK(Added(kits.baseline, ValidateProject(kits.project)) == expected);
	CHECK(Added(kits.baseline, ValidateProject(kits.project, kits.scratch.path / "elsewhere")) == expected);
	CHECK(LoadProjectSignKits(kits.project, kits.folder).kits.empty());
}

TEST_CASE("Sign kit validation names the airport, the signs and what to do", "[project][validation][sign-kit]")
{
	KitProject kits;
	const fs::path pack = kits.scratch.path / "Exported";
	ExportOptions options;
	ExportReport report;
	std::string error;

	SECTION("Signs, or the airport's default, naming a kit the project doesn't list")
	{
		kits.project.airports.front().defaultSignKit = "gone";
		kits.Add(1, "{@Y}A", "missing-kit");
		kits.Add(1, "{@Y}B", "missing-kit");
		kits.Add(1, "{@Y}A", "Test-Kit");
		kits.Add(2, "{@Y}B");
		const std::vector<std::string> expected = {
			"KTST: the airport's default sign kit 'gone' isn't one of the project's sign kits, so its sign that "
			"names no kit is exported as X-Plane's own sign: add the kit to the project's sign kits or choose another "
			"default",
			"KTST: Sign 1 ({@Y}A) and 1 more sign name the sign kit 'missing-kit', which isn't one of the project's "
			"sign kits, so they are exported as X-Plane's own signs: add the kit to the project's sign kits or choose "
			"another kit",
			"KTST: Sign 3 ({@Y}A) names the sign kit 'Test-Kit', which isn't one of the project's sign kits (it "
			"lists 'test-kit': letter case counts), so it is exported as X-Plane's own sign: add the kit to the "
			"project's sign kits or choose another kit" };
		CHECK(kits.Findings() == expected);

		// The export does what they say
		REQUIRE(ExportSceneryPack(kits.project, kits.folder, pack, options, report, &error));
		CHECK(report.kitSigns == 0);
		CHECK(report.kitSignsAsXPlaneSigns == 4);
		CHECK(Added(kits.baseline, report.problems) == expected);

		// A default nothing follows is still reported
		kits.Signs().pop_back();
		CHECK(Has(kits.Findings(), "KTST: the airport's default sign kit 'gone' isn't one of the project's sign kits: "
			"add the kit to the project's sign kits or choose another default"));
	}

	SECTION("A kit listed twice, and kits only letter case tells apart")
	{
		kits.project.signKits = { { "test-kit", "Old", "kits/old" }, { "test-kit", "Export test kit", "kits/test" },
			{ "TEST-KIT", "Shouting", "kits/test" } };
		kits.Add(1, "{@Y}A", "test-kit");
		const std::vector<std::string> findings = kits.Findings();
		CHECK(Has(findings, "Sign kits 'test-kit' and 'TEST-KIT' differ only in letter case, so a scenery pack "
			"export can't give each its own folder in objects/signs (Windows and macOS ignore case): the signs of "
			"every kit but the first it meets are written as X-Plane's own signs; give the kits ids that differ in "
			"more than letter case"));
		CHECK(Has(findings, "Sign kit 'test-kit' is listed 2 times (kits/old, kits/test): its signs use the last, "
			"kits/test; remove the others"));
		// TEST-KIT's signkit.json says test-kit
		CHECK(Has(findings, "Sign kit 'TEST-KIT' (kits/test): its signkit.json calls it 'test-kit', but the project "
			"and its signs name it 'TEST-KIT': give the two the same id"));
		CHECK(findings.size() == 3);
		const ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
		REQUIRE(read.Find("test-kit"));
		CHECK(read.Find("test-kit")->listed == 2);
		CHECK(read.Find("test-kit")->reference.folder == "kits/test");
		CHECK(read.Find("test-kit")->kit);
	}

	SECTION("An id of X-Plane's signs, and an id that can't name a folder")
	{
		kits.project.signKits = { { "xplane", "Not ours", "kits/test" }, { "con", "Reserved", "kits/test" } };
		kits.Add(1, "{@Y}A", "con");
		const std::vector<std::string> expected = {
			"Sign kit 'xplane' (kits/test): the id 'xplane' names X-Plane's own signs, so no sign can be drawn with "
			"this kit: give the kit another id (in its signkit.json and the project's sign kits)",
			"Sign kit 'con' can't name a folder in objects/signs: \"con\" is a reserved name on Windows. Its sign is "
			"exported as X-Plane's own sign: give the kit another id (in its signkit.json and the project's sign "
			"kits)" };
		const std::vector<std::string> findings = kits.Findings();
		CHECK(findings.size() == 2);
		for (const std::string &finding : expected)
		{
			INFO(finding);
			CHECK(Has(findings, finding));
		}
		const ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
		CHECK(read.Find("xplane")->issue == SignKitIssue::XPlaneId);
		CHECK(read.Find("con")->issue == SignKitIssue::BadId);
		CHECK(read.GetUsableKits().empty());
	}

	SECTION("A kit folder that doesn't load: its first errors")
	{
		kits.project.signKits = { { "test-kit", "Export test kit", "kits/nowhere" } };
		kits.Add(1, "{@Y}A", "test-kit");
		kits.Add(1, "{@Y}B", "test-kit");
		std::vector<std::string> findings = kits.Findings();
		REQUIRE(findings.size() == 1);
		const std::string where = VFS::ToUtf8((kits.folder / "kits" / "nowhere").lexically_normal());
		CHECK(findings[0].starts_with("Sign kit 'test-kit' could not be read from " + where + ": signkit.json could "
			"not be read in"));
		CHECK(findings[0].ends_with(". Its 2 signs are exported as X-Plane's own signs: fix the kit, or the folder the "
			"project names for it (kits/nowhere)"));

		// Five pieces gone (size 1 keeps yellow's A, so yellow needs its other pieces there): three are named
		const fs::path broken = kits.folder / "kits" / "broken";
		WriteExportKit(broken);
		for (const std::string piece : { "Y/B", "Y/Logo", "Y/Gap_1", "Y/Gap_4", "Rail_8" })
			fs::remove(broken / "S" / (piece + ".obj"));
		kits.project.signKits = { { "test-kit", "Export test kit", "kits/broken" } };
		findings = kits.Findings();
		REQUIRE(findings.size() == 1);
		CHECK_THAT(findings[0], ContainsSubstring(": Missing piece file: "));
		CHECK(CountMentioning(findings, "Missing piece file") == 1);
		CHECK_THAT(findings[0], ContainsSubstring(" (and 2 more problems). Its 2 signs are exported as X-Plane's own "
			"signs: fix the kit, or the folder the project names for it (kits/broken)"));
		const ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
		CHECK(read.Find("test-kit")->issue == SignKitIssue::Unreadable);
		CHECK(read.Find("test-kit")->errors.size() == 5);
	}

	SECTION("A manifest id other than the project's; a kit linked from outside the project folder is no finding")
	{
		WriteExportKit(kits.scratch.path / "Shared kits" / "test");
		kits.project.signKits = { { "other-id", "Renamed", "kits/test" },
			{ "test-kit", "Export test kit", "../Shared kits/test" } };
		kits.Add(1, "{@Y}A", "other-id");
		kits.Add(1, "{@Y}B", "test-kit");
		const std::vector<std::string> expected = {
			"Sign kit 'other-id' (kits/test): its signkit.json calls it 'test-kit', but the project and its signs name "
			"it 'other-id': give the two the same id" };
		CHECK(kits.Findings() == expected);
		CHECK(CountMentioning(kits.Findings(), "outside") == 0);
		const ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
		REQUIRE(read.Find("test-kit"));
		CHECK(read.Find("test-kit")->outsideProject);		// The PROJECT panel notes it
		CHECK(read.Find("test-kit")->kit);
		REQUIRE(ExportSceneryPack(kits.project, kits.folder, pack, options, report, &error));
		CHECK(report.kitSigns == 2);
		CHECK(fs::is_directory(pack / "objects" / "signs" / "other-id"));
		CHECK(fs::is_directory(pack / "objects" / "signs" / "test-kit"));
	}

	SECTION("Kit signs the kit can't read, show or merge are exported as X-Plane's signs")
	{
		// A piece naming another texture than the others: signs with it can't be merged
		WriteText(kits.folder / "kits" / "test" / "S" / "Y" / "B.obj", "I\n800\nOBJ\n\nTEXTURE ../../other.png\n"
			"POINT_COUNTS 4 0 0 6\n" + Panel() + "TRIS 0 6\n");
		kits.Add(1, "{@R}A", "test-kit");
		kits.Add(1, "{@R}B", "test-kit");
		kits.Add(3, "{@Y}A", "test-kit");
		kits.Add(1, "{@Y}A{nonsense", "test-kit");
		kits.Add(1, "{@Y}B", "test-kit");
		kits.Add(1, "{@Y}A", "test-kit");				// Fine
		const std::vector<std::string> findings = kits.Findings();
		CHECK(Has(findings, "KTST: Sign 1 ({@R}A) and 1 more sign: kit 'test-kit' has no red colour, so they are "
			"exported as X-Plane's own signs with the same text: change their text or size, or choose another kit"));
		CHECK(Has(findings, "KTST: Sign 3 ({@Y}A): kit 'test-kit' has no size 3, so it is exported as X-Plane's own "
			"sign with the same text: change its text or size, or choose another kit"));
		CHECK(Has(findings, "KTST: Sign 4 ({@Y}A{nonsense): the sign text has errors: Unclosed { (read with kit "
			"'test-kit'), so it is exported as X-Plane's own sign with the same text: correct its text"));
		CHECK(CountMentioning(findings, "KTST: Sign 5 ({@Y}B): kit 'test-kit': its pieces can't be merged: ") == 1);
		CHECK(CountMentioning(findings, ", so it is exported as X-Plane's own sign with the same text: fix the kit's "
			"pieces") == 1);
		// Written as row 20, its text is checked as X-Plane's
		CHECK(Has(findings, "KTST: Sign {@Y}A{nonsense: Unclosed { (column 6)"));
		CHECK(CountMentioning(findings, "Sign 6 ") == 0);
		CHECK(findings.size() == 5);

		REQUIRE(ExportSceneryPack(kits.project, kits.folder, pack, options, report, &error));
		CHECK(report.kitSigns == 1);
		CHECK(report.kitSignsAsXPlaneSigns == 5);
		CHECK(Added(kits.baseline, report.problems) == findings);
	}

	SECTION("A kit glyph on a sign X-Plane draws is named as such")
	{
		kits.Add(1, "{@Y}{logo}A", "xplane");
		kits.Add(1, "{@Y}{logo}A", "missing-kit");
		kits.Add(1, "{@Y}{logo}A", "test-kit");		// The kit has it
		const std::vector<std::string> findings = kits.Findings();
		CHECK(CountMentioning(findings, "KTST: Sign {@Y}{logo}A: {logo} is a sign kit's glyph, which X-Plane's own "
			"signs don't have: draw the sign with a kit that has it, or remove it (column 6)") == 2);
		CHECK(CountMentioning(findings, "Unsupported character") == 0);
		CHECK(CountMentioning(findings, "Sign 3 ") == 0);
		CHECK(findings.size() == 3);	// And sign 2's kit isn't listed
	}

	SECTION("A project without a folder can't read its kits")
	{
		kits.Add(1, "{@Y}A", "test-kit");
		const std::vector<std::string> findings = Added(kits.baseline, ValidateProject(kits.project));
		const std::vector<std::string> expected = { "Sign kit 'test-kit' can't be read: the project has no folder yet "
			"(save it first). Its sign is exported as X-Plane's own sign" };
		CHECK(findings == expected);
	}
}

TEST_CASE("Validation, the export and the viewport's kits agree on each kit sign", "[project][validation][sign-kit]")
{
	for (const std::string defaultKit : { "", "test-kit", "missing-kit" })
	{
		INFO("default kit '" << defaultKit << "'");
		KitProject kits;
		kits.project.signKits.clear();
		AddSigns(kits.project);
		kits.project.airports.front().defaultSignKit = defaultKit;
		kits.Add(1, "{@Y}A", "TEST-KIT");
		kits.Add(2, "{@L}A{@@}{@Y}{logo}");

		ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
		const std::map<std::string, std::shared_ptr<const XPlane::SignKit>> usable = read.GetUsableKits();
		const fs::path pack = kits.scratch.path / "Exported";
		ExportOptions options;
		ExportReport report;
		std::string error;
		REQUIRE(ExportSceneryPack(kits.project, kits.folder, pack, options, report, &error));
		CHECK(report.problems == ValidateProject(kits.project, kits.folder));

		// The rows apt.dat kept: X-Plane's signs, and kit signs the export couldn't place
		XPlane::AptFile apt;
		REQUIRE(XPlane::LoadAptDat(pack / "Earth nav data" / "apt.dat", apt, &error));
		std::set<long long> rows;
		for (const XPlane::AptSign &row : apt.airports.front().signs)
			rows.insert(std::llround(row.latitude * 1e6));

		const ProjectAirport &airport = kits.project.airports.front();
		size_t placed = 0;
		for (size_t i = 0; i < airport.airport.signs.size(); ++i)
		{
			const XPlane::AptSign &sign = airport.airport.signs[i];
			INFO("sign " << i + 1 << " " << sign.text << " kit '" << sign.kit << "'");
			const std::string kitId = ResolveSignKitId(sign, airport);
			CHECK(kitId == XPlane::ResolveSignKit(sign, airport.defaultSignKit));	// The viewport's resolution
			const KitSignCheck verdict = kitId.empty() ? KitSignCheck{} : read.CheckSign(sign, kitId);
			const bool drawnWithKit = !kitId.empty() && verdict.fault == KitSignFault::None;
			CHECK(drawnWithKit == !rows.contains(std::llround(sign.latitude * 1e6)));
			if (!kitId.empty())
			{
				// The viewport has the kit exactly when the export could read it
				const bool readable = verdict.fault != KitSignFault::NotListed &&
					verdict.fault != KitSignFault::KitUnusable;
				CHECK(usable.contains(kitId) == readable);
			}
			placed += drawnWithKit ? 1 : 0;
		}
		CHECK(report.kitSigns == placed);
		CHECK(placed >= 4);
	}
}

TEST_CASE("The Scenery Gateway's copy of an airport has X-Plane's signs for kit signs", "[project][gateway][sign-kit]")
{
	KitProject kits;
	kits.project.signKits.clear();
	AddSigns(kits.project);
	const XPlane::AptAirport &airport = kits.project.airports.front().airport;

	for (const std::string defaultKit : { "", "test-kit" })
	{
		INFO("default kit '" << defaultKit << "'");
		size_t converted = 99;
		const XPlane::AptAirport copy = XPlane::WithKitSignsAsXPlaneSigns(airport, defaultKit, &converted);
		CHECK(converted == XPlane::CountKitSigns(airport, defaultKit));
		CHECK(converted == (defaultKit.empty() ? 6u : 7u));
		CHECK(XPlane::WithKitSignsAsXPlaneSigns(airport, defaultKit).signs.size() == airport.signs.size());

		// Every sign is X-Plane's whatever default it is given later, with its text, size and place
		REQUIRE(copy.signs.size() == airport.signs.size());
		for (const std::string later : { "", "test-kit", "missing-kit" })
			CHECK(XPlane::CountKitSigns(copy, later) == 0);
		for (size_t i = 0; i < copy.signs.size(); ++i)
		{
			CHECK(copy.signs[i].kit == XPlane::XPLANE_SIGN_KIT_ID);
			CHECK(copy.signs[i].kitPadding == XPlane::AptSignKitPadding::Default);
			CHECK(copy.signs[i].text == airport.signs[i].text);
			CHECK(copy.signs[i].size == airport.signs[i].size);
			CHECK(copy.signs[i].latitude == airport.signs[i].latitude);
			CHECK(copy.signs[i].heading == airport.signs[i].heading);
		}

		// Its apt.dat: a row 20 for every sign, the same bytes as the airport's
		XPlane::AptFile file;
		file.version = 1200;
		file.airports = { copy };
		XPlane::AptFile original = file;
		original.airports = { airport };
		const std::string written = XPlane::WriteAptDat(file);
		CHECK(written == XPlane::WriteAptDat(original));
		XPlane::AptFile parsed;
		REQUIRE(XPlane::ParseAptDat(written, parsed));
		REQUIRE(parsed.airports.size() == 1);
		REQUIRE(parsed.airports.front().signs.size() == airport.signs.size());
		for (size_t i = 0; i < airport.signs.size(); ++i)
			CHECK(parsed.airports.front().signs[i].text == airport.signs[i].text);
		size_t rows = 0;
		std::istringstream lines(written);
		for (std::string line; std::getline(lines, line);)
			rows += line.starts_with("20 ") ? 1 : 0;
		CHECK(rows == airport.signs.size());
	}

	CHECK(XPlane::DescribeGatewayKitSigns("KTST", 0).empty());
	CHECK(XPlane::DescribeGatewayKitSigns("KTST", 1) == "KTST: Gateway airports can't hold custom objects: 1 sign "
		"drawn with a sign kit is submitted as X-Plane's own sign with the same text");
	CHECK(XPlane::DescribeGatewayKitSigns("KTST", 7) == "KTST: Gateway airports can't hold custom objects: 7 signs "
		"drawn with sign kits are submitted as X-Plane's own signs with the same text");
}

// -------------------------------------------------------
// Importing a kit into a project (the PROJECT panel's SIGN KITS > Import Sign Kit...)

namespace
{
	/* @brief The made-up kit under another id (and name). */
	void WriteKitWithId(const fs::path &folder, const std::string &id, const std::string &name = "Other test kit")
	{
		WriteExportKit(folder);
		std::string manifest = ReadText(folder / "signkit.json");
		const auto replace = [&manifest](const std::string &from, const std::string &to)
		{
			const size_t at = manifest.find(from);
			REQUIRE(at != std::string::npos);
			manifest.replace(at, from.size(), to);
		};
		replace("\"id\": \"test-kit\"", "\"id\": \"" + id + "\"");
		replace("\"name\": \"Export test kit\"", "\"name\": \"" + name + "\"");
		WriteText(folder / "signkit.json", manifest);
	}

	bool HasIssue(const SignKitImport &import, const SignKitImportIssue issue)
	{
		return std::ranges::find(import.issues, issue) != import.issues.end();
	}

	/* @brief Every file under a folder, relative and '/' separated, with its bytes. */
	std::map<std::string, std::string> FilesIn(const fs::path &folder)
	{
		std::map<std::string, std::string> files;
		for (const fs::directory_entry &entry : fs::recursive_directory_iterator(folder))
		{
			if (entry.is_regular_file())
				files[VFS::ToGenericUtf8(entry.path().lexically_relative(folder))] = ReadText(entry.path());
		}
		return files;
	}

	/* @brief Names in a folder starting with '.': what a copy left behind. */
	size_t HiddenIn(const fs::path &folder)
	{
		size_t count = 0;
		std::error_code ec;
		for (const fs::directory_entry &entry : fs::directory_iterator(folder, ec))
			count += VFS::ToUtf8(entry.path().filename()).starts_with(".") ? 1 : 0;
		return count;
	}
}

TEST_CASE("A sign kit folder is kept relative to the project folder, else as an absolute path",
	"[project][sign-kit][import]")
{
	Scratch scratch;
	const fs::path project = scratch.path / "Projects" / "KTST";
	CHECK(MakeSignKitFolderReference(project / "kits" / "test", project) == "kits/test");
	CHECK(MakeSignKitFolderReference(project / "kits" / "test" / "", project) == "kits/test");
	CHECK(MakeSignKitFolderReference(project / "kits" / ".." / "other", project) == "other");
	CHECK(MakeSignKitFolderReference(scratch.path / "Shared kits" / "aep", project) == "../../Shared kits/aep");
	CHECK(MakeSignKitFolderReference(project, project) == ".");
	CHECK(MakeSignKitFolderReference(fs::path(), project).empty());
	// Without a project folder: the absolute path, '/' separated
	const std::string absolute = MakeSignKitFolderReference(scratch.path / "Shared kits" / "aep", fs::path());
	CHECK(absolute == VFS::ToGenericUtf8((scratch.path / "Shared kits" / "aep").lexically_normal()));
	CHECK(fs::path(absolute).is_absolute());
#ifdef _WIN32
	// Another drive has no relative path; a drive letter's case doesn't matter
	CHECK(MakeSignKitFolderReference("K:\\SEDX Test Kits\\AEP Taxisigns", "G:\\Projects\\KTST") ==
		"K:/SEDX Test Kits/AEP Taxisigns");
	CHECK(MakeSignKitFolderReference("g:/Projects/KTST/kits/aep", "G:/Projects/KTST") == "kits/aep");
#endif
}

TEST_CASE("A project reads a kit linked by an absolute path, with no finding",
	"[project][validation][sign-kit][import]")
{
	KitProject kits;
	const fs::path shared = kits.scratch.path / "Shared kits" / "test";
	WriteExportKit(shared);
	const std::string folder = VFS::ToGenericUtf8(shared);
	REQUIRE(fs::path(folder).is_absolute());
	kits.project.signKits = { { "test-kit", "Export test kit", folder } };
	kits.Add(1, "{@Y}A", "test-kit");
	const ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
	REQUIRE(read.Find("test-kit"));
	CHECK(read.Find("test-kit")->kit);
	CHECK(read.Find("test-kit")->outsideProject);
	CHECK(VFS::PathKey(read.Find("test-kit")->folder) == VFS::PathKey(shared));
	CHECK(kits.Findings().empty());

	// The export reads it there too
	const fs::path pack = kits.scratch.path / "Exported";
	ExportOptions options;
	ExportReport report;
	std::string error;
	REQUIRE(ExportSceneryPack(kits.project, kits.folder, pack, options, report, &error));
	CHECK(report.kitSigns == 1);
	CHECK(fs::is_directory(pack / "objects" / "signs" / "test-kit"));
}

TEST_CASE("Reloading one sign kit reads only that kit again", "[project][sign-kit][import]")
{
	KitProject kits;
	const fs::path other = kits.folder / "kits" / "other";
	WriteKitWithId(other, "other-kit");
	kits.project.signKits.push_back({ "other-kit", "Other test kit", "kits/other" });
	kits.Add(1, "{@Y}A", "test-kit");
	kits.Add(1, "{@Y}A", "other-kit");
	ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
	REQUIRE(read.Find("test-kit"));
	REQUIRE(read.Find("other-kit"));
	REQUIRE(read.Find("test-kit")->kit);
	REQUIRE(read.Find("other-kit")->kit);

	// What CheckSign keeps: both kits' pieces and their signs' verdicts
	for (const XPlane::AptSign &sign : kits.Signs())
		CHECK(read.CheckSign(sign, sign.kit).fault == KitSignFault::None);
	CHECK(read.checked.size() == 2);
	const size_t pieces = read.pieces.GetSize();
	const std::shared_ptr<const XPlane::SignKit> test = read.Find("test-kit")->kit;
	const std::shared_ptr<const XPlane::SignKit> before = read.Find("other-kit")->kit;

	// Its files change: it is read again, as the list names it; the other kit is the same object, with its verdict
	std::string manifest = ReadText(other / "signkit.json");
	const std::string name = "\"Other test kit\"";
	manifest.replace(manifest.find(name), name.size(), "\"Renamed kit\"");
	WriteText(other / "signkit.json", manifest);
	REQUIRE(ReloadProjectSignKit(read, "other-kit"));
	CHECK(read.Find("test-kit")->kit == test);
	const ProjectSignKit *reloaded = read.Find("other-kit");
	REQUIRE(reloaded->kit);
	CHECK(reloaded->kit != before);
	CHECK(reloaded->kit->name == "Renamed kit");
	CHECK(reloaded->reference == SignKitReference{ "other-kit", "Other test kit", "kits/other" });
	CHECK(reloaded->listed == 1);
	CHECK(VFS::PathKey(reloaded->folder) == VFS::PathKey(other));
	CHECK(read.checked.size() == 1);
	CHECK(read.checked.begin()->first.starts_with("test-kit\n"));
	CHECK(read.pieces.GetSize() < pieces);
	CHECK(read.CheckSign(kits.Signs()[1], "other-kit").fault == KitSignFault::None);

	// A kit that can't be read any more says why; an id the project doesn't list changes nothing
	fs::remove(other / "S" / "Y" / "A.obj");
	REQUIRE(ReloadProjectSignKit(read, "other-kit"));
	reloaded = read.Find("other-kit");
	CHECK_FALSE(reloaded->kit);
	CHECK(reloaded->issue == SignKitIssue::Unreadable);
	CHECK(reloaded->errors == std::vector<std::string>{ "Missing piece file: S/Y/A.obj" });
	CHECK(read.Find("test-kit")->kit == test);
	CHECK_FALSE(ReloadProjectSignKit(read, "nowhere"));
	CHECK(read.kits.size() == 2);
}

TEST_CASE("Importing a sign kit links it where it is, or copies it into the project", "[project][sign-kit][import]")
{
	KitProject kits;		// Lists test-kit at kits/test
	const fs::path shared = kits.scratch.path / "Shared kits" / "other";
	WriteKitWithId(shared, "other-kit");

	SECTION("Linked where it is: relative to the project folder")
	{
		const SignKitImport import = CheckSignKitImport(kits.project, kits.folder, shared, false);
		REQUIRE(import.kit);
		CHECK(import.CanImport());
		CHECK(import.issues.empty());
		CHECK(import.kitErrors.empty());
		CHECK(import.Describe().empty());
		CHECK(import.reference == SignKitReference{ "other-kit", "Other test kit", "../Shared kits/other" });
		CHECK(import.copyTo.empty());
		CHECK_FALSE(import.insideProject);
		CHECK(VFS::PathKey(import.folder) == VFS::PathKey(shared));

		// Listed, it is read with the project's kits, and the project has no finding about it
		kits.project.signKits.push_back(import.reference);
		kits.Add(1, "{@Y}A", "other-kit");
		const ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
		REQUIRE(read.Find("other-kit"));
		CHECK(read.Find("other-kit")->kit);
		CHECK(read.Find("other-kit")->outsideProject);
		CHECK(kits.Findings().empty());
	}

	SECTION("A kit the project lists already is refused: reload it instead")
	{
		const SignKitImport import =
			CheckSignKitImport(kits.project, kits.folder, kits.folder / "kits" / "test", false);
		REQUIRE(import.kit);
		CHECK_FALSE(import.CanImport());
		CHECK(import.issues == std::vector<SignKitImportIssue>{ SignKitImportIssue::Listed });
		CHECK(import.listedId == "test-kit");
		CHECK(import.listedFolder == "kits/test");
		CHECK(import.insideProject);
		CHECK(import.Describe() == std::vector<std::string>{ "the project lists sign kit 'test-kit' already "
			"(kits/test): reload it instead" });

		// The last entry with the id is the one named; an id only letter case tells apart is refused too
		kits.project.signKits = { { "Other-Kit", "Shouting", "kits/shouting" } };
		const SignKitImport twin = CheckSignKitImport(kits.project, kits.folder, shared, false);
		CHECK(twin.issues == std::vector<SignKitImportIssue>{ SignKitImportIssue::ListedOtherCase });
		CHECK(twin.listedId == "Other-Kit");
		kits.project.signKits.push_back({ "other-kit", "Old", "kits/old" });
		kits.project.signKits.push_back({ "other-kit", "New", "kits/new" });
		const SignKitImport listed = CheckSignKitImport(kits.project, kits.folder, shared, false);
		CHECK(listed.issues == std::vector<SignKitImportIssue>{ SignKitImportIssue::Listed });
		CHECK(listed.listedFolder == "kits/new");
	}

	SECTION("A project without a folder, a folder without a kit, an id that can't name a folder")
	{
		const SignKitImport unsaved = CheckSignKitImport(kits.project, fs::path(), shared, true);
		REQUIRE(unsaved.kit);		// What it is is still shown
		CHECK(unsaved.issues == std::vector<SignKitImportIssue>{ SignKitImportIssue::NoProjectFolder });
		CHECK(unsaved.copyTo.empty());
		CHECK_FALSE(unsaved.CanImport());

		const fs::path empty = kits.scratch.path / "Not a kit";
		fs::create_directories(empty);
		const SignKitImport none = CheckSignKitImport(kits.project, kits.folder, empty, false);
		CHECK_FALSE(none.kit);
		CHECK_FALSE(none.kitErrors.empty());
		CHECK_FALSE(none.CanImport());
		CHECK(none.Describe() == none.kitErrors);

		// A kit whose id can't name a folder doesn't load at all (XPlane::ParseSignKit refuses it), so it can't be
		// imported, nor used with --sign-kit
		const fs::path reserved = kits.scratch.path / "Reserved";
		WriteKitWithId(reserved, "con");
		const SignKitImport bad = CheckSignKitImport(kits.project, kits.folder, reserved, true);
		CHECK_FALSE(bad.kit);
		CHECK(bad.kitErrors == std::vector<std::string>{ "id can't name the kit's export folder: \"con\" is a reserved "
			"name on Windows" });
		CHECK(bad.copyTo.empty());
		CHECK_FALSE(bad.CanImport());
		CHECK(bad.Describe() == bad.kitErrors);
	}

	SECTION("Copied into the project: sign kits/<id>, every file, and the copy read in place")
	{
		const SignKitImport import = CheckSignKitImport(kits.project, kits.folder, shared, true);
		REQUIRE(import.CanImport());
		CHECK(import.reference == SignKitReference{ "other-kit", "Other test kit", "sign kits/other-kit" });
		CHECK(VFS::PathKey(import.copyTo) == VFS::PathKey(kits.folder / "sign kits" / "other-kit"));
		CHECK_FALSE(fs::exists(import.copyTo));		// Checking writes nothing

		SignKitCopyProgress progress;
		std::string error;
		REQUIRE(CopySignKitFolder(import.folder, import.copyTo, &progress, &error));
		CHECK(error.empty());
		const std::map<std::string, std::string> original = FilesIn(shared);
		CHECK(FilesIn(import.copyTo) == original);
		CHECK(progress.files.load() == original.size());
		CHECK(progress.totalFiles.load() == original.size());
		CHECK(progress.bytes.load() == progress.totalBytes.load());
		CHECK(HiddenIn(kits.folder / "sign kits") == 0);

		kits.project.signKits.push_back(import.reference);
		kits.Add(1, "{@Y}A", "other-kit");
		const ProjectSignKits read = LoadProjectSignKits(kits.project, kits.folder);
		REQUIRE(read.Find("other-kit"));
		CHECK(read.Find("other-kit")->kit);
		CHECK_FALSE(read.Find("other-kit")->outsideProject);
		CHECK(kits.Findings().empty());

		// Not twice: the project lists it, and its folder is there
		const SignKitImport again = CheckSignKitImport(kits.project, kits.folder, shared, true);
		CHECK(HasIssue(again, SignKitImportIssue::Listed));
		CHECK(HasIssue(again, SignKitImportIssue::CopyExists));
		error.clear();
		CHECK_FALSE(CopySignKitFolder(shared, import.copyTo, nullptr, &error));
		CHECK_THAT(error, ContainsSubstring("exists already"));
		CHECK(FilesIn(import.copyTo) == original);
	}

	SECTION("A kit in the project folder is linked, never copied")
	{
		const fs::path inside = kits.folder / "my kits" / "other";
		WriteKitWithId(inside, "other-kit");
		const SignKitImport import = CheckSignKitImport(kits.project, kits.folder, inside, true);
		REQUIRE(import.CanImport());
		CHECK(import.insideProject);
		CHECK(import.copyTo.empty());
		CHECK(import.reference.folder == "my kits/other");
	}

	SECTION("A copy into a folder inside the kit, and a cancelled copy, leave nothing behind")
	{
		const fs::path outer = kits.scratch.path / "Outer kit";
		WriteKitWithId(outer, "outer-kit");
		const fs::path inner = outer / "Project";
		fs::create_directories(inner);
		const SignKitImport import = CheckSignKitImport(kits.project, inner, outer, true);
		CHECK(HasIssue(import, SignKitImportIssue::CopyIntoItself));
		CHECK_FALSE(import.CanImport());
		std::string error;
		CHECK_FALSE(CopySignKitFolder(outer, inner / "sign kits" / "outer-kit", nullptr, &error));
		CHECK_FALSE(fs::exists(inner / "sign kits"));

		SignKitCopyProgress progress;
		progress.cancel = true;
		const fs::path target = kits.folder / "sign kits" / "other-kit";
		error.clear();
		CHECK_FALSE(CopySignKitFolder(shared, target, &progress, &error));
		CHECK(error == "cancelled");
		CHECK_FALSE(fs::exists(target));
		if (fs::exists(target.parent_path()))
			CHECK(HiddenIn(target.parent_path()) == 0);
	}
}
