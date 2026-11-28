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
		CHECK(sign.front.glyphs[0].color == SignColor::Location);
		CHECK(sign.front.glyphs[2].color == SignColor::Red);
		CHECK(Names(sign.back) == "^lu P 2 P 2");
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
		CHECK(distance.front.glyphs[0].color == SignColor::Distance);

		const SignText noEntry = ParseSignText("{no-entry}");
		CHECK(noEntry.IsValid());
		CHECK(noEntry.front.glyphs[0].name == "no-entry");
		CHECK(noEntry.front.glyphs[0].color == SignColor::Fixed);

		CHECK(Names(ParseSignText("{@Y}A{comma}B").front) == "A , B");
		CHECK(Names(ParseSignText("{@Y}*").front) == "*");
		CHECK(Names(ParseSignText("{@R}{r2}").front) == "r2");

		const SignText location = ParseSignText("{@L,A}");
		CHECK(location.IsValid());
		CHECK(Names(location.front) == "A");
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
		CHECK(sign.front.glyphs[0].color == SignColor::Fixed);
		CHECK(sign.front.glyphs[1].color == SignColor::Yellow);
		CHECK(Names(ParseSignText("{@R}{safety}A").front) == "safety A");
		CHECK(ParseSignText("{@R}{critical}A").front.glyphs[1].color == SignColor::Red);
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
		{ "{@Y}BOOK|{@R}CASE", "Divider between different colours", 8 },
		{ "{@Y}|A", "Divider at the start of a side", 4 },
		{ "{@Y}A|", "Divider at the end of a side", 5 },
		{ "{@Y}A||B", "Two dividers in a row", 6 },
		{ "{@Y}A|{hazard}", "Divider next to a fixed glyph", 5 },
		{ "{@Y}A{@@}B{@@}C", "The back side is already started", 11 },
		{ "{@Y}{@@}", "The sign has no glyphs", 0 },
		{ "{@@}", "The sign has no glyphs", 0 },
		{ "{@Y,,A}", "Empty item between commas", 4 },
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
			Seen &seen = firstErrors[sign.errors.empty() ? std::string("Empty front side") : sign.errors[0].message];
			if (seen.count++ == 0)
				seen.example = text;
		}
	}

	std::vector<std::pair<std::string, Seen>> ranked(firstErrors.begin(), firstErrors.end());
	std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) { return a.second.count > b.second.count; });
	std::string summary = std::to_string(signs) + " signs, " + std::to_string(failures) + " failures";
	for (size_t i = 0; i < ranked.size() && i < 10; ++i)
		summary += "\n  " + std::to_string(ranked[i].second.count) + " x " + ranked[i].first + "   e.g. " + ranked[i].second.example;
	INFO(summary);

	CHECK(signs > 100000);
	CHECK(failures * 10000 < signs);
}
