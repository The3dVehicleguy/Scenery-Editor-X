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
 * -------------------------------------------------------
 * LibraryLayoutTests.cpp
 * -------------------------------------------------------
 * Created: 19/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <Editor/panels/library_layout.h>

using namespace SceneryEditorX::LibraryLayout;

// -------------------------------------------------------

namespace
{
	constexpr float SPACING = 8.0f;		// ImGui's default ItemSpacing.x
}

TEST_CASE("X-Plane library: side by side when both panes fit", "[library-layout]")
{
	// A bottom dock: wide and short
	CHECK_FALSE(IsStacked(1100.0f, 600.0f, 1.0f, SPACING));
	CHECK_FALSE(IsStacked(1600.0f, 300.0f, 1.0f, SPACING));

	// Exactly the two minimums and the gap: still side by side; one pixel less stacks
	const float fits = LIST_MIN_WIDTH + DETAILS_MIN_WIDTH + SPACING;
	CHECK_FALSE(IsStacked(fits, fits, 1.0f, SPACING));
	CHECK(IsStacked(fits - 1.0f, 300.0f, 1.0f, SPACING));
}

TEST_CASE("X-Plane library: stacked in a narrow side dock (#152)", "[library-layout]")
{
	// The reported panel: 433 x 1344
	CHECK(IsStacked(433.0f, 1344.0f, 1.0f, SPACING));
	// Too narrow for both panes, however short
	CHECK(IsStacked(420.0f, 200.0f, 1.0f, SPACING));
	CHECK(IsStacked(300.0f, 300.0f, 1.0f, SPACING));
	CHECK(IsStacked(0.0f, 0.0f, 1.0f, SPACING));
}

TEST_CASE("X-Plane library: stacked when much taller than wide", "[library-layout]")
{
	// Wide enough for both panes, but a tall floating window or side dock
	CHECK(IsStacked(700.0f, 1100.0f, 1.0f, SPACING));
	// The aspect limit itself: 1.5 times as tall stays side by side, taller stacks
	CHECK_FALSE(IsStacked(700.0f, 700.0f * STACK_ASPECT, 1.0f, SPACING));
	CHECK(IsStacked(700.0f, 700.0f * STACK_ASPECT + 1.0f, 1.0f, SPACING));
}

TEST_CASE("X-Plane library: the minimums follow the UI scale", "[library-layout]")
{
	// 600 pixels fit both panes at 100 % but not at 150 % (750 pixels of minimums)
	CHECK_FALSE(IsStacked(600.0f, 400.0f, 1.0f, SPACING));
	CHECK(IsStacked(600.0f, 400.0f, 1.5f, SPACING * 1.5f));
	CHECK_FALSE(IsStacked(800.0f, 400.0f, 1.5f, SPACING * 1.5f));
}

TEST_CASE("X-Plane library: the stacked list leaves the details their minimum height", "[library-layout]")
{
	// Room for both: the list stops where the details keep exactly their minimum below it
	const Range roomy = GetListHeightRange(800.0f, 1.0f, SPACING);
	CHECK(roomy.min == LIST_MIN_HEIGHT);
	CHECK(roomy.max == 800.0f - DETAILS_MIN_HEIGHT - SPACING);
	CHECK(800.0f - roomy.max - SPACING == DETAILS_MIN_HEIGHT);

	// Exactly both minimums and the gap: the list can't move
	const float both = LIST_MIN_HEIGHT + DETAILS_MIN_HEIGHT + SPACING;
	const Range exact = GetListHeightRange(both, 1.0f, SPACING);
	CHECK(exact.min == LIST_MIN_HEIGHT);
	CHECK(exact.max == LIST_MIN_HEIGHT);

	// Too short for both: the list keeps its minimum, the details get what is left (less than theirs)
	const Range shortPanel = GetListHeightRange(250.0f, 1.0f, SPACING);
	CHECK(shortPanel.min == LIST_MIN_HEIGHT);
	CHECK(shortPanel.max == LIST_MIN_HEIGHT);
	CHECK(250.0f - shortPanel.max - SPACING < DETAILS_MIN_HEIGHT);

	// Nothing at all: still a valid range
	const Range empty = GetListHeightRange(0.0f, 1.0f, SPACING);
	CHECK(empty.max >= empty.min);

	// The minimums follow the UI scale
	const Range scaled = GetListHeightRange(800.0f, 2.0f, SPACING * 2.0f);
	CHECK(scaled.min == LIST_MIN_HEIGHT * 2.0f);
	CHECK(scaled.max == 800.0f - DETAILS_MIN_HEIGHT * 2.0f - SPACING * 2.0f);
}

TEST_CASE("X-Plane library: the side-by-side list leaves the details their minimum width", "[library-layout]")
{
	const Range wide = GetListWidthRange(1100.0f, 1.0f, SPACING);
	CHECK(wide.min == LIST_MIN_WIDTH);
	CHECK(1100.0f - wide.max - SPACING == DETAILS_MIN_WIDTH);

	// The narrowest side-by-side panel IsStacked allows: the list can't move
	const float narrowest = LIST_MIN_WIDTH + DETAILS_MIN_WIDTH + SPACING;
	REQUIRE_FALSE(IsStacked(narrowest, 300.0f, 1.0f, SPACING));
	const Range tight = GetListWidthRange(narrowest, 1.0f, SPACING);
	CHECK(tight.min == LIST_MIN_WIDTH);
	CHECK(tight.max == LIST_MIN_WIDTH);
}

TEST_CASE("X-Plane library: the rule is a compile-time constant", "[library-layout]")
{
	static_assert(IsStacked(433.0f, 1344.0f, 1.0f, SPACING));
	static_assert(!IsStacked(1100.0f, 600.0f, 1.0f, SPACING));
	SUCCEED();
}
