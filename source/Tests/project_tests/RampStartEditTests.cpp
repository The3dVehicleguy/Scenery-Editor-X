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
 * RampStartEditTests.cpp
 * -------------------------------------------------------
 * Created: 25/12/2026
 * -------------------------------------------------------
 */
#include <Editor/core/ramp_start_edit.h>
#include <catch2/catch_all.hpp>
#include <limits>
#include <optional>
#include <string>

// -------------------------------------------------------

using SceneryEditorX::RampStartEdit;
using SceneryEditorX::XPlane::AptStartup;

namespace
{
	AptStartup Gate(const std::string &name, const std::string &airlines = "")
	{
		AptStartup gate;
		gate.name = name;
		gate.airlines = airlines;
		return gate;
	}

	/** @brief A frame of the panel: its fields may write to the ramp start, and say when an edit is done. */
	std::optional<AptStartup> Frame(RampStartEdit &edit, AptStartup &row, const std::string &airlines, const bool done = false)
	{
		edit.Begin(row);
		row.airlines = airlines;
		return edit.End(row, done);
	}

	std::optional<AptStartup> Frame(RampStartEdit &edit, AptStartup &row)
	{
		return Frame(edit, row, row.airlines);
	}
}

// -------------------------------------------------------

TEST_CASE("Ramp start edit: what is typed is one edit, from before the first key", "[ramp-start-edit]")
{
	RampStartEdit edit;
	AptStartup gate = Gate("Gate 1", "ual");
	CHECK_FALSE(Frame(edit, gate));
	for (const char *typed : { "a", "aa", "aal" })
		CHECK_FALSE(Frame(edit, gate, typed));
	CHECK(Frame(edit, gate, "aal", true) == Gate("Gate 1", "ual"));

	// The next one starts from there, without a frame in between
	CHECK_FALSE(Frame(edit, gate, "aal d"));
	CHECK(Frame(edit, gate, "aal dal", true) == Gate("Gate 1", "aal"));
}

TEST_CASE("Ramp start edit: a field that is done with what it had is no edit", "[ramp-start-edit]")
{
	RampStartEdit edit;
	AptStartup gate = Gate("Gate 1", "ual");
	CHECK_FALSE(Frame(edit, gate, "u"));
	CHECK_FALSE(Frame(edit, gate, "ual", true));
	CHECK(Frame(edit, gate, "dal", true) == Gate("Gate 1", "ual"));
}

TEST_CASE("Ramp start edit: what was typed counts when its field is gone before it was left", "[ramp-start-edit]")
{
	// The panel was hidden, and shows the ramp start again: no field is active, so it is done
	RampStartEdit edit;
	AptStartup gate = Gate("Gate 1", "ual");
	CHECK_FALSE(Frame(edit, gate, "aal"));
	CHECK(Frame(edit, gate, "aal", true) == Gate("Gate 1", "ual"));
	CHECK_FALSE(Frame(edit, gate, "aal", true));		// Once
}

TEST_CASE("Ramp start edit: a value in the file that is no number doesn't count as a change", "[ramp-start-edit]")
{
	RampStartEdit edit;
	AptStartup gate = Gate("Gate 1", "ual");
	gate.heading = std::numeric_limits<float>::quiet_NaN();
	CHECK_FALSE(Frame(edit, gate, "ual", true));
	CHECK_FALSE(Frame(edit, gate, "ual", true));
	CHECK_FALSE(Frame(edit, gate, "a"));
	CHECK_FALSE(Frame(edit, gate, "aal"));
	const std::optional<AptStartup> before = Frame(edit, gate, "aal", true);
	REQUIRE(before);
	CHECK(before->airlines == "ual");
	gate.heading = 90.0f;
	CHECK_FALSE(Frame(edit, gate, "aal", true));
	gate.heading = std::numeric_limits<float>::infinity();
	CHECK_FALSE(Frame(edit, gate, "aal", true));
}

TEST_CASE("Ramp start edit: one changed elsewhere is edited from there", "[ramp-start-edit]")
{
	// An undo, the viewport or a check's fix, whatever field of the editor is active meanwhile
	RampStartEdit edit;
	AptStartup gate = Gate("Gate 1", "ual");
	CHECK_FALSE(Frame(edit, gate));
	gate.latitude = 40.0;
	gate.airlines = "aal";
	const AptStartup changed = gate;
	CHECK(Frame(edit, gate, "dal", true) == changed);
}

TEST_CASE("Ramp start edit: another one is edited from what it is", "[ramp-start-edit]")
{
	RampStartEdit edit;
	AptStartup first = Gate("Gate 1", "ual"), second = Gate("Gate 2", "dal");
	SECTION("after a look at the first")
	{
		CHECK_FALSE(Frame(edit, first));
	}
	SECTION("after an edit of the first")
	{
		CHECK(Frame(edit, first, "aal", true));
	}
	SECTION("while the first is being typed in")
	{
		CHECK_FALSE(Frame(edit, first, "a"));
	}
	SECTION("the same ramp start of the same airport, opened from somewhere else")
	{
		second.name = first.name;
		CHECK_FALSE(Frame(edit, first));
	}
	const AptStartup before = second;
	CHECK(Frame(edit, second, "klm", true) == before);
}
