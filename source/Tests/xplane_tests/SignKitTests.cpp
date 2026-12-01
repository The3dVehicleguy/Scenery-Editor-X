/**
 * -------------------------------------------------------
 * Scenery Editor X - Tests
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * SignKitTests.cpp
 * -------------------------------------------------------
 * Sign kits (issue #116 part 4): kit glyph names in sign text, the signkit.json manifest and its errors, modular
 * layouts and merged sign objects from a made-up kit the tests write into a temp folder. With SEDX_AEP_SIGN_KIT (a
 * converted AEP kit folder) and SEDX_AEP_LIVE_DIR (AEP-Live's Resources folder) set, every sign AEP-Live generated is
 * decoded into its pieces, laid out again by SEDX and compared piece for piece, then merged by SEDX and compared with
 * AEP-Live's OBJ ([sign-kit-aep]).
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_obj8.h>
#include <SceneryEditorX/xplane/xp_obj8_writer.h>
#include <SceneryEditorX/xplane/xp_sign.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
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

	/* @brief Writes the test kit (manifest and tiny OBJ8 pieces, empty unless pieceText makes them) into the folder. */
	void WriteTestKit(const TempDir &dir, const std::string &manifest = kTestManifest,
		const std::function<std::string(const std::string &)> &pieceText = {})
	{
		dir.Write("signkit.json", manifest);
		for (const std::string &file : TestKitFiles())
			dir.Write(file, pieceText ? pieceText(file) : std::string("I\n800\nOBJ\n"));
	}

	/* @brief "../" for each folder the piece is in: the way back to the kit folder. */
	std::string UpToKit(const std::string &file)
	{
		std::string up;
		for (const char c : file)
		{
			if (c == '/')
				up += "../";
		}
		return up;
	}

	/* @brief A 0.1 x 0.2 m panel at z = 0.05 (two triangles), its normal leaning +x, from vertex `first` on. */
	std::string Panel(const int first, const float y = 0.0f)
	{
		const std::pair<float, float> corners[] = { { 0.0f, 0.0f }, { 0.1f, 0.0f }, { 0.1f, 1.0f }, { 0.0f, 1.0f } };
		std::ostringstream text;
		for (const auto &[x, v] : corners)
			text << "VT " << x << " " << y + v * 0.2f << " 0.05 0.6 0 0.8 " << x * 10.0f << " " << v << "\n";
		for (const int i : { 0, 1, 2, 0, 2, 3 })
			text << "IDX " << first + i << "\n";
		return text.str();
	}

	/*
	 * Made-up art for the test kit's pieces (none of it is AEP's): every piece one panel naming sign.png / sign_LIT.png
	 * from the kit folder. Glyphs and symbols GLOBAL_no_blend 0.5 and GLOBAL_luminance 60 (A carries a spill light, B
	 * a custom light); gaps and blanks the same at luminance 90; frame pieces spell the texture SIGN.png, cut out with
	 * ATTR_no_blend 0.5 and GLOBAL_cockpit_lit; posts are blended, with a second panel for 1000 - 3000 m.
	 */
	std::string TestPiece(const std::string &file)
	{
		const std::string up = UpToKit(file);
		const std::string name = file.substr(file.rfind('/') + 1);
		const bool frame = name.starts_with("Rail_") || name == "Cap.obj";
		std::string text = "I\n800\nOBJ\n\nTEXTURE " + up + (frame ? "SIGN.png" : "sign.png") + "\nTEXTURE_LIT " + up +
			"sign_LIT.png\nGLOBAL_specular 1\n";
		if (name == "Post.obj")
		{
			return text + "GLOBAL_luminance 60\nPOINT_COUNTS 8 0 0 12\n" + Panel(0) + Panel(4, 0.5f) +
				"ATTR_LOD 0 1000\nTRIS 0 6\nATTR_LOD 1000 3000\nTRIS 6 6\n";
		}
		if (frame)
		{
			return text + "GLOBAL_cockpit_lit\nGLOBAL_luminance 60\n" + Panel(0) +
				"ATTR_LOD 0 1000\nATTR_no_blend 0.5\nTRIS 0 6\n";
		}

		const bool filler = name.starts_with("Blank_") || name.starts_with("Gap_");
		text += std::string("GLOBAL_no_blend 0.5\nGLOBAL_luminance ") + (filler ? "90" : "60") +
			"\nPOINT_COUNTS 4 0 0 6\n" + Panel(0) + "ATTR_LOD 0 1000\nTRIS 0 6\n";
		if (name == "A.obj")
			text += "LIGHT_SPILL_CUSTOM 0.05 0.1 0.06 1 0.9 0.8 1 2 0.6 0 0.8 0.1 none\n";
		if (name == "B.obj")
			text += "LIGHT_CUSTOM 0.02 0.03 0.04 1 1 1 1 0.5 0 0 1 1 none\n";
		return text;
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

	SECTION("The id xplane names X-Plane's own signs: no kit can take it, in any case")
	{
		CHECK(std::string(XPLANE_SIGN_KIT_ID) == "xplane");
		for (const std::string_view id : { "xplane", "XPlane", "XPLANE", "xPlAnE" })
		{
			INFO(id);
			CHECK(IsXPlaneSignKitId(id));
			const SignKitLoadResult result = ParseSignKit(Edited("\"test-kit\"", "\"" + std::string(id) + "\""));
			CHECK_FALSE(result.kit);
			REQUIRE(result.errors.size() == 1);
			CHECK(result.errors.front() == "id must not be \"xplane\" in any case (it names X-Plane's own signs)");
		}
		for (const std::string_view id : { "xplane-kit", "x-plane", "xplanes", "my.xplane", "" })
			CHECK_FALSE(IsXPlaneSignKitId(id));
		CHECK(ParseSignKit(Edited("\"test-kit\"", "\"xplane-kit\"")).kit);

		// From a folder too
		TempDir dir;
		WriteTestKit(dir, Edited("\"test-kit\"", "\"XPlane\""));
		const SignKitLoadResult loaded = LoadSignKit(dir.path);
		CHECK_FALSE(loaded.kit);
		CHECK(HasError(loaded.errors, "id must not be \"xplane\""));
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

		// The id names the kit's export folder: names VFS::CheckPortableName refuses are refused here, so a kit that
		// loads can always be imported and exported
		const std::vector<std::pair<std::string, std::string>> unportable = {
			{ "CON", "id can't name the kit's export folder: \"CON\" is a reserved name on Windows" },
			{ "nul.signs", "id can't name the kit's export folder: \"nul.signs\" is a reserved name on Windows" },
			{ "com1", "id can't name the kit's export folder: \"com1\" is a reserved name on Windows" },
			{ "kit.", "id can't name the kit's export folder: Windows doesn't allow names ending in a dot or a "
				"space" },
			{ "..", "id can't name the kit's export folder: \"..\" isn't a usable name" },
			{ std::string(256, 'k'), "id can't name the kit's export folder: the name is longer than 255 "
				"characters" },
		};
		for (const auto &[id, error] : unportable)
		{
			INFO(id);
			CHECK(SceneryEditorX::VFS::CheckPortableName(id) != "");
			const SignKitLoadResult result = ParseSignKit(Edited("\"test-kit\"", "\"" + id + "\""));
			CHECK_FALSE(result.kit);
			CHECK(result.errors == std::vector<std::string>{ error });
		}
		for (const std::string_view id : { "con-signs", "com10", "kit.v2", "a", ".kit" })
		{
			INFO(id);
			CHECK(ParseSignKit(Edited("\"test-kit\"", "\"" + std::string(id) + "\"")).kit);
		}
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
		// Pads are per sign size, 1 to 5
		for (const std::string_view key : { "x", "0", "6", "20", "01", "" })
		{
			INFO(key);
			const SignKitLoadResult result = ParseSignKit(Edited("\"pads\": { \"1\"",
				"\"pads\": { \"" + std::string(key) + "\""));
			CHECK_FALSE(result.kit);
			CHECK(result.errors == std::vector<std::string>{ "pads." + std::string(key) +
				" is not a sign size (1 to 5)" });
		}
		const SignKitLoadResult five = ParseSignKit(Edited("\"pads\": { \"1\": \"lib/pad.obj\"",
			"\"pads\": { \"1\": \"lib/pad.obj\", \"5\": \"lib/big pad.obj\""));
		REQUIRE(five.kit);
		CHECK(five.kit->pads == std::map<int, std::string>{ { 1, "lib/pad.obj" }, { 5, "lib/big pad.obj" } });
		CHECK(HasError(ParseSignKit(Edited("\"lib/pad.obj\"", "\"\"")).errors, "pads.1 must be a library path"));
	}

	SECTION("A spacing table row for any glyph after any glyph is refused: that gap is defaultGap")
	{
		SignKitLoadResult result = ParseSignKit(Edited("[\"flat\", \"*\", 0]", "[\"*\", \"*\", 2]"));
		CHECK_FALSE(result.kit);
		CHECK(result.errors == std::vector<std::string>{ "spacing.table.1 is [\"*\", \"*\", gap], which is never "
			"used: put that gap in spacing.defaultGap" });

		// In a colour's own spacing too; "*" against a class, and "*" as a glyph of a pair, are fine
		result = ParseSignKit(Edited("\"joinPrevious\": true", "\"joinPrevious\": true, \"spacing\": { \"table\": "
			"[[\"*\", \"*\", 1]] }"));
		CHECK(result.errors == std::vector<std::string>{ "colors.fixed.spacing.table.0 is [\"*\", \"*\", gap], "
			"which is never used: put that gap in colors.fixed.spacing.defaultGap" });
		CHECK(ParseSignKit(Edited("[\"flat\", \"*\", 0]", "[\"*\", \"flat\", 0]")).kit);
		CHECK(ParseSignKit(Edited("[\"7\", \"7\", 5]", "[\"*\", \"*\", 5]")).kit);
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
			{ "\"Cap.obj\"", "\"x/./Cap.obj\"" },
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

	SECTION("Paths name files and folders every system can have")
	{
		// Made on Linux or macOS, a kit must still open on Windows
		const std::vector<std::pair<std::string_view, std::string_view>> names = {
			{ "\"A.obj\"", "\"CON.obj\"" },
			{ "\"folder\": \"S\"", "\"folder\": \"nul\"" },
			{ "\"7.obj\"", "\"Y./7.obj\"" },
			{ "\"Arrow.obj\"", "\"Arrow.obj \"" },
			{ "\"Cap.obj\"", "\"Ca|p.obj\"" },
		};
		for (const auto &[from, to] : names)
		{
			const SignKitLoadResult result = ParseSignKit(Edited(from, to));
			INFO(to);
			INFO(Joined(result.errors));
			CHECK_FALSE(result.kit);
			CHECK(HasError(result.errors, "can't be a file or folder name on every system"));
		}
		// Punctuation that is fine everywhere stays fine (",.obj", "-.obj" are real glyph pieces)
		CHECK(ParseSignKit(Edited("\"A.obj\"", "\",.obj\"")).kit);
		CHECK(ParseSignKit(Edited("\"A.obj\"", "\"-.obj\"")).kit);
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
		{
			// Every colour the manifest describes, at both its sizes
			const SignKitLoadResult whole = LoadSignKit(dir.path);
			REQUIRE(whole.kit);
			CHECK(whole.kit->sizes[0].colors == std::array<bool, 5>{ true, true, true, false, true });
			CHECK(whole.kit->sizes[1].colors == std::array<bool, 5>{ true, true, true, false, true });
		}

		// A colour that has some of its glyph pieces at a size needs them all, and its other pieces; so does what
		// every sign of a size is built on
		fs::remove(dir.path / "S" / "Y" / "B.obj");
		fs::remove(dir.path / "W" / "Post.obj");
		SignKitLoadResult result = LoadSignKit(dir.path);
		CHECK_FALSE(result.kit);
		CHECK(result.errors ==
			std::vector<std::string>{ "Missing piece file: S/Y/B.obj", "Missing piece file: W/Post.obj" });

		// At most 20 named: size 2 keeps one glyph piece of each colour, so each needs the rest (37 files)
		fs::remove_all(dir.path / "W");
		for (const char *const keep : { "W/Y/A.obj", "W/R/A.obj", "W/L/A.obj", "W/Stop.obj" })
			dir.Write(keep, "I\n800\nOBJ\n");
		result = LoadSignKit(dir.path);
		REQUIRE(result.errors.size() == 21);
		CHECK(result.errors[0] == "Missing piece file: S/Y/B.obj");
		CHECK(result.errors.back() == "... and 18 more missing piece files");

		// A size with none of the colours' glyph pieces offers nothing: the kit doesn't load
		fs::remove_all(dir.path / "W");
		WriteTestKit(dir);
		fs::remove_all(dir.path / "S");
		result = LoadSignKit(dir.path);
		CHECK(result.errors == std::vector<std::string>{ "sizes.1 has none of the colours' glyph pieces (its folder "
			"is 'S')" });

		fs::remove(dir.path / "signkit.json");
		result = LoadSignKit(dir.path);
		REQUIRE(result.errors.size() == 1);
		CHECK(HasError(result.errors, "signkit.json could not be read"));
	}

	SECTION("A size offers the colours whose glyph pieces are in its folders")
	{
		// Size 1 has no red pieces, size 2 no symbols (nor the fillers only symbols use): the kit loads
		TempDir dir;
		WriteTestKit(dir);
		fs::remove_all(dir.path / "S" / "R");
		for (const char *const piece : { "Stop.obj", "Badge.obj", "Gap_1.obj", "Gap_2.obj", "Gap_4.obj" })
			fs::remove(dir.path / "W" / piece);
		const SignKitLoadResult result = LoadSignKit(dir.path);
		INFO(Joined(result.errors));
		REQUIRE(result.kit);
		const SignKit &kit = *result.kit;
		CHECK(kit.sizes[0].colors == std::array<bool, 5>{ true, false, true, false, true });
		CHECK(kit.sizes[1].colors == std::array<bool, 5>{ true, true, true, false, false });
		CHECK(kit.OffersColor(1, SignColor::Yellow));
		CHECK_FALSE(kit.OffersColor(1, SignColor::Red));
		CHECK(kit.OffersColor(2, SignColor::Red));
		CHECK_FALSE(kit.OffersColor(2, SignColor::Fixed));
		CHECK_FALSE(kit.OffersColor(1, SignColor::Distance));	// No distance colour at all
		CHECK_FALSE(kit.OffersColor(3, SignColor::Yellow));		// No size 3
		CHECK_FALSE(kit.OffersColor(0, SignColor::Yellow));

		// Signs of those colours at those sizes can't be laid out, and the palette greys their glyphs, saying why
		const auto layoutErrors = [&kit](const std::string_view text, const int size)
		{
			const SignKitLayout layout = LayoutKitSign(kit, ParseSignText(text, kit.GetParseOptions()), size);
			CHECK(layout.pieces.empty());
			return layout.errors;
		};
		CHECK(layoutErrors("{@Y}A{@@}{@R}A", 1) == std::vector<std::string>{ "The kit has no red pieces at size 1" });
		CHECK(layoutErrors("{@Y}A{badge}", 2) == std::vector<std::string>{ "The kit has no symbols at size 2" });
		CHECK(LayoutKitSign(kit, Parse(kit, "{@Y}A{@@}{@R}A"), 2).errors.empty());
		CHECK(LayoutKitSign(kit, Parse(kit, "{@Y}A{badge}"), 1).errors.empty());
		std::string why;
		CHECK_FALSE(CanKitShowGlyph(kit, "A", SignColor::Red, 1, &why));
		CHECK(why == "The kit has no red pieces at size 1");
		CHECK_FALSE(CanKitShowGlyph(kit, "badge", SignColor::Fixed, 2, &why));
		CHECK(why == "The kit has no symbols at size 2");
		CHECK(CanKitShowGlyph(kit, "A", SignColor::Red, 2, &why));
		CHECK(DescribeKitLayoutError("test-kit", "The kit has no red pieces at size 1") ==
			"kit 'test-kit' has no red pieces at size 1");

		// A parsed kit reads no files: every size offers every colour it describes
		const SignKit parsed = LoadTestKit();
		CHECK(parsed.sizes[0].colors == std::array<bool, 5>{ true, true, true, true, true });
		CHECK(parsed.OffersColor(1, SignColor::Red));
		CHECK_FALSE(parsed.OffersColor(1, SignColor::Distance));
	}

	SECTION("A colour no size offers keeps the kit from loading, and so do missing structural pieces")
	{
		TempDir dir;
		WriteTestKit(dir);
		fs::remove_all(dir.path / "S" / "L");
		fs::remove_all(dir.path / "W" / "L");
		SignKitLoadResult result = LoadSignKit(dir.path);
		CHECK(result.errors == std::vector<std::string>{ "colors.location has its glyph pieces in no size's folder "
			"(its folder is 'L' in each)" });

		// Blank fillers, frame and support are needed at every size that offers a colour
		WriteTestKit(dir);
		fs::remove(dir.path / "S" / "Blank_5.obj");
		fs::remove(dir.path / "S" / "Rail_8.obj");
		fs::remove(dir.path / "W" / "Cap.obj");
		result = LoadSignKit(dir.path);
		CHECK(result.errors == std::vector<std::string>{ "Missing piece file: S/Blank_5.obj",
			"Missing piece file: S/Rail_8.obj", "Missing piece file: W/Cap.obj" });

		// A colour's fillers and caps are needed where it has glyph pieces
		WriteTestKit(dir);
		fs::remove(dir.path / "W" / "L" / "Close.obj");
		fs::remove(dir.path / "S" / "Y" / "Gap_4.obj");
		result = LoadSignKit(dir.path);
		CHECK(result.errors == std::vector<std::string>{ "Missing piece file: S/Y/Gap_4.obj",
			"Missing piece file: W/L/Close.obj" });
	}
}

TEST_CASE("The sign kit a sign is drawn with (the scene's rule)", "[sign][kit]")
{
	AptSign sign;
	const auto resolve = [&sign](const std::string &own, const std::string_view airportDefault)
	{
		sign.kit = own;
		return ResolveSignKit(sign, airportDefault);
	};

	// No default: X-Plane's signs unless the sign names a kit; "xplane" in any case is X-Plane's sign
	CHECK(resolve("", "") == "");
	CHECK(resolve("aep", "") == "aep");
	CHECK(resolve("xplane", "") == "");
	CHECK(resolve("XPlane", "") == "");

	// A default kit: signs without one follow it, signs naming one keep it, "xplane" keeps X-Plane's sign
	CHECK(resolve("", "aep") == "aep");
	CHECK(resolve("plain", "aep") == "plain");
	CHECK(resolve("xplane", "aep") == "");
	CHECK(resolve("XPLANE", "aep") == "");

	// A default spelled "xplane" (a hand edit) is X-Plane's signs; ids are returned as written, whatever the padding
	CHECK(resolve("", "xplane") == "");
	CHECK(resolve("", "XPlane") == "");
	CHECK(resolve("plain", "xplane") == "plain");
	sign.kitPadding = AptSignKitPadding::End;
	CHECK(resolve("Plain", "") == "Plain");
	CHECK(resolve("", "Test-Kit") == "Test-Kit");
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

	SECTION("A row-20 sign's own padding choice")
	{
		const SignText text = Parse(kit, "{@Y}A{@@}{@Y}AB");
		const auto faces = [&text](const SignKit &with, const SignKitLayoutOptions &options)
		{
			const SignKitLayout layout = LayoutKitSign(with, text, 1, options);
			INFO(Joined(layout.errors));
			REQUIRE(layout.errors.empty());
			return Describe(layout, SignKitPart::Face, 0.01f);
		};
		SignKitLayoutOptions atStart;
		atStart.shorterFace = SignKitPadSide::Start;
		SignKitLayoutOptions atEnd;
		atEnd.shorterFace = SignKitPadSide::End;
		REQUIRE(faces(kit, atStart) != faces(kit, atEnd));

		AptSign sign;
		CHECK(sign.kitPadding == AptSignKitPadding::Default);
		CHECK_FALSE(GetSignKitLayoutOptions(sign).shorterFace);
		sign.kitPadding = AptSignKitPadding::Start;
		CHECK(GetSignKitLayoutOptions(sign).shorterFace == SignKitPadSide::Start);
		CHECK(faces(kit, GetSignKitLayoutOptions(sign)) == faces(kit, atStart));
		sign.kitPadding = AptSignKitPadding::End;
		CHECK(GetSignKitLayoutOptions(sign).shorterFace == SignKitPadSide::End);
		CHECK(faces(kit, GetSignKitLayoutOptions(sign)) == faces(kit, atEnd));

		// Default is the kit's choice, whichever it is; the sign's own choice wins over it
		const SignKitLoadResult startKit =
			ParseSignKit(Edited("\"shorterFace\": \"end\"", "\"shorterFace\": \"start\""));
		REQUIRE(startKit.kit);
		sign.kitPadding = AptSignKitPadding::Default;
		CHECK(faces(kit, GetSignKitLayoutOptions(sign)) == faces(kit, atEnd));
		CHECK(faces(*startKit.kit, GetSignKitLayoutOptions(sign)) == faces(kit, atStart));
		sign.kitPadding = AptSignKitPadding::End;
		CHECK(faces(*startKit.kit, GetSignKitLayoutOptions(sign)) == faces(kit, atEnd));

		// The viewport and an export key a sign's object on its resolved padding: the kit's default and the same
		// side named by the sign share one object; the other side doesn't
		sign.size = 1;
		sign.kitPadding = AptSignKitPadding::Default;
		const KitSignKey byKit = MakeKitSignKey(kit, sign, text);
		sign.kitPadding = AptSignKitPadding::End;
		const KitSignKey named = MakeKitSignKey(kit, sign, text);
		sign.kitPadding = AptSignKitPadding::Start;
		const KitSignKey other = MakeKitSignKey(kit, sign, text);
		CHECK(byKit.padding == SignKitPadSide::End);
		CHECK(byKit.ToString("k") == named.ToString("k"));
		CHECK(byKit.GetObjectName() == named.GetObjectName());
		CHECK(byKit.GetObjectName() != other.GetObjectName());
		CHECK(byKit.ToString("k") != byKit.ToString("j"));
		CHECK(byKit.ToString("k") == "k\n1\nend\n" + WriteSignText(text));
		const std::string name = byKit.GetObjectName();
		CHECK(name.starts_with("sign-1-"));
		CHECK(name.ends_with(".obj"));
		CHECK(name.size() == std::string("sign-1-0123456789abcdef.obj").size());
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
		CHECK(broken.errors == std::vector<std::string>{ "The kit can't make 1 unit from its 'gaps' fillers" });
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

TEST_CASE("Kit sign messages read naturally after the kit's id", "[sign][kit]")
{
	const SignKit kit = LoadTestKit();
	const auto described = [&kit](const std::string_view text, const int size, const SignKit *with = nullptr)
	{
		const SignKit &by = with ? *with : kit;
		const SignKitLayout layout = LayoutKitSign(by, ParseSignText(text, by.GetParseOptions()), size);
		REQUIRE(layout.errors.size() == 1);
		return DescribeKitLayoutError("test-kit", layout.errors.front());
	};

	SECTION("Every layout error")
	{
		CHECK(described("{@Y}A}", 1) == "kit 'test-kit': the sign text has errors: Unexpected }");
		CHECK(described("{@Y}A", 3) == "kit 'test-kit' has no size 3");
		CHECK(described("{@Y}Z", 1) == "kit 'test-kit' can't show 'Z' in yellow");
		CHECK(described("{@B}12", 1) == "kit 'test-kit' has no distance colour");
		CHECK(described("{@Y}A{hazard}", 1) == "kit 'test-kit' has no 'hazard' symbol");
		CHECK(DescribeKitLayoutError("test-kit", "The sign has no glyphs") == "kit 'test-kit': the sign has no glyphs");

		// No symbols at all; none at a size (LoadSignKit decides that from the files: here by hand)
		SignKit plain = kit;
		plain.colors[static_cast<size_t>(SignColor::Fixed)].present = false;
		CHECK(described("{@Y}A{safety}", 1, &plain) == "kit 'test-kit' has no symbols");
		SignKit sparse = kit;
		sparse.sizes[1].colors[static_cast<size_t>(SignColor::Fixed)] = false;
		sparse.sizes[1].colors[static_cast<size_t>(SignColor::Location)] = false;
		CHECK(described("{@Y}A{safety}", 2, &sparse) == "kit 'test-kit' has no symbols at size 2");
		CHECK(described("{@L}A", 2, &sparse) == "kit 'test-kit' has no location pieces at size 2");

		// Fillers, the shorter face's blank and the frame that can't make a length
		SignKit gaps = kit;
		gaps.colors[static_cast<size_t>(SignColor::Yellow)].endPad = 3.5f;
		CHECK(described("{@Y}A", 1, &gaps) == "kit 'test-kit' can't make 3.5 units from its 'gaps' fillers");
		gaps.colors[static_cast<size_t>(SignColor::Yellow)].startPad = 4.0f;
		gaps.colors[static_cast<size_t>(SignColor::Yellow)].endPad = 1.0f;
		gaps.fillers["gaps"] = { { "Gap_4.obj", 4.0f } };
		CHECK(described("{@Y}A", 1, &gaps) == "kit 'test-kit' can't make 1 unit from its 'gaps' fillers");
		SignKit blanks = kit;
		blanks.fillers["blanks"] = { { "Blank_5.obj", 5.0f } };
		CHECK(described("{@Y}AB", 1, &blanks) ==
			"kit 'test-kit' can't make the shorter face's 28 units from its 'blanks' fillers");
		SignKit frame = kit;
		frame.frame = { { "Rail_8.obj", 8.0f } };
		CHECK(described("{@Y}AB", 1, &frame) == "kit 'test-kit' can't make the sign's 28 units from its frame pieces");

		// Any other wording: the kit's id, a colon, the message's first word in lower case unless it isn't a word
		CHECK(DescribeKitLayoutError("k", "The kit's frame is odd") == "kit 'k': its frame is odd");
		CHECK(DescribeKitLayoutError("k", "Its pieces draw nothing") == "kit 'k': its pieces draw nothing");
		CHECK(DescribeKitLayoutError("k", "LOD trouble") == "kit 'k': LOD trouble");
		CHECK(DescribeKitLayoutError("k", "X-Plane can't") == "kit 'k': X-Plane can't");
		CHECK(DescribeKitLayoutError("k", "") == "kit 'k': ");
	}

	SECTION("Merge errors and warnings")
	{
		// A parsed kit has no folder to read its pieces from
		const SignKitLayout layout = LayoutKitSign(kit, Parse(kit, "{@Y}A"), 1);
		SignKitPieceCache cache;
		Obj8Data object;
		std::string error;
		REQUIRE_FALSE(BuildKitSignObject(kit, layout, cache, object, &error));
		CHECK(DescribeKitMergeError("test-kit", error) == "kit 'test-kit': its pieces can't be merged: the kit wasn't "
			"loaded from a folder, so its pieces can't be read");
		CHECK(DescribeKitMergeError("k", "Piece 'S/Y/A.obj' names other textures than 'S/Y/B.obj': TEXTURE_LIT "
			"'a.png', not 'b.png'") == "kit 'k': its pieces can't be merged: piece 'S/Y/A.obj' names other textures "
			"than 'S/Y/B.obj': TEXTURE_LIT 'a.png', not 'b.png'");
		CHECK(DescribeKitMergeError("k", "Missing piece file: S/Y/A.obj") ==
			"kit 'k': its pieces can't be merged: missing piece file: S/Y/A.obj");
		const SignKitLayout broken = LayoutKitSign(kit, Parse(kit, "{@Y}A"), 3);
		REQUIRE_FALSE(BuildKitSignObject(kit, broken, cache, object, &error));
		CHECK(DescribeKitMergeError("k", error) ==
			"kit 'k': its pieces can't be merged: the sign's layout has errors: the kit has no size 3");

		// Warnings name their setting first and keep its spelling
		CHECK(DescribeKitLayoutError("k", "GLOBAL_luminance 60 for the whole sign (most of its glyphs have it), not "
			"90 as its fillers have") == "kit 'k': GLOBAL_luminance 60 for the whole sign (most of its glyphs have "
			"it), not 90 as its fillers have");
		CHECK(DescribeKitLayoutError("k", "The pieces' LODs overlap and don't all start at 0 (0-50, 10-100 m): "
			"X-Plane may not draw them as each piece alone") == "kit 'k': the pieces' LODs overlap and don't all "
			"start at 0 (0-50, 10-100 m): X-Plane may not draw them as each piece alone");
		CHECK(DescribeKitLayoutError("k", "Some pieces have LODs (ATTR_LOD) and some don't") ==
			"kit 'k': some pieces have LODs (ATTR_LOD) and some don't");
	}
}

namespace
{
	/* @brief Path parts joined with '/', empty ones left out (as the layout names pieces). */
	std::string JoinPath(const std::initializer_list<std::string_view> parts)
	{
		std::string out;
		for (const std::string_view part : parts)
		{
			if (part.empty())
				continue;
			if (!out.empty())
				out += '/';
			out += part;
		}
		return out;
	}

	/**
	 * @brief Why a layout's glyph pieces aren't where its glyphs are; empty when they are. Every glyph of both faces
	 * has exactly one face placement naming it, with the piece and width the kit's table gives it in its colour (the
	 * colour's widthExtra included). Along each face in reading order (the front from -x to +x, the back from +x to
	 * -x) the face's pieces don't overlap, stay inside the sign's width and meet the glyphs in their order. Frame
	 * and support placements name no glyph.
	 */
	std::string GlyphMappingProblem(const SignKit &kit, const SignText &text, const int sizeCode,
		const SignKitLayout &layout)
	{
		constexpr float kTolerance = 1e-4f;
		const SignKitSize &size = kit.sizes[static_cast<size_t>(sizeCode - 1)];
		const float half = layout.width * 0.5f;
		for (const SignKitPlacement &placement : layout.pieces)
		{
			if (placement.part != SignKitPart::Face && placement.glyph != -1)
				return "the frame or support piece " + placement.piece + " names glyph " +
					std::to_string(placement.glyph);
		}
		for (const bool back : { false, true })
		{
			const SignSide &side = back ? text.back : text.front;
			const std::string face = back ? "back" : "front";
			struct Span
			{
				float from = 0.0f;
				float to = 0.0f;
				int glyph = -1;
				std::string piece;
			};
			std::vector<Span> spans;
			std::vector<int> found(side.glyphs.size(), 0);
			for (const SignKitPlacement &placement : layout.pieces)
			{
				if (placement.part != SignKitPart::Face || placement.back != back)
					continue;
				// Reading order: the back's pieces cover [x - w, x], read from +x
				const float from = back ? 0.0f - placement.x : placement.x;
				spans.push_back({ from, from + placement.width, placement.glyph, placement.piece });
				if (placement.glyph < 0)
					continue;
				if (static_cast<size_t>(placement.glyph) >= side.glyphs.size())
					return face + ": " + placement.piece + " names glyph " + std::to_string(placement.glyph);
				++found[static_cast<size_t>(placement.glyph)];
				const SignGlyph &glyph = side.glyphs[static_cast<size_t>(placement.glyph)];
				const SignKitColor &color = kit.colors[static_cast<size_t>(glyph.color)];
				const SignKitPiece &piece = kit.glyphTables.at(color.glyphs).at(glyph.name);
				const std::string expected = JoinPath({ size.folder, color.folder, piece.piece });
				if (placement.piece != expected)
					return face + " glyph " + glyph.name + ": " + placement.piece + ", not " + expected;
				const float width = (piece.width + color.widthExtra) * size.unit;
				if (std::fabs(placement.width - width) > kTolerance)
				{
					return face + " glyph " + glyph.name + ": " + std::to_string(placement.width) + " m wide, not " +
						std::to_string(width);
				}
			}
			for (size_t g = 0; g < found.size(); ++g)
			{
				if (found[g] != 1)
					return face + " glyph " + std::to_string(g) + " has " + std::to_string(found[g]) + " pieces";
			}
			std::sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) { return a.from < b.from; });
			int last = -1;
			for (size_t i = 0; i < spans.size(); ++i)
			{
				if (spans[i].from < -half - kTolerance || spans[i].to > half + kTolerance)
					return face + ": " + spans[i].piece + " is outside the sign";
				if (i + 1 < spans.size() && spans[i].to > spans[i + 1].from + kTolerance)
					return face + ": " + spans[i].piece + " overlaps " + spans[i + 1].piece;
				if (spans[i].glyph >= 0)
				{
					if (spans[i].glyph <= last)
						return face + ": glyph " + std::to_string(spans[i].glyph) + " is out of reading order";
					last = spans[i].glyph;
				}
			}
		}
		return {};
	}
}

TEST_CASE("Sign kit layouts: each glyph's piece", "[sign][kit]")
{
	const SignKit kit = LoadTestKit();

	SECTION("Glyph pieces name their glyph and say how wide they are; nothing else names one")
	{
		const SignKitLayout layout = LayoutKitSign(kit, Parse(kit, "{@Y}AB{@@}{@R}77"), 1);
		REQUIRE(layout.errors.empty());
		std::vector<std::string> glyphs;
		for (const SignKitPlacement &placement : layout.pieces)
		{
			if (placement.glyph < 0)
				continue;
			std::ostringstream text;
			text << (placement.back ? "~" : "") << placement.glyph << ":" << placement.piece << "@" <<
				std::round(placement.x * 1000.0f) / 10.0f << "+" << std::round(placement.width * 1000.0f) / 10.0f;
			glyphs.push_back(text.str());
		}
		// Front A at -11 units (10 wide), B at 0 (12); back red 7s 7 wide (6 + 1), the first at the back's start
		// (3 units in from +14, the back read from +x), 4 units apart (5 - 1)
		CHECK(glyphs == std::vector<std::string>{ "0:S/Y/A.obj@-11+10", "1:S/Y/B.obj@0+12", "~0:S/R/7.obj@11+7",
			"~1:S/R/7.obj@0+7" });
		for (const SignKitPlacement &placement : layout.pieces)
		{
			if (placement.part == SignKitPart::Frame && placement.piece == "S/Rail_8.obj")
				CHECK(placement.width == Catch::Approx(0.08f));
			if (placement.part == SignKitPart::Frame && placement.piece == "S/Cap.obj")
				CHECK(placement.width == 0.0f);
			if (placement.part == SignKitPart::Support)
				CHECK(placement.width == 0.0f);
			const bool filler = placement.piece.find("Gap_") != std::string::npos ||
				placement.piece.find("Blank_") != std::string::npos;
			if (filler)
			{
				CHECK(placement.glyph == -1);
				CHECK(placement.width > 0.0f);
			}
		}
	}

	SECTION("Every glyph of both faces is in its piece, in reading order")
	{
		SignKitLayoutOptions start;
		start.shorterFace = SignKitPadSide::Start;
		SignKitLayoutOptions end;
		end.shorterFace = SignKitPadSide::End;
		for (const std::string_view text : { "{@Y}AB", "{@L}A{@Y}{^l}B{safety}{@@}{@R}77{badge}", "{@Y}{logo}|A{badge}",
			"{@Y}A{@@}{@Y}AB", "{@Y}B{@@}{@R}A", "{@@}{@L}AB|7", "{@R}7{@@}{@Y}B{^l}{@L}A" })
		{
			for (const int size : { 1, 2 })
			{
				for (const SignKitLayoutOptions &options : { start, end })
				{
					const SignText sign = Parse(kit, text);
					const SignKitLayout layout = LayoutKitSign(kit, sign, size, options);
					INFO(text << " at size " << size << (options.shorterFace == SignKitPadSide::Start ? ", start" :
						", end"));
					INFO(Joined(layout.errors));
					REQUIRE(layout.errors.empty());
					CHECK(GlyphMappingProblem(kit, sign, size, layout) == "");
				}
			}
		}
	}

	SECTION("What a kit can show, glyph by glyph, as LayoutKitSign says it")
	{
		std::string why;
		CHECK(CanKitShowGlyph(kit, "A", SignColor::Yellow, 1, &why));
		CHECK(why.empty());
		CHECK(CanKitShowGlyph(kit, "logo", SignColor::Red, 2));
		CHECK(CanKitShowGlyph(kit, "safety", SignColor::Fixed, 1));
		const auto refused = [&kit](const std::string_view name, const SignColor color, const int size)
		{
			std::string reason;
			CHECK_FALSE(CanKitShowGlyph(kit, name, color, size, &reason));
			return reason;
		};
		CHECK(refused("Z", SignColor::Yellow, 1) == "The kit can't show 'Z' in yellow");
		CHECK(refused("1", SignColor::Distance, 1) == "The kit has no distance colour");
		CHECK(refused("hazard", SignColor::Fixed, 1) == "The kit has no 'hazard' symbol");
		CHECK(refused("A", SignColor::Yellow, 3) == "The kit has no size 3");
		CHECK(refused("A", SignColor::Yellow, 0) == "The kit has no size 0");

		// The same verdict as laying out a sign of that one glyph, for every glyph X-Plane's text allows
		for (const SignColor color : { SignColor::Yellow, SignColor::Red, SignColor::Location, SignColor::Fixed })
		{
			for (const std::string &name : GetPaletteGlyphs(color == SignColor::Fixed ? color : SignColor::Yellow))
			{
				if (!CanShowGlyph(name, color) || name == "|")
					continue;
				SignText one;
				one.front.glyphs.push_back({ name, color, 0 });
				const SignKitLayout layout = LayoutKitSign(kit, one, 1);
				INFO(name);
				std::string reason;
				CHECK(CanKitShowGlyph(kit, name, color, 1, &reason) == layout.errors.empty());
				if (!layout.errors.empty())
					CHECK(layout.errors.front() == reason);
			}
		}
	}
}

// -------------------------------------------------------
// Merged sign objects

namespace
{
	/* @brief The made-up kit with its art (TestPiece), loaded from the folder. */
	SignKit LoadArtKit(const TempDir &dir)
	{
		WriteTestKit(dir, kTestManifest, TestPiece);
		const SignKitLoadResult result = LoadSignKit(dir.path);
		INFO(Joined(result.errors));
		REQUIRE(result.kit);
		return *result.kit;
	}

	SignKitLayout HandLayout(std::vector<SignKitPlacement> pieces)
	{
		SignKitLayout layout;
		layout.pieces = std::move(pieces);
		return layout;
	}

	/* @brief The text with one piece of it replaced (the piece must be in it). */
	std::string Replaced(std::string text, const std::string_view from, const std::string_view to)
	{
		const size_t at = text.find(from);
		REQUIRE(at != std::string::npos);
		text.replace(at, from.size(), to);
		return text;
	}

	struct Bounds
	{
		std::array<float, 3> min = { INFINITY, INFINITY, INFINITY };
		std::array<float, 3> max = { -INFINITY, -INFINITY, -INFINITY };
	};

	Bounds BoundsOf(const Obj8Data &data)
	{
		Bounds bounds;
		for (const Obj8Vertex &v : data.vertices)
		{
			for (int k = 0; k < 3; ++k)
			{
				bounds.min[k] = std::min(bounds.min[k], v.position[k]);
				bounds.max[k] = std::max(bounds.max[k], v.position[k]);
			}
		}
		return bounds;
	}

	/* @brief What differs between two objects in what a merged sign holds (floats exactly); empty when nothing. */
	std::string ObjectDifference(const Obj8Data &a, const Obj8Data &b)
	{
		const auto same = [](const auto &x, const auto &y)
		{
			return std::equal(std::begin(x), std::end(x), std::begin(y));
		};
		if (a.texture != b.texture || a.textureLit != b.textureLit || a.textureNormal != b.textureNormal ||
			a.normalRatio != b.normalRatio || a.normalMetalness != b.normalMetalness)
		{
			return "textures";
		}
		if (a.hasGlobalNoBlend != b.hasGlobalNoBlend || a.globalNoBlend != b.globalNoBlend ||
			a.hasGlobalShadowBlend != b.hasGlobalShadowBlend || a.globalShadowBlend != b.globalShadowBlend ||
			a.globalNoShadow != b.globalNoShadow || a.hasGlobalSpecular != b.hasGlobalSpecular ||
			a.globalSpecular != b.globalSpecular || a.globalLuminance != b.globalLuminance ||
			a.globalCockpitLit != b.globalCockpitLit || a.globalTintAlbedo != b.globalTintAlbedo ||
			a.globalTintEmissive != b.globalTintEmissive)
		{
			return "object globals";
		}
		if (a.vertices.size() != b.vertices.size())
			return "vertex count";
		for (size_t i = 0; i < a.vertices.size(); ++i)
		{
			const Obj8Vertex &x = a.vertices[i];
			const Obj8Vertex &y = b.vertices[i];
			if (!same(x.position, y.position) || !same(x.normal, y.normal) || !same(x.uv, y.uv))
				return "vertex " + std::to_string(i);
		}
		if (a.indices != b.indices)
			return "indices";
		if (a.lods.size() != b.lods.size())
			return "LOD count";
		for (size_t i = 0; i < a.lods.size(); ++i)
		{
			if (a.lods[i].nearDistance != b.lods[i].nearDistance || a.lods[i].farDistance != b.lods[i].farDistance)
				return "LOD " + std::to_string(i);
		}
		if (a.batches.size() != b.batches.size())
			return "batch count";
		for (size_t i = 0; i < a.batches.size(); ++i)
		{
			const Obj8Batch &x = a.batches[i];
			const Obj8Batch &y = b.batches[i];
			const bool sameRanges = x.ranges.size() == y.ranges.size() && std::equal(x.ranges.begin(), x.ranges.end(),
				y.ranges.begin(), [](const Obj8Batch::Range &r, const Obj8Batch::Range &s)
				{
					return r.offset == s.offset && r.count == s.count;
				});
			if (x.lod != y.lod || x.node != y.node || !(x.state == y.state) || !sameRanges)
				return "batch " + std::to_string(i);
		}
		if (a.lights.size() != b.lights.size())
			return "light count";
		for (size_t i = 0; i < a.lights.size(); ++i)
		{
			const Obj8Light &x = a.lights[i];
			const Obj8Light &y = b.lights[i];
			if (x.kind != y.kind || x.name != y.name || !same(x.position, y.position) || x.params != y.params ||
				x.dataref != y.dataref || x.lod != y.lod)
			{
				return "light " + std::to_string(i);
			}
		}
		return {};
	}

	/* @brief Each triangle turns the way its first vertex's normal faces (a turned piece must not mirror). */
	bool TrianglesFaceTheirNormals(const Obj8Data &data)
	{
		for (size_t t = 0; t + 2 < data.indices.size(); t += 3)
		{
			const float *a = data.vertices[data.indices[t]].position;
			const float *b = data.vertices[data.indices[t + 1]].position;
			const float *c = data.vertices[data.indices[t + 2]].position;
			const float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
			const float v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
			const float cross[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
			const float *n = data.vertices[data.indices[t]].normal;
			if (cross[0] * n[0] + cross[1] * n[1] + cross[2] * n[2] <= 0.0f)
				return false;
		}
		return true;
	}
}

TEST_CASE("Kit sign objects", "[sign][kit][object]")
{
	TempDir dir;
	const SignKit kit = LoadArtKit(dir);
	SignKit merging = kit;		/* Supports in the sign's object */
	merging.support.merge = true;
	SignKitPieceCache cache;
	using Catch::Approx;
	constexpr double kMargin = 1e-6;

	SECTION("Front pieces move, back pieces turn about +y with their normals and lights")
	{
		const SignKitLayout layout = HandLayout({ { "S/Y/A.obj", -0.3f, false, SignKitPart::Face },
			{ "S/Y/A.obj", 0.4f, true, SignKitPart::Face }, { "S/Y/B.obj", 0.2f, true, SignKitPart::Face } });
		Obj8Data object;
		std::string error;
		REQUIRE(BuildKitSignObject(kit, layout, cache, object, &error));
		INFO(Joined(object.warnings));
		CHECK(object.warnings.empty());

		// Piece vertex 1 is (0.1, 0, 0.05), normal (0.6, 0, 0.8), uv (1, 0)
		REQUIRE(object.vertices.size() == 12);
		const Obj8Vertex &front = object.vertices[1];
		CHECK(front.position[0] == Approx(-0.2).margin(kMargin));
		CHECK(front.position[2] == Approx(0.05).margin(kMargin));
		CHECK((front.normal[0] == 0.6f && front.normal[2] == 0.8f));
		const Obj8Vertex &back = object.vertices[5];
		CHECK(back.position[0] == Approx(0.3).margin(kMargin));
		CHECK(back.position[1] == 0.0f);
		CHECK(back.position[2] == Approx(-0.05).margin(kMargin));
		CHECK((back.normal[0] == -0.6f && back.normal[1] == 0.0f && back.normal[2] == -0.8f));
		CHECK((back.uv[0] == 1.0f && back.uv[1] == 0.0f));
		CHECK(TrianglesFaceTheirNormals(object));
		CHECK(object.indices == std::vector<uint32_t>{ 0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 8, 9, 10, 8, 10, 11 });

		// Front A covers [-0.3, -0.2], back A [0.3, 0.4], back B [0.1, 0.2]
		const Bounds bounds = BoundsOf(object);
		CHECK(bounds.min[0] == Approx(-0.3).margin(kMargin));
		CHECK(bounds.max[0] == Approx(0.4).margin(kMargin));
		CHECK((bounds.min[1] == 0.0f && bounds.max[1] == Approx(0.2).margin(kMargin)));
		CHECK((bounds.min[2] == Approx(-0.05).margin(kMargin) && bounds.max[2] == Approx(0.05).margin(kMargin)));

		// One state, one LOD: one batch, its indices one range
		REQUIRE(object.lods.size() == 1);
		CHECK((object.lods[0].nearDistance == 0.0f && object.lods[0].farDistance == 1000.0f));
		REQUIRE(object.batches.size() == 1);
		REQUIRE(object.batches[0].ranges.size() == 1);
		CHECK((object.batches[0].ranges[0].offset == 0 && object.batches[0].ranges[0].count == 18));
		CHECK(object.batches[0].lod == 0);

		// A's spill light moves; on the back it turns with its aim (dx, dz). B's custom light only moves
		REQUIRE(object.lights.size() == 3);
		const Obj8Light &frontSpill = object.lights[0];
		CHECK(frontSpill.kind == Obj8Light::Kind::SpillCustom);
		CHECK(frontSpill.position[0] == Approx(-0.25).margin(kMargin));
		CHECK(frontSpill.params == std::vector<float>{ 1.0f, 0.9f, 0.8f, 1.0f, 2.0f, 0.6f, 0.0f, 0.8f, 0.1f });
		const Obj8Light &backSpill = object.lights[1];
		CHECK(backSpill.position[0] == Approx(0.35).margin(kMargin));
		CHECK(backSpill.position[1] == Approx(0.1).margin(kMargin));
		CHECK(backSpill.position[2] == Approx(-0.06).margin(kMargin));
		CHECK(backSpill.params == std::vector<float>{ 1.0f, 0.9f, 0.8f, 1.0f, 2.0f, -0.6f, 0.0f, -0.8f, 0.1f });
		CHECK(backSpill.lod == 0);
		const Obj8Light &custom = object.lights[2];
		CHECK(custom.kind == Obj8Light::Kind::Custom);
		CHECK(custom.position[0] == Approx(0.18).margin(kMargin));
		CHECK(custom.position[2] == Approx(-0.04).margin(kMargin));
		CHECK(custom.params == std::vector<float>{ 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.0f, 0.0f, 1.0f, 1.0f });

		// Textures from the kit folder; the pieces' GLOBAL_no_blend in the batch and on the object again
		CHECK(object.texture == "sign.png");
		CHECK(object.textureLit == "sign_LIT.png");
		CHECK((object.hasGlobalNoBlend && object.globalNoBlend == 0.5f));
		CHECK((!object.batches[0].state.blend && object.batches[0].state.alphaCutoff == 0.5f));
		CHECK((object.hasGlobalSpecular && object.globalSpecular == 1.0f && object.globalLuminance == 60.0f));
	}

	SECTION("A laid out sign: one batch per LOD and state, LODs unioned, supports in or out")
	{
		const SignKitLayout layout = LayoutKitSign(kit, Parse(kit, "{@Y}AB"), 1);
		REQUIRE(layout.errors.empty());
		size_t vertices = 0;
		size_t posts = 0;
		for (const SignKitPlacement &placement : layout.pieces)
		{
			vertices += placement.part == SignKitPart::Support ? 8 : 4;
			posts += placement.part == SignKitPart::Support ? 1 : 0;
		}
		REQUIRE(posts == 3);

		// The kit says support.merge: the posts are in the sign's object
		Obj8Data object;
		std::string error;
		REQUIRE(BuildKitSignObject(merging, layout, cache, object, &error));
		CHECK(object.vertices.size() == vertices);
		CHECK(TrianglesFaceTheirNormals(object));

		// 0 - 1000 from every piece, 1000 - 3000 from the posts' far panel
		REQUIRE(object.lods.size() == 2);
		CHECK((object.lods[1].nearDistance == 1000.0f && object.lods[1].farDistance == 3000.0f));

		// Glyphs, fillers and frame (GLOBAL_no_blend or ATTR_no_blend 0.5) in one batch; blended posts in one per LOD
		REQUIRE(object.batches.size() == 3);
		CHECK((object.batches[0].lod == 0 && !object.batches[0].state.blend));
		CHECK((object.batches[1].lod == 0 && object.batches[1].state.blend));
		CHECK((object.batches[2].lod == 1 && object.batches[2].state.blend));
		uint32_t offset = 0;
		for (const Obj8Batch &batch : object.batches)
		{
			REQUIRE(batch.ranges.size() == 1);
			CHECK(batch.ranges[0].offset == offset);
			offset += batch.ranges[0].count;
		}
		CHECK(offset == object.indices.size());
		CHECK(object.indices.size() == (vertices - 8 * posts) / 4 * 6 + posts * 12);
		CHECK_FALSE(object.hasGlobalNoBlend);

		// The frame spells its texture SIGN.png: the same file, written as the first piece spells it
		CHECK(object.texture == "sign.png");

		// The fillers' luminance and the frame's cockpit lighting aren't the glyphs': the glyphs' values (though the
		// fillers outnumber them on the faces), two warnings naming the kinds of piece that differ, not the pieces
		INFO(Joined(object.warnings));
		CHECK((object.globalLuminance == 60.0f && !object.globalCockpitLit));
		CHECK(object.warnings == std::vector<std::string>{
			"GLOBAL_luminance 60 for the whole sign (most of its glyphs have it), not 90 as its fillers and blank "
			"pieces have",
			"GLOBAL_cockpit_lit off for the whole sign (most of its glyphs have it), not on as its frame pieces "
			"have" });

		// Another sign of the kit with the same differences gets the same words (the export and the log count
		// them once per kit), whichever pieces it uses
		Obj8Data other;
		REQUIRE(BuildKitSignObject(merging, LayoutKitSign(kit, Parse(kit, "{@Y}7{^l}{@@}{@Y}BAB"), 1), cache, other,
			&error));
		CHECK(other.warnings == object.warnings);

		// Other glyphs, caps and supports are named too, each other value in the order the layout brings it: B and
		// the location caps at 70, the posts at 80
		TempDir varied;
		WriteTestKit(varied, kTestManifest, [](const std::string &file)
		{
			std::string text = TestPiece(file);
			const bool seventy = file.ends_with("/L/Open.obj") || file.ends_with("/L/Close.obj") ||
				file.ends_with("/B.obj");
			const std::string_view from = "GLOBAL_luminance 60";
			if (seventy || file.ends_with("/Post.obj"))
				text.replace(text.find(from), from.size(), seventy ? "GLOBAL_luminance 70" : "GLOBAL_luminance 80");
			return text;
		});
		const SignKitLoadResult loaded = LoadSignKit(varied.path);
		REQUIRE(loaded.kit);
		SignKit variedKit = *loaded.kit;
		variedKit.support.merge = true;
		SignKitPieceCache variedCache;
		Obj8Data kinds;
		REQUIRE(BuildKitSignObject(variedKit, LayoutKitSign(variedKit, Parse(variedKit, "{@L}AB{@Y}7"), 1), variedCache,
			kinds, &error));
		INFO(Joined(kinds.warnings));
		CHECK(kinds.warnings == std::vector<std::string>{
			"GLOBAL_luminance 60 for the whole sign (most of its glyphs have it), not 70 as its other glyphs and caps "
			"have, nor 90 as its fillers and blank pieces have, nor 80 as its supports have",
			"GLOBAL_cockpit_lit off for the whole sign (most of its glyphs have it), not on as its frame pieces "
			"have" });

		// By default the posts are objects of their own: one LOD, one batch, every batch cut out, so the object is
		// GLOBAL_no_blend again
		Obj8Data bare;
		REQUIRE(BuildKitSignObject(kit, layout, cache, bare, &error));
		CHECK(bare.vertices.size() == vertices - 8 * posts);
		CHECK(bare.lods.size() == 1);
		CHECK(bare.batches.size() == 1);
		CHECK((bare.hasGlobalNoBlend && bare.globalNoBlend == 0.5f));
	}

	SECTION("Merged signs write and read back the same")
	{
		const std::vector<SignKitLayout> layouts = {
			LayoutKitSign(kit, Parse(kit, "{@L}A{@Y}{^l}B{safety}{@@}{@R}77{badge}"), 1),
			LayoutKitSign(kit, Parse(kit, "{@Y}AB{@@}{@Y}BA"), 2),
			HandLayout({ { "S/Y/A.obj", -0.3f, false, SignKitPart::Face },
				{ "S/Y/A.obj", 0.4f, true, SignKitPart::Face }, { "S/Y/B.obj", 0.2f, true, SignKitPart::Face } })
		};
		for (const SignKitLayout &layout : layouts)
		{
			REQUIRE(layout.errors.empty());
			const SignKit *const kits[] = { &kit, &merging };
			for (const SignKit *withPosts : kits)
			{
				Obj8Data object;
				std::string error;
				REQUIRE(BuildKitSignObject(*withPosts, layout, cache, object, &error));
				std::string text;
				REQUIRE(WriteObj8(object, text, &error));
				Obj8Data back;
				REQUIRE(ParseObj8(text, back, &error));
				CHECK(ObjectDifference(object, back).empty());
				INFO(ObjectDifference(object, back));
				std::string again;
				REQUIRE(WriteObj8(back, again, &error));
				CHECK(again == text);
			}
		}
	}

	SECTION("What can't be merged is refused, naming the piece")
	{
		const auto refused = [&kit](const SignKitLayout &layout)
		{
			SignKitPieceCache fresh;
			Obj8Data object;
			object.vertices.resize(1);
			std::string error;
			CHECK_FALSE(BuildKitSignObject(kit, layout, fresh, object, &error));
			CHECK(object.vertices.empty());
			CHECK(object.warnings.empty());
			return error;
		};
		const SignKitLayout ab = HandLayout({ { "S/Y/A.obj", 0.0f, false, SignKitPart::Face },
			{ "S/Y/B.obj", 0.1f, false, SignKitPart::Face } });
		const std::string pieceB = TestPiece("S/Y/B.obj");

		// Other textures, unless the kit names the textures its signs use (below)
		dir.Write("S/Y/B.obj", Replaced(pieceB, "sign_LIT.png", "other_LIT.png"));
		CHECK(refused(ab) == "Piece 'S/Y/B.obj' names other textures than 'S/Y/A.obj': TEXTURE_LIT "
			"'other_LIT.png', not 'sign_LIT.png'");
		Obj8Data object;
		std::string error;

		// Animation, and anything else WriteObj8 wouldn't write
		dir.Write("S/Y/B.obj", "I\n800\nOBJ\n" + Panel(0) + "ANIM_begin\nANIM_trans 0 0 0 0 0 1 0 1 sim/x\nTRIS 0 6\n"
			"ANIM_end\n");
		CHECK(refused(ab).starts_with("Piece 'S/Y/B.obj' can't be part of a sign: Animated object"));
		dir.Write("S/Y/B.obj", pieceB + "ATTR_cockpit\nTRIS 0 6\n");
		CHECK(refused(ab).starts_with("Piece 'S/Y/B.obj' can't be part of a sign: Batch 1: cockpit geometry"));

		// A named light can't be turned: refused on the back, fine on the front
		dir.Write("S/Y/B.obj", pieceB + "LIGHT_NAMED airplane_beacon 0 0.1 0.05\n");
		CHECK(refused(HandLayout({ { "S/Y/B.obj", 0.1f, true, SignKitPart::Face } })) ==
			"Piece 'S/Y/B.obj' is placed on the back, and its LIGHT_NAMED 'airplane_beacon' can't be turned with it "
			"(its aim, if it has one, is in its name)");
		SignKitPieceCache reread;
		REQUIRE(BuildKitSignObject(kit, ab, reread, object, &error));
		CHECK(object.lights.back().kind == Obj8Light::Kind::Named);

		// Missing pieces, textures outside the kit folder
		CHECK(refused(HandLayout({ { "S/Y/Missing.obj", 0.0f, false, SignKitPart::Face } })) ==
			"Missing piece file: S/Y/Missing.obj");
		dir.Write("S/Y/B.obj", Replaced(pieceB, "TEXTURE ../../sign.png", "TEXTURE ../../../sign.png"));
		CHECK(refused(ab) ==
			"Piece 'S/Y/B.obj' names TEXTURE '../../../sign.png', which isn't inside the kit folder");

		// Layouts with nothing to merge
		CHECK(refused(SignKitLayout{}) == "The sign's layout has no pieces");
		SignKitLayout broken;
		broken.errors.push_back("The kit has no size 3");
		CHECK(refused(broken) == "The sign's layout has errors: the kit has no size 3");
		CHECK(refused(HandLayout({ { "S/Post.obj", 0.0f, false, SignKitPart::Support } })) ==
			"The sign has no pieces but its supports, which the kit places as objects of their own");
	}

	SECTION("A kit that names its textures: the pieces' own texture lines are ignored")
	{
		const SignKitLoadResult named = ParseSignKit(Replaced(kTestManifest, "\"minCount\": 2 },",
			"\"minCount\": 2 }, \"textures\": { \"day\": \"art/kit.png\", \"lit\": \"art/kit_LIT.png\", "
			"\"normal\": \"art/kit_NML.png\", \"normalMetalness\": true },"));
		INFO(Joined(named.errors));
		REQUIRE(named.kit);
		SignKit textured = *named.kit;
		textured.folder = kit.folder;
		const SignKitTextures &textures = textured.textures;
		CHECK((textures.present && textures.day == "art/kit.png" && textures.lit == "art/kit_LIT.png" &&
			textures.normal == "art/kit_NML.png" && textures.normalMetalness));

		// Other textures, even one outside the kit folder: the kit's are used, without a warning
		dir.Write("S/Y/B.obj", Replaced(TestPiece("S/Y/B.obj"),
			"TEXTURE ../../sign.png\nTEXTURE_LIT ../../sign_LIT.png", "TEXTURE ../../../other.png"));
		const SignKitLayout ab = HandLayout({ { "S/Y/A.obj", 0.0f, false, SignKitPart::Face },
			{ "S/Y/B.obj", 0.1f, false, SignKitPart::Face } });
		Obj8Data object;
		std::string error;
		CHECK_FALSE(BuildKitSignObject(kit, ab, cache, object, &error));
		REQUIRE(BuildKitSignObject(textured, ab, cache, object, &error));
		CHECK((object.texture == "art/kit.png" && object.textureLit == "art/kit_LIT.png"));
		CHECK((object.textureNormal == "art/kit_NML.png" && object.normalMetalness && object.normalRatio == 1.0f));
		CHECK(object.warnings.empty());
		std::string text;
		REQUIRE(WriteObj8(object, text, &error));
		CHECK(text.find("TEXTURE art/kit.png\nTEXTURE_LIT art/kit_LIT.png\nTEXTURE_NORMAL art/kit_NML.png\n"
			"NORMAL_METALNESS\n") != std::string::npos);
	}

	SECTION("Manifest fields for merged signs: textures and support.merge")
	{
		const auto errors = [](const std::string_view textures)
		{
			const SignKitLoadResult result = ParseSignKit(Replaced(kTestManifest, "\"minCount\": 2 },",
				"\"minCount\": 2 }, \"textures\": " + std::string(textures) + ","));
			CHECK_FALSE(result.kit);
			return Joined(result.errors);
		};
		CHECK(errors("{ \"lit\": \"a.png\" }") == "textures.day is missing\n");
		CHECK(errors("{ \"day\": \"../a.png\" }").starts_with("textures.day must be a path inside the kit folder"));
		CHECK(errors("{ \"day\": \"a.png\", \"lit\": \"\" }") == "textures.lit must not be empty\n");
		CHECK(errors("{ \"day\": \"a.png\", \"normalMetalness\": true }") ==
			"textures.normalMetalness needs textures.normal\n");
		CHECK(errors("{ \"day\": \"a.png\", \"normal\": \"n.png\", \"normalMetalness\": 1 }") ==
			"textures.normalMetalness must be true or false\n");
		CHECK(errors("\"a.png\"") == "textures must be an object\n");

		CHECK_FALSE(kit.textures.present);
		CHECK_FALSE(kit.support.merge);
		const SignKitLoadResult merge = ParseSignKit(Replaced(kTestManifest, "\"minCount\": 2",
			"\"minCount\": 2, \"merge\": true"));
		REQUIRE(merge.kit);
		CHECK(merge.kit->support.merge);
		const SignKitLoadResult bad = ParseSignKit(Replaced(kTestManifest, "\"minCount\": 2",
			"\"minCount\": 2, \"merge\": \"yes\""));
		CHECK(Joined(bad.errors) == "support.merge must be true or false\n");
	}

	SECTION("Pieces are read once, case-insensitively, and failures are remembered")
	{
		const SignKitLayout spellings = HandLayout({ { "s/y/a.obj", 0.0f, false, SignKitPart::Face },
			{ "S/Y/A.obj", 0.2f, false, SignKitPart::Face }, { "S/Y/A.obj", 0.4f, false, SignKitPart::Face } });
		Obj8Data object;
		std::string error;
		REQUIRE(BuildKitSignObject(kit, spellings, cache, object, &error));
		CHECK(object.vertices.size() == 12);
		CHECK(cache.GetSize() == 2);

		CHECK(cache.Get(kit, "S/Y/Missing.obj", &error) == nullptr);
		CHECK(error == "Missing piece file: S/Y/Missing.obj");
		dir.Write("S/Y/Missing.obj", TestPiece("S/Y/A.obj"));
		CHECK(cache.Get(kit, "S/Y/Missing.obj") == nullptr);
		cache.Clear();
		CHECK(cache.GetSize() == 0);
		CHECK(cache.Get(kit, "S/Y/Missing.obj") != nullptr);

		CHECK(cache.Get(kit, "../A.obj", &error) == nullptr);
		CHECK(error == "The piece path '../A.obj' isn't inside the kit folder");
		CHECK(cache.Get(LoadTestKit(), "S/Y/A.obj", &error) == nullptr);
		CHECK(error == "The kit wasn't loaded from a folder, so its pieces can't be read");
	}

	SECTION("Warnings for LODs X-Plane may draw otherwise than each piece alone")
	{
		// Posts in 0 - 50 and 50 - 1000 against the glyphs' 0 - 1000: overlapping, not all from 0
		dir.Write("S/Post.obj", Replaced(Replaced(TestPiece("S/Post.obj"), "ATTR_LOD 0 1000", "ATTR_LOD 0 50"),
			"ATTR_LOD 1000 3000", "ATTR_LOD 50 1000"));
		const SignKitLayout layout = HandLayout({ { "S/Y/A.obj", 0.0f, false, SignKitPart::Face },
			{ "S/Post.obj", 0.0f, false, SignKitPart::Support } });
		Obj8Data object;
		std::string error;
		REQUIRE(BuildKitSignObject(merging, layout, cache, object, &error));
		CHECK(object.warnings == std::vector<std::string>{ "The pieces' LODs overlap and don't all start at 0 "
			"(0-1000, 0-50, 50-1000 m): X-Plane may not draw them as each piece alone" });

		// A piece outside any LOD among pieces in LODs
		dir.Write("S/Y/B.obj", Replaced(TestPiece("S/Y/B.obj"), "ATTR_LOD 0 1000\n", ""));
		const SignKitLayout mixed = HandLayout({ { "S/Y/A.obj", 0.0f, false, SignKitPart::Face },
			{ "S/Y/B.obj", 0.1f, false, SignKitPart::Face } });
		REQUIRE(BuildKitSignObject(kit, mixed, cache, object, &error));
		CHECK(object.warnings == std::vector<std::string>{ "Some pieces have LODs (ATTR_LOD) and some don't: the "
			"geometry and lights outside any LOD show at every distance" });
		CHECK(object.batches.size() == 2);
	}
}

// -------------------------------------------------------
// Flat views

namespace
{
	/*
	 * @brief A panel from (x0, y0) to (x1, y1) at z, its first vertex `first`: its corners clockwise as seen from +z
	 * when it faces the front (OBJ8's front faces are clockwise), else as seen from -z.
	 */
	std::string ViewPanel(const int first, const float x0, const float x1, const float y0, const float y1,
		const float z, const bool facesFront)
	{
		std::ostringstream text;
		const std::pair<float, float> corners[] = { { x0, y0 }, { x0, y1 }, { x1, y1 }, { x1, y0 } };
		for (const auto &[x, y] : corners)
		{
			text << "VT " << x << " " << y << " " << z << " 0 0 " << (facesFront ? 1 : -1) << " " <<
				(x - x0) / (x1 - x0) << " " << (y - y0) / (y1 - y0) << "\n";
		}
		const std::array<int, 6> clockwise = { 0, 1, 2, 0, 2, 3 };
		const std::array<int, 6> other = { 0, 2, 1, 0, 3, 2 };
		for (const int i : facesFront ? clockwise : other)
			text << "IDX " << first + i << "\n";
		return text.str();
	}

	/*
	 * Made-up art for the flat views (none of it is AEP's): every piece a 0.1 x 0.2 m face panel from y = 0.3 at
	 * z = 0.05 facing +z and a rear panel at z = -0.04 facing -z, in its 0 - 1000 m LOD, plus a panel higher up for
	 * 1000 - 3000 m that no view shows; posts are one ATTR_no_cull panel from the ground (both sides show).
	 */
	std::string ViewPiece(const std::string &file)
	{
		const std::string name = file.substr(file.rfind('/') + 1);
		const std::string text = "I\n800\nOBJ\n\nTEXTURE " + UpToKit(file) + "sign.png\n";
		if (name == "Post.obj")
		{
			return text + "POINT_COUNTS 4 0 0 6\n" + ViewPanel(0, -0.01f, 0.01f, 0.0f, 0.3f, 0.0f, true) +
				"ATTR_no_cull\nTRIS 0 6\n";
		}
		return text + "POINT_COUNTS 12 0 0 18\n" + ViewPanel(0, 0.0f, 0.1f, 0.3f, 0.5f, 0.05f, true) +
			ViewPanel(4, 0.0f, 0.1f, 0.3f, 0.5f, -0.04f, false) + ViewPanel(8, 0.0f, 0.1f, 0.6f, 0.7f, 0.05f, true) +
			"ATTR_LOD 0 1000\nTRIS 0 12\nATTR_LOD 1000 3000\nTRIS 12 6\n";
	}

	/* @brief Twice the triangle's signed area in its view: negative when its corners run clockwise. */
	float SignedArea(const SignKitViewTriangle &t)
	{
		return (t.x[1] - t.x[0]) * (t.y[2] - t.y[0]) - (t.x[2] - t.x[0]) * (t.y[1] - t.y[0]);
	}

	/* @brief The x range of a view's triangles of one placement kind (glyph, part, back piece). */
	std::pair<float, float> RangeOf(const SignKitView &view, const std::function<bool(const SignKitViewTriangle &)> &of)
	{
		std::pair<float, float> range = { INFINITY, -INFINITY };
		for (const SignKitViewTriangle &triangle : view.triangles)
		{
			if (!of(triangle))
				continue;
			for (const float x : triangle.x)
			{
				range.first = std::min(range.first, x);
				range.second = std::max(range.second, x);
			}
		}
		return range;
	}

	/**
	 * @brief Why a sign's flat views don't show its glyphs where they read; empty when they do: each view has
	 * triangles and one span per glyph of its face, its glyphs left to right in reading order, each span with art
	 * (its y range not empty).
	 */
	std::string ViewProblem(const SignText &text, const SignKitElevation &elevation)
	{
		for (const bool back : { false, true })
		{
			const SignKitView &view = back ? elevation.back : elevation.front;
			const SignSide &side = back ? text.back : text.front;
			const std::string face = back ? "back" : "front";
			if (view.triangles.empty())
				return face + ": no triangles";
			if (view.glyphs.size() != side.glyphs.size())
			{
				return face + ": " + std::to_string(view.glyphs.size()) + " spans for " +
					std::to_string(side.glyphs.size()) + " glyphs";
			}
			for (size_t i = 0; i < view.glyphs.size(); ++i)
			{
				const SignKitGlyphSpan &span = view.glyphs[i];
				if (span.glyph != i)
					return face + ": glyph " + std::to_string(span.glyph) + " is span " + std::to_string(i);
				if (!(span.x1 > span.x0) || !(span.y1 > span.y0))
					return face + ": glyph " + std::to_string(i) + " has an empty span";
			}
		}
		return {};
	}
}

TEST_CASE("Kit sign flat views", "[sign][kit][object]")
{
	TempDir dir;
	WriteTestKit(dir, kTestManifest, ViewPiece);
	const SignKitLoadResult loaded = LoadSignKit(dir.path);
	INFO(Joined(loaded.errors));
	REQUIRE(loaded.kit);
	const SignKit &kit = *loaded.kit;
	SignKitPieceCache cache;
	using Catch::Approx;

	SECTION("Each view shows the sides facing it, nearest last, the back's x turned so it isn't mirrored")
	{
		SignKitPlacement front{ "S/Y/A.obj", -0.3f, false, SignKitPart::Face, 0, 0.1f };
		SignKitPlacement back{ "S/Y/A.obj", 0.4f, true, SignKitPart::Face, 0, 0.1f };
		const SignKitElevation elevation = BuildKitSignElevation(kit, HandLayout({ front, back }), cache);
		INFO(Joined(elevation.errors));
		CHECK(elevation.errors.empty());
		CHECK(elevation.texture == "sign.png");

		// From the front: the front piece's face (z 0.05) over the back piece's rear turned to face it (z 0.04)
		REQUIRE(elevation.front.triangles.size() == 4);
		CHECK((elevation.front.triangles[0].backPiece && elevation.front.triangles[1].backPiece));
		CHECK((!elevation.front.triangles[2].backPiece && !elevation.front.triangles[3].backPiece));
		CHECK((elevation.front.triangles[0].depth == Approx(0.04f) && elevation.front.triangles[3].depth ==
			Approx(0.05f)));
		const auto frontFace = RangeOf(elevation.front, [](const SignKitViewTriangle &t) { return !t.backPiece; });
		CHECK((frontFace.first == Approx(-0.3f) && frontFace.second == Approx(-0.2f)));
		const auto turnedRear = RangeOf(elevation.front, [](const SignKitViewTriangle &t) { return t.backPiece; });
		CHECK((turnedRear.first == Approx(0.3f) && turnedRear.second == Approx(0.4f)));

		// From behind: the back piece's face, read left to right (x turned), over the front piece's rear
		REQUIRE(elevation.back.triangles.size() == 4);
		CHECK((elevation.back.triangles[0].depth == Approx(0.04f) && elevation.back.triangles[3].depth ==
			Approx(0.05f)));
		const auto backFace = RangeOf(elevation.back, [](const SignKitViewTriangle &t) { return t.backPiece; });
		CHECK((backFace.first == Approx(-0.4f) && backFace.second == Approx(-0.3f)));
		const auto frontRear = RangeOf(elevation.back, [](const SignKitViewTriangle &t) { return !t.backPiece; });
		CHECK((frontRear.first == Approx(0.2f) && frontRear.second == Approx(0.3f)));

		// Every triangle clockwise as its viewer sees it; the far LOD's panel (y 0.6 - 0.7) in neither view
		for (const SignKitView *view : { &elevation.front, &elevation.back })
		{
			for (const SignKitViewTriangle &triangle : view->triangles)
			{
				CHECK(SignedArea(triangle) < 0.0f);
				for (const float y : triangle.y)
					CHECK(y <= 0.5f + 1e-6f);
			}
		}
		CHECK((elevation.minX == Approx(-0.4f) && elevation.maxX == Approx(0.4f)));
		CHECK((elevation.minY == Approx(0.3f) && elevation.maxY == Approx(0.5f)));

		// The glyph spans: the width the layout gives, the art's height
		REQUIRE(elevation.front.glyphs.size() == 1);
		const SignKitGlyphSpan &a = elevation.front.glyphs[0];
		CHECK((a.glyph == 0 && a.x0 == Approx(-0.3f) && a.x1 == Approx(-0.2f)));
		CHECK((a.y0 == Approx(0.3f) && a.y1 == Approx(0.5f)));
		REQUIRE(elevation.back.glyphs.size() == 1);
		CHECK((elevation.back.glyphs[0].x0 == Approx(-0.4f) && elevation.back.glyphs[0].x1 == Approx(-0.3f)));
		CHECK((elevation.front.faceX0 == Approx(-0.3f) && elevation.front.faceX1 == Approx(-0.2f)));
		CHECK((elevation.front.faceY0 == Approx(0.3f) && elevation.front.faceY1 == Approx(0.5f)));
	}

	SECTION("A laid out sign: glyphs in reading order on both views, supports from both sides")
	{
		const SignText text = Parse(kit, "{@Y}AB{@@}{@L}B7{@Y}{^l}");
		const SignKitLayout layout = LayoutKitSign(kit, text, 1);
		REQUIRE(layout.errors.empty());
		const SignKitElevation elevation = BuildKitSignElevation(kit, layout, cache);
		INFO(Joined(elevation.errors));
		CHECK(elevation.errors.empty());
		CHECK(ViewProblem(text, elevation) == "");

		// Each span is its placement's width, turned for the back
		for (const SignKitPlacement &placement : layout.pieces)
		{
			if (placement.glyph < 0)
				continue;
			const SignKitView &view = placement.back ? elevation.back : elevation.front;
			const SignKitGlyphSpan &span = view.glyphs[static_cast<size_t>(placement.glyph)];
			const float x0 = placement.back ? -placement.x : placement.x;
			CHECK((span.x0 == Approx(x0) && span.x1 == Approx(x0 + placement.width)));
		}
		// The back reads B 7 ^l from the left: B's span is left of ^l's
		CHECK(elevation.back.glyphs.front().x0 < elevation.back.glyphs.back().x0);

		// ATTR_no_cull posts: both sides, in both views (two triangles each)
		const auto posts = std::count_if(layout.pieces.begin(), layout.pieces.end(),
			[](const SignKitPlacement &p) { return p.part == SignKitPart::Support; });
		REQUIRE(posts >= 2);
		for (const SignKitView *view : { &elevation.front, &elevation.back })
		{
			const auto shown = std::count_if(view->triangles.begin(), view->triangles.end(),
				[](const SignKitViewTriangle &t) { return t.part == SignKitPart::Support; });
			CHECK(shown == posts * 2);
		}
		CHECK(elevation.minY == Approx(0.0f));
		CHECK(std::is_sorted(elevation.front.triangles.begin(), elevation.front.triangles.end(),
			[](const SignKitViewTriangle &a, const SignKitViewTriangle &b) { return a.depth < b.depth; }));
	}

	SECTION("A layout with errors draws nothing; a piece that can't be read is left out, saying so")
	{
		SignKitLayout broken;
		broken.errors.push_back("The kit has no size 3");
		const SignKitElevation none = BuildKitSignElevation(kit, broken, cache);
		CHECK(none.front.triangles.empty());
		CHECK(none.errors == std::vector<std::string>{ "The sign's layout has errors: the kit has no size 3" });

		const SignKitElevation partly = BuildKitSignElevation(kit, HandLayout({
			{ "S/Y/Missing.obj", 0.0f, false, SignKitPart::Face, 0, 0.1f },
			{ "S/Y/A.obj", 0.1f, false, SignKitPart::Face, 1, 0.1f } }), cache);
		CHECK(partly.errors == std::vector<std::string>{ "Missing piece file: S/Y/Missing.obj" });
		CHECK(partly.front.triangles.size() == 2);
		REQUIRE(partly.front.glyphs.size() == 2);
		// The unread glyph keeps its span, with the face's height
		CHECK((partly.front.glyphs[0].y0 == Approx(0.3f) && partly.front.glyphs[0].y1 == Approx(0.5f)));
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

namespace
{
	/* @brief One of AEP-Live's generated signs that SEDX lays out piece for piece as AEP-Live did. */
	struct AepMatch
	{
		std::string name;						/* AEP-Live's file name */
		std::string text;						/* The sign text it decodes to */
		int sizeCode = 0;
		const Obj8Data *object = nullptr;		/* AEP-Live's OBJ */
		const SignKitLayout *layout = nullptr;	/* SEDX's layout of the text */
	};

	struct AepOracleCounts
	{
		size_t signs = 0;
		size_t decoded = 0;
		size_t emptyLocation = 0;
		size_t unreadable = 0;
		size_t matched = 0;
		size_t mismatched = 0;
		std::string problems;
	};

	/* @brief The converted AEP kit and AEP-Live's Resources folder; skips the case unless both are named. */
	std::pair<SignKit, fs::path> AepSetup()
	{
		const std::string kitFolder = Environment("SEDX_AEP_SIGN_KIT");
		const std::string liveFolder = Environment("SEDX_AEP_LIVE_DIR");
		if (kitFolder.empty() || liveFolder.empty())
		{
			SKIP("SEDX_AEP_SIGN_KIT (the converted AEP kit) and SEDX_AEP_LIVE_DIR (AEP-Live's Resources) aren't both "
				"set");
		}

		const SignKitLoadResult loaded = LoadSignKit(SceneryEditorX::VFS::FromUtf8(kitFolder));
		INFO(Joined(loaded.errors));
		REQUIRE(loaded.kit);
		return { *loaded.kit, SceneryEditorX::VFS::FromUtf8(liveFolder) };
	}

	/**
	 * @brief Every sign AEP-Live generated, decoded into its pieces, read back as sign text and laid out again with the
	 * kit; `matched` (when set) is called for each sign laid out piece for piece as AEP-Live did.
	 */
	AepOracleCounts WalkAepOracle(const SignKit &kit, const fs::path &liveFolder,
		const std::function<void(const AepMatch &)> &matched)
	{
		const SignParseOptions options = kit.GetParseOptions();

		// AEP-Live's file names start with its size: small, medium, large, large distance remaining
		const std::map<std::string, int> sizeCodes = { { "Sm", 1 }, { "Md", 2 }, { "Lg", 3 }, { "Ld", 4 } };
		std::map<int, AepLibrary> libraries;

		std::vector<fs::path> signs;
		std::error_code ec;
		for (const fs::directory_entry &entry : fs::directory_iterator(liveFolder, ec))
		{
			const std::string name = entry.path().filename().string();
			if (name.size() > 11 && name.ends_with("_Text.obj") && sizeCodes.contains(name.substr(0, 2)))
				signs.push_back(entry.path());
		}
		std::sort(signs.begin(), signs.end());
		REQUIRE(!signs.empty());

		AepOracleCounts counts;
		counts.signs = signs.size();
		const auto note = [&counts](const std::string &line)
		{
			if (std::count(counts.problems.begin(), counts.problems.end(), '\n') < 12)
				counts.problems += "\n  " + line;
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
			++counts.decoded;

			// The glyphs of each face, in reading order (AEP-Live writes the front, then the back)
			std::map<std::string, std::pair<SignColor, std::string>> glyphOf;
			for (size_t c = 0; c < kit.colors.size(); ++c)
			{
				const SignKitColor &color = kit.colors[c];
				if (!color.present)
					continue;
				for (const auto &[glyph, piece] : kit.glyphTables.at(color.glyphs))
				{
					const std::string folder = color.folder.empty() ? std::string() : color.folder + "/";
					glyphOf[size.folder + "/" + folder + piece.piece] = { static_cast<SignColor>(c), glyph };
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
				SignSide &side = piece.back ? text.back : text.front;
				side.glyphs.push_back({ glyph->second.second, glyph->second.first, 0 });
			}
			if (emptyRun)
			{
				// "{@L}{@@}...": X-Plane draws nothing for a colour without glyphs, AEP-Live an empty location frame
				++counts.emptyLocation;
				continue;
			}

			const std::string written = WriteSignText(text);
			const SignText parsed = ParseSignText(written, options);
			if (!parsed.IsValid() || !SameSignGlyphs(parsed, text))
			{
				++counts.unreadable;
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
			if (!difference.empty())
			{
				++counts.mismatched;
				note(name + " (" + written + "): " + difference);
				continue;
			}
			++counts.matched;
			if (matched)
				matched({ name, written, sizeCode, &sign, &layout });
		}
		return counts;
	}

	/* @brief True when each vertex of a has its own vertex in b, every value within the tolerance (both ways round). */
	bool SameVertexMultiset(const std::vector<Obj8Vertex> &a, const std::vector<Obj8Vertex> &b, const float tolerance,
		std::string &why)
	{
		if (a.size() != b.size())
		{
			why = std::to_string(a.size()) + " vertices, AEP-Live " + std::to_string(b.size());
			return false;
		}
		using Cell = std::array<long long, 3>;
		const auto cellOf = [](const Obj8Vertex &v)
		{
			return Cell{ std::llround(v.position[0] * 1000.0f), std::llround(v.position[1] * 1000.0f),
				std::llround(v.position[2] * 1000.0f) };
		};
		const auto close = [tolerance](const Obj8Vertex &x, const Obj8Vertex &y)
		{
			for (int k = 0; k < 3; ++k)
			{
				if (std::fabs(x.position[k] - y.position[k]) > tolerance ||
					std::fabs(x.normal[k] - y.normal[k]) > tolerance)
				{
					return false;
				}
			}
			return std::fabs(x.uv[0] - y.uv[0]) <= tolerance && std::fabs(x.uv[1] - y.uv[1]) <= tolerance;
		};

		std::map<Cell, std::vector<size_t>> grid;
		for (size_t i = 0; i < b.size(); ++i)
			grid[cellOf(b[i])].push_back(i);
		std::vector<bool> used(b.size(), false);
		for (size_t i = 0; i < a.size(); ++i)
		{
			const Cell cell = cellOf(a[i]);
			bool found = false;
			for (int d = 0; d < 27 && !found; ++d)
			{
				const auto it = grid.find({ cell[0] + d % 3 - 1, cell[1] + d / 3 % 3 - 1, cell[2] + d / 9 - 1 });
				if (it == grid.end())
					continue;
				for (const size_t j : it->second)
				{
					if (!used[j] && close(a[i], b[j]))
					{
						used[j] = true;
						found = true;
						break;
					}
				}
			}
			if (!found)
			{
				const Obj8Vertex &v = a[i];
				why = "vertex " + std::to_string(i) + " (" + std::to_string(v.position[0]) + ", " +
					std::to_string(v.position[1]) + ", " + std::to_string(v.position[2]) + ") has none like it";
				return false;
			}
		}
		return true;
	}

	/* @brief ASCII lower-case copy. */
	std::string ToLowerAscii(std::string text)
	{
		for (char &c : text)
		{
			if (c >= 'A' && c <= 'Z')
				c = static_cast<char>(c - 'A' + 'a');
		}
		return text;
	}

	/* @brief How SEDX's merged sign differs from AEP-Live's (geometry, bounds, lights, textures); empty if not. */
	std::string AepDifference(const Obj8Data &ours, const Obj8Data &theirs)
	{
		constexpr float kTolerance = 1e-4f;
		std::string why;
		if (!SameVertexMultiset(ours.vertices, theirs.vertices, kTolerance, why))
			return why;
		if (ours.indices.size() != theirs.indices.size())
		{
			return std::to_string(ours.indices.size()) + " indices, AEP-Live " +
				std::to_string(theirs.indices.size());
		}
		const Bounds a = BoundsOf(ours);
		const Bounds b = BoundsOf(theirs);
		for (int k = 0; k < 3; ++k)
		{
			if (std::fabs(a.min[k] - b.min[k]) > kTolerance || std::fabs(a.max[k] - b.max[k]) > kTolerance)
				return "bounds on axis " + std::to_string(k);
		}
		if (ours.lights.size() != theirs.lights.size())
		{
			return std::to_string(ours.lights.size()) + " lights, AEP-Live " +
				std::to_string(theirs.lights.size());
		}
		for (size_t i = 0; i < ours.lights.size(); ++i)
		{
			const Obj8Light &x = ours.lights[i];
			const Obj8Light &y = theirs.lights[i];
			bool same = x.kind == y.kind && x.params.size() == y.params.size() && x.lod == y.lod;
			for (int k = 0; same && k < 3; ++k)
				same = std::fabs(x.position[k] - y.position[k]) <= kTolerance;
			for (size_t k = 0; same && k < x.params.size(); ++k)
				same = std::fabs(x.params[k] - y.params[k]) <= kTolerance;	// r g b a size dx dy dz semi
			if (!same)
				return "light " + std::to_string(i);
		}
		const auto key = [](const std::string &path) { return ToLowerAscii(path); };
		if (key(ours.texture) != key(theirs.texture) || key(ours.textureLit) != key(theirs.textureLit) ||
			key(ours.textureNormal) != key(theirs.textureNormal) || ours.normalMetalness != theirs.normalMetalness)
		{
			return "textures " + ours.texture + " / " + ours.textureLit + " / " + ours.textureNormal + ", AEP-Live " +
				theirs.texture + " / " + theirs.textureLit + " / " + theirs.textureNormal;
		}
		if (ours.globalLuminance != theirs.globalLuminance || ours.hasGlobalSpecular != theirs.hasGlobalSpecular ||
			ours.globalSpecular != theirs.globalSpecular)
		{
			return "GLOBAL_luminance " + std::to_string(ours.globalLuminance) + " / GLOBAL_specular " +
				std::to_string(ours.globalSpecular) + ", AEP-Live " + std::to_string(theirs.globalLuminance) + " / " +
				std::to_string(theirs.globalSpecular);
		}
		if (ours.lods.size() != theirs.lods.size())
			return std::to_string(ours.lods.size()) + " LODs, AEP-Live " + std::to_string(theirs.lods.size());
		for (size_t i = 0; i < ours.lods.size(); ++i)
		{
			if (ours.lods[i].nearDistance != theirs.lods[i].nearDistance ||
				ours.lods[i].farDistance != theirs.lods[i].farDistance)
			{
				return "LOD " + std::to_string(i);
			}
		}
		return {};
	}
}

TEST_CASE("AEP-Live's generated signs laid out again with the AEP sign kit", "[sign][kit][sign-kit-aep]")
{
	const std::pair<SignKit, fs::path> setup = AepSetup();
	const SignKit &kit = setup.first;

	// Each laid out sign's glyphs in their pieces, and the SIGN EDITOR's flat views of it reading as it reads
	SignKitPieceCache cache;
	size_t mapped = 0;
	size_t viewed = 0;
	std::string viewProblems;
	const auto noteView = [&viewProblems](const std::string &line)
	{
		if (std::count(viewProblems.begin(), viewProblems.end(), '\n') < 12)
			viewProblems += "\n  " + line;
	};
	const AepOracleCounts counts = WalkAepOracle(kit, setup.second, [&](const AepMatch &match)
	{
		const SignText text = ParseSignText(match.text, kit.GetParseOptions());
		const std::string mapping = GlyphMappingProblem(kit, text, match.sizeCode, *match.layout);
		if (mapping.empty())
			++mapped;
		else
			noteView(match.name + " (" + match.text + "): " + mapping);
		const SignKitElevation elevation = BuildKitSignElevation(kit, *match.layout, cache);
		const std::string view = elevation.errors.empty() ? ViewProblem(text, elevation) : elevation.errors.front();
		if (view.empty())
			++viewed;
		else
			noteView(match.name + " (" + match.text + ") view: " + view);
	});

	const size_t representable = counts.decoded - counts.emptyLocation;
	INFO(mapped << " signs with every glyph in its piece, " << viewed << " whose flat views read as they read, of "
		<< counts.matched << viewProblems);
	WARN("AEP-Live: " << mapped << " of " << counts.matched << " laid out signs map every glyph to its piece; "
		<< viewed << " flat views read in order");
	CHECK(mapped == counts.matched);
	CHECK(viewed == counts.matched);
	INFO(counts.signs << " generated signs: " << counts.decoded << " decoded, " << counts.emptyLocation
		<< " with an empty location run SEDX's text can't express, " << counts.unreadable
		<< " whose text doesn't read back, " << counts.matched << " of the other " << representable
		<< " laid out exactly like AEP-Live, " << counts.mismatched << " differ" << counts.problems);
	WARN("AEP-Live: " << counts.signs << " signs, " << counts.decoded << " decoded, " << counts.emptyLocation
		<< " with an empty location run (not expressible), " << counts.matched << " of " << representable
		<< " laid out exactly like AEP-Live");
	// Every sign must decode, and every sign SEDX's text can express must come out piece for piece the same: the
	// only ones left out are "{@L}{@@}" signs, where AEP-Live draws an empty location frame X-Plane doesn't
	CHECK(counts.decoded == counts.signs);
	CHECK(counts.unreadable == 0);
	CHECK(counts.mismatched == 0);
	CHECK(counts.matched == representable);
	CHECK(counts.emptyLocation * 20 <= counts.signs);
}

TEST_CASE("AEP-Live's generated signs merged again with the AEP sign kit", "[sign][kit][object][sign-kit-aep]")
{
	const std::pair<SignKit, fs::path> setup = AepSetup();
	const SignKit &kit = setup.first;

	// The kit names AEP's RULES textures, as AEP-Live writes them, and places its supports as objects of their own
	INFO("signkit.json needs \"textures\" and support.merge false (make_signkit.py writes them)");
	REQUIRE(kit.textures.present);
	CHECK((kit.textures.day == "Taxisigns.png" && kit.textures.lit == "Taxisigns_LIT.png"));
	CHECK((kit.textures.normal == "Taxisigns_NML.png" && kit.textures.normalMetalness));
	REQUIRE_FALSE(kit.support.merge);
	SignKitPieceCache cache;
	size_t built = 0;
	size_t same = 0;
	size_t written = 0;
	size_t cutOut = 0;		/* Ours GLOBAL_no_blend, AEP-Live's blended */
	std::map<std::string, size_t> warnings;	/* The setting a warning names -> signs with it */
	std::set<std::string> texts;			/* Every warning's words: the log and the export say each once */
	std::string problems;
	const auto note = [&problems](const std::string &line)
	{
		if (std::count(problems.begin(), problems.end(), '\n') < 12)
			problems += "\n  " + line;
	};

	std::string withSupports;
	const AepOracleCounts counts = WalkAepOracle(kit, setup.second, [&](const AepMatch &match)
	{
		Obj8Data ours;
		std::string error;
		if (withSupports.empty())
		{
			// Merged anyway, AEP's Support.obj (no TEXTURE_LIT of its own) takes the kit's textures, and its LODs
			// (0 - 50, 50 - 1000) overlap the sign's 0 - 5000
			SignKit merging = kit;
			merging.support.merge = true;
			CHECK(BuildKitSignObject(merging, *match.layout, cache, ours, &error));
			CHECK(HasError(ours.warnings,
				"The pieces' LODs overlap and don't all start at 0 (0-5000, 0-50, 50-1000 m)"));
			withSupports = match.text + ": " + Joined(ours.warnings);
		}
		if (!BuildKitSignObject(kit, *match.layout, cache, ours, &error))
		{
			note(match.name + " (" + match.text + "): " + error);
			return;
		}
		++built;

		const std::string difference = AepDifference(ours, *match.object);
		if (difference.empty())
			++same;
		else
			note(match.name + " (" + match.text + "): " + difference);

		std::set<std::string> named;
		for (const std::string &warning : ours.warnings)
		{
			named.insert(warning.substr(0, warning.find(' ')));
			texts.insert(warning);
		}
		for (const std::string &setting : named)
			++warnings[setting];
		const bool theirsCutOut = match.object->hasGlobalNoBlend || std::any_of(match.object->batches.begin(),
			match.object->batches.end(), [](const Obj8Batch &batch) { return !batch.state.blend; });
		cutOut += ours.hasGlobalNoBlend && !theirsCutOut ? 1 : 0;

		// What X-Plane would read: the merged sign written and read back
		std::string text;
		Obj8Data back;
		if (WriteObj8(ours, text, &error) && ParseObj8(text, back, &error) && ObjectDifference(ours, back).empty())
			++written;
		else
			note(match.name + ": doesn't write and read back (" + error + ")");
	});

	std::string tally;
	for (const auto &[setting, signs] : warnings)
		tally += " " + setting + " " + std::to_string(signs) + ";";
	INFO(counts.matched << " signs laid out like AEP-Live: " << built << " merged, " << same
		<< " with AEP-Live's vertices, bounds, lights, textures and LODs, " << written << " written and read back"
		<< problems);
	INFO("With supports: " << withSupports);
	WARN("AEP-Live: " << same << " of " << counts.matched << " merged signs match AEP-Live's OBJ (vertices within "
		"1e-4, bounds, lights, textures, LODs); " << cutOut << " are GLOBAL_no_blend where AEP-Live's are blended; "
		"signs warned about:" << (tally.empty() ? std::string(" none") : tally));
	// The warnings name kinds of piece, not pieces, so hundreds of signs share a few texts: one log line each
	std::string distinct;
	for (const std::string &text : texts)
		distinct += "\n  " + text;
	WARN("AEP-Live: the merged signs' warnings in " << texts.size() << " distinct texts:" << distinct);
	CHECK(texts.size() <= 2 * warnings.size());
	CHECK(counts.matched > 0);
	CHECK(built == counts.matched);
	CHECK(same == counts.matched);
	CHECK(written == counts.matched);

	// AEP's Black/ symbols (',', '-', Divider, the arrows, ...) name Taxisigns.png as their LIT texture and Support.obj
	// names none: the pieces' own textures refuse them, the kit's let them merge. (No sign text reaches the symbols
	// yet: a location run shows only A-Z, 0-9 and '|', and the kit maps no '|'.)
	SignKit strict = kit;
	strict.textures = {};
	strict.support.merge = true;
	const SignKitLayout pieces = HandLayout({ { "Medium/Black/BlackStart.obj", -0.2f, false, SignKitPart::Face },
		{ "Medium/Black/A.obj", -0.03f, false, SignKitPart::Face },
		{ "Medium/Black/-.obj", 0.28f, false, SignKitPart::Face },
		{ "Medium/Black/Divider.obj", 0.53f, false, SignKitPart::Face },
		{ "Medium/Support.obj", 0.0f, false, SignKitPart::Support } });
	Obj8Data object;
	std::string error;
	CHECK_FALSE(BuildKitSignObject(strict, pieces, cache, object, &error));
	CHECK(error == "Piece 'Medium/Black/-.obj' names other textures than 'Medium/Black/BlackStart.obj': TEXTURE_LIT "
		"'Taxisigns.png', not 'Taxisigns_LIT.png'");
	SignKit named = kit;
	named.support.merge = true;
	REQUIRE(BuildKitSignObject(named, pieces, cache, object, &error));
	CHECK((object.texture == "Taxisigns.png" && object.textureLit == "Taxisigns_LIT.png"));
	CHECK((object.textureNormal == "Taxisigns_NML.png" && object.normalMetalness));
}

// -------------------------------------------------------
