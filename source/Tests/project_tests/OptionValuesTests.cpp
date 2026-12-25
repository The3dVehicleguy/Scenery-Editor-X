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
 * OptionValuesTests.cpp
 * -------------------------------------------------------
 * Created: 25/12/2026
 * -------------------------------------------------------
 */
#include <Editor/core/option_values.h>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>

// -------------------------------------------------------

using SceneryEditorX::OptionValues::ReadNumbers;

TEST_CASE("Option values: every number is read", "[option-values]")
{
	int first = 0, second = 0;
	uint32_t third = 0;
	REQUIRE(ReadNumbers("30,25,4294967295", first, second, third));
	CHECK(first == 30);
	CHECK(second == 25);
	CHECK(third == 4294967295u);
	REQUIRE(ReadNumbers("-10", first));
	CHECK(first == -10);
	REQUIRE(ReadNumbers(" 270 , 12 ", first, second));		// In quotes
	CHECK(first == 270);
	CHECK(second == 12);
}

TEST_CASE("Option values: a value that isn't as it should be changes nothing", "[option-values]")
{
	int first = 1, second = 2;
	uint32_t third = 3;
	for (const char *text : { "", " ", "30", "30,", "30,25", "30,25,", "30,25,7,8", "30,25,7x", "30,x,7", "x,25,7", "30 25 7", "30;25;7", "30,,7", ",25,7",
		"30,25,-7", "30,25,4294967296", "3000000000,25,7", "30.5,25,7", "--traffic-time" })
	{
		CAPTURE(text);
		CHECK_FALSE(ReadNumbers(text, first, second, third));
		CHECK(first == 1);
		CHECK(second == 2);
		CHECK(third == 3);
	}
	for (const char *text : { "", "270,", "270,12", "north", "270 knots" })
	{
		CAPTURE(text);
		CHECK_FALSE(ReadNumbers(text, first));
		CHECK(first == 1);
	}
}
