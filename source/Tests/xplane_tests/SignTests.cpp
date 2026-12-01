/**
 * -------------------------------------------------------
 * Scenery Editor X - Tests
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * SignTests.cpp
 * -------------------------------------------------------
 * Airport sign text (the text of an apt.dat row 20): colours, sides, glyphs, dividers and error columns, plus a sweep
 * over every sign in X-Plane 12's Global Airports file when an install is found.
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_sign.h>
#include <SceneryEditorX/xplane/xp_sign_library.h>
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace SceneryEditorX::XPlane;
namespace fs = std::filesystem;

namespace
{
	/* @brief The glyph names of one side joined with spaces. */
	std::string Names(const SignSide &side)
	{
		std::string out;
		for (const SignGlyph &glyph : side.glyphs)
		{
			if (!out.empty())
				out += ' ';
			out += glyph.name;
		}
		return out;
	}

	/* @brief The X-Plane 12 install X-Plane's install list names (empty when there is none). */
	fs::path FindXPlane()
	{
		for (const fs::path &root : SceneryEditorX::VFS::FindXPlaneInstalls(12))
		{
			if (fs::exists(root / "Resources" / "default scenery"))
				return root;
		}
		return {};
	}
}

TEST_CASE("Sign text: colours, sides and glyphs", "[xplane][sign]")
{
	SECTION("A location sign on the front, arrows and a letter on the back")
	{
		const SignText sign = ParseSignText("{@L}H{@@,@Y,^l}A{^r}");
		CHECK(sign.IsValid());
		CHECK(Names(sign.front) == "H");
		REQUIRE(sign.front.glyphs.size() == 1);
		CHECK(sign.front.glyphs[0].color == SignColor::Location);
		CHECK(Names(sign.back) == "^l A ^r");
		for (const SignGlyph &glyph : sign.back.glyphs)
			CHECK(glyph.color == SignColor::Yellow);
	}

	SECTION("Colours change in the middle of a side and carry across the side switch")
	{
		const SignText sign = ParseSignText("{@L}P2{@R}16-34CAT{r1}{@Y}{@@}{^lu}P2{@L}P2");
		CHECK(sign.IsValid());
		CHECK(Names(sign.front) == "P 2 1 6 - 3 4 C A T r1");
		REQUIRE(sign.front.glyphs.size() == 11);
		CHECK(sign.front.glyphs[0].color == SignColor::Location);
		CHECK(sign.front.glyphs[2].color == SignColor::Red);
		CHECK(Names(sign.back) == "^lu P 2 P 2");
		REQUIRE(sign.back.glyphs.size() == 5);
		CHECK(sign.back.glyphs[0].color == SignColor::Yellow);
		CHECK(sign.back.glyphs[3].color == SignColor::Location);
	}

	SECTION("Comma items, a divider and a multi-character glyph")
	{
		const SignText sign = ParseSignText("{@Y,^lu,TERMINAL,|,CARGO,^ru}");
		CHECK(sign.IsValid());
		CHECK(Names(sign.front) == "^lu T E R M I N A L | C A R G O ^ru");
		CHECK(ParseSignText("{@Y,WEST_APRON,^r}").IsValid());
		CHECK(Names(ParseSignText("{@Y,WEST_APRON,^r}").front) == "W E S T _ A P R O N ^r");
	}

	SECTION("The sample sign from the airport tests")
	{
		CHECK(ParseSignText("{@L}C{@Y}C5{^r}").IsValid());
	}

	SECTION("Distance remaining, fixed glyphs, commas, symbols and the rest")
	{
		const SignText distance = ParseSignText("{@B}5");
		CHECK(distance.IsValid());
		REQUIRE(distance.front.glyphs.size() == 1);
		CHECK(distance.front.glyphs[0].color == SignColor::Distance);

		const SignText noEntry = ParseSignText("{no-entry}");
		CHECK(noEntry.IsValid());
		REQUIRE(noEntry.front.glyphs.size() == 1);
		CHECK(noEntry.front.glyphs[0].name == "no-entry");
		CHECK(noEntry.front.glyphs[0].color == SignColor::Fixed);

		CHECK(Names(ParseSignText("{@Y}A{comma}B").front) == "A , B");
		CHECK(Names(ParseSignText("{@Y}*").front) == "*");
		CHECK(Names(ParseSignText("{@R}{r2}").front) == "r2");

		const SignText location = ParseSignText("{@L,A}");
		CHECK(location.IsValid());
		CHECK(Names(location.front) == "A");
		REQUIRE(location.front.glyphs.size() == 1);
		CHECK(location.front.glyphs[0].color == SignColor::Location);

		const SignText dropped = ParseSignText("{@B}1|2");
		CHECK(dropped.IsValid());
		CHECK(Names(dropped.front) == "1 2");
	}

	SECTION("A fixed glyph needs no colour and leaves the current one alone")
	{
		const SignText sign = ParseSignText("{hazard}{@Y}A");
		CHECK(sign.IsValid());
		CHECK(Names(sign.front) == "hazard A");
		REQUIRE(sign.front.glyphs.size() == 2);
		CHECK(sign.front.glyphs[0].color == SignColor::Fixed);
		CHECK(sign.front.glyphs[1].color == SignColor::Yellow);
		CHECK(Names(ParseSignText("{@R}{safety}A").front) == "safety A");
		const SignText critical = ParseSignText("{@R}{critical}A");
		REQUIRE(critical.front.glyphs.size() == 2);
		CHECK(critical.front.glyphs[1].color == SignColor::Red);
	}

	SECTION("A back-only sign is valid")
	{
		const SignText sign = ParseSignText("{@@}{@Y}A");
		CHECK(sign.IsValid());
		CHECK(Names(sign.front).empty());
		CHECK(Names(sign.back) == "A");
	}

	SECTION("A divider takes the colour where it appears, so a colour change after it is the error")
	{
		CHECK(ParseSignText("{@Y,^l}N|M5{^u,@L}N5{@Y}|N{^r}").IsValid());
	}

	SECTION("Glyph columns are byte offsets into the text")
	{
		const SignText sign = ParseSignText("{@Y,^lu,AB}");
		REQUIRE(sign.front.glyphs.size() == 3);
		CHECK(sign.front.glyphs[0].column == 4);
		CHECK(sign.front.glyphs[1].column == 8);
		CHECK(sign.front.glyphs[2].column == 9);
	}
}

TEST_CASE("Sign text: errors point at the column", "[xplane][sign]")
{
	struct Case
	{
		const char *text;
		const char *message;
		size_t column;
	};
	const Case cases[] =
	{
		{ "", "Sign text is empty", 0 },
		{ "{@Y}A B", "Whitespace is not allowed", 5 },
		{ "AB", "Glyph before a colour (@Y, @R, @L or @B)", 0 },
		{ "{@Y}A{", "Unclosed {", 5 },
		{ "{@Y}A}", "Unexpected }", 5 },
		{ "{@Y}{}", "Empty {}", 4 },
		{ "{@Y{@R}}", "Nested {", 3 },
		{ "{@Y}A#", "Unsupported character '#'", 5 },
		{ "{@Y}a", "Unsupported character 'a'", 4 },
		{ "{@Y}{^x}", "Unknown glyph '^x'", 5 },
		{ "{@Q}A", "Unknown directive '@Q'", 1 },
		{ "{@L}A-1", "'-' is not allowed on a location sign (@L takes A-Z and 0-9)", 5 },
		{ "{@B}1A", "'A' is not allowed on a distance-remaining sign (@B takes 0-9)", 5 },
		{ "{@L}{^r}", "'^r' is not allowed on a location sign (@L takes A-Z and 0-9)", 5 },
		{ "{@L}A{^r}", "'^r' is not allowed on a location sign (@L takes A-Z and 0-9)", 6 },
		{ "{@B}{r1}", "'r1' is not allowed on a distance-remaining sign (@B takes 0-9)", 5 },
		{ "{@Y}BOOK|{@R}CASE", "Divider between different colours", 8 },
		{ "{@Y}|A", "Divider at the start of a side", 4 },
		{ "{@Y}A|", "Divider at the end of a side", 5 },
		{ "{@Y}A||B", "Two dividers in a row", 6 },
		{ "{@Y}A|{hazard}", "Divider next to a fixed glyph", 5 },
		{ "{@Y}A{@@}B{@@}C", "The back side is already started", 11 },
		{ "{@Y}{@@}", "The sign has no glyphs", 0 },
		{ "{@@}", "The sign has no glyphs", 0 },
		{ "{@Y,,A}", "Empty item between commas", 4 },
		{ "{@Y,}", "Empty item between commas", 4 },
	};
	for (const Case &c : cases)
	{
		INFO("text: " << c.text);
		const SignText sign = ParseSignText(c.text);
		CHECK_FALSE(sign.IsValid());
		REQUIRE(sign.errors.size() >= 1);
		CHECK(sign.errors[0].message == c.message);
		CHECK(sign.errors[0].column == c.column);
	}

	SECTION("Every offending character is reported once, in order")
	{
		const SignText sign = ParseSignText("{@Y}a b");
		REQUIRE(sign.errors.size() == 3);
		CHECK(sign.errors[0].column == 4);
		CHECK(sign.errors[1].message == "Whitespace is not allowed");
		CHECK(sign.errors[2].column == 6);
	}

	SECTION("The missing colour is reported once per side, at the first glyph")
	{
		const SignText sign = ParseSignText("AB{@@}CD");
		REQUIRE(sign.errors.size() == 2);
		CHECK(sign.errors[0].column == 0);
		CHECK(sign.errors[1].column == 6);
	}

	SECTION("A divider next to a fixed glyph is reported at the divider, even with no colour set")
	{
		const SignText sign = ParseSignText("{hazard}|A");
		const auto it = std::find_if(sign.errors.begin(), sign.errors.end(),
			[](const SignError &e) { return e.message == "Divider next to a fixed glyph"; });
		REQUIRE(it != sign.errors.end());
		CHECK(it->column == 8);
	}

	SECTION("Divider errors follow the parse errors")
	{
		const SignText sign = ParseSignText("{@Y}|A#");
		REQUIRE(sign.errors.size() == 2);
		CHECK(sign.errors[0].message == "Unsupported character '#'");
		CHECK(sign.errors[1].message == "Divider at the start of a side");
	}

	SECTION("A sign without glyphs with nothing else wrong has only that error")
	{
		const SignText sign = ParseSignText("{@Y}");
		REQUIRE(sign.errors.size() == 1);
		CHECK(sign.errors[0].message == "The sign has no glyphs");
	}
}

TEST_CASE("Sign text: every sign in X-Plane's Global Airports parses", "[xplane][sign][library-sweep]")
{
	const fs::path xplane = FindXPlane();
	if (xplane.empty())
	{
		WARN("No X-Plane 12 install found (x-plane_install_12.txt): skipped");
		return;
	}
	const fs::path aptDat = xplane / "Global Scenery" / "Global Airports" / "Earth nav data" / "apt.dat";
	std::ifstream in(aptDat, std::ios::binary);
	if (!in)
	{
		WARN("No Global Airports apt.dat at " << aptDat.string() << ": skipped");
		return;
	}

	size_t signs = 0;
	size_t failures = 0;
	struct Seen
	{
		size_t count = 0;
		std::string example;
	};
	std::map<std::string, Seen> firstErrors;

	std::string line;
	while (std::getline(in, line))
	{
		if (line.size() < 3 || line[0] != '2' || line[1] != '0' || line[2] != ' ')
			continue;
		// "20 <lat> <lon> <heading> 0 <size> <text>": the text is everything after the sixth field
		size_t pos = 0;
		bool complete = true;
		for (int field = 0; field < 6 && complete; ++field)
		{
			pos = line.find_first_not_of(" \t", pos);
			if (pos != std::string::npos)
				pos = line.find_first_of(" \t", pos);
			complete = pos != std::string::npos;
		}
		if (!complete)
			continue;
		pos = line.find_first_not_of(" \t", pos);
		std::string text = pos == std::string::npos ? std::string() : line.substr(pos);
		if (!text.empty() && text.back() == '\r')
			text.pop_back();

		++signs;
		const SignText sign = ParseSignText(text);
		if (!sign.IsValid())
		{
			++failures;
			REQUIRE(!sign.errors.empty());
			Seen &seen = firstErrors[sign.errors[0].message];
			if (seen.count++ == 0)
				seen.example = text;
		}
	}

	std::vector<std::pair<std::string, Seen>> ranked(firstErrors.begin(), firstErrors.end());
	std::sort(ranked.begin(), ranked.end(),
		[](const auto &a, const auto &b) { return a.second.count > b.second.count; });
	std::string summary = std::to_string(signs) + " signs, " + std::to_string(failures) + " failures";
	for (size_t i = 0; i < ranked.size() && i < 10; ++i)
	{
		summary += "\n  " + std::to_string(ranked[i].second.count) + " x " + ranked[i].first;
		summary += "   e.g. " + ranked[i].second.example;
	}
	INFO(summary);

	CHECK(signs > 100000);
	CHECK(failures * 10000 < signs);
}


namespace
{
	/* @brief Metres per atlas pixel of a size 2 sign (0.381 m legend, face 1.875 times that, 120 px high). */
	constexpr float PX = 0.381f * 1.875f / 120.0f;

	/* @brief Checks one side covers 0..width left to right with no gaps. */
	void CheckSideSpansWidth(const SignFaceLayout &face, const float width)
	{
		REQUIRE_FALSE(face.quads.empty());
		CHECK(face.quads.front().x0 == 0.0f);
		CHECK(face.quads.back().x1 == Catch::Approx(width));
		for (size_t i = 0; i < face.quads.size(); ++i)
		{
			CHECK(face.quads[i].x1 > face.quads[i].x0);
			CHECK(face.quads[i].uv.s0 < face.quads[i].uv.s1);
			CHECK(face.quads[i].uv.t0 < face.quads[i].uv.t1);
			if (i > 0)
				CHECK(face.quads[i].x0 == Catch::Approx(face.quads[i - 1].x1));
		}
	}
}

TEST_CASE("Sign layout: sizes", "[xplane][sign]")
{
	const SignDimensions two = GetSignDimensions(2);
	CHECK(two.faceHeight == Catch::Approx(0.714375f));
	CHECK(two.faceBottom == Catch::Approx(0.30f));
	CHECK(two.depth == Catch::Approx(0.25f));

	const SignDimensions four = GetSignDimensions(4);
	CHECK(four.faceHeight == Catch::Approx(1.875f));
	CHECK(four.faceBottom == Catch::Approx(0.60f));
	CHECK(four.depth == Catch::Approx(0.35f));

	CHECK(GetSignDimensions(1).faceHeight == Catch::Approx(0.305f * 1.875f));
	CHECK(GetSignDimensions(3).faceHeight == Catch::Approx(0.457f * 1.875f));
	CHECK(GetSignDimensions(5).faceHeight == Catch::Approx(0.640f * 1.875f));
	CHECK(GetSignDimensions(5).depth == Catch::Approx(0.35f));
	CHECK(GetSignDimensions(0).faceHeight == two.faceHeight);
	CHECK(GetSignDimensions(9).faceHeight == two.faceHeight);
	CHECK(GetSignDimensions(-3).faceBottom == two.faceBottom);
}

TEST_CASE("Sign layout: glyph cells, margins and texture coordinates", "[xplane][sign]")
{
	SECTION("A yellow letter is margin, cell, margin; the empty back is one blank quad")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@Y}A"), 2);
		CHECK(layout.width == Catch::Approx(135 * PX));
		REQUIRE(layout.front.quads.size() == 3);
		const SignAtlasRect &a = layout.front.quads[1].uv;
		CHECK(a.s0 == Catch::Approx(811 / 2048.f));
		CHECK(a.s1 == Catch::Approx(898 / 2048.f));
		CHECK(a.t0 == Catch::Approx(1 - 124 / 1024.f));
		CHECK(a.t1 == Catch::Approx(1 - 4 / 1024.f));
		CHECK(layout.front.quads[1].x1 - layout.front.quads[1].x0 == Catch::Approx(87 * PX));
		CHECK(layout.dimensions.faceHeight == Catch::Approx(0.714375f));
		REQUIRE(layout.back.quads.size() == 1);
		CHECK(layout.back.quads[0].x0 == 0.0f);
		CHECK(layout.back.quads[0].x1 == Catch::Approx(layout.width));
		CheckSideSpansWidth(layout.front, layout.width);
		CheckSideSpansWidth(layout.back, layout.width);
	}

	SECTION("Red uses the same cells 256 px lower")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@R}A"), 2);
		REQUIRE(layout.front.quads.size() == 3);
		CHECK(layout.front.quads[1].uv.t0 == Catch::Approx(1 - 380 / 1024.f));
		CHECK(layout.front.quads[1].uv.t1 == Catch::Approx(1 - 260 / 1024.f));
	}

	SECTION("The second row of the yellow band")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@Y}Q"), 2);
		REQUIRE(layout.front.quads.size() == 3);
		CHECK(layout.front.quads[1].uv.s0 == Catch::Approx(2 / 2048.f));
		CHECK(layout.front.quads[1].uv.t1 == Catch::Approx(1 - 132 / 1024.f));
	}

	SECTION("A divider is a 16 px dark slice between two cells")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@Y}A|B"), 2);
		CHECK(layout.width == Catch::Approx((24 + 87 + 16 + 76 + 24) * PX));
		REQUIRE(layout.front.quads.size() == 5);
		const SignAtlasRect &d = layout.front.quads[2].uv;
		CHECK(d.s0 == Catch::Approx(1764 / 2048.f));
		CHECK(d.s1 == Catch::Approx(1780 / 2048.f));
		CHECK(d.t1 == Catch::Approx(1 - 132 / 1024.f));
	}

	SECTION("A red divider still uses the yellow dark slice")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@R}A|B"), 2);
		REQUIRE(layout.front.quads.size() == 5);
		CHECK(layout.front.quads[2].uv.s0 == Catch::Approx(1764 / 2048.f));
		CHECK(layout.front.quads[2].uv.t1 == Catch::Approx(1 - 132 / 1024.f));
	}

	SECTION("A divider at the start of a colour run replaces that margin")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@Y}A{@R}|B"), 2);
		CHECK(layout.width == Catch::Approx((24 + 87 + 24 + 16 + 76 + 24) * PX));
		CHECK(layout.front.quads.size() == 6);
	}

	SECTION("Distance remaining signs use the white on black digits")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@B}12"), 2);
		CHECK(layout.width == Catch::Approx(288 * PX));
		REQUIRE(layout.front.quads.size() == 4);
		CHECK(layout.front.quads[1].uv.s0 == Catch::Approx(516 / 2048.f));
		CHECK(layout.front.quads[1].uv.t1 == Catch::Approx(1 - 772 / 1024.f));
		CHECK(layout.front.quads[2].uv.s0 == Catch::Approx(644 / 2048.f));
		CHECK(layout.front.quads[0].uv.s0 >= 1796 / 2048.f);
		CHECK(layout.front.quads[0].uv.s1 <= 2044 / 2048.f);
	}

	SECTION("A fixed glyph is its own art with no margins")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{no-entry}"), 2);
		CHECK(layout.width == Catch::Approx(120 * PX));
		REQUIRE(layout.front.quads.size() == 1);
		CHECK(layout.front.quads[0].uv.s0 == Catch::Approx(1924 / 2048.f));
		CHECK(layout.front.quads[0].uv.s1 == Catch::Approx(2044 / 2048.f));
		CHECK(layout.front.quads[0].uv.t1 == Catch::Approx(1 - 900 / 1024.f));
		CHECK(LayoutSign(ParseSignText("{hazard}"), 2).width == Catch::Approx(248 * PX));
		CHECK(LayoutSign(ParseSignText("{safety}"), 2).width == Catch::Approx(248 * PX));
		CHECK(LayoutSign(ParseSignText("{critical}"), 2).width == Catch::Approx(248 * PX));
	}

	SECTION("Roman numeral glyphs draw the I cell N times with cropped ends")
	{
		CHECK(LayoutSign(ParseSignText("{@Y}{r1}"), 2).width == Catch::Approx((24 + 64 + 24) * PX));
		const SignLayout two = LayoutSign(ParseSignText("{@Y}{r2}"), 2);
		CHECK(two.width == Catch::Approx((24 + 49 + 49 + 24) * PX));
		REQUIRE(two.front.quads.size() == 4);
		CHECK(two.front.quads[1].uv.s0 == Catch::Approx(1674 / 2048.f));
		CHECK(two.front.quads[1].uv.s1 == Catch::Approx(1723 / 2048.f));
		CHECK(two.front.quads[2].uv.s0 == Catch::Approx(1689 / 2048.f));
		CHECK(two.front.quads[2].uv.s1 == Catch::Approx(1738 / 2048.f));
		const SignLayout three = LayoutSign(ParseSignText("{@Y}{r3}"), 2);
		CHECK(three.width == Catch::Approx((24 + 49 + 34 + 49 + 24) * PX));
		REQUIRE(three.front.quads.size() == 5);
		CHECK(three.front.quads[2].uv.s0 == Catch::Approx(1689 / 2048.f));
		CHECK(three.front.quads[2].uv.s1 == Catch::Approx(1723 / 2048.f));
	}

	SECTION("The underscore is a 56 px blank")
	{
		CHECK(LayoutSign(ParseSignText("{@Y}A_B"), 2).width == Catch::Approx((24 + 87 + 56 + 76 + 24) * PX));
	}

	SECTION("Arrows use the second row cells")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@Y}{^l}"), 2);
		REQUIRE(layout.front.quads.size() >= 2);
		CHECK(layout.width == Catch::Approx((24 + 80 + 24) * PX));
		CHECK(layout.front.quads[1].uv.s0 == Catch::Approx(900 / 2048.f));
	}

	SECTION("Sizes scale the width with the face height")
	{
		const float two = LayoutSign(ParseSignText("{@Y}A"), 2).width;
		const float four = LayoutSign(ParseSignText("{@Y}A"), 4).width;
		CHECK(four / two == Catch::Approx(1.0f / 0.381f));
	}
}

TEST_CASE("Sign layout: location runs share one frame", "[xplane][sign]")
{
	SECTION("Two glyphs: first and last crops")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@L}A1"), 2);
		CHECK(layout.width == Catch::Approx(224 * PX));
		REQUIRE(layout.front.quads.size() == 2);
		CHECK(layout.front.quads[0].uv.s0 == Catch::Approx(4 / 2048.f));
		CHECK(layout.front.quads[0].uv.s1 == Catch::Approx(116 / 2048.f));
		CHECK(layout.front.quads[1].uv.s0 == Catch::Approx(1420 / 2048.f));
		CHECK(layout.front.quads[1].uv.s1 == Catch::Approx(1532 / 2048.f));
		CHECK(layout.front.quads[1].uv.t1 == Catch::Approx(1 - 644 / 1024.f));
	}

	SECTION("A single glyph is framed all round")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@L}H"), 2);
		CHECK(layout.width == Catch::Approx(120 * PX));
		REQUIRE(layout.front.quads.size() == 1);
		CHECK(layout.front.quads[0].uv.s0 == Catch::Approx((7 * 128 + 4) / 2048.f));
		CHECK(layout.front.quads[0].uv.s1 == Catch::Approx((7 * 128 + 124) / 2048.f));
		CHECK(layout.front.quads[0].uv.t1 == Catch::Approx(1 - 516 / 1024.f));
	}

	SECTION("Three glyphs have a middle cell")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@L}ABC"), 2);
		CHECK(layout.width == Catch::Approx((112 + 104 + 112) * PX));
		REQUIRE(layout.front.quads.size() == 3);
		CHECK(layout.front.quads[1].uv.s0 == Catch::Approx((128 + 12) / 2048.f));
		CHECK(layout.front.quads[1].uv.s1 == Catch::Approx((128 + 116) / 2048.f));
	}

	SECTION("A divider splits the frame into two groups")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@L}AB|CD"), 2);
		CHECK(layout.width == Catch::Approx((112 + 112 + 16 + 112 + 112) * PX));
		REQUIRE(layout.front.quads.size() == 5);
		CHECK(layout.front.quads[1].uv.s0 == Catch::Approx((128 + 12) / 2048.f));
		CHECK(layout.front.quads[1].uv.s1 == Catch::Approx((128 + 124) / 2048.f));
		CHECK(layout.front.quads[3].uv.s0 == Catch::Approx((2 * 128 + 4) / 2048.f));
		CHECK(layout.front.quads[3].uv.s1 == Catch::Approx((2 * 128 + 116) / 2048.f));
	}
}

TEST_CASE("Sign layout: both sides span the housing", "[xplane][sign]")
{
	SECTION("The narrower side is centred between two fills")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@L}H{@@,@Y,^l}A{^r}"), 2);
		CHECK(layout.width == Catch::Approx(295 * PX));
		CheckSideSpansWidth(layout.front, layout.width);
		CheckSideSpansWidth(layout.back, layout.width);
		REQUIRE(layout.front.quads.size() == 3);
		CHECK(layout.front.quads[0].x1 == Catch::Approx(87.5f * PX));
		CHECK(layout.front.quads[2].x0 == Catch::Approx((87.5f + 120) * PX));
		CHECK(layout.front.quads[0].uv.s0 == Catch::Approx(640 / 2048.f));
		CHECK(layout.front.quads[0].uv.s1 == Catch::Approx(1024 / 2048.f));
		CHECK(layout.front.quads[0].uv.t1 == Catch::Approx(1 - 900 / 1024.f));
		CHECK(layout.back.quads.size() == 5);
	}

	SECTION("Equal widths need no fill")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@Y}A{@@}A"), 2);
		CHECK(layout.width == Catch::Approx(135 * PX));
		CHECK(layout.front.quads.size() == 3);
		CHECK(layout.back.quads.size() == 3);
	}

	SECTION("A back-only sign has a blank front")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@@,@Y}A"), 2);
		CHECK(layout.width == Catch::Approx(135 * PX));
		REQUIRE(layout.front.quads.size() == 1);
		CHECK(layout.front.quads[0].x1 == Catch::Approx(layout.width));
		CHECK(layout.front.quads[0].uv.s0 == Catch::Approx(640 / 2048.f));
		CHECK(layout.back.quads.size() == 3);
	}

	SECTION("An invalid sign has no layout")
	{
		const SignLayout layout = LayoutSign(ParseSignText("AB"), 2);
		CHECK(layout.width == 0.0f);
		CHECK(layout.front.quads.empty());
		CHECK(layout.back.quads.empty());
	}

	SECTION("The housing rect is the 384 px housing slice")
	{
		const SignAtlasRect housing = GetSignHousingRect();
		CHECK(housing.s0 == Catch::Approx(256 / 2048.f));
		CHECK(housing.s1 == Catch::Approx(640 / 2048.f));
		CHECK(housing.t0 == Catch::Approx(1 - 1020 / 1024.f));
		CHECK(housing.t1 == Catch::Approx(1 - 900 / 1024.f));
	}
}

namespace
{
	/* @brief The (name, colour) pairs of both sides, with a marker between the sides. */
	std::vector<std::pair<std::string, SignColor>> GlyphSequence(const SignText &sign)
	{
		std::vector<std::pair<std::string, SignColor>> out;
		for (const SignGlyph &glyph : sign.front.glyphs)
			out.emplace_back(glyph.name, glyph.color);
		out.emplace_back("@@", SignColor::Fixed);
		for (const SignGlyph &glyph : sign.back.glyphs)
			out.emplace_back(glyph.name, glyph.color);
		return out;
	}

	/* @brief True when text parses, writes and parses again to the same glyphs on each side, without errors. */
	bool RoundTrips(const std::string &text)
	{
		const SignText first = ParseSignText(text);
		if (!first.IsValid())
			return false;
		const SignText second = ParseSignText(WriteSignText(first));
		return second.errors.empty() && GlyphSequence(first) == GlyphSequence(second);
	}
}

TEST_CASE("Sign text writer", "[xplane][sign][write]")
{
	CHECK(WriteSignText(ParseSignText("{@L}H{@@,@Y,^l}A{^r}")) == "{@L}H{@@}{@Y}{^l}A{^r}");
	CHECK(WriteSignText(ParseSignText("{@Y,^lu,TERMINAL,|,CARGO,^ru}")) == "{@Y}{^lu}TERMINAL|CARGO{^ru}");
	CHECK(WriteSignText(ParseSignText("{@@,@Y,^l}YL")) == "{@@}{@Y}{^l}YL");
	CHECK(WriteSignText(ParseSignText("{no-entry}")) == "{no-entry}");
	CHECK(WriteSignText(ParseSignText("{@Y}A{comma}B")) == "{@Y}A{comma}B");
	CHECK(WriteSignText(ParseSignText("{@Y}A{hazard}B")) == "{@Y}A{hazard}B");
	CHECK(WriteSignText(SignText{}) == "");
	// A divider takes the modal colour, which may differ from the glyph before it (a real Global Airports sign)
	CHECK(RoundTrips("{@Y,^l}N|M5{^u,@L}N5{@Y}|N{^r}"));
}

TEST_CASE("Written sign text reads back as the same glyphs", "[xplane][sign][write]")
{
	const std::vector<std::string> texts =
	{
		"{@L}H{@@,@Y,^l}A{^r}",
		"{@L}P2{@R}16-34CAT{r1}{@Y}{@@}{^lu}P2{@L}P2",
		"{@Y,^lu,TERMINAL,|,CARGO,^ru}",
		"{@Y,WEST_APRON,^r}",
		"{@L}C{@Y}C5{^r}",
		"{no-entry}",
		"{@Y}A{hazard}B",
		"{@@,@Y,^l}YL",
		"{@L}C{@R}2-20{@@,@Y,^ld}A{@L}C",
		"{@B}5",
		"{@R}{r2}",
		"{@L,A}"
	};
	REQUIRE(texts.size() == 12);
	for (const std::string &text : texts)
	{
		INFO(text);
		CHECK(RoundTrips(text));
	}
}

TEST_CASE("Every Global Airports sign survives a write", "[xplane][sign][write][library-sweep]")
{
	const fs::path xplane = FindXPlane();
	if (xplane.empty())
	{
		WARN("No X-Plane 12 install found (x-plane_install_12.txt): skipped");
		return;
	}
	const fs::path aptDat = xplane / "Global Scenery" / "Global Airports" / "Earth nav data" / "apt.dat";
	std::ifstream in(aptDat, std::ios::binary);
	if (!in)
	{
		WARN("No Global Airports apt.dat at " << aptDat.string() << ": skipped");
		return;
	}

	size_t signs = 0;
	size_t valid = 0;
	size_t mismatches = 0;
	std::string firstMismatch;
	std::string line;
	while (std::getline(in, line))
	{
		if (line.size() < 3 || line[0] != '2' || line[1] != '0' || line[2] != ' ')
			continue;
		size_t pos = 0;
		bool complete = true;
		for (int field = 0; field < 6 && complete; ++field)
		{
			pos = line.find_first_not_of(" \t", pos);
			if (pos != std::string::npos)
				pos = line.find_first_of(" \t", pos);
			complete = pos != std::string::npos;
		}
		if (!complete)
			continue;
		pos = line.find_first_not_of(" \t", pos);
		std::string text = pos == std::string::npos ? std::string() : line.substr(pos);
		if (!text.empty() && text.back() == '\r')
			text.pop_back();

		++signs;
		if (!ParseSignText(text).IsValid())
			continue;
		++valid;
		if (!RoundTrips(text))
		{
			if (mismatches++ == 0)
				firstMismatch = text;
		}
	}
	INFO(std::to_string(signs) + " signs, " + std::to_string(valid) + " valid, " + std::to_string(mismatches)
		+ " mismatches; first: " + firstMismatch);
	CHECK(valid > 100000);
	CHECK(mismatches == 0);
}

TEST_CASE("Sign palette and classification", "[xplane][sign]")
{
	CHECK(GetPaletteGlyphs(SignColor::Distance).size() == 10);
	CHECK(GetPaletteGlyphs(SignColor::Location).size() == 37);
	CHECK(GetPaletteGlyphs(SignColor::Yellow).size() == 54);
	CHECK(GetPaletteGlyphs(SignColor::Red) == GetPaletteGlyphs(SignColor::Yellow));
	CHECK(GetPaletteGlyphs(SignColor::Fixed) == std::vector<std::string>{ "no-entry", "critical", "safety", "hazard" });

	CHECK_FALSE(CanShowGlyph("^r", SignColor::Location));
	CHECK_FALSE(CanShowGlyph("A", SignColor::Distance));
	CHECK_FALSE(CanShowGlyph("|", SignColor::Distance));
	CHECK(CanShowGlyph("|", SignColor::Location));
	CHECK(CanShowGlyph("r2", SignColor::Red));
	CHECK_FALSE(CanShowGlyph("hazard", SignColor::Yellow));
	CHECK(CanShowGlyph("hazard", SignColor::Fixed));
	CHECK_FALSE(CanShowGlyph("", SignColor::Yellow));

	// Every palette entry of every colour can be shown and has a tile; the parser accepts it
	for (const SignColor color : { SignColor::Yellow, SignColor::Red, SignColor::Location, SignColor::Distance,
		SignColor::Fixed })
	{
		for (const std::string &name : GetPaletteGlyphs(color))
		{
			INFO(name);
			CHECK(CanShowGlyph(name, color));
			const SignAtlasRect rect = GetGlyphAtlasRect(name, color);
			CHECK(rect.s1 > rect.s0);
			CHECK(rect.t1 > rect.t0);
		}
	}

	const SignAtlasRect a = GetGlyphAtlasRect("A", SignColor::Yellow);
	CHECK(a.s0 == Catch::Approx(811 / 2048.f));
	CHECK(a.s1 == Catch::Approx(898 / 2048.f));
	const SignAtlasRect none = GetGlyphAtlasRect("^r", SignColor::Location);
	CHECK(none.s0 == 0.0f);
	CHECK(none.s1 == 0.0f);
	CHECK(none.t0 == 0.0f);
	CHECK(none.t1 == 0.0f);

	CHECK(ClassifySign(ParseSignText("{@L}C{@R}2-20")) == SignKind::Mandatory);
	CHECK(ClassifySign(ParseSignText("{@Y,^l}C{@L}D")) == SignKind::Direction);
	CHECK(ClassifySign(ParseSignText("{@L}B")) == SignKind::Location);
	CHECK(ClassifySign(ParseSignText("{@B}5")) == SignKind::Distance);
	CHECK(ClassifySign(ParseSignText("{critical}")) == SignKind::Symbols);
	CHECK(ClassifySign(ParseSignText("{no-entry}")) == SignKind::Mandatory);

	const SignLayout layout = LayoutSign(ParseSignText("{@Y}A"), 2);
	REQUIRE(layout.front.quads.size() == 3);
	CHECK(layout.front.quads[0].glyph == -1);
	CHECK(layout.front.quads[1].glyph == 0);
	CHECK(layout.front.quads[2].glyph == -1);
}

TEST_CASE("Sign runs: one per colour segment, one per symbol", "[xplane][sign]")
{
	// "first+count colour" of each run, Y R L B for the colours and S for a symbol
	const auto runs = [](const SignSide &side)
	{
		std::string out;
		for (const SignRun &run : GetSignRuns(side))
		{
			constexpr std::string_view letters = "YRLBS";
			if (!out.empty())
				out += ' ';
			out += std::to_string(run.first) + "+" + std::to_string(run.count);
			out += letters[static_cast<size_t>(run.color)];
		}
		return out;
	};

	const SignText mixed = ParseSignText("{@Y}A|B{@R}22-4{hazard}{critical}{@L}C");
	REQUIRE(mixed.errors.empty());
	CHECK(runs(mixed.front) == "0+3Y 3+4R 7+1S 8+1S 9+1L");
	CHECK(runs(mixed.back).empty());

	const SignText twoFaces = ParseSignText("{@L}H{@@,@Y,^l}A{^r}");
	REQUIRE(twoFaces.errors.empty());
	CHECK(runs(twoFaces.front) == "0+1L");
	CHECK(runs(twoFaces.back) == "0+3Y");

	// A restated colour doesn't start a run; a divider stays in its neighbours' run
	CHECK(runs(ParseSignText("{@Y}A{@Y}B").front) == "0+2Y");
	CHECK(runs(ParseSignText("{@L}A|B").front) == "0+3L");
	CHECK(runs(ParseSignText("{@B}12{@Y}C").front) == "0+2B 2+1Y");
	CHECK(GetSignRuns(SignSide{}).empty());

	// After a recolour the repaired divider joins the new colour's run
	SignText recoloured = ParseSignText("{@Y}A|BC");
	REQUIRE(SetGlyphColor(recoloured, false, { 0, 1, 2 }, SignColor::Red).changed);
	CHECK(runs(recoloured.front) == "0+3R 3+1Y");
}

TEST_CASE("Sign atlas rectangles of the palette", "[xplane][sign]")
{
	const auto check = [](const SignAtlasRect &rect, const float x0, const float x1, const int band)
	{
		CHECK(rect.s0 == Catch::Approx(x0 / 2048.f));
		CHECK(rect.s1 == Catch::Approx(x1 / 2048.f));
		CHECK(rect.t0 == Catch::Approx(1.f - static_cast<float>(band + 124) / 1024.f));
		CHECK(rect.t1 == Catch::Approx(1.f - static_cast<float>(band + 4) / 1024.f));
	};

	SECTION("The blank '_' is 56 px wide, red's band is 256 px lower")
	{
		check(GetGlyphAtlasRect("_", SignColor::Yellow), 1800, 1856, 128);
		check(GetGlyphAtlasRect("_", SignColor::Red), 1800, 1856, 128 + 256);
	}

	SECTION("A location glyph crops 4 px off both sides of its 128 px cell")
	{
		check(GetGlyphAtlasRect("A", SignColor::Location), 4, 124, 512);
		check(GetGlyphAtlasRect("H", SignColor::Location), 7 * 128 + 4, 7 * 128 + 124, 512);
	}

	SECTION("r2 is the one roman cell, the divider the dark slice of the yellow band")
	{
		check(GetGlyphAtlasRect("r2", SignColor::Yellow), 1674, 1738, 128);
		check(GetGlyphAtlasRect("|", SignColor::Yellow), 1764, 1780, 128);
	}

	SECTION("A distance digit sits in the distance band")
	{
		check(GetGlyphAtlasRect("1", SignColor::Distance), 516, 636, 768);
	}

	SECTION("Red A has yellow A's columns, a band 256 px lower")
	{
		check(GetGlyphAtlasRect("A", SignColor::Yellow), 811, 898, 0);
		check(GetGlyphAtlasRect("A", SignColor::Red), 811, 898, 256);
	}
}

TEST_CASE("Sign quads name their glyph", "[xplane][sign]")
{
	const auto glyphsOf = [](const SignFaceLayout &face)
	{
		std::vector<int> glyphs;
		for (const SignQuad &quad : face.quads)
			glyphs.push_back(quad.glyph);
		return glyphs;
	};

	SECTION("A two-glyph location run: each frame piece carries its glyph")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@L}A1"), 2);
		CHECK(glyphsOf(layout.front) == std::vector<int>{ 0, 1 });
	}

	SECTION("A roman numeral's quads all carry its index")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@Y}{r3}"), 2);
		const std::vector<int> glyphs = glyphsOf(layout.front);
		REQUIRE(glyphs.size() >= 3);
		CHECK(glyphs.front() == -1);
		CHECK(glyphs.back() == -1);
		for (size_t i = 1; i + 1 < glyphs.size(); ++i)
			CHECK(glyphs[i] == 0);
	}

	SECTION("The blank '_' and a divider have a quad of their own")
	{
		const std::vector<int> blank = glyphsOf(LayoutSign(ParseSignText("{@Y}A_"), 2).front);
		CHECK(std::count(blank.begin(), blank.end(), 1) >= 1);
		const std::vector<int> divider = glyphsOf(LayoutSign(ParseSignText("{@L}A|B"), 2).front);
		CHECK(std::count(divider.begin(), divider.end(), 1) == 1);
		CHECK(std::count(divider.begin(), divider.end(), 0) >= 1);
		CHECK(std::count(divider.begin(), divider.end(), 2) >= 1);
	}

	SECTION("The back face counts its own glyphs from 0")
	{
		const SignLayout layout = LayoutSign(ParseSignText("{@L}H{@@}{@Y}A"), 2);
		const std::vector<int> glyphs = glyphsOf(layout.back);
		CHECK(std::count(glyphs.begin(), glyphs.end(), 0) == 1);
		CHECK(std::count_if(glyphs.begin(), glyphs.end(), [](const int glyph) { return glyph > 0; }) == 0);
	}
}

TEST_CASE("CanShowGlyph is what the parser accepts", "[xplane][sign]")
{
	std::vector<std::string> names;
	for (const char c : std::string_view("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-*./_"))
		names.emplace_back(1, c);
	for (const char *name : { ",", "^l", "^r", "^u", "^d", "^lu", "^ru", "^ld", "^rd", "r1", "r2", "r3", "|" })
		names.emplace_back(name);

	const std::vector<std::string> symbols = { "no-entry", "critical", "safety", "hazard" };
	const auto spell = [](const std::string &name)
	{
		if (name == ",")
			return std::string("{comma}");
		return name.size() > 1 ? "{" + name + "}" : name;
	};

	struct Case
	{
		SignColor color;
		const char *directive;
		const char *before;
		const char *after;
	};
	const Case cases[] =
	{
		{ SignColor::Yellow, "{@Y}", "A", "B" }, { SignColor::Red, "{@R}", "A", "B" },
		{ SignColor::Location, "{@L}", "A", "B" }, { SignColor::Distance, "{@B}", "1", "2" }
	};

	for (const Case &c : cases)
	{
		for (const std::string &name : names)
		{
			if (name == "|" && c.color == SignColor::Distance)
				continue;		// The parser drops it silently
			INFO(c.directive << " " << name);
			const SignText sign = ParseSignText(std::string(c.directive) + c.before + spell(name) + c.after);
			bool parsed = false;
			for (const SignGlyph &glyph : sign.front.glyphs)
				parsed = parsed || (glyph.name == name && glyph.color == c.color);
			parsed = parsed && sign.errors.empty();
			CHECK(CanShowGlyph(name, c.color) == parsed);
		}

		for (const std::string &name : symbols)
		{
			INFO(c.directive << " " << name);
			const SignText sign = ParseSignText(std::string(c.directive) + c.before + spell(name) + c.after);
			REQUIRE(sign.errors.empty());
			bool fixed = false;
			for (const SignGlyph &glyph : sign.front.glyphs)
				fixed = fixed || (glyph.name == name && glyph.color == SignColor::Fixed);
			CHECK(fixed);
			CHECK(CanShowGlyph(name, SignColor::Fixed));
			CHECK_FALSE(CanShowGlyph(name, c.color));
		}
	}
}

namespace
{
	/* @brief The written text of an edited sign. */
	std::string Edited(const SignText &text)
	{
		return WriteSignText(text);
	}
}

TEST_CASE("Sign edits: insert", "[xplane][sign][edit]")
{
	SECTION("A glyph goes in the slot, a symbol keeps its own colour")
	{
		SignText sign = ParseSignText("{@Y}A");
		const SignEditResult result = InsertGlyph(sign, false, 1, "^r", SignColor::Yellow);
		CHECK(result.changed);
		CHECK(Edited(sign) == "{@Y}A{^r}");

		SignText empty;
		CHECK(InsertGlyph(empty, false, 0, "no-entry", SignColor::Yellow).changed);
		CHECK(Edited(empty) == "{no-entry}");
		REQUIRE(empty.front.glyphs.size() == 1);
		CHECK(empty.front.glyphs[0].color == SignColor::Fixed);
	}

	SECTION("A glyph the colour can't show is refused and named")
	{
		SignText sign = ParseSignText("{@L}A");
		const SignEditResult result = InsertGlyph(sign, false, 1, "^r", SignColor::Location);
		CHECK_FALSE(result.changed);
		CHECK(result.message.find("location") != std::string::npos);
		CHECK(result.message.find("^r") != std::string::npos);
		CHECK(Edited(sign) == "{@L}A");
	}

	SECTION("A divider needs two plain glyphs of one colour")
	{
		SignText sign = ParseSignText("{@Y}AB");
		CHECK(InsertGlyph(sign, false, 1, "|", SignColor::Red).changed);
		CHECK(Edited(sign) == "{@Y}A|B");

		SignText one = ParseSignText("{@Y}A");
		CHECK_FALSE(InsertGlyph(one, false, 1, "|", SignColor::Yellow).changed);
		CHECK_FALSE(InsertGlyph(one, false, 0, "|", SignColor::Yellow).changed);

		SignText colours = ParseSignText("{@Y}A{@R}B");
		CHECK_FALSE(InsertGlyph(colours, false, 1, "|", SignColor::Yellow).changed);

		SignText next = ParseSignText("{@Y}A|B");
		CHECK_FALSE(InsertGlyph(next, false, 2, "|", SignColor::Yellow).changed);

		SignText symbol = ParseSignText("{@Y}A{hazard}B");
		CHECK_FALSE(InsertGlyph(symbol, false, 1, "|", SignColor::Yellow).changed);

		SignText distance = ParseSignText("{@B}12");
		const SignEditResult result = InsertGlyph(distance, false, 1, "|", SignColor::Distance);
		CHECK_FALSE(result.changed);
		CHECK(result.message.find("distance") != std::string::npos);
	}

	SECTION("A glyph of another colour between a divider's sides removes the divider")
	{
		SignText sign = ParseSignText("{@Y}A|B");
		const SignEditResult result = InsertGlyph(sign, false, 2, "C", SignColor::Red);
		CHECK(result.changed);
		CHECK(result.message.find("Removed a divider") != std::string::npos);
		CHECK(Edited(sign) == "{@Y}A{@R}C{@Y}B");
	}

	SECTION("Unknown names and bad slots are refused with nothing changed")
	{
		SignText sign = ParseSignText("{@Y}A");
		SignEditResult result = InsertGlyph(sign, false, 1, "ab", SignColor::Yellow);
		CHECK_FALSE(result.changed);
		CHECK(result.message == "Unknown glyph 'ab'");
		result = InsertGlyph(sign, false, 1, "a", SignColor::Yellow);
		CHECK(result.message == "Unknown glyph 'a'");
		result = InsertGlyph(sign, false, 2, "B", SignColor::Yellow);
		CHECK_FALSE(result.changed);
		CHECK(Edited(sign) == "{@Y}A");
	}

	SECTION("The back face takes glyphs too, and columns are reset")
	{
		SignText sign = ParseSignText("{@L}H");
		CHECK(InsertGlyph(sign, true, 0, "A", SignColor::Yellow).changed);
		CHECK(Edited(sign) == "{@L}H{@@}{@Y}A");
		for (const SignGlyph &glyph : sign.front.glyphs)
			CHECK(glyph.column == 0);
		for (const SignGlyph &glyph : sign.back.glyphs)
			CHECK(glyph.column == 0);
	}
}

TEST_CASE("Sign edits: remove, move, recolour", "[xplane][sign][edit]")
{
	SECTION("Removing a divider's neighbour removes the divider")
	{
		SignText sign = ParseSignText("{@Y}A|B");
		const SignEditResult result = RemoveGlyphs(sign, false, { 2 });
		CHECK(result.changed);
		CHECK(result.message.find("Removed a divider") != std::string::npos);
		CHECK(Edited(sign) == "{@Y}A");
	}

	SECTION("Removing the divider itself needs no repair")
	{
		SignText sign = ParseSignText("{@Y}A|B");
		const SignEditResult result = RemoveGlyphs(sign, false, { 1 });
		CHECK(result.changed);
		CHECK(result.message.empty());
		CHECK(Edited(sign) == "{@Y}AB");
	}

	SECTION("Indices are a set; an index out of range refuses everything")
	{
		SignText sign = ParseSignText("{@Y}ABCD");
		CHECK(RemoveGlyphs(sign, false, { 3, 0, 3 }).changed);
		CHECK(Edited(sign) == "{@Y}BC");

		const SignEditResult result = RemoveGlyphs(sign, false, { 0, 2 });
		CHECK_FALSE(result.changed);
		CHECK(result.message == "No glyph at position 2");
		CHECK(Edited(sign) == "{@Y}BC");
	}

	SECTION("Removing a divider's colour-mate repairs repeatedly")
	{
		SignText sign = ParseSignText("{@Y}A|B|C");
		CHECK(RemoveGlyphs(sign, false, { 2 }).changed);
		CHECK(Edited(sign) == "{@Y}A|C");
	}

	SECTION("Moving within a face counts the slot before the move")
	{
		SignText sign = ParseSignText("{@Y}ABC");
		CHECK(MoveGlyphs(sign, false, { 0 }, false, 3).changed);
		CHECK(Edited(sign) == "{@Y}BCA");

		SignText same = ParseSignText("{@Y}ABC");
		const SignEditResult none = MoveGlyphs(same, false, { 1 }, false, 2);
		CHECK_FALSE(none.changed);
		CHECK(none.message.empty());
		CHECK(Edited(same) == "{@Y}ABC");

		SignText several = ParseSignText("{@Y}ABCD");
		CHECK(MoveGlyphs(several, false, { 2, 0 }, false, 4).changed);
		CHECK(Edited(several) == "{@Y}BDAC");
	}

	SECTION("A glyph moved to the other face keeps its colour")
	{
		SignText sign = ParseSignText("{@L}H{@@}{@Y}A");
		CHECK(MoveGlyphs(sign, true, { 0 }, false, 1).changed);
		CHECK(Edited(sign) == "{@L}H{@Y}A");
		CHECK(sign.back.glyphs.empty());
	}

	SECTION("A bad slot or index refuses the move")
	{
		SignText sign = ParseSignText("{@Y}AB");
		CHECK_FALSE(MoveGlyphs(sign, false, { 0 }, false, 3).changed);
		CHECK_FALSE(MoveGlyphs(sign, false, { 2 }, false, 0).changed);
		CHECK(Edited(sign) == "{@Y}AB");
	}

	SECTION("Recolouring a divider's neighbour removes the divider")
	{
		SignText sign = ParseSignText("{@Y}A|B");
		const SignEditResult result = SetGlyphColor(sign, false, { 2 }, SignColor::Red);
		CHECK(result.changed);
		CHECK(result.message.find("Removed a divider") != std::string::npos);
		CHECK(Edited(sign) == "{@Y}A{@R}B");
	}

	SECTION("Recolouring both neighbours keeps the divider in the new colour")
	{
		SignText sign = ParseSignText("{@Y}A|B");
		CHECK(SetGlyphColor(sign, false, { 0, 1, 2 }, SignColor::Location).changed);
		CHECK(Edited(sign) == "{@L}A|B");
		CHECK(sign.front.glyphs[1].color == SignColor::Location);
	}

	SECTION("A glyph the colour can't show refuses the whole recolour")
	{
		SignText sign = ParseSignText("{@Y}{^r}");
		const SignEditResult result = SetGlyphColor(sign, false, { 0 }, SignColor::Location);
		CHECK_FALSE(result.changed);
		CHECK(result.message.find("location") != std::string::npos);

		SignText two = ParseSignText("{@Y}A{^r}");
		CHECK_FALSE(SetGlyphColor(two, false, { 0, 1 }, SignColor::Location).changed);
		CHECK(Edited(two) == "{@Y}A{^r}");
	}

	SECTION("Symbols are skipped, unless they are all there is")
	{
		SignText sign = ParseSignText("{@Y}A{hazard}");
		CHECK(SetGlyphColor(sign, false, { 0, 1 }, SignColor::Red).changed);
		CHECK(Edited(sign) == "{@R}A{hazard}");
		CHECK(sign.front.glyphs[1].color == SignColor::Fixed);

		SignText only = ParseSignText("{hazard}");
		const SignEditResult result = SetGlyphColor(only, false, { 0 }, SignColor::Red);
		CHECK_FALSE(result.changed);
		CHECK(result.message == "Symbols keep their own colours");

		SignText same = ParseSignText("{@Y}A");
		CHECK_FALSE(SetGlyphColor(same, false, { 0 }, SignColor::Yellow).changed);
	}
}

TEST_CASE("Sign edits: swap, clear and bad text", "[xplane][sign][edit]")
{
	SECTION("Swapping the faces")
	{
		SignText sign = ParseSignText("{@L}H{@@}{@Y}A");
		CHECK(SwapFaces(sign).changed);
		CHECK(Edited(sign) == "{@Y}A{@@}{@L}H");

		SignText one = ParseSignText("{@Y}A");
		CHECK(SwapFaces(one).changed);
		CHECK(Edited(one) == "{@@}{@Y}A");
	}

	SECTION("Clearing a face")
	{
		SignText sign = ParseSignText("{@L}H{@@}{@Y}A");
		CHECK(ClearFace(sign, true).changed);
		CHECK(Edited(sign) == "{@L}H");
		CHECK_FALSE(ClearFace(sign, true).changed);
	}

	SECTION("Text with errors is left alone")
	{
		SignText sign = ParseSignText("{@Y}A B");
		REQUIRE_FALSE(sign.errors.empty());
		const std::string before = Edited(sign);
		for (const SignEditResult &result :
			{ InsertGlyph(sign, false, 0, "A", SignColor::Yellow), RemoveGlyphs(sign, false, { 0 }),
				MoveGlyphs(sign, false, { 0 }, true, 0), SetGlyphColor(sign, false, { 0 }, SignColor::Red),
				SwapFaces(sign), ClearFace(sign, false) })
		{
			CHECK_FALSE(result.changed);
			CHECK(result.message == "Fix the sign text first");
		}
		CHECK(Edited(sign) == before);
	}
}

TEST_CASE("Sign edits: only the edited face is repaired", "[xplane][sign][edit]")
{
	// The parser accepts the front's divider between red and yellow; the edit repairs would remove it
	constexpr std::string_view text = "{@R}22-4{@Y}|{^l}B{@@}{@L}B";
	const SignText parsed = ParseSignText(text);
	REQUIRE(parsed.errors.empty());
	REQUIRE(Names(parsed.front) == "2 2 - 4 | ^l B");

	SECTION("An edit of the back keeps the front's divider, and the writer still writes it")
	{
		SignText sign = parsed;
		const SignEditResult result = InsertGlyph(sign, true, 1, "C", SignColor::Location);
		CHECK(result.changed);
		CHECK(result.message.empty());
		CHECK(Names(sign.front) == "2 2 - 4 | ^l B");
		CHECK(Names(sign.back) == "B C");
		CHECK(Edited(sign) == "{@R}22-4{@Y}|{^l}B{@@}{@L}BC");
		CHECK(Names(ParseSignText(Edited(sign)).front) == "2 2 - 4 | ^l B");

		SignText removed = parsed;
		CHECK(RemoveGlyphs(removed, true, { 0 }).changed);
		CHECK(Names(removed.front) == "2 2 - 4 | ^l B");
		SignText cleared = parsed;
		CHECK(ClearFace(cleared, true).changed);
		CHECK(Names(cleared.front) == "2 2 - 4 | ^l B");
	}

	SECTION("An edit of the front repairs it and says so")
	{
		SignText sign = parsed;
		const SignEditResult result = InsertGlyph(sign, false, 7, "C", SignColor::Yellow);
		CHECK(result.changed);
		CHECK(result.message == "Removed a divider that sat between two colours");
		CHECK(Names(sign.front) == "2 2 - 4 ^l B C");
		CHECK(Names(sign.back) == "B");
	}

	SECTION("A move across faces and a swap repair both faces")
	{
		SignText moved = parsed;
		const SignEditResult result = MoveGlyphs(moved, true, { 0 }, false, 0);
		CHECK(result.changed);
		CHECK(result.message == "Removed a divider that sat between two colours");
		CHECK(Names(moved.front) == "B 2 2 - 4 ^l B");
		CHECK(moved.back.glyphs.empty());

		SignText swapped = parsed;
		CHECK(SwapFaces(swapped).changed);
		CHECK(Names(swapped.front) == "B");
		CHECK(Names(swapped.back) == "2 2 - 4 ^l B");
	}
}

TEST_CASE("Sign edits: a kit's own glyphs", "[xplane][sign][edit]")
{
	SignParseOptions options;
	options.kitGlyphs = { { "half", false }, { "logo", true } };
	SignText sign = ParseSignText("{@B}1", options);
	REQUIRE(sign.IsValid());

	// Without the options the edits don't know them
	SignText plain = sign;
	const SignEditResult unknown = InsertGlyph(plain, false, 1, "half", SignColor::Distance);
	CHECK_FALSE(unknown.changed);
	CHECK(unknown.message == "Unknown glyph 'half'");

	// With them: a coloured one takes the colour given (any of the four), a fixed one is a symbol
	CHECK(InsertGlyph(sign, false, 1, "half", SignColor::Distance, options).changed);
	CHECK(InsertGlyph(sign, false, 2, "logo", SignColor::Yellow, options).changed);
	REQUIRE(sign.front.glyphs.size() == 3);
	CHECK((sign.front.glyphs[1].name == "half" && sign.front.glyphs[1].color == SignColor::Distance));
	CHECK((sign.front.glyphs[2].name == "logo" && sign.front.glyphs[2].color == SignColor::Fixed));
	const SignEditResult symbol = InsertGlyph(sign, false, 0, "half", SignColor::Fixed, options);
	CHECK_FALSE(symbol.changed);
	CHECK(symbol.message == "'half' needs a colour");

	// Written in braces, they read back as the same glyphs with the same options (and not without them)
	const std::string text = WriteSignText(sign);
	CHECK(text.find("{half}") != std::string::npos);
	CHECK(text.find("{logo}") != std::string::npos);
	CHECK(SameSignGlyphs(ParseSignText(text, options), sign));
	CHECK_FALSE(ParseSignText(text).IsValid());

	// Recoloured: any of the four with the options, refused without them; a fixed one keeps its art
	CHECK(SetGlyphColor(sign, false, { 1 }, SignColor::Red, options).changed);
	CHECK(sign.front.glyphs[1].color == SignColor::Red);
	CHECK_FALSE(SetGlyphColor(sign, false, { 1 }, SignColor::Yellow).changed);
	CHECK(SetGlyphColor(sign, false, { 2 }, SignColor::Yellow, options).message == "Symbols keep their own colours");

	// X-Plane's own glyphs keep X-Plane's rules with the options too
	CHECK_FALSE(InsertGlyph(sign, false, 0, "^l", SignColor::Distance, options).changed);
	CHECK(InsertGlyph(sign, false, 0, "^l", SignColor::Yellow, options).changed);
}

TEST_CASE("Sign edits: an empty sign is editable", "[xplane][sign][edit]")
{
	SignText empty = ParseSignText("");
	REQUIRE_FALSE(empty.errors.empty());
	CHECK(InsertGlyph(empty, false, 0, "A", SignColor::Yellow).changed);
	CHECK(Edited(empty) == "{@Y}A");
	CHECK(empty.errors.empty());

	SignText colour = ParseSignText("{@Y}");
	CHECK(InsertGlyph(colour, false, 0, "B", SignColor::Red).changed);
	CHECK(Edited(colour) == "{@R}B");

	SignText back = ParseSignText("{@@}");
	CHECK(InsertGlyph(back, true, 0, "C", SignColor::Location).changed);
	CHECK(Edited(back) == "{@@}{@L}C");

	SignText broken = ParseSignText("{@Y");
	REQUIRE_FALSE(broken.errors.empty());
	const SignEditResult result = InsertGlyph(broken, false, 0, "A", SignColor::Yellow);
	CHECK_FALSE(result.changed);
	CHECK(result.message == "Fix the sign text first");
}

TEST_CASE("Sign text: empty signs", "[xplane][sign]")
{
	SECTION("Nothing on the sign: no text, colours or the side switch only")
	{
		for (const std::string_view text : { "", "{@Y}", "{@@}", "{@@,@L}", "{@R}{@@}{@B}" })
		{
			INFO(text);
			const SignText sign = ParseSignText(text);
			CHECK(IsEmptySign(sign));
			CHECK_FALSE(sign.IsValid());
			CHECK_FALSE(sign.errors.empty());
		}
		CHECK(IsEmptySign(SignText{}));
	}

	SECTION("A glyph on either face is not empty")
	{
		CHECK_FALSE(IsEmptySign(ParseSignText("{@Y}A")));
		const SignText backOnly = ParseSignText("{@@}{@Y}A");
		CHECK(backOnly.IsValid());
		CHECK_FALSE(IsEmptySign(backOnly));
		CHECK_FALSE(IsEmptySign(ParseSignText("{hazard}")));
	}

	SECTION("A real error is not empty, glyphs or not")
	{
		for (const std::string_view text : { "{@Q}", "{xyz}", "{@Y", "}", "{@Y}A B", "{@Y}|" })
		{
			INFO(text);
			const SignText sign = ParseSignText(text);
			REQUIRE_FALSE(sign.errors.empty());
			CHECK_FALSE(IsEmptySign(sign));
		}
	}

	SECTION("Faces edited empty: no errors left, still empty and editable")
	{
		SignText sign = ParseSignText("{@L}H{@@}{@Y}A");
		CHECK(ClearFace(sign, false).changed);
		CHECK(ClearFace(sign, true).changed);
		CHECK(sign.errors.empty());
		CHECK(IsEmptySign(sign));
		CHECK(InsertGlyph(sign, false, 0, "B", SignColor::Yellow).changed);
		CHECK_FALSE(IsEmptySign(sign));
	}
}

TEST_CASE("Sign library: JSON round trip, layout and refusals", "[xplane][sign][library]")
{
	SECTION("Three signs survive a write and a parse")
	{
		SignLibrary library;
		library.signs = {
			{"Gate \"B\" 1", "{@L}B1", 2},
			{"Hold 09", "{@Y}^lu|A{@@}{@R}09", 4},
			{"Symbols", "{hazard}{@B}1,2", 5}
		};

		SignLibrary parsed;
		std::string error = "unset";
		REQUIRE(ParseSignLibrary(WriteSignLibrary(library), parsed, &error));
		CHECK(error.empty());
		REQUIRE(parsed.signs.size() == library.signs.size());
		for (size_t i = 0; i < library.signs.size(); ++i)
		{
			CHECK(parsed.signs[i].name == library.signs[i].name);
			CHECK(parsed.signs[i].text == library.signs[i].text);
			CHECK(parsed.signs[i].size == library.signs[i].size);
		}
	}

	SECTION("Written layout: version first, then signs with name, text and size")
	{
		SignLibrary library;
		library.signs = {{"A", "{@L}A", 2}};
		CHECK(WriteSignLibrary(library) == "{\n"
		                                   "    \"version\": 1,\n"
		                                   "    \"signs\": [\n"
		                                   "        {\n"
		                                   "            \"name\": \"A\",\n"
		                                   "            \"text\": \"{@L}A\",\n"
		                                   "            \"size\": 2\n"
		                                   "        }\n"
		                                   "    ]\n"
		                                   "}\n");
	}

	SECTION("An empty library writes an empty signs array")
	{
		CHECK(WriteSignLibrary(SignLibrary{}) == "{\n    \"version\": 1,\n    \"signs\": []\n}\n");
	}

	SECTION("A size outside 1..5 becomes 2 and unknown fields are kept")
	{
		SignLibrary out;
		REQUIRE(ParseSignLibrary(R"({"version":1,"signs":[{"name":"X","text":"{@L}B","size":9,"extra":1}]})", out));
		REQUIRE(out.signs.size() == 1);
		CHECK(out.signs[0].size == 2);
		CHECK(out.signs[0].other == R"({"size":9,"extra":1})");

		REQUIRE(ParseSignLibrary(
			R"({"signs":[{"name":"Lo","text":"t","size":0},{"name":"Hi","text":"t","size":5}]})", out));
		REQUIRE(out.signs.size() == 2);
		CHECK(out.signs[0].size == 2);
		CHECK(out.signs[0].other == R"({"size":0})");
		CHECK(out.signs[1].size == 5);
		CHECK(out.signs[1].other.empty());
	}

	SECTION("A size this build can't use is written back as it was, until a new size is put")
	{
		SignLibrary library;
		REQUIRE(ParseSignLibrary(R"({"signs":[{"name":"Big","text":"{@L}B","size":7},)"
			R"({"name":"Float","text":"{@L}F","size":2.5},{"name":"Word","text":"{@L}W","size":"large"},)"
			R"({"name":"None","text":"{@L}N"}]})", library));
		REQUIRE(library.signs.size() == 4);
		for (const SignLibraryEntry &entry : library.signs)
			CHECK(entry.size == 2);
		CHECK(library.signs[3].other.empty());

		const auto written = [](const SignLibrary &from)
		{
			SignLibrary read;
			REQUIRE(ParseSignLibrary(WriteSignLibrary(from), read));
			return read;
		};
		SignLibrary again = written(library);
		REQUIRE(again.signs.size() == 4);
		CHECK(again.signs[0].other == R"({"size":7})");
		CHECK(again.signs[1].other == R"({"size":2.5})");
		CHECK(again.signs[2].other == R"({"size":"large"})");
		CHECK(again.signs[3].other.empty());
		CHECK(WriteSignLibrary(again).find("\"size\": 2\n") != std::string::npos);	// "None" gets the default

		CHECK(RenameSignLibraryEntry(library, "Big", "Bigger") == SignLibraryChange::Renamed);
		CHECK(PutSignLibraryEntry(library, {"Float", "{@L}F", 3}) == SignLibraryChange::Replaced);
		again = written(library);
		CHECK(again.signs[0].name == "Bigger");
		CHECK(again.signs[0].other == R"({"size":7})");
		CHECK(again.signs[1].size == 3);
		CHECK(again.signs[1].other.empty());

		CHECK(PutSignLibraryEntry(library, {"New", "{@L}N", 4, R"({"size":9,"finish":"x"})"}) ==
			SignLibraryChange::Added);
		CHECK(library.signs.back().other == R"({"finish":"x"})");
		CHECK(written(library).signs.back().size == 4);
	}

	SECTION("An entry without a string name or text is kept unread, not shown as a sign")
	{
		SignLibrary out;
		REQUIRE(ParseSignLibrary(R"({"signs":[{"name":"NoText"},{"text":"{@L}B"},{"name":3,"text":"x"},)"
			R"({"name":"Ok","text":"{@L}A"},7]})", out));
		REQUIRE(out.signs.size() == 1);
		CHECK(out.signs[0].name == "Ok");
		CHECK(out.signs[0].text == "{@L}A");
		CHECK(out.signs[0].size == 2);
		CHECK(out.signs[0].other.empty());
		CHECK(out.unreadEntries == std::vector<std::string>{
			R"({"name":"NoText"})", R"({"text":"{@L}B"})", R"({"name":3,"text":"x"})", "7"});
	}

	SECTION("Malformed input is refused with a reason and leaves the output empty")
	{
		for (const char *text : {"{not json", "", "[]", R"({"signs":3})", R"({"version":1})"})
		{
			SignLibrary out;
			out.signs = {{"Stale", "{@L}S", 2}};
			out.unreadEntries = {"{}"};
			out.other = R"({"stale":1})";
			out.version = 3;
			std::string error;
			CHECK_FALSE(ParseSignLibrary(text, out, &error));
			CHECK_FALSE(error.empty());
			CHECK(out.signs.empty());
			CHECK(out.unreadEntries.empty());
			CHECK(out.other.empty());
			CHECK(out.version == 1);
		}
	}

	SECTION("A newer version is kept; one this build can't use reads as 1 and is written back as it was")
	{
		SignLibrary out;
		REQUIRE(ParseSignLibrary(R"({"version": 7, "signs": []})", out));
		CHECK(out.signs.empty());
		CHECK(out.version == 7);
		CHECK(out.other.empty());

		REQUIRE(ParseSignLibrary(R"({"signs":[]})", out));
		CHECK(out.version == 1);
		CHECK(out.other.empty());
		CHECK(WriteSignLibrary(out).starts_with("{\n    \"version\": 1,\n"));

		for (const std::string kept : {"0", "-3", "\"2\"", "2.5", "99999999999", "18446744073709551615", "null",
			"[1]"})
		{
			CAPTURE(kept);
			REQUIRE(ParseSignLibrary(R"({"version":)" + kept + R"(,"signs":[],"note":1})", out));
			CHECK(out.version == 1);
			CHECK(out.other == R"({"version":)" + kept + R"(,"note":1})");

			SignLibrary again;
			REQUIRE(ParseSignLibrary(WriteSignLibrary(out), again));
			CHECK(again.other == out.other);
			CHECK(WriteSignLibrary(out).starts_with("{\n    \"version\": " + (kept == "[1]" ? "[\n" : kept + ",\n")));
		}
	}

	SECTION("Text that is not valid UTF-8 is written without throwing")
	{
		SignLibrary library;
		library.signs = {{"Bad \xff name", "{@L}\xc3", 2}};
		std::string json;
		REQUIRE_NOTHROW(json = WriteSignLibrary(library));
		SignLibrary parsed;
		CHECK(ParseSignLibrary(json, parsed));
		CHECK(parsed.signs.size() == 1);
	}
}

TEST_CASE("Sign library: what an older build can't read survives its save", "[xplane][sign][library]")
{
	// A library a newer build wrote: a higher version, a top-level field, entry fields and an entry kind this build
	// doesn't know. Editors of every version share the file, so an older one's save must not drop any of it.
	const std::string newer = R"({"version":3,"signs":[)"
		R"({"name":"Alpha","text":"{@L}A","size":2,"finish":"matte","parts":[1,2]},)"
		R"({"name":"Kit only","kit":"custom"},)"
		R"({"name":"Bravo","text":"{@L}B","size":3}],"kits":{"custom":"art.png"}})";

	SignLibrary library;
	REQUIRE(ParseSignLibrary(newer, library));
	REQUIRE(library.signs.size() == 2);
	CHECK(library.version == 3);
	CHECK(library.other == R"({"kits":{"custom":"art.png"}})");
	CHECK(library.signs[0].other == R"({"finish":"matte","parts":[1,2]})");
	CHECK(library.signs[1].other.empty());
	CHECK(library.unreadEntries == std::vector<std::string>{R"({"name":"Kit only","kit":"custom"})"});

	SECTION("Written back as read: known fields first, then the others in their order, unread entries after the signs")
	{
		CHECK(WriteSignLibrary(library) == "{\n"
		                                   "    \"version\": 3,\n"
		                                   "    \"signs\": [\n"
		                                   "        {\n"
		                                   "            \"name\": \"Alpha\",\n"
		                                   "            \"text\": \"{@L}A\",\n"
		                                   "            \"size\": 2,\n"
		                                   "            \"finish\": \"matte\",\n"
		                                   "            \"parts\": [\n"
		                                   "                1,\n"
		                                   "                2\n"
		                                   "            ]\n"
		                                   "        },\n"
		                                   "        {\n"
		                                   "            \"name\": \"Bravo\",\n"
		                                   "            \"text\": \"{@L}B\",\n"
		                                   "            \"size\": 3\n"
		                                   "        },\n"
		                                   "        {\n"
		                                   "            \"name\": \"Kit only\",\n"
		                                   "            \"kit\": \"custom\"\n"
		                                   "        }\n"
		                                   "    ],\n"
		                                   "    \"kits\": {\n"
		                                   "        \"custom\": \"art.png\"\n"
		                                   "    }\n"
		                                   "}\n");
	}

	SECTION("Each change keeps them: replace, rename, add, remove")
	{
		CHECK(PutSignLibraryEntry(library, {"alpha", "{@R}22", 4}) == SignLibraryChange::Replaced);
		CHECK(RenameSignLibraryEntry(library, "Alpha", "Alpha two") == SignLibraryChange::Renamed);
		CHECK(PutSignLibraryEntry(library, {"Charlie", "{@L}C", 2}) == SignLibraryChange::Added);
		CHECK(RemoveSignLibraryEntry(library, "Bravo") == SignLibraryChange::Removed);

		SignLibrary again;
		REQUIRE(ParseSignLibrary(WriteSignLibrary(library), again));
		REQUIRE(again.signs.size() == 2);
		CHECK(again.signs[0].name == "Alpha two");
		CHECK(again.signs[0].text == "{@R}22");
		CHECK(again.signs[0].size == 4);
		CHECK(again.signs[0].other == R"({"finish":"matte","parts":[1,2]})");
		CHECK(again.signs[1].name == "Charlie");
		CHECK(again.signs[1].other.empty());
		CHECK(again.unreadEntries == library.unreadEntries);
		CHECK(again.other == library.other);
		CHECK(again.version == 3);
	}

	SECTION("A sign added with other fields keeps them")
	{
		CHECK(PutSignLibraryEntry(library, {"Delta", "{@L}D", 2, R"({"finish":"matte"})"}) ==
			SignLibraryChange::Added);
		CHECK(library.signs.back().other == R"({"finish":"matte"})");
	}

	SECTION("Kept fields named like written ones, and kept text that isn't JSON, are left out; a kept size and version "
		"are written")
	{
		SignLibrary odd;
		odd.version = 0;
		odd.other = R"({"version":9,"signs":[],"note":"kept"})";
		odd.signs = {{"A", "{@L}A", 2, R"({"name":"B","size":5,"color":"red"})"}, {"B", "{@L}B", 2, "not json"}};
		odd.unreadEntries = {"{broken", R"({"kit":"x"})"};

		SignLibrary read;
		REQUIRE(ParseSignLibrary(WriteSignLibrary(odd), read));
		CHECK(read.version == 9);
		CHECK(read.other == R"({"note":"kept"})");

		odd.other.clear();
		REQUIRE(ParseSignLibrary(WriteSignLibrary(odd), read));
		CHECK(read.version == 1);	// No kept version: version 0 is written as 1
		REQUIRE(read.signs.size() == 2);
		CHECK(read.signs[0].name == "A");
		CHECK(read.signs[0].size == 5);
		CHECK(read.signs[0].other == R"({"color":"red"})");
		CHECK(read.signs[1].other.empty());
		CHECK(read.unreadEntries == std::vector<std::string>{R"({"kit":"x"})"});
	}
}

TEST_CASE("Sign library: a sign's kit", "[xplane][sign][library]")
{
	SECTION("A kit and its padding are written after the size, and read back")
	{
		SignLibrary library;
		library.signs = { { "Kit", "{@L}A{@@}{@B}1{half}", 4, "", "xcodr-aep", AptSignKitPadding::Start },
			{ "Ours", "{@Y}B", 2, "", XPLANE_SIGN_KIT_ID, AptSignKitPadding::Default },
			{ "Padding only", "{@Y}C", 2, "", "", AptSignKitPadding::End } };
		const std::string json = WriteSignLibrary(library);
		CHECK(json.find("            \"size\": 4,\n"
		                "            \"kit\": \"xcodr-aep\",\n"
		                "            \"kit-padding\": \"start\"\n") != std::string::npos);
		CHECK(json.find("\"kit\": \"xplane\"\n") != std::string::npos);
		CHECK(json.find("\"kit-padding\": \"end\"\n") != std::string::npos);

		SignLibrary read;
		REQUIRE(ParseSignLibrary(json, read));
		REQUIRE(read.signs.size() == 3);
		for (size_t i = 0; i < read.signs.size(); ++i)
		{
			CHECK(read.signs[i].kit == library.signs[i].kit);
			CHECK(read.signs[i].kitPadding == library.signs[i].kitPadding);
			CHECK(read.signs[i].other.empty());
		}
	}

	SECTION("A sign without a kit is written as before kits")
	{
		SignLibrary library;
		library.signs = { { "A", "{@L}A", 2 } };
		CHECK(WriteSignLibrary(library) == "{\n"
		                                   "    \"version\": 1,\n"
		                                   "    \"signs\": [\n"
		                                   "        {\n"
		                                   "            \"name\": \"A\",\n"
		                                   "            \"text\": \"{@L}A\",\n"
		                                   "            \"size\": 2\n"
		                                   "        }\n"
		                                   "    ]\n"
		                                   "}\n");
		SignLibrary read;
		REQUIRE(ParseSignLibrary(R"({"signs":[{"name":"A","text":"{@L}A","kit-padding":"default"}]})", read));
		REQUIRE(read.signs.size() == 1);
		CHECK((read.signs[0].kit.empty() && read.signs[0].kitPadding == AptSignKitPadding::Default));
		CHECK(read.signs[0].other.empty());
	}

	SECTION("A kit or padding this build can't read is kept and written back as it was, until a new one is put")
	{
		SignLibrary library;
		REQUIRE(ParseSignLibrary(R"({"signs":[{"name":"A","text":"{@L}A","kit":5,"kit-padding":"middle"},)"
			R"({"name":"B","text":"{@L}B","kit":"aep","kit-padding":7}]})", library));
		REQUIRE(library.signs.size() == 2);
		CHECK((library.signs[0].kit.empty() && library.signs[0].kitPadding == AptSignKitPadding::Default));
		CHECK(library.signs[0].other == R"({"kit":5,"kit-padding":"middle"})");
		CHECK((library.signs[1].kit == "aep" && library.signs[1].other == R"({"kit-padding":7})"));

		SignLibrary again;
		REQUIRE(ParseSignLibrary(WriteSignLibrary(library), again));
		CHECK(again.signs[0].other == library.signs[0].other);
		CHECK((again.signs[1].kit == "aep" && again.signs[1].other == library.signs[1].other));

		// Put again: the kit and padding given replace them (an empty kit too: the entry then has none)
		CHECK(PutSignLibraryEntry(library, { "a", "{@L}A", 2, "", "aep", AptSignKitPadding::End }) ==
			SignLibraryChange::Replaced);
		CHECK((library.signs[0].kit == "aep" && library.signs[0].kitPadding == AptSignKitPadding::End));
		CHECK(library.signs[0].other.empty());
		CHECK(PutSignLibraryEntry(library, { "B", "{@L}B", 2 }) == SignLibraryChange::Replaced);
		CHECK((library.signs[1].kit.empty() && library.signs[1].other.empty()));
		CHECK(PutSignLibraryEntry(library, { "C", "{@L}C", 2, R"({"kit":"x","kit-padding":"end","n":1})", "y" }) ==
			SignLibraryChange::Added);
		CHECK((library.signs[2].kit == "y" && library.signs[2].other == R"({"n":1})"));
		REQUIRE(ParseSignLibrary(WriteSignLibrary(library), again));
		REQUIRE(again.signs.size() == 3);
		CHECK((again.signs[0].kit == "aep" && again.signs[0].kitPadding == AptSignKitPadding::End));
		CHECK(again.signs[1].kit.empty());
		CHECK(again.signs[2].kit == "y");
	}

	SECTION("A rename keeps the kit")
	{
		SignLibrary library;
		library.signs = { { "A", "{@L}A", 2, "", "aep", AptSignKitPadding::Start } };
		CHECK(RenameSignLibraryEntry(library, "A", "Alpha") == SignLibraryChange::Renamed);
		CHECK((library.signs[0].kit == "aep" && library.signs[0].kitPadding == AptSignKitPadding::Start));
	}
}

TEST_CASE("Sign library: byte order mark, names compared without case, lookups", "[xplane][sign][library]")
{
	SECTION("A byte order mark is skipped, and the library then parses")
	{
		const std::string withMark = std::string("\xEF\xBB\xBF") + R"({"signs":[{"name":"A","text":"{@L}A"}]})";
		SignLibrary out;
		REQUIRE(ParseSignLibrary(SkipByteOrderMark(withMark), out));
		CHECK(out.signs.size() == 1);
		CHECK(SkipByteOrderMark("{}") == "{}");
		CHECK(SkipByteOrderMark("").empty());
		CHECK(SkipByteOrderMark("\xEF\xBB").size() == 2);
	}

	SECTION("Names are trimmed and compared with ASCII folding")
	{
		CHECK(TrimSignName("  Gate B1 \t") == "Gate B1");
		CHECK(TrimSignName(" \t ").empty());
		CHECK(TrimSignName("").empty());
		CHECK(SameSignName("Gate B1", "gate b1"));
		CHECK_FALSE(SameSignName("Gate B1", "Gate B2"));
		CHECK_FALSE(SameSignName("Gate", "Gate "));
	}

	SECTION("A lookup finds an entry by name and can skip one")
	{
		SignLibrary library;
		library.signs = {{"Alpha", "{@L}A", 2}, {"Bravo", "{@L}B", 2}};
		CHECK(FindSignLibraryName(library, "BRAVO") == 1);
		CHECK(FindSignLibraryName(library, "Bravo", 1) == static_cast<size_t>(-1));
		CHECK(FindSignLibraryName(library, "Charlie") == static_cast<size_t>(-1));
	}
}

TEST_CASE("Sign library: changes name their entry, as another editor left the file", "[xplane][sign][library]")
{
	// What each editor read: they apply their one change to the file as it is now, not to an old copy
	SignLibrary file;
	file.signs = {{"Alpha", "{@L}A", 2}, {"Bravo", "{@L}B", 2}};

	SECTION("Put adds a new name after the others, trimmed")
	{
		CHECK(PutSignLibraryEntry(file, {"  Charlie ", "{@Y}C{^r}", 3}) == SignLibraryChange::Added);
		REQUIRE(file.signs.size() == 3);
		CHECK(file.signs[2].name == "Charlie");
		CHECK(file.signs[2].text == "{@Y}C{^r}");
		CHECK(file.signs[2].size == 3);
		CHECK(file.signs[0].name == "Alpha");
		CHECK(file.signs[1].name == "Bravo");
	}

	SECTION("Put on a name the file has replaces its text and size, keeping its name and place")
	{
		CHECK(PutSignLibraryEntry(file, {"alpha", "{@R}22", 1}) == SignLibraryChange::Replaced);
		REQUIRE(file.signs.size() == 2);
		CHECK(file.signs[0].name == "Alpha");
		CHECK(file.signs[0].text == "{@R}22");
		CHECK(file.signs[0].size == 1);
	}

	SECTION("Put refuses an empty name")
	{
		CHECK(PutSignLibraryEntry(file, {" \t", "{@L}A", 2}) == SignLibraryChange::EmptyName);
		CHECK(file.signs.size() == 2);
	}

	SECTION("Two editors' saves both stay: each adds to what the other wrote")
	{
		SignLibrary mine = file, theirs = file;
		CHECK(PutSignLibraryEntry(theirs, {"Yankee", "{@L}Y", 2}) == SignLibraryChange::Added);
		// I read the file after they wrote it, then add mine
		mine = theirs;
		CHECK(PutSignLibraryEntry(mine, {"Xray", "{@L}X", 2}) == SignLibraryChange::Added);
		REQUIRE(mine.signs.size() == 4);
		CHECK(FindSignLibraryName(mine, "Yankee") == 2);
		CHECK(FindSignLibraryName(mine, "Xray") == 3);
	}

	SECTION("Rename finds the entry by name, case-insensitively, and allows a change of case")
	{
		CHECK(RenameSignLibraryEntry(file, "BRAVO", " Bravo two ") == SignLibraryChange::Renamed);
		CHECK(file.signs[1].name == "Bravo two");
		CHECK(RenameSignLibraryEntry(file, "alpha", "ALPHA") == SignLibraryChange::Renamed);
		CHECK(file.signs[0].name == "ALPHA");
	}

	SECTION("Rename refuses a missing entry, a taken name and an empty one, and changes nothing")
	{
		const SignLibrary before = file;
		CHECK(RenameSignLibraryEntry(file, "Charlie", "Delta") == SignLibraryChange::Missing);
		CHECK(RenameSignLibraryEntry(file, "Alpha", "bravo") == SignLibraryChange::NameTaken);
		CHECK(RenameSignLibraryEntry(file, "Alpha", "  ") == SignLibraryChange::EmptyName);
		REQUIRE(file.signs.size() == before.signs.size());
		for (size_t i = 0; i < file.signs.size(); ++i)
			CHECK(file.signs[i].name == before.signs[i].name);
	}

	SECTION("Remove finds the entry by name, and refuses one another editor already removed")
	{
		CHECK(RemoveSignLibraryEntry(file, "alpha") == SignLibraryChange::Removed);
		REQUIRE(file.signs.size() == 1);
		CHECK(file.signs[0].name == "Bravo");
		CHECK(RemoveSignLibraryEntry(file, "Alpha") == SignLibraryChange::Missing);
		CHECK(file.signs.size() == 1);
	}

	SECTION("Only the outcomes that change the library count as changes")
	{
		CHECK(IsSignLibraryChanged(SignLibraryChange::Added));
		CHECK(IsSignLibraryChanged(SignLibraryChange::Replaced));
		CHECK(IsSignLibraryChanged(SignLibraryChange::Renamed));
		CHECK(IsSignLibraryChanged(SignLibraryChange::Removed));
		CHECK_FALSE(IsSignLibraryChanged(SignLibraryChange::Missing));
		CHECK_FALSE(IsSignLibraryChanged(SignLibraryChange::NameTaken));
		CHECK_FALSE(IsSignLibraryChanged(SignLibraryChange::EmptyName));
	}
}

TEST_CASE("Sign text: two spellings of one sign have the same glyphs", "[xplane][sign]")
{
	CHECK(SameSignGlyphs(ParseSignText("{@Y,^l}A"), ParseSignText("{@Y}{^l}A")));
	CHECK(SameSignGlyphs(ParseSignText("{@L}H{@@,@Y,^l}A{^r}"), ParseSignText("{@L}H{@@}{@Y}{^l}A{^r}")));
	CHECK(SameSignGlyphs(ParseSignText("{@Y,WEST_APRON}"), ParseSignText("{@Y}WEST_APRON")));
	CHECK(SameSignGlyphs(ParseSignText(""), ParseSignText("{@Y}")));

	// Another glyph, another colour, another face or one glyph more is another sign
	CHECK_FALSE(SameSignGlyphs(ParseSignText("{@Y}A"), ParseSignText("{@Y}B")));
	CHECK_FALSE(SameSignGlyphs(ParseSignText("{@Y}A"), ParseSignText("{@L}A")));
	CHECK_FALSE(SameSignGlyphs(ParseSignText("{@Y}A"), ParseSignText("{@@,@Y}A")));
	CHECK_FALSE(SameSignGlyphs(ParseSignText("{@Y}A"), ParseSignText("{@Y}AB")));

	// A written sign has the glyphs of the text it was written from
	const SignText parsed = ParseSignText("{@L}P2{@R}16-34CAT{r1}{@Y}{@@}{^lu}P2{@L}P2");
	CHECK(SameSignGlyphs(parsed, ParseSignText(WriteSignText(parsed))));
}
