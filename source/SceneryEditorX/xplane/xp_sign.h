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
 * xp_sign.h
 * -------------------------------------------------------
 * Created: 28/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * The text of an airport sign (the text of an apt.dat row 20), described in X-Plane's Taxi-Sign Specification.
	 *
	 * Outside braces every character is a glyph. A "{...}" group holds comma separated items: a directive (@Y yellow,
	 * @R red, @L location, @B distance remaining, @@ switch to the back side), a multi-character glyph (^u ^d ^l ^r
	 * ^lu ^ru ^ld ^rd r1 r2 r3 no-entry critical safety hazard, comma for a ","), a "|" divider or a string of single
	 * characters. The colour is modal: it carries across glyphs and across the side switch. Fixed glyphs (hazard, safety,
	 * critical, no-entry) have a colour of their own.
	 *
	 * This header only depends on the standard library so sign text can be unit tested without the engine.
	 */

	/* @brief The colour a glyph is drawn in: the sign's @Y / @R / @L / @B colour, or the fixed art of a symbol. */
	enum class SignColor : uint8_t
	{
		Yellow,		/* @Y: black on yellow, directions */
		Red,		/* @R: white on red, mandatory instructions */
		Location,	/* @L: yellow on black, where the aircraft is */
		Distance,	/* @B: white on black, distance remaining */
		Fixed		/* A symbol with its own art (hazard, safety, critical, no-entry) */
	};

	/* @brief One glyph of a sign: a single character, a divider "|" or a multi-character name such as "^lu" or "r1". */
	struct SignGlyph
	{
		std::string name;							/* "A", "|", "^lu", "r1", "no-entry" ({comma} is ",") */
		SignColor color = SignColor::Yellow;
		size_t column = 0;							/* 0-based byte offset of the glyph in the sign text */
	};

	/* @brief The glyphs of one side of a sign, left to right. */
	struct SignSide
	{
		std::vector<SignGlyph> glyphs;
	};

	/* @brief A problem in the sign text. */
	struct SignError
	{
		size_t column = 0;							/* 0-based byte offset of the offending character or item */
		std::string message;
	};

	/* @brief A parsed sign: its two sides and every problem found (the parser keeps going after an error). */
	struct SignText
	{
		SignSide front;
		SignSide back;
		std::vector<SignError> errors;

		/* @brief True when the text parsed without errors and at least one side has glyphs (a back-only sign is valid). */
		[[nodiscard]] bool IsValid() const;
	};

	/* @brief Parses the text of an airport sign. Never throws; problems are collected in SignText::errors. */
	SignText ParseSignText(std::string_view text);

}

// -------------------------------------------------------
