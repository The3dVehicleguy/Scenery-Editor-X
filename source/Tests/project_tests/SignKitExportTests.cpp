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
