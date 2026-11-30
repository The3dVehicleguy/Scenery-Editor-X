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
#include <SceneryEditorX/xplane/xp_obj8.h>
#include <string>
#include <string_view>

using namespace SceneryEditorX::XPlane;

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
