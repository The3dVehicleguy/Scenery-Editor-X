/**
 * -------------------------------------------------------
 * Scenery Editor X - Tests
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * SignKitTests.cpp
 * -------------------------------------------------------
 * Sign kits (issue #116 part 4): kit glyph names in sign text, the signkit.json manifest and its errors, and modular
 * layouts from a made-up kit the tests write into a temp folder. With SEDX_AEP_SIGN_KIT (a converted AEP kit folder)
 * and SEDX_AEP_LIVE_DIR (AEP-Live's Resources folder) set, every sign AEP-Live generated is decoded into its pieces,
 * laid out again by SEDX and compared piece for piece ([sign-kit-aep]).
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_obj8.h>
#include <SceneryEditorX/xplane/xp_sign.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace SceneryEditorX::XPlane;
namespace fs = std::filesystem;

namespace
{
	struct TempDir
	{
		fs::path path;
		TempDir()
		{
			path = fs::temp_directory_path() /
				("sedx_sign_kit_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			fs::create_directories(path);
		}
		~TempDir()
		{
			std::error_code ec;
			fs::remove_all(path, ec);
		}
		void Write(const std::string &name, const std::string &text) const
		{
			const fs::path file = path / name;
			fs::create_directories(file.parent_path());
			std::ofstream(file, std::ios::binary) << text;
		}
	};

	/*
	 * A made-up kit (none of its numbers are AEP's): sizes 1 ("S", 1 cm units) and 2 ("W", 2 cm, centred faces);
	 * yellow, red (+1 wide, gaps 1 less) and location (caps) runs share one glyph table; symbols in the size folder;
	 * gaps from 4 / 2 / 1 unit fillers, blanks from 20 / 5 / 1 unit ones; an 8 + 1 unit frame with end caps; posts
	 * every 20 units.
	 */
	const char *const kTestManifest = R"({
		"format": 1, "id": "test-kit", "name": "Test kit", "kind": "modular", "future": { "ignored": true },
		"sizes": {
			"1": { "folder": "S", "unit": 0.01 },
			"2": { "folder": "W", "unit": 0.02, "centreShorterFace": true }
		},
		"shorterFace": "end",
		"fillers": {
			"gaps": [["Gap_1.obj", 1], ["Gap_4.obj", 4], ["Gap_2.obj", 2]],
			"blanks": [["Blank_5.obj", 5], ["Blank_20.obj", 20], ["Blank_1.obj", 1]]
		},
		"blank": { "folder": "", "fillers": "blanks" },
		"glyphs": {
			"plain": { "A": ["A.obj", 10], "B": { "piece": "B.obj", "width": 12 }, "7": ["7.obj", 6],
				"^l": ["Arrow.obj", 20], "|": ["Bar.obj", 3], "logo": ["Logo.obj", 30] },
			"marks": { "safety": ["Stop.obj", 40], "badge": ["Badge.obj", 25] }
		},
		"colors": {
			"yellow": { "folder": "Y", "glyphs": "plain", "fillers": "gaps", "startPad": 3, "endPad": 2,
				"gapBefore": 1, "gapAfter": 2 },
			"red": { "folder": "R", "glyphs": "plain", "fillers": "gaps", "startPad": 3, "endPad": 2, "gapBefore": 1,
				"gapAfter": 2, "widthExtra": 1, "gapAdjust": -1 },
			"location": { "folder": "L", "glyphs": "plain", "fillers": "gaps", "startCap": ["Open.obj", 2],
				"endCap": ["Close.obj", 2], "innerPad": 1 },
			"fixed": { "folder": "", "glyphs": "marks", "fillers": "gaps", "endPad": 4, "gapAfter": 1,
				"joinPrevious": true }
		},
		"spacing": {
			"defaultGap": 3,
			"left": { "round": ["B"], "flat": ["A"] },
			"right": { "round": ["A"], "flat": ["B"] },
			"table": [["round", "round", 1], ["flat", "*", 0]],
			"pairs": [["7", "7", 5]]
		},
		"frame": { "pieces": [["Rail_1.obj", 1], ["Rail_8.obj", 8]], "end": "Cap.obj" },
		"support": { "piece": "Post.obj", "spacing": 20, "inset": 3, "minCount": 2 },
		"pads": { "1": "lib/pad.obj" }
	})";

	/* @brief Every piece file the test kit names, relative to its folder. */
	std::vector<std::string> TestKitFiles()
	{
		std::vector<std::string> files;
		const std::vector<std::string> glyphs = { "A", "B", "7", "Arrow", "Bar", "Logo", "Gap_1", "Gap_2", "Gap_4" };
		for (const std::string size : { "S", "W" })
		{
			for (const std::string colour : { "Y", "R", "L" })
			{
				for (const std::string &glyph : glyphs)
					files.push_back(size + "/" + colour + "/" + glyph + ".obj");
			}
			for (const std::string piece : { "L/Open", "L/Close", "Stop", "Badge", "Gap_1", "Gap_2", "Gap_4", "Blank_1",
				"Blank_5", "Blank_20", "Rail_1", "Rail_8", "Cap", "Post" })
			{
				files.push_back(size + "/" + piece + ".obj");
			}
		}
		return files;
	}

	/* @brief Writes the test kit (manifest and tiny OBJ8 pieces) into the folder. */
	void WriteTestKit(const TempDir &dir, const std::string &manifest = kTestManifest)
	{
		dir.Write("signkit.json", manifest);
		for (const std::string &file : TestKitFiles())
			dir.Write(file, "I\n800\nOBJ\n");
	}

	SignKit LoadTestKit()
	{
		const SignKitLoadResult result = ParseSignKit(kTestManifest);
		INFO((result.errors.empty() ? std::string() : result.errors.front()));
		REQUIRE(result.kit);
		return *result.kit;
	}

	/* @brief The manifest with one piece of text replaced (the text must be in it). */
	std::string Edited(const std::string_view from, const std::string_view to)
	{
		std::string manifest = kTestManifest;
		const size_t at = manifest.find(from);
		REQUIRE(at != std::string::npos);
		manifest.replace(at, from.size(), to);
		return manifest;
	}

	bool HasError(const std::vector<std::string> &errors, const std::string_view text)
	{
		return std::any_of(errors.begin(), errors.end(),
			[text](const std::string &error) { return error.find(text) != std::string::npos; });
	}

	std::string Joined(const std::vector<std::string> &lines)
	{
		std::string out;
		for (const std::string &line : lines)
			out += line + "\n";
		return out;
	}

	/* @brief A part of a layout as "piece@x" (x in units, back pieces "~piece@x"), joined with spaces. */
	std::string Describe(const SignKitLayout &layout, const SignKitPart part, const float unit)
	{
		std::string out;
		for (const SignKitPlacement &placement : layout.pieces)
		{
			if (placement.part != part)
				continue;
			const double units = std::round(static_cast<double>(placement.x) / unit * 1000.0) / 1000.0 + 0.0;
			std::ostringstream text;
			text << (placement.back ? "~" : "") << placement.piece << "@" << units;
			out += (out.empty() ? "" : " ") + text.str();
		}
		return out;
	}

	SignText Parse(const SignKit &kit, const std::string_view text)
	{
		const SignText sign = ParseSignText(text, kit.GetParseOptions());
		INFO(text);
		INFO((sign.errors.empty() ? std::string() : sign.errors.front().message));
		REQUIRE(sign.IsValid());
		return sign;
	}
}

// -------------------------------------------------------

TEST_CASE("Kit glyph names in sign text", "[sign][kit]")
{
	SECTION("What a kit glyph name is")
	{
		for (const std::string_view name : { "logo", "my_logo-2", "ab", "x1", "half" })
			CHECK(IsKitGlyphName(name));
		for (const std::string_view name : { "", "a", "12", "1-2", "_-", "Logo", "LOGO", "r1", "r3", "safety",
			"no-entry", "critical", "hazard", "comma", "^lu", "lo go", "log{o" })
		{
			INFO(name);
			CHECK_FALSE(IsKitGlyphName(name));
		}
	}

	SECTION("Without options a kit name reads as X-Plane reads it")
	{
		for (const std::string_view text : { "{@Y}{logo}A", "{@Y}A{badge}", "{@L}A{@@}{@Y}{^l}B", "{@Y}{12}" })
		{
			const SignText plain = ParseSignText(text);
			const SignText withEmpty = ParseSignText(text, SignParseOptions{});
			CHECK(SameSignGlyphs(plain, withEmpty));
			REQUIRE(plain.errors.size() == withEmpty.errors.size());
			for (size_t i = 0; i < plain.errors.size(); ++i)
			{
				CHECK(plain.errors[i].message == withEmpty.errors[i].message);
				CHECK(plain.errors[i].column == withEmpty.errors[i].column);
			}
		}
		const SignText sign = ParseSignText("{@Y}{logo}A");
		CHECK_FALSE(sign.IsValid());
		CHECK(sign.errors.front().message == "Unsupported character 'l'");
		CHECK(sign.errors.front().column == 5);
		// Only digits: still the characters 1 and 2
		const SignText digits = ParseSignText("{@Y}{12}", SignParseOptions{ { { "12", false } } });
		REQUIRE(digits.front.glyphs.size() == 2);
		CHECK(digits.front.glyphs[0].name == "1");
	}

	SignParseOptions options;
	options.kitGlyphs = { { "logo", false }, { "badge", true }, { "half", false }, { "r1", true }, { "Bad", false } };

	SECTION("Coloured kit glyphs take the colour, fixed ones are symbols")
	{
		const SignText sign = ParseSignText("{@Y}{logo}A{@R}B{badge}{@@}{logo}", options);
		REQUIRE(sign.IsValid());
		REQUIRE(sign.front.glyphs.size() == 4);
		CHECK(sign.front.glyphs[0].name == "logo");
		CHECK(sign.front.glyphs[0].color == SignColor::Yellow);
		CHECK(sign.front.glyphs[0].column == 5);
		CHECK(sign.front.glyphs[2].color == SignColor::Red);
		CHECK(sign.front.glyphs[3].name == "badge");
		CHECK(sign.front.glyphs[3].color == SignColor::Fixed);
		REQUIRE(sign.back.glyphs.size() == 1);
		CHECK(sign.back.glyphs[0].color == SignColor::Red);
	}

	SECTION("A coloured kit glyph goes in any colour: the kit decides")
	{
		const SignText distance = ParseSignText("{@B}1{half}", options);
		REQUIRE(distance.IsValid());
		CHECK(distance.front.glyphs[1].color == SignColor::Distance);
		CHECK(ParseSignText("{@L}A{logo}", options).IsValid());
		// Built-in arrows still can't go on a location sign
		CHECK_FALSE(ParseSignText("{@L}A{^l}", options).IsValid());
	}

	SECTION("Names that can't be kit glyphs are ignored, unlisted ones aren't glyphs")
	{
		const SignText numeral = ParseSignText("{@Y}{r1}", options);
		REQUIRE(numeral.IsValid());
		CHECK(numeral.front.glyphs[0].color == SignColor::Yellow);
		CHECK_FALSE(ParseSignText("{@Y}{Bad}", options).IsValid());
		CHECK_FALSE(ParseSignText("{@Y}{other}", options).IsValid());
		const SignText before = ParseSignText("{logo}", options);
		REQUIRE(before.errors.size() == 1);
		CHECK(before.errors[0].message == "Glyph before a colour (@Y, @R, @L or @B)");
	}

	SECTION("Divider rules: fixed kit glyphs are symbols")
	{
		const SignText symbol = ParseSignText("{@Y}A|{badge}", options);
		REQUIRE(symbol.errors.size() == 1);
		CHECK(symbol.errors[0].message == "Divider next to a fixed glyph");
		CHECK(ParseSignText("{@Y}A|{logo}", options).IsValid());
		CHECK_FALSE(ParseSignText("{@Y}{logo}|{@R}A", options).IsValid());
	}

	SECTION("Written text reads back with the same options")
	{
		for (const std::string_view text : { "{@Y}{logo}A{@R}B{badge}{@@}{logo}", "{badge}{@L}A{@@}{@B}1{half}",
			"{@R}{logo}|{logo}", "{badge}" })
		{
			const SignText sign = ParseSignText(text, options);
			INFO(text);
			REQUIRE(sign.IsValid());
			const std::string written = WriteSignText(sign);
			INFO(written);
			const SignText again = ParseSignText(written, options);
			CHECK(again.IsValid());
			CHECK(SameSignGlyphs(sign, again));
		}
		CHECK(WriteSignText(ParseSignText("{@Y}{logo}A{badge}", options)) == "{@Y}{logo}A{badge}");
	}
}

TEST_CASE("Sign kit manifest", "[sign][kit]")
{
	SECTION("The test kit loads: fields, sorted series, spacing and kit glyphs")
	{
		TempDir dir;
		WriteTestKit(dir);
		const SignKitLoadResult result = LoadSignKit(dir.path);
		INFO(Joined(result.errors));
		REQUIRE(result.kit);
		const SignKit &kit = *result.kit;
		CHECK(kit.folder == dir.path);
		CHECK(kit.id == "test-kit");
		CHECK(kit.kind == "modular");
		CHECK(kit.sizes[0].present);
		CHECK(kit.sizes[0].folder == "S");
		CHECK(kit.sizes[0].unit == Catch::Approx(0.01f));
		CHECK_FALSE(kit.sizes[0].centreShorterFace);
		CHECK(kit.sizes[1].centreShorterFace);
		CHECK_FALSE(kit.sizes[2].present);
		CHECK(kit.shorterFace == SignKitPadSide::End);
		CHECK(kit.loneEndPad);
		const std::vector<SignKitPiece> &gaps = kit.fillers.at("gaps");
		REQUIRE(gaps.size() == 3);
		CHECK(gaps[0].piece == "Gap_4.obj");
		CHECK(gaps[2].piece == "Gap_1.obj");
		CHECK(kit.frame.front().piece == "Rail_8.obj");
		CHECK(kit.glyphTables.at("plain").at("B").width == 12.0f);
		const SignKitColor &red = kit.colors[static_cast<size_t>(SignColor::Red)];
		CHECK(red.present);
		CHECK(red.widthExtra == 1.0f);
		CHECK(red.gapAdjust == -1.0f);
		CHECK_FALSE(kit.colors[static_cast<size_t>(SignColor::Distance)].present);
		CHECK(kit.colors[static_cast<size_t>(SignColor::Location)].startCap.piece == "Open.obj");
		CHECK(kit.colors[static_cast<size_t>(SignColor::Fixed)].joinPrevious);
		CHECK(kit.support.present);
		CHECK(kit.support.minCount == 2);
		CHECK(kit.pads.at(1) == "lib/pad.obj");

		CHECK(kit.spacing.Gap("A", "B") == 1.0f);		// round, round
		CHECK(kit.spacing.Gap("B", "A") == 0.0f);		// flat, anything
		CHECK(kit.spacing.Gap("B", "^l") == 0.0f);		// "*" takes glyphs without a class too
		CHECK(kit.spacing.Gap("A", "A") == 3.0f);		// round, flat: no rule, the default
		CHECK(kit.spacing.Gap("7", "7") == 5.0f);		// an explicit pair

		const std::vector<SignKitGlyphName> names = kit.GetGlyphNames();
		REQUIRE(names.size() == 2);
		CHECK(names[0].name == "logo");
		CHECK_FALSE(names[0].fixed);
		CHECK(names[1].name == "badge");
		CHECK(names[1].fixed);
	}

	SECTION("Not JSON, not an object, nothing in it")
	{
		const SignKitLoadResult broken = ParseSignKit("{ \"format\": 1, ");
		REQUIRE(broken.errors.size() == 1);
		CHECK(HasError(broken.errors, "The manifest is not JSON"));
		CHECK_FALSE(broken.kit);
		CHECK(ParseSignKit("[1, 2]").errors == std::vector<std::string>{ "The manifest must be a JSON object" });

		const SignKitLoadResult empty = ParseSignKit("{}");
		CHECK_FALSE(empty.kit);
		for (const std::string_view field : { "format is missing", "id is missing", "name is missing",
			"kind is missing", "sizes is missing", "glyphs is missing", "colors is missing" })
		{
			INFO(field);
			CHECK(HasError(empty.errors, field));
		}
	}

	SECTION("Header fields")
	{
		CHECK(HasError(ParseSignKit(Edited("\"format\": 1", "\"format\": 2")).errors, "format must be 1"));
		CHECK(HasError(ParseSignKit(Edited("\"format\": 1", "\"format\": \"1\"")).errors, "format must be 1"));
		CHECK(HasError(ParseSignKit(Edited("\"test-kit\"", "\"test kit\"")).errors, "id must be letters, digits"));
		CHECK(HasError(ParseSignKit(Edited("\"modular\"", "\"atlas\"")).errors, "kind must be \"modular\""));
		CHECK(HasError(ParseSignKit(Edited("\"Test kit\"", "7")).errors, "name must be text"));
		CHECK(HasError(ParseSignKit(Edited("\"shorterFace\": \"end\"", "\"shorterFace\": \"middle\"")).errors,
			"shorterFace must be \"start\" or \"end\""));
	}

	SECTION("Bad numbers name their field")
	{
		CHECK(HasError(ParseSignKit(Edited("\"unit\": 0.01", "\"unit\": 0")).errors,
			"sizes.1.unit must be a positive number"));
		CHECK(HasError(ParseSignKit(Edited("\"unit\": 0.02", "\"unit\": \"wide\"")).errors,
			"sizes.2.unit must be a positive number"));
		CHECK(HasError(ParseSignKit(Edited("\"unit\": 0.02", "\"unit\": 1e300")).errors,
			"sizes.2.unit must be a positive number"));
		CHECK(HasError(ParseSignKit(Edited("\"startPad\": 3", "\"startPad\": -3")).errors,
			"colors.yellow.startPad must be a number, 0 or more"));
		CHECK(HasError(ParseSignKit(Edited("[\"A.obj\", 10]", "[\"A.obj\", 0]")).errors,
			"glyphs.plain.A width must be a positive number"));
		CHECK(HasError(ParseSignKit(Edited("[\"A.obj\", 10]", "[\"A.obj\"]")).errors,
			"glyphs.plain.A must be [piece, width]"));
		CHECK(HasError(ParseSignKit(Edited("\"width\": 12", "\"wide\": 12")).errors,
			"glyphs.plain.B must be [piece, width]"));
		CHECK(HasError(ParseSignKit(Edited("[\"round\", \"round\", 1]", "[\"round\", \"round\", -1]")).errors,
			"spacing.table.0 gap must be a number, 0 or more"));
		CHECK(HasError(ParseSignKit(Edited("[\"7\", \"7\", 5]", "[\"7\", 5]")).errors,
			"spacing.pairs.0 must be [first, second, gap]"));
		CHECK(HasError(ParseSignKit(Edited("\"minCount\": 2", "\"minCount\": 0")).errors,
			"support.minCount must be a whole number from 1 to 1000"));
		CHECK(HasError(ParseSignKit(Edited("\"spacing\": 20", "\"spacing\": 0")).errors,
			"support.spacing must be a positive number"));
		CHECK(HasError(ParseSignKit(Edited("\"widthExtra\": 1", "\"widthExtra\": -6")).errors,
			"colors.red.widthExtra leaves '7' no width"));
		CHECK(HasError(ParseSignKit(Edited("\"centreShorterFace\": true", "\"centreShorterFace\": 1")).errors,
			"sizes.2.centreShorterFace must be true or false"));
	}

	SECTION("Sizes, tables and names that don't exist")
	{
		CHECK(HasError(ParseSignKit(Edited("\"2\": { \"folder\"", "\"9\": { \"folder\"")).errors,
			"sizes.9 is not a sign size (1 to 5)"));
		CHECK(HasError(ParseSignKit(Edited("\"glyphs\": \"marks\"", "\"glyphs\": \"symbols\"")).errors,
			"colors.fixed.glyphs names no glyph table: 'symbols'"));
		CHECK(HasError(ParseSignKit(Edited("\"fillers\": \"blanks\"", "\"fillers\": \"spaces\"")).errors,
			"blank.fillers names no filler series: 'spaces'"));
		CHECK(HasError(ParseSignKit(Edited("\"7\": [\"7.obj\", 6]", "\"Ab\": [\"7.obj\", 6]")).errors,
			"glyphs.plain.Ab is not a glyph name"));
		CHECK(HasError(ParseSignKit(Edited("\"badge\": [", "\"logo\": [")).errors,
			"'logo' is both a symbol (colors.fixed) and a yellow glyph"));
		CHECK(HasError(ParseSignKit(Edited("\"flat\": [\"B\"]", "\"flat\": [\"A\"]")).errors,
			"spacing.right 'A' is in two classes ('flat' and 'round')"));
		CHECK(HasError(ParseSignKit(Edited("\"pads\": { \"1\"", "\"pads\": { \"x\"")).errors,
			"pads.x is not a sign size code"));
	}

	SECTION("Paths never leave the kit folder")
	{
		const std::vector<std::pair<std::string_view, std::string_view>> escapes = {
			{ "\"folder\": \"S\"", "\"folder\": \"../S\"" },
			{ "\"folder\": \"W\"", "\"folder\": \"/W\"" },
			{ "\"A.obj\"", "\"C:/A.obj\"" },
			{ "\"7.obj\"", "\"Y\\\\7.obj\"" },
			{ "\"Arrow.obj\"", "\"Y//Arrow.obj\"" },
			{ "\"Cap.obj\"", "\"x/../../Cap.obj\"" },
			{ "\"Post.obj\"", "\"\"" },
		};
		for (const auto &[from, to] : escapes)
		{
			const SignKitLoadResult result = ParseSignKit(Edited(from, to));
			INFO(to);
			INFO(Joined(result.errors));
			CHECK_FALSE(result.kit);
			CHECK((HasError(result.errors, "must be a path inside the kit folder") ||
				HasError(result.errors, "must not be empty")));
		}
	}

	SECTION("Every error is collected")
	{
		std::string manifest = Edited("\"unit\": 0.01", "\"unit\": -1");
		manifest.replace(manifest.find("\"A.obj\", 10"), 11, "\"../A.obj\", 10");
		manifest.replace(manifest.find("\"format\": 1"), 11, "\"format\": 0");
		const SignKitLoadResult result = ParseSignKit(manifest);
		INFO(Joined(result.errors));
		CHECK(result.errors.size() == 3);
	}

	SECTION("Missing piece files, and no manifest")
	{
		TempDir dir;
		WriteTestKit(dir);
		fs::remove(dir.path / "S" / "Y" / "B.obj");
		fs::remove(dir.path / "W" / "Post.obj");
		SignKitLoadResult result = LoadSignKit(dir.path);
		CHECK_FALSE(result.kit);
		CHECK(result.errors ==
			std::vector<std::string>{ "Missing piece file: S/Y/B.obj", "Missing piece file: W/Post.obj" });

		fs::remove_all(dir.path / "S");
		result = LoadSignKit(dir.path);
		REQUIRE(result.errors.size() == 21);
		CHECK(result.errors.back().find("more missing piece files") != std::string::npos);

		fs::remove(dir.path / "signkit.json");
		result = LoadSignKit(dir.path);
		REQUIRE(result.errors.size() == 1);
		CHECK(HasError(result.errors, "signkit.json could not be read"));
	}
}

TEST_CASE("Sign kit layouts", "[sign][kit]")
{
	const SignKit kit = LoadTestKit();

	SECTION("Two glyphs: pads, a class gap, the blank back, frame and posts")
	{
		const SignKitLayout layout = LayoutKitSign(kit, Parse(kit, "{@Y}AB"), 1);
		INFO(Joined(layout.errors));
		REQUIRE(layout.errors.empty());
		CHECK(layout.width == Catch::Approx(0.28f));
		// 3 + A 10 + 1 + B 12 + 2 = 28 units from -14
		CHECK(Describe(layout, SignKitPart::Face, 0.01f) ==
			"S/Y/Gap_2.obj@-14 S/Y/Gap_1.obj@-12 S/Y/A.obj@-11 S/Y/Gap_1.obj@-1 S/Y/B.obj@0 S/Y/Gap_2.obj@12 "
			"~S/Blank_20.obj@14 ~S/Blank_5.obj@-6 ~S/Blank_1.obj@-11 ~S/Blank_1.obj@-12 ~S/Blank_1.obj@-13");
		CHECK(Describe(layout, SignKitPart::Frame, 0.01f) ==
			"S/Cap.obj@-14 ~S/Cap.obj@14 S/Rail_8.obj@-14 S/Rail_8.obj@-6 S/Rail_8.obj@2 S/Rail_1.obj@10 "
			"S/Rail_1.obj@11 S/Rail_1.obj@12 S/Rail_1.obj@13");
		// 22 units between the outer posts: three posts, 11 apart
		CHECK(Describe(layout, SignKitPart::Support, 0.01f) == "S/Post.obj@-11 S/Post.obj@0 S/Post.obj@11");
		// Parts come in order: faces, frame, supports
		CHECK(std::is_sorted(layout.pieces.begin(), layout.pieces.end(),
			[](const SignKitPlacement &a, const SignKitPlacement &b) { return a.part < b.part; }));
	}

	SECTION("Runs: caps, gaps before and after, symbols joined to the run before them, both faces")
	{
		// Front: location A | yellow ^l B | safety. Back: red 7 7 | badge (lone glyph after a run: end pad kept)
		const SignKitLayout layout = LayoutKitSign(kit, Parse(kit, "{@L}A{@Y}{^l}B{safety}{@@}{@R}77{badge}"), 1);
		INFO(Joined(layout.errors));
		REQUIRE(layout.errors.empty());
		// Front: Open 2, 1, A 10, 1, Close 2 | 1, ^l 20, 3 (default), B 12 | Stop 40, 4 = 96
		// Back: 3, 7 7 (6 + 1), 4 (5 - 1), 7 7 | Badge 25, 4 = 50, then 46 units of blank at its end
		CHECK(layout.width == Catch::Approx(0.96f));
		CHECK(Describe(layout, SignKitPart::Face, 0.01f) ==
			"S/L/Open.obj@-48 S/L/Gap_1.obj@-46 S/L/A.obj@-45 S/L/Gap_1.obj@-35 S/L/Close.obj@-34 "
			"S/Y/Gap_1.obj@-32 S/Y/Arrow.obj@-31 S/Y/Gap_2.obj@-11 S/Y/Gap_1.obj@-9 S/Y/B.obj@-8 "
			"S/Stop.obj@4 S/Gap_4.obj@44 "
			"~S/R/Gap_2.obj@48 ~S/R/Gap_1.obj@46 ~S/R/7.obj@45 ~S/R/Gap_4.obj@38 ~S/R/7.obj@34 ~S/Badge.obj@27 "
			"~S/Gap_4.obj@2 ~S/Blank_20.obj@-2 ~S/Blank_20.obj@-22 ~S/Blank_5.obj@-42 ~S/Blank_1.obj@-47");
	}

	SECTION("A lone glyph after another run gets no end pad when the kit says so")
	{
		SignKit lone = kit;
		lone.loneEndPad = false;
		const SignKitLayout layout = LayoutKitSign(lone, Parse(kit, "{@L}A{@R}7"), 1);
		REQUIRE(layout.errors.empty());
		// Open 2, 1, A 10, 1, Close 2, red 1 before, 7 (7), no end pad = 24
		CHECK(Describe(layout, SignKitPart::Face, 0.01f) ==
			"S/L/Open.obj@-12 S/L/Gap_1.obj@-10 S/L/A.obj@-9 S/L/Gap_1.obj@1 S/L/Close.obj@2 S/R/Gap_1.obj@4 "
			"S/R/7.obj@5 ~S/Blank_20.obj@12 ~S/Blank_1.obj@-8 ~S/Blank_1.obj@-9 ~S/Blank_1.obj@-10 "
			"~S/Blank_1.obj@-11");
		CHECK(LayoutKitSign(kit, Parse(kit, "{@L}A{@R}7"), 1).width == Catch::Approx(0.26f));
	}

	SECTION("The shorter face: at the end, at the start, centred")
	{
		// Front A: 3 + 10 + 2 = 15; back A B: 28; 13 units of blank
		const SignText text = Parse(kit, "{@Y}A{@@}{@Y}AB");
		const SignKitLayout end = LayoutKitSign(kit, text, 1);
		REQUIRE(end.errors.empty());
		CHECK(Describe(end, SignKitPart::Face, 0.01f).rfind(
			"S/Y/Gap_2.obj@-14 S/Y/Gap_1.obj@-12 S/Y/A.obj@-11 S/Y/Gap_2.obj@-1 S/Blank_5.obj@1 S/Blank_5.obj@6 "
			"S/Blank_1.obj@11 S/Blank_1.obj@12 S/Blank_1.obj@13 ~", 0) == 0);

		SignKitLayoutOptions start;
		start.shorterFace = SignKitPadSide::Start;
		const SignKitLayout startLayout = LayoutKitSign(kit, text, 1, start);
		REQUIRE(startLayout.errors.empty());
		CHECK(Describe(startLayout, SignKitPart::Face, 0.01f).rfind(
			"S/Blank_5.obj@-14 S/Blank_5.obj@-9 S/Blank_1.obj@-4 S/Blank_1.obj@-3 S/Blank_1.obj@-2 "
			"S/Y/Gap_2.obj@-1 S/Y/Gap_1.obj@1 S/Y/A.obj@2 S/Y/Gap_2.obj@12 ", 0) == 0);

		// Size 2 centres it: 6 before, 7 after (the odd unit after the face)
		const SignKitLayout centred = LayoutKitSign(kit, text, 2);
		REQUIRE(centred.errors.empty());
		CHECK(centred.width == Catch::Approx(0.56f));
		CHECK(Describe(centred, SignKitPart::Face, 0.02f).rfind(
			"W/Blank_5.obj@-14 W/Blank_1.obj@-9 W/Y/Gap_2.obj@-8 W/Y/Gap_1.obj@-6 W/Y/A.obj@-5 W/Y/Gap_2.obj@5 "
			"W/Blank_5.obj@7 W/Blank_1.obj@12 W/Blank_1.obj@13 ", 0) == 0);

		// A 1 unit difference can't be centred: it goes to the side (B 17 against red A 16)
		const SignText odd = Parse(kit, "{@Y}B{@@}{@R}A");
		CHECK(Describe(LayoutKitSign(kit, odd, 2), SignKitPart::Face, 0.02f).find("~W/Blank_1.obj@-7.5") !=
			std::string::npos);
		CHECK(Describe(LayoutKitSign(kit, odd, 2, start), SignKitPart::Face, 0.02f).find("~W/Blank_1.obj@8.5") !=
			std::string::npos);
	}

	SECTION("Kit glyphs and dividers")
	{
		const SignKitLayout layout = LayoutKitSign(kit, Parse(kit, "{@Y}{logo}|A{badge}"), 1);
		INFO(Joined(layout.errors));
		REQUIRE(layout.errors.empty());
		// 3, logo 30, 3, | 3, 3, A 10 | badge 25, 4 (a lone symbol after a run keeps its end pad here)
		CHECK(Describe(layout, SignKitPart::Face, 0.01f).rfind(
			"S/Y/Gap_2.obj@-40.5 S/Y/Gap_1.obj@-38.5 S/Y/Logo.obj@-37.5 S/Y/Gap_2.obj@-7.5 S/Y/Gap_1.obj@-5.5 "
			"S/Y/Bar.obj@-4.5 S/Y/Gap_2.obj@-1.5 S/Y/Gap_1.obj@0.5 S/Y/A.obj@1.5 S/Badge.obj@11.5 "
			"S/Gap_4.obj@36.5", 0) == 0);
	}

	SECTION("Fillers the greedy split can't use still make the gap when whole pieces can")
	{
		const std::string_view gaps = "[[\"Gap_1.obj\", 1], [\"Gap_4.obj\", 4], [\"Gap_2.obj\", 2]]";
		const SignKitLoadResult variant = ParseSignKit(Edited(gaps, "[[\"Gap_4.obj\", 4], [\"Gap_3.obj\", 3]]"));
		INFO(Joined(variant.errors));
		REQUIRE(variant.kit);
		SignKit odd = *variant.kit;
		odd.colors[static_cast<size_t>(SignColor::Yellow)].startPad = 6;
		odd.colors[static_cast<size_t>(SignColor::Yellow)].endPad = 4;
		const SignKitLayout layout = LayoutKitSign(odd, Parse(odd, "{@Y}A"), 1);
		INFO(Joined(layout.errors));
		REQUIRE(layout.errors.empty());
		CHECK(Describe(layout, SignKitPart::Face, 0.01f).rfind(
			"S/Y/Gap_3.obj@-10 S/Y/Gap_3.obj@-7 S/Y/A.obj@-4 S/Y/Gap_4.obj@6 ", 0) == 0);

		// 1 unit can't be made at all: an error and no pieces
		odd.colors[static_cast<size_t>(SignColor::Yellow)].endPad = 1;
		const SignKitLayout broken = LayoutKitSign(odd, Parse(odd, "{@Y}A"), 1);
		CHECK(broken.pieces.empty());
		CHECK(broken.errors == std::vector<std::string>{ "The kit's 'gaps' fillers can't make 1 units" });
	}

	SECTION("What the kit can't show gives errors and no pieces")
	{
		const auto errors = [&kit](const std::string_view text, const int size)
		{
			const SignKitLayout layout = LayoutKitSign(kit, ParseSignText(text, kit.GetParseOptions()), size);
			CHECK(layout.pieces.empty());
			CHECK(layout.width == 0.0f);
			return layout.errors;
		};
		CHECK(errors("{@Y}A}", 1) == std::vector<std::string>{ "The sign text has errors: Unexpected }" });
		CHECK(errors("", 1) == std::vector<std::string>{ "The sign text has errors: Sign text is empty" });
		CHECK(errors("{@Y}A", 3) == std::vector<std::string>{ "The kit has no size 3" });
		CHECK(errors("{@Y}A", 0) == std::vector<std::string>{ "The kit has no size 0" });
		CHECK(errors("{@Y}AZ{@@}{@R}ZZ", 1) == std::vector<std::string>{ "The kit can't show 'Z' in yellow",
			"The kit can't show 'Z' in red" });
		CHECK(errors("{@B}12", 1) == std::vector<std::string>{ "The kit has no distance colour" });
		CHECK(errors("{@Y}A{hazard}", 1) == std::vector<std::string>{ "The kit has no 'hazard' symbol" });
	}
}

// -------------------------------------------------------
// AEP-Live's generated signs against SEDX's layout

namespace
{
	struct AepPiece
	{
		std::string path;							/* Relative to the kit folder */
		std::vector<Obj8Vertex> vertices;			/* In index order */
		std::vector<Obj8Light> lights;
	};

	struct AepPlacement
	{
		std::string path;
		bool back = false;
		float x = 0.0f;
	};

	using AepKey = std::array<int, 4>;

	AepKey KeyOf(const Obj8Vertex &v, const bool back)
	{
		const auto q = [](const float value) { return static_cast<int>(std::lround(value * 100.0f)); };
		return { q(v.position[1]), q(back ? -v.position[2] : v.position[2]), q(v.uv[0]), q(v.uv[1]) };
	}

	std::vector<Obj8Vertex> InIndexOrder(const Obj8Data &data)
	{
		std::vector<Obj8Vertex> out;
		out.reserve(data.indices.size());
		for (const uint32_t index : data.indices)
		{
			if (index < data.vertices.size())
				out.push_back(data.vertices[index]);
		}
		return out.empty() ? data.vertices : out;
	}

	/* @brief Every piece of a size folder, indexed by its first vertex (both ways round). */
	struct AepLibrary
	{
		std::vector<AepPiece> pieces;
		std::map<AepKey, std::vector<std::pair<size_t, bool>>> index;

		bool Load(const fs::path &kitFolder, const std::string &sizeFolder, std::string &error)
		{
			std::vector<fs::path> files;
			std::error_code ec;
			for (auto it = fs::recursive_directory_iterator(kitFolder / sizeFolder, ec);
				it != fs::recursive_directory_iterator(); it.increment(ec))
			{
				if (ec)
					break;
				if (it->is_regular_file(ec) && it->path().extension() == ".obj")
					files.push_back(it->path());
			}
			std::sort(files.begin(), files.end());
			for (const fs::path &file : files)
			{
				Obj8Data data;
				if (!LoadObj8(file, data, &error))
					return false;
				AepPiece piece;
				piece.path = fs::relative(file, kitFolder).generic_string();
				piece.vertices = InIndexOrder(data);
				piece.lights = data.lights;
				if (piece.vertices.empty())
					continue;
				for (const bool back : { false, true })
					index[KeyOf(piece.vertices.front(), back)].push_back({ pieces.size(), back });
				pieces.push_back(std::move(piece));
			}
			return !pieces.empty();
		}
	};

	/* @brief Where the piece lies at sign[pos..] (front or turned about +y), or nothing when it isn't there. */
	std::optional<float> Fits(const std::vector<Obj8Vertex> &sign, const size_t pos, const AepPiece &piece,
		const bool back)
	{
		if (pos + piece.vertices.size() > sign.size())
			return std::nullopt;
		const float s = back ? -1.0f : 1.0f;
		const float dx = sign[pos].position[0] - s * piece.vertices.front().position[0];
		for (size_t i = 0; i < piece.vertices.size(); ++i)
		{
			const Obj8Vertex &a = sign[pos + i];
			const Obj8Vertex &b = piece.vertices[i];
			const float expected[8] = { s * b.position[0] + dx, b.position[1], s * b.position[2], s * b.normal[0],
				b.normal[1], s * b.normal[2], b.uv[0], b.uv[1] };
			const float actual[8] = { a.position[0], a.position[1], a.position[2], a.normal[0], a.normal[1],
				a.normal[2], a.uv[0], a.uv[1] };
			for (int k = 0; k < 8; ++k)
			{
				const float tolerance = k >= 3 && k <= 5 ? 2e-3f : 2.5e-4f;
				if (std::fabs(expected[k] - actual[k]) > tolerance)
					return std::nullopt;
			}
		}
		return dx;
	}

	/* @brief True when the piece's lights, placed like the piece, are the sign's next lights. */
	bool LightsFollow(const AepPiece &piece, const bool back, const float dx, const std::vector<Obj8Light> &lights,
		const size_t next)
	{
		if (next + piece.lights.size() > lights.size())
			return false;
		const float s = back ? -1.0f : 1.0f;
		for (size_t i = 0; i < piece.lights.size(); ++i)
		{
			const Obj8Light &a = piece.lights[i];
			const Obj8Light &b = lights[next + i];
			if (a.kind != b.kind || a.params.size() != b.params.size())
				return false;
			const float position[3] = { s * a.position[0] + dx, a.position[1], s * a.position[2] };
			for (int k = 0; k < 3; ++k)
			{
				if (std::fabs(position[k] - b.position[k]) > 2e-3f)
					return false;
			}
			for (size_t k = 0; k < a.params.size(); ++k)
			{
				// LIGHT_SPILL_CUSTOM r g b a size dx dy dz width: a turned piece's direction turns with it
				const bool turns = a.kind == Obj8Light::Kind::SpillCustom && (k == 5 || k == 7);
				if (std::fabs((turns ? s : 1.0f) * a.params[k] - b.params[k]) > 2e-3f)
					return false;
			}
		}
		return true;
	}

	/* @brief The pieces a generated sign is made of, in its order; false (and why) when a vertex fits no piece. */
	bool DecodeSign(const Obj8Data &sign, const AepLibrary &library, std::vector<AepPlacement> &out, std::string &why)
	{
		const std::vector<Obj8Vertex> vertices = InIndexOrder(sign);
		size_t pos = 0;
		size_t light = 0;
		while (pos < vertices.size())
		{
			// The index keys each piece by its first vertex as placed (front, or turned), so the sign's own vertex
			// finds both; neighbouring keys catch values that round the other way
			const AepKey key = KeyOf(vertices[pos], false);
			std::vector<std::pair<std::pair<size_t, bool>, float>> found;
			std::set<std::pair<size_t, bool>> tried;
			for (int d = 0; d < 81; ++d)
			{
				const AepKey probe = { key[0] + d % 3 - 1, key[1] + d / 3 % 3 - 1, key[2] + d / 9 % 3 - 1,
					key[3] + d / 27 - 1 };
				const auto it = library.index.find(probe);
				if (it == library.index.end())
					continue;
				for (const auto &candidate : it->second)
				{
					if (!tried.insert(candidate).second)
						continue;
					const bool back = candidate.second;
					if (const std::optional<float> dx = Fits(vertices, pos, library.pieces[candidate.first], back))
						found.push_back({ candidate, *dx });
				}
			}
			if (found.empty())
			{
				why = "no piece at vertex " + std::to_string(pos);
				return false;
			}
			size_t most = 0;
			for (const auto &[candidate, dx] : found)
				most = std::max(most, library.pieces[candidate.first].vertices.size());
			std::sort(found.begin(), found.end());
			bool placed = false;
			for (const auto &[candidate, dx] : found)
			{
				const AepPiece &piece = library.pieces[candidate.first];
				if (piece.vertices.size() != most || !LightsFollow(piece, candidate.second, dx, sign.lights, light))
					continue;
				out.push_back({ piece.path, candidate.second, dx });
				light += piece.lights.size();
				pos += most;
				placed = true;
				break;
			}
			if (!placed)
			{
				why = "the lights at vertex " + std::to_string(pos) + " match no piece";
				return false;
			}
		}
		if (light != sign.lights.size())
		{
			why = std::to_string(sign.lights.size() - light) + " lights left over";
			return false;
		}
		return true;
	}

	std::string Environment(const char *name)
	{
		const char *value = std::getenv(name);
		return value ? std::string(value) : std::string();
	}
}

TEST_CASE("AEP-Live's generated signs laid out again with the AEP sign kit", "[sign][kit][sign-kit-aep]")
{
	const std::string kitFolder = Environment("SEDX_AEP_SIGN_KIT");
	const std::string liveFolder = Environment("SEDX_AEP_LIVE_DIR");
	if (kitFolder.empty() || liveFolder.empty())
		SKIP("SEDX_AEP_SIGN_KIT (the converted AEP kit) and SEDX_AEP_LIVE_DIR (AEP-Live's Resources) aren't both set");

	const SignKitLoadResult loaded = LoadSignKit(SceneryEditorX::VFS::FromUtf8(kitFolder));
	INFO(Joined(loaded.errors));
	REQUIRE(loaded.kit);
	const SignKit &kit = *loaded.kit;
	const SignParseOptions options = kit.GetParseOptions();

	// AEP-Live's file names start with its size: small, medium, large, large distance remaining
	const std::map<std::string, int> sizeCodes = { { "Sm", 1 }, { "Md", 2 }, { "Lg", 3 }, { "Ld", 4 } };
	std::map<int, AepLibrary> libraries;

	std::vector<fs::path> signs;
	std::error_code ec;
	for (const fs::directory_entry &entry : fs::directory_iterator(SceneryEditorX::VFS::FromUtf8(liveFolder), ec))
	{
		const std::string name = entry.path().filename().string();
		if (name.size() > 11 && name.ends_with("_Text.obj") && sizeCodes.contains(name.substr(0, 2)))
			signs.push_back(entry.path());
	}
	std::sort(signs.begin(), signs.end());
	REQUIRE(!signs.empty());

	size_t decoded = 0, emptyLocation = 0, unreadable = 0, matched = 0, mismatched = 0;
	std::string problems;
	const auto note = [&problems](const std::string &line)
	{
		if (std::count(problems.begin(), problems.end(), '\n') < 12)
			problems += "\n  " + line;
	};

	for (const fs::path &file : signs)
	{
		const std::string name = file.filename().string();
		const int sizeCode = sizeCodes.at(name.substr(0, 2));
		const SignKitSize &size = kit.sizes[static_cast<size_t>(sizeCode - 1)];
		REQUIRE(size.present);
		if (!libraries.contains(sizeCode))
		{
			std::string error;
			const bool loadedPieces = libraries[sizeCode].Load(kit.folder, size.folder, error);
			INFO(error);
			REQUIRE(loadedPieces);
		}

		Obj8Data sign;
		std::string why;
		std::vector<AepPlacement> pieces;
		if (!LoadObj8(file, sign, &why) || !DecodeSign(sign, libraries.at(sizeCode), pieces, why))
		{
			note(name + ": not decoded, " + why);
			continue;
		}
		++decoded;

		// The glyphs of each face, in reading order (AEP-Live writes the front, then the back)
		std::map<std::string, std::pair<SignColor, std::string>> glyphOf;
		for (size_t c = 0; c < kit.colors.size(); ++c)
		{
			const SignKitColor &color = kit.colors[c];
			if (!color.present)
				continue;
			for (const auto &[glyph, piece] : kit.glyphTables.at(color.glyphs))
			{
				std::string path = size.folder + "/" + (color.folder.empty() ? "" : color.folder + "/") + piece.piece;
				glyphOf[path] = { static_cast<SignColor>(c), glyph };
			}
		}
		const SignKitColor &location = kit.colors[static_cast<size_t>(SignColor::Location)];
		const std::string startCap = size.folder + "/" + location.folder + "/" + location.startCap.piece;
		const std::string endCap = size.folder + "/" + location.folder + "/" + location.endCap.piece;
		SignText text;
		bool emptyRun = false;
		bool inLocation = false;
		bool locationGlyphs = false;
		for (const AepPlacement &piece : pieces)
		{
			if (piece.path == startCap)
			{
				inLocation = true;
				locationGlyphs = false;
			}
			else if (piece.path == endCap)
			{
				emptyRun = emptyRun || (inLocation && !locationGlyphs);
				inLocation = false;
			}
			const auto glyph = glyphOf.find(piece.path);
			if (glyph == glyphOf.end())
				continue;
			locationGlyphs = locationGlyphs || glyph->second.first == SignColor::Location;
			(piece.back ? text.back : text.front).glyphs.push_back({ glyph->second.second, glyph->second.first, 0 });
		}
		if (emptyRun)
		{
			// "{@L}{@@}...": X-Plane draws nothing for a colour without glyphs, AEP-Live an empty location frame
			++emptyLocation;
			continue;
		}

		const std::string written = WriteSignText(text);
		const SignText parsed = ParseSignText(written, options);
		if (!parsed.IsValid() || !SameSignGlyphs(parsed, text))
		{
			++unreadable;
			note(name + ": " + written + " doesn't read back" +
				(parsed.errors.empty() ? std::string() : " (" + parsed.errors.front().message + ")"));
			continue;
		}

		// AEP-Live's trailing l / r: the shorter face's blank at its start or its end
		SignKitLayoutOptions layoutOptions;
		layoutOptions.shorterFace = name[name.size() - 10] == 'r' ? SignKitPadSide::End : SignKitPadSide::Start;
		const SignKitLayout layout = LayoutKitSign(kit, parsed, sizeCode, layoutOptions);
		std::vector<SignKitPlacement> ours;
		for (const SignKitPlacement &placement : layout.pieces)
		{
			if (placement.part != SignKitPart::Support)
				ours.push_back(placement);
		}

		std::string difference;
		if (!layout.errors.empty())
			difference = layout.errors.front();
		else if (ours.size() != pieces.size())
			difference = std::to_string(ours.size()) + " pieces, AEP-Live " + std::to_string(pieces.size());
		for (size_t i = 0; difference.empty() && i < ours.size(); ++i)
		{
			if (ours[i].piece != pieces[i].path || ours[i].back != pieces[i].back ||
				std::fabs(ours[i].x - pieces[i].x) > 1e-4f)
			{
				difference = "piece " + std::to_string(i) + ": " + ours[i].piece + (ours[i].back ? " back" : "") +
					" at " + std::to_string(ours[i].x) + ", AEP-Live " + pieces[i].path +
					(pieces[i].back ? " back" : "") + " at " + std::to_string(pieces[i].x);
			}
		}
		if (difference.empty())
			++matched;
		else
		{
			++mismatched;
			note(name + " (" + written + "): " + difference);
		}
	}

	const size_t representable = decoded - emptyLocation;
	INFO(signs.size() << " generated signs: " << decoded << " decoded, " << emptyLocation
		<< " with an empty location run SEDX's text can't express, " << unreadable << " whose text doesn't read back, "
		<< matched << " of the other " << representable << " laid out exactly like AEP-Live, " << mismatched
		<< " differ" << problems);
	WARN("AEP-Live: " << signs.size() << " signs, " << decoded << " decoded, " << emptyLocation
		<< " with an empty location run (not expressible), " << matched << " of " << representable
		<< " laid out exactly like AEP-Live");
	// Every sign must decode, and every sign SEDX's text can express must come out piece for piece the same: the
	// only ones left out are "{@L}{@@}" signs, where AEP-Live draws an empty location frame X-Plane doesn't
	CHECK(decoded == signs.size());
	CHECK(unreadable == 0);
	CHECK(mismatched == 0);
	CHECK(matched == representable);
	CHECK(emptyLocation * 20 <= signs.size());
}

// -------------------------------------------------------
