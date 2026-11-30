/**
 * -------------------------------------------------------
 * Scenery Editor X - Tests
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * LightEditTests.cpp
 * -------------------------------------------------------
 * The Lighting Editor's core (issue #110): OBJ lights keep their source lines, the editable light document writes an
 * OBJ back changing only its light lines (indentation, comments, line endings and every other byte kept), lights
 * repeated across LODs edit as one, new lights go into every LOD band, LIGHT_PARAM defaults follow lights.txt
 * parameter names, the catalog groups by name prefix, debug shapes follow spill range / cone width, and variants copy
 * an object's textures.
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/xplane/xp_light_edit.h>
#include <SceneryEditorX/xplane/xp_obj8.h>
#include <SceneryEditorX/xplane/xp_text.h>
#include <algorithm>
#include <string>
#include <string_view>

using namespace SceneryEditorX::XPlane;

namespace
{
	/* @brief Parses OBJ text and builds its light document (both must succeed). */
	LightDocument BuildDocument(const std::string &text, Obj8Data *parsed = nullptr)
	{
		Obj8Data data;
		std::string error;
		REQUIRE(ParseObj8(text, data, &error));
		LightDocument document;
		REQUIRE(BuildLightDocument(text, data, document, &error));
		if (parsed)
			*parsed = std::move(data);
		return document;
	}

	/* @brief The text of one 1-based line (without its ending). */
	std::string LineOf(const std::string &text, const uint32_t number)
	{
		LineReader reader(text);
		std::string_view line;
		while (reader.Next(line))
		{
			if (reader.GetLineNumber() == number)
				return std::string(line);
		}
		return {};
	}

	// A triangle for TRIS rows to draw
	constexpr const char *TRIANGLE = "VT 0 0 0 0 1 0 0 0\nVT 1 0 0 0 1 0 0 0\nVT 0 0 1 0 1 0 0 0\nIDX 0\nIDX 1\nIDX 2\n";
}

// -------------------------------------------------------

TEST_CASE("OBJ lights remember their source line", "[xplane][light-edit]")
{
	const std::string text =
		"I\n"									// 1
		"800\n"									// 2
		"OBJ\n"									// 3
		"\n"									// 4
		"POINT_COUNTS 0 0 0 0\n"				// 5
		"# lights\n"							// 6
		"LIGHT_NAMED airplane_nav_left_size 1 2 3\n"	// 7
		"IF GLOBAL_LIGHTING\n"					// 8
		"LIGHT_PARAM full_custom_halo 0 1 0 1 1 1 1 0.5\n"	// 9
		"ENDIF\n";								// 10

	Obj8Data data;
	std::string error;
	REQUIRE(ParseObj8(text, data, &error));
	REQUIRE(data.lights.size() == 2);
	CHECK(data.lights[0].line == 7);
	CHECK(data.lights[1].line == 9);
}

TEST_CASE("An unedited light document writes the file back byte for byte", "[xplane][light-edit]")
{
	const std::string text =
		"I\r\n800\r\nOBJ\r\n\r\nPOINT_COUNTS 0 0 0 0\r\n"
		"ATTR_LOD 0 100\r\n"
		"\tLIGHT_NAMED\tairplane_nav_left_size\t1.0000\t2\t-0.0000 # left\r\n"
		"LIGHT_PARAM full_custom_halo 0 1 0 1 1 1 1 0.5\r\n"
		"ATTR_LOD 100 1000\r\n"
		"\tLIGHT_NAMED\tairplane_nav_left_size\t1.0000\t2\t-0.0000 # left\r\n"
		"# end\r\n";

	const LightDocument document = BuildDocument(text);
	CHECK(document.crlf);
	CHECK(document.lights.size() == 2);	// The named light's two LOD copies are one light

	std::string out;
	std::string error;
	REQUIRE(ApplyLightEdits(text, document, out, &error));
	CHECK(out == text);
}

TEST_CASE("Editing a light rewrites only its line, keeping indentation, comment and CRLF", "[xplane][light-edit]")
{
	const std::string head = "I\r\n800\r\nOBJ\r\n\r\nPOINT_COUNTS 0 0 0 0\r\n";
	const std::string text = head + "\tLIGHT_NAMED name 0 0 0 # note\r\nLIGHT_NAMED other 1 1 1\r\n";

	LightDocument document = BuildDocument(text);
	REQUIRE(document.lights.size() == 2);
	CHECK(document.lights[0].args.empty());	// The comment isn't an argument
	document.lights[0].position[0] = 1.5f;
	document.lights[0].position[1] = 2.0f;
	document.lights[0].position[2] = -3.0f;

	std::string out;
	REQUIRE(ApplyLightEdits(text, document, out));
	CHECK(out == head + "\tLIGHT_NAMED name 1.5 2 -3 # note\r\nLIGHT_NAMED other 1 1 1\r\n");
}

TEST_CASE("Light numbers print shortest, without exponents or negative zero", "[xplane][light-edit]")
{
	CHECK(FormatLightNumber(1.5f) == "1.5");
	CHECK(FormatLightNumber(2.0f) == "2");
	CHECK(FormatLightNumber(-0.0f) == "0");
	CHECK(FormatLightNumber(11.6385f) == "11.6385");
	CHECK(FormatLightNumber(0.000015f).find('e') == std::string::npos);
}

TEST_CASE("Identical lights in two LODs edit as one", "[xplane][light-edit]")
{
	const std::string head = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n";
	const std::string text = head + "ATTR_LOD 0 100\nLIGHT_NAMED a 0 1 0\nATTR_LOD 100 1000\nLIGHT_NAMED a 0 1 0\n";

	LightDocument document = BuildDocument(text);
	REQUIRE(document.lights.size() == 1);
	CHECK(document.lights[0].lines == std::vector<uint32_t>{ 7, 9 });
	CHECK(document.lights[0].lods == std::vector<int>{ 0, 1 });

	SECTION("an edit changes every copy")
	{
		document.lights[0].position[1] = 2.0f;
		std::string out;
		REQUIRE(ApplyLightEdits(text, document, out));
		CHECK(out == head + "ATTR_LOD 0 100\nLIGHT_NAMED a 0 2 0\nATTR_LOD 100 1000\nLIGHT_NAMED a 0 2 0\n");
	}
	SECTION("a delete removes every copy")
	{
		document.lights.clear();
		std::string out;
		REQUIRE(ApplyLightEdits(text, document, out));
		CHECK(out == head + "ATTR_LOD 0 100\nATTR_LOD 100 1000\n");
	}
}

TEST_CASE("New lights go into every LOD band after its last light, or at its end", "[xplane][light-edit]")
{
	const std::string head = std::string("I\n800\nOBJ\n\nPOINT_COUNTS 3 0 0 3\n") + TRIANGLE;	// Lines 1-11
	const std::string text = head + "ATTR_LOD 0 100\nTRIS 0 3\nLIGHT_NAMED a 0 1 0\n"	// 12-14
									"ATTR_LOD 100 1000\nTRIS 0 3\n\n# end\n";			// 15-18

	Obj8Data data;
	LightDocument document = BuildDocument(text, &data);
	REQUIRE(data.lods.size() == 2);
	CHECK(data.lods[0].line == 12);
	CHECK(data.lods[1].line == 15);
	REQUIRE(document.bands.size() == 2);
	CHECK(document.bands[0].lastLightLine == 14);
	CHECK(document.bands[1].lastLightLine == 0);
	CHECK(document.bands[1].lastCommandLine == 16);

	EditableLight added;
	added.kind = Obj8Light::Kind::Named;
	added.name = "b";
	added.position[0] = 1.0f;
	added.position[1] = 2.0f;
	added.position[2] = 3.0f;
	document.lights.push_back(added);

	std::string out;
	REQUIRE(ApplyLightEdits(text, document, out));
	CHECK(out == head + "ATTR_LOD 0 100\nTRIS 0 3\nLIGHT_NAMED a 0 1 0\nLIGHT_NAMED b 1 2 3\n"
						"ATTR_LOD 100 1000\nTRIS 0 3\nLIGHT_NAMED b 1 2 3\n\n# end\n");

	// The new light's copies read back as one light
	const LightDocument again = BuildDocument(out);
	REQUIRE(again.lights.size() == 2);
	CHECK(again.lights[1].lines.size() == 2);
}

TEST_CASE("Lights in animation groups and IF branches are never merged or moved", "[xplane][light-edit]")
{
	const std::string head = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n";	// Lines 1-5
	const std::string text = head +
		"ATTR_LOD 0 100\nANIM_begin\nLIGHT_NAMED a 0 0 0\nANIM_end\n"			// 6-9
		"ATTR_LOD 100 1000\nANIM_begin\nLIGHT_NAMED a 0 0 0\nANIM_end\n"		// 10-13
		"IF GLOBAL_LIGHTING\nLIGHT_NAMED on 0 0 0\nELSE\nLIGHT_NAMED off 0 0 0\nENDIF\n";	// 14-18

	LightDocument document = BuildDocument(text);
	CHECK(document.lights.size() == 3);	// Both group copies stay separate; the inactive branch isn't read
	CHECK(std::find(document.originalLines.begin(), document.originalLines.end(), 17u) == document.originalLines.end());

	// Every light deleted and one added: the inactive branch survives, and the new light lands outside the groups and the IF
	document.lights.clear();
	EditableLight added;
	added.name = "new";
	added.position[0] = added.position[1] = added.position[2] = 1.0f;
	document.lights.push_back(added);

	std::string out;
	REQUIRE(ApplyLightEdits(text, document, out));
	CHECK(out == head + "ATTR_LOD 0 100\nANIM_begin\nANIM_end\nLIGHT_NAMED new 1 1 1\n"
						"ATTR_LOD 100 1000\nANIM_begin\nANIM_end\n"
						"IF GLOBAL_LIGHTING\nELSE\nLIGHT_NAMED off 0 0 0\nENDIF\nLIGHT_NAMED new 1 1 1\n");
}

TEST_CASE("LIGHT_PARAM keeps its cd suffix and unchanged words", "[xplane][light-edit]")
{
	const std::string head = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n";
	const std::string text = head + "LIGHT_PARAM x 0 0 0 1 1 1 150cd 0 0 1 0.9\n";

	LightDocument document = BuildDocument(text);
	REQUIRE(document.lights.size() == 1);
	CHECK(document.lights[0].kind == Obj8Light::Kind::Param);
	CHECK(document.lights[0].args == std::vector<std::string>{ "1", "1", "1", "150cd", "0", "0", "1", "0.9" });

	document.lights[0].position[0] = 5.0f;
	std::string out;
	REQUIRE(ApplyLightEdits(text, document, out));
	CHECK(LineOf(out, 6) == "LIGHT_PARAM x 5 0 0 1 1 1 150cd 0 0 1 0.9");

	const Obj8Light light = ToObj8Light(document.lights[0]);
	CHECK(light.params == std::vector<float>{ 1.0f, 1.0f, 1.0f, 150.0f, 0.0f, 0.0f, 1.0f, 0.9f });
}

TEST_CASE("Apply fails when the file changed on disk", "[xplane][light-edit]")
{
	const std::string head = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n";
	const LightDocument document = BuildDocument(head + "LIGHT_NAMED a 0 0 0\n");

	std::string out = "unchanged";
	std::string error;
	CHECK_FALSE(ApplyLightEdits(head + "TRIS 0 3\n", document, out, &error));
	CHECK(out == "unchanged");
	CHECK(error.find("line 6") != std::string::npos);
}

TEST_CASE("Default arguments follow the parameter names", "[xplane][light-edit]")
{
	LightDefinition definition;
	definition.name = "airplane_landing_bb";
	definition.params = { "R", "G", "B", "INDEX", "INTENSITY", "DX", "DY", "DZ", "WIDTH" };
	CHECK(DefaultLightArgs(definition) == std::vector<std::string>{ "1", "1", "1", "0", "1000cd", "0", "0", "1", "0.5" });

	definition.params = { "ZERO", "ZERO_", "NEG_ONE", "DIR_MAG", "SIZE", "A", "UNKNOWN" };
	CHECK(DefaultLightArgs(definition) == std::vector<std::string>{ "0", "0", "-1", "1", "1", "1", "0" });

	// Custom lights: white, the whole texture / a 60 degree cone, no dataref
	CHECK(DefaultCustomLightArgs(Obj8Light::Kind::Custom) == std::vector<std::string>{ "1", "1", "1", "1", "1", "0", "0", "1", "1", "NULL" });
	CHECK(DefaultCustomLightArgs(Obj8Light::Kind::SpillCustom) == std::vector<std::string>{ "1", "1", "1", "1", "5", "0", "0", "1", "0.5", "NULL" });
}
