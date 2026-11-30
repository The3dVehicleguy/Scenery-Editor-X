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
