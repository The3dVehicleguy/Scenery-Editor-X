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
#include <SceneryEditorX/xplane/xp_facade_authoring.h>
#include <SceneryEditorX/xplane/xp_light_edit.h>
#include <SceneryEditorX/xplane/xp_light_info.h>
#include <SceneryEditorX/xplane/xp_obj8.h>
#include <SceneryEditorX/xplane/xp_text.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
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

TEST_CASE("Apply refuses a name or argument that wouldn't read back as one word", "[xplane][light-edit]")
{
	const std::string head = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n";
	const std::string text = head + "LIGHT_NAMED a 0 0 0\nLIGHT_CUSTOM 0 0 0 1 1 1 1 0.5 0 0 1 1 sim/x\n";
	const LightDocument document = BuildDocument(text);
	REQUIRE(document.lights.size() == 2);

	// A line break would start a command of its own, '#' comments out the rest of the line, a blank splits the word
	const std::vector<std::string> bad = { "", "X\nTRIS 0 3", "a\rb", "a#b", "#", "a b", "a\tb", "a\fb", "a\vb" };
	for (const std::string &word : bad)
	{
		CAPTURE(word);
		std::string out = "unchanged";
		std::string error;

		LightDocument named = document;
		named.lights[0].name = word;
		CHECK_FALSE(ApplyLightEdits(text, named, out, &error));
		CHECK(error.find("line 6") != std::string::npos);
		CHECK(error.find("light name") != std::string::npos);

		LightDocument custom = document;
		custom.lights[1].args.back() = word;
		CHECK_FALSE(ApplyLightEdits(text, custom, out, &error));
		CHECK(error.find("line 7") != std::string::npos);
		CHECK(error.find("light argument") != std::string::npos);

		LightDocument added = document;
		EditableLight light;
		light.name = word;
		added.lights.push_back(light);
		CHECK_FALSE(ApplyLightEdits(text, added, out, &error));
		CHECK(error.find("new light") != std::string::npos);

		LightDocument addedArg = document;
		EditableLight param;
		param.kind = Obj8Light::Kind::Param;
		param.name = "full_custom_halo";
		param.args = { "1", word };
		addedArg.lights.push_back(param);
		CHECK_FALSE(ApplyLightEdits(text, addedArg, out, &error));
		CHECK(error.find("light argument") != std::string::npos);

		CHECK(out == "unchanged");
	}

	SECTION("Lines it doesn't rewrite are never checked, and plain words still go through")
	{
		LightDocument edited = document;
		edited.lights[0].name = "airplane_beacon";
		edited.lights[1].args.back() = "sim/flightmodel/lights[0]";
		std::string out;
		REQUIRE(ApplyLightEdits(text, edited, out));
		CHECK(out == head + "LIGHT_NAMED airplane_beacon 0 0 0\n"
		                    "LIGHT_CUSTOM 0 0 0 1 1 1 1 0.5 0 0 1 1 sim/flightmodel/lights[0]\n");
	}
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

// -------------------------------------------------------
// Catalog summaries, debug shapes, variants
// -------------------------------------------------------

namespace
{
	// A small lights.txt: a parameterized directional photometric light, a flashing named light, a dataref-driven one
	constexpr const char *LIBRARY_LIGHTS = "A\n850\nLIGHT_SPECS\n\n"
		"TEXTURE 1000_lights_close.dds\nX_DIVISIONS 16\nY_DIVISIONS 8\n"
		"LIGHT_PARAM_DEF\tairplane_nav_bb\t9\tR\tG\tB\tINDEX\tINTENSITY\tDX\tDY\tDZ\tWIDTH\n"
		"BILLBOARD_HW\tairplane_nav_bb\tR\tG\tB\t1\tINTENSITY\t1 3 5\tDX\tDY\tDZ\tWIDTH\t0\t0\t0\t0\n"
		"BILLBOARD_HW\ttaxi_g\t0\t1\t0\t1\t15cd\t1 3 5\t0\t0\t0\t1\t0\t0\t0\t1\n"
		"SPILL_HW_FLA\ttaxi_g\t0\t1\t0\t1\t5\t1\t0\t1\t0\n"
		"BILLBOARD_SW\ttest\t1\t1\t1\t1\t1\t1 2 6\t0\t0\t0\t1\tsim/graphics/animation/lights/strobe\n";
}

TEST_CASE("The catalog groups lights by name prefix", "[xplane][light-edit]")
{
	LightCatalog catalog;
	REQUIRE(catalog.Parse(LIBRARY_LIGHTS));

	const std::vector<LightSummary> lights = SummarizeCatalog(catalog);
	REQUIRE(lights.size() == 3);
	CHECK(lights[0].name == "airplane_nav_bb");
	CHECK(lights[0].group == "airplane");
	CHECK(lights[1].name == "test");
	CHECK(lights[1].group == "other");
	CHECK(lights[2].name == "taxi_g");
	CHECK(lights[2].group == "taxi");

	const LightSummary &nav = lights[0];
	CHECK(nav.params.size() == 9);
	CHECK(nav.billboard);
	CHECK_FALSE(nav.spill);
	CHECK(nav.photometric);
	CHECK(nav.directional);
	CHECK_FALSE(nav.flashing);
	CHECK_FALSE(nav.dataref);
	CHECK(nav.hasCell);
	CHECK(nav.cell[2] > nav.cell[0]);

	const LightSummary &taxi = lights[2];
	CHECK(taxi.params.empty());
	CHECK(taxi.billboard);
	CHECK(taxi.spill);
	CHECK(taxi.photometric);
	CHECK_FALSE(taxi.directional);
	CHECK(taxi.flashing);

	CHECK(lights[1].dataref);
	CHECK(lights[1].flashing);	// The strobe processor
}

TEST_CASE("Light shapes follow spill range and cone width", "[xplane][light-edit]")
{
	ResolvedLight spot;
	LightSpillSpec spill;
	spill.size = 20.0f;
	spill.direction[2] = 1.0f;
	spill.width = 0.5f;
	spot.spills.push_back(spill);

	const LightShapes shapes = ComputeLightShapes(spot);
	CHECK(shapes.hasReach);
	CHECK(shapes.reach == Catch::Approx(20.0f));
	CHECK(shapes.reachHalfAngleDeg == Catch::Approx(60.0f));
	CHECK(shapes.falloff == Catch::Approx(10.0f));
	CHECK(shapes.reachDirection[2] == Catch::Approx(1.0f));

	ResolvedLight point;
	spill.direction[2] = 0.0f;
	point.spills.push_back(spill);
	CHECK(ComputeLightShapes(point).reachHalfAngleDeg == Catch::Approx(180.0f));

	// A photometric billboard's beam: WIDTH is the cosine of its half angle; a legacy one shows where dot + width > 0
	ResolvedLight beams;
	LightBillboardSpec photometric;
	photometric.intensity = 1000.0f;
	photometric.direction[0] = 1.0f;
	photometric.width = 0.5f;
	beams.billboards.push_back(photometric);
	LightShapes beam = ComputeLightShapes(beams);
	CHECK(beam.hasBeam);
	CHECK(beam.beamHalfAngleDeg == Catch::Approx(60.0f));
	CHECK(beam.beamDirection[0] == Catch::Approx(1.0f));

	LightBillboardSpec legacy;
	legacy.direction[1] = 2.0f;
	legacy.width = 0.0f;
	beams.billboards = { legacy };
	beam = ComputeLightShapes(beams);
	CHECK(beam.hasBeam);
	CHECK(beam.beamHalfAngleDeg == Catch::Approx(90.0f));

	legacy.width = 1.0f;	// Omnidirectional
	beams.billboards = { legacy };
	CHECK_FALSE(ComputeLightShapes(beams).hasBeam);
}

TEST_CASE("Variant copies bring textures and their twins", "[xplane][light-edit]")
{
	namespace fs = std::filesystem;
	const fs::path root = fs::temp_directory_path() / "sedx_light_variant_test";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "pack" / "objects");
	fs::create_directories(root / "pack" / "textures");
	const auto write = [](const fs::path &path, const std::string &bytes)
	{
		std::ofstream file(path, std::ios::binary);
		file << bytes;
	};
	const std::string head = "I\r\n800\r\nOBJ\r\n\r\nTEXTURE ../textures/wall.png\r\nTEXTURE_LIT ../textures/wall_LIT.png\r\nPOINT_COUNTS 0 0 0 0\r\n";
	write(root / "pack" / "objects" / "a.obj", head + "LIGHT_NAMED a 0 0 0\r\n");
	write(root / "pack" / "textures" / "wall.dds", "dds bytes");		// Named .png, shipped as .dds
	write(root / "pack" / "textures" / "wall_LIT.png", "lit bytes");

	const std::string edited = head + "LIGHT_NAMED a 1 2 3\r\n";
	fs::path written;
	FacadeFileCopy report;
	std::string error;
	REQUIRE(CopyObjectWithTextures(edited, root / "pack" / "objects" / "a.obj", root / "out", "a_lit", written, &report, &error));
	CHECK(written == root / "out" / "a_lit.obj");
	CHECK(fs::exists(root / "out" / "wall.dds"));
	CHECK(fs::exists(root / "out" / "wall_LIT.png"));

	std::ifstream file(written, std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	CHECK(text == "I\r\n800\r\nOBJ\r\n\r\nTEXTURE wall.png\r\nTEXTURE_LIT wall_LIT.png\r\nPOINT_COUNTS 0 0 0 0\r\nLIGHT_NAMED a 1 2 3\r\n");
	file.close();
	fs::remove_all(root, ec);
}

TEST_CASE("Catalog groups sort without regard to case", "[xplane][light-edit]")
{
	// lights.txt mixes capitalized prefixes (CL, HGV, PD...) with lower-case ones: one alphabet, not capitals first
	LightCatalog catalog;
	REQUIRE(catalog.Parse(std::string(LIBRARY_LIGHTS) + "BILLBOARD_HW\tCL_red\t1\t0\t0\t1\t15cd\t1 3 5\t0\t0\t0\t1\t0\t0\t0\t1\n"));

	const std::vector<LightSummary> lights = SummarizeCatalog(catalog);
	REQUIRE(lights.size() == 4);
	CHECK(lights[0].group == "airplane");
	CHECK(lights[1].group == "CL");
	CHECK(lights[2].group == "other");
	CHECK(lights[3].group == "taxi");
}

TEST_CASE("Texture references are found in TEXTURE_MAP and decal rows", "[xplane][light-edit]")
{
	const auto reference = [](const std::string_view row)
	{
		const auto [start, length] = FindTextureReference(row);
		return start == std::string_view::npos ? std::string("<none>") : std::string(row.substr(start, length));
	};
	// TEXTURE_MAP <usage> <path>: the usage word isn't part of the path (X-Plane 12 normal / material maps)
	CHECK(reference("TEXTURE_MAP material_gloss ../tex/m.png") == "../tex/m.png");
	CHECK(reference("TEXTURE_MAP normal my maps/n.png\r") == "my maps/n.png");
	// Decals: numbers, the texture, then numbers again
	CHECK(reference("DECAL_PARAMS 4 0 0 0 1 1 1 0 grit.png 1") == "grit.png");
	CHECK(reference("NORMAL_DECAL_PARAMS 4 noise normal.dds 0.5") == "noise normal.dds");	// As the parser reads it: paths may hold spaces
	// Rows that already worked keep working
	CHECK(reference("TEXTURE ../textures/wall.png") == "../textures/wall.png");
	CHECK(reference("TEXTURE_NORMAL 1.0 wall_NML.png") == "wall_NML.png");
	CHECK(reference("POINT_COUNTS 0 0 0 0") == "<none>");
}

TEST_CASE("Variant copies bring TEXTURE_MAP and decal textures", "[xplane][light-edit]")
{
	namespace fs = std::filesystem;
	const fs::path root = fs::temp_directory_path() / "sedx_light_variant_maps";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "pack" / "objects");
	fs::create_directories(root / "pack" / "textures");
	const auto write = [](const fs::path &path, const std::string &bytes)
	{
		std::ofstream file(path, std::ios::binary);
		file << bytes;
	};
	write(root / "pack" / "textures" / "m.png", "material bytes");
	write(root / "pack" / "textures" / "grit.png", "decal bytes");
	const std::string text = "I\n800\nOBJ\n\nTEXTURE_MAP material_gloss ../textures/m.png\nDECAL_PARAMS 4 0 0 0 1 1 1 0 ../textures/grit.png 1\n"
							 "POINT_COUNTS 0 0 0 0\nLIGHT_NAMED a 0 0 0\n";
	write(root / "pack" / "objects" / "a.obj", text);

	fs::path written;
	std::string error;
	REQUIRE(CopyObjectWithTextures(text, root / "pack" / "objects" / "a.obj", root / "out", "a_lit", written, nullptr, &error));
	CHECK(fs::exists(root / "out" / "m.png"));
	CHECK(fs::exists(root / "out" / "grit.png"));
	std::ifstream file(written, std::ios::binary);
	const std::string out((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	file.close();
	CHECK(out.find("TEXTURE_MAP material_gloss m.png\n") != std::string::npos);
	CHECK(out.find("DECAL_PARAMS 4 0 0 0 1 1 1 0 grit.png 1\n") != std::string::npos);
	fs::remove_all(root, ec);
}

namespace
{
	/* @brief Two documents hold the same lights, copies, bands and line endings. */
	void CheckSameDocument(const LightDocument &actual, const LightDocument &expected)
	{
		REQUIRE(actual.lights.size() == expected.lights.size());
		for (size_t i = 0; i < actual.lights.size(); ++i)
		{
			INFO("light " << i);
			const EditableLight &a = actual.lights[i];
			const EditableLight &e = expected.lights[i];
			CHECK(a.kind == e.kind);
			CHECK(a.name == e.name);
			CHECK(std::equal(a.position, a.position + 3, e.position));
			CHECK(a.args == e.args);
			CHECK(a.node == e.node);
			CHECK(a.lods == e.lods);
			CHECK(a.lines == e.lines);
			CHECK(a.readOnly == e.readOnly);
		}
		REQUIRE(actual.bands.size() == expected.bands.size());
		for (size_t i = 0; i < actual.bands.size(); ++i)
		{
			CHECK(actual.bands[i].lod == expected.bands[i].lod);
			CHECK(actual.bands[i].lastLightLine == expected.bands[i].lastLightLine);
			CHECK(actual.bands[i].lastCommandLine == expected.bands[i].lastCommandLine);
		}
		CHECK(actual.originalLines == expected.originalLines);
		CHECK(actual.crlf == expected.crlf);
	}

	/* @brief Two parses hold the same lights. */
	void CheckSameLights(const std::vector<Obj8Light> &actual, const std::vector<Obj8Light> &expected)
	{
		REQUIRE(actual.size() == expected.size());
		for (size_t i = 0; i < actual.size(); ++i)
		{
			INFO("parsed light " << i);
			const Obj8Light &a = actual[i];
			const Obj8Light &e = expected[i];
			CHECK(a.kind == e.kind);
			CHECK(a.name == e.name);
			CHECK(std::equal(a.position, a.position + 3, e.position));
			CHECK(a.params == e.params);
			CHECK(a.extraArgs == e.extraArgs);
			CHECK(a.dataref == e.dataref);
			CHECK(a.node == e.node);
			CHECK(a.lod == e.lod);
			CHECK(a.visibility == e.visibility);
			CHECK(a.line == e.line);
		}
	}

	const std::string IN_PLACE_TEXT =
		"I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n"
		"ATTR_LOD 0 1000\n"
		"LIGHT_NAMED airplane_nav_left_size 1 2 3\n"
		"LIGHT_PARAM full_custom_halo 0 1 0 1 1 1 150cd 0 0 1 0.9\n"
		"LIGHT_CUSTOM 0 0 0 1 1 1 1 0.5 0 0 1 1 sim/lights/beacon\n"
		"ANIM_begin\n"
		"\tLIGHT_SPILL_CUSTOM 0 0 0 1 0.5 0 1 10 0 0 -1 0.8 none\n"
		"ANIM_end\n"
		"ATTR_LOD 1000 5000\n"
		"LIGHT_NAMED airplane_nav_left_size 1 2 3\n";
}

TEST_CASE("Light edits in place update the document and the parse as a new parse would", "[xplane][light-edit]")
{
	Obj8Data data;
	const LightDocument document = BuildDocument(IN_PLACE_TEXT, &data);
	REQUIRE(document.lights.size() == 4);

	LightDocument edited = document;
	edited.lights[0].position[1] = 2.5f;		// Both LOD copies
	edited.lights[1].args[3] = "300cd";
	edited.lights[1].position[2] = -1.25f;
	edited.lights[2].args[0] = "0.5";
	edited.lights[3].position[0] = 0.75f;		// In its animation group
	std::string out;
	REQUIRE(ApplyLightEdits(IN_PLACE_TEXT, edited, out));

	Obj8Data expectedData;
	const LightDocument expected = BuildDocument(out, &expectedData);
	REQUIRE(UpdateLightsInPlace(document, edited, data));
	CheckSameDocument(edited, expected);
	CheckSameLights(data.lights, expectedData.lights);
}

TEST_CASE("Light edits that add, delete, split or merge lights aren't done in place", "[xplane][light-edit]")
{
	Obj8Data data;
	const LightDocument document = BuildDocument(IN_PLACE_TEXT, &data);
	const std::vector<Obj8Light> before = data.lights;

	SECTION("A new light")
	{
		LightDocument edited = document;
		EditableLight light;
		light.name = "airplane_beacon";
		edited.lights.push_back(light);
		CHECK_FALSE(UpdateLightsInPlace(document, edited, data));
	}
	SECTION("A deleted light")
	{
		LightDocument edited = document;
		edited.lights.erase(edited.lights.begin() + 2);
		CHECK_FALSE(UpdateLightsInPlace(document, edited, data));
	}
	SECTION("A word that reads back as two")
	{
		LightDocument edited = document;
		edited.lights[1].args[0] = "1 2";
		CHECK_FALSE(UpdateLightsInPlace(document, edited, data));
	}
	SECTION("A comment in a word")
	{
		LightDocument edited = document;
		edited.lights[1].args[0] = "1#";
		CHECK_FALSE(UpdateLightsInPlace(document, edited, data));
	}
	SECTION("A light made the same as one in another LOD (read back as its copy)")
	{
		const std::string text = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\nATTR_LOD 0 1000\nLIGHT_NAMED a 0 0 0\nATTR_LOD 1000 5000\nLIGHT_NAMED a 1 0 0\n";
		Obj8Data twoData;
		const LightDocument two = BuildDocument(text, &twoData);
		REQUIRE(two.lights.size() == 2);
		LightDocument edited = two;
		edited.lights[1].position[0] = 0.0f;
		const std::vector<Obj8Light> twoBefore = twoData.lights;
		CHECK_FALSE(UpdateLightsInPlace(two, edited, twoData));
		CheckSameLights(twoData.lights, twoBefore);
	}
	CheckSameLights(data.lights, before);	// Untouched when refused
}

TEST_CASE("A new light that can't be written is refused instead of writing blank lines", "[xplane][light-edit]")
{
	const std::string text =
		"I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\nATTR_LOD 0 1000\nLIGHT_NAMED a 0 0 0\nATTR_LOD 1000 5000\nLIGHT_NAMED a 0 0 0\n";
	LightDocument document = BuildDocument(text);
	EditableLight legacy;
	legacy.kind = Obj8Light::Kind::Legacy;	// Legacy LIGHTS rows have no command of their own
	document.lights.push_back(legacy);

	std::string out = "unchanged";
	std::string error;
	CHECK_FALSE(ApplyLightEdits(text, document, out, &error));
	CHECK(out == "unchanged");
	CHECK_FALSE(error.empty());
}

TEST_CASE("Every finite light number prints in fixed notation and reads back", "[xplane][light-edit]")
{
	// The widest fixed texts a float has: the largest values and the smallest denormal
	for (const float value : { std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), 1e38f,
							   std::numeric_limits<float>::min(), std::numeric_limits<float>::denorm_min(), -1.17549435e-38f })
	{
		INFO(value);
		const std::string text = FormatLightNumber(value);
		CHECK(text != "0");
		CHECK(text.find('e') == std::string::npos);
		CHECK(std::strtof(text.c_str(), nullptr) == value);
	}
}

TEST_CASE("A new light in a file without lines is refused, not dropped", "[xplane][light-edit]")
{
	LightDocument document;
	document.bands.push_back({});
	EditableLight light;
	light.name = "airplane_beacon";
	document.lights.push_back(light);

	std::string out = "unchanged";
	std::string error;
	CHECK_FALSE(ApplyLightEdits("", document, out, &error));
	CHECK(out == "unchanged");
	CHECK_FALSE(error.empty());
}

TEST_CASE("A new light takes the place of a band's deleted lights", "[xplane][light-edit]")
{
	const std::string head = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n";
	const std::string text = head + "ATTR_LOD 0 1000\nLIGHT_NAMED a 0 0 0\nATTR_LOD 1000 5000\nLIGHT_NAMED b 1 0 0\n";
	LightDocument document = BuildDocument(text);
	REQUIRE(document.lights.size() == 2);

	document.lights.erase(document.lights.begin());	// Band 0's only light
	EditableLight light;
	light.name = "c";
	light.position[0] = 2.0f;
	document.lights.push_back(light);

	std::string out;
	REQUIRE(ApplyLightEdits(text, document, out));
	CHECK(out == head + "ATTR_LOD 0 1000\nLIGHT_NAMED c 2 0 0\nATTR_LOD 1000 5000\nLIGHT_NAMED b 1 0 0\nLIGHT_NAMED c 2 0 0\n");

	const LightDocument reread = BuildDocument(out);
	REQUIRE(reread.lights.size() == 2);
	CHECK(reread.lights[0].name == "c");
	CHECK(reread.lights[0].lines.size() == 2);	// One light in both LODs
	CHECK(reread.lights[1].name == "b");
}

TEST_CASE("A rewritten light line keeps its trailing blanks", "[xplane][light-edit]")
{
	const std::string head = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n";
	const std::string text = head + "LIGHT_NAMED a 0 0 0   \t\n";
	LightDocument document = BuildDocument(text);
	REQUIRE(document.lights.size() == 1);
	document.lights[0].position[0] = 1.0f;

	std::string out;
	REQUIRE(ApplyLightEdits(text, document, out));
	CHECK(out == head + "LIGHT_NAMED a 1 0 0   \t\n");
}

TEST_CASE("Only the light commands X-Plane knows count as a light's line", "[xplane][light-edit]")
{
	const std::string head = "I\n800\nOBJ\n\nPOINT_COUNTS 0 0 0 0\n";
	const LightDocument document = BuildDocument(head + "LIGHT_NAMED a 0 0 0\n");
	REQUIRE(document.lights.size() == 1);

	// The file changed on disk: line 6 now holds another command starting with LIGHT
	for (const std::string &changed : { std::string("LIGHTNING_NAMED a 0 0 0\n"), std::string("LIGHTS 0 0 0 1 1 1 1\n") })
	{
		INFO(changed);
		std::string out = "unchanged";
		std::string error;
		CHECK_FALSE(ApplyLightEdits(head + changed, document, out, &error));
		CHECK(out == "unchanged");
		CHECK(error.find("line 6") != std::string::npos);
	}
}
