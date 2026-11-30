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
 * xp_sign_library.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/* @brief One saved sign: a name for the library, the sign text (apt.dat row 20) and its size code (1 to 5). */
	struct SignLibraryEntry
	{
		std::string name;
		std::string text;
		int size = 2;
	};

	/* @brief The user's saved signs, in the order they were saved. */
	struct SignLibrary
	{
		std::vector<SignLibraryEntry> signs;
	};

	/*
	 * @brief Reads a sign library from JSON text. Clears out first. Returns false (out left empty, *error set when
	 * error is non-null) for malformed JSON or a top level that is not an object with a "signs" array. Unknown fields
	 * are ignored, entries without a string name or text are skipped, a size outside 1..5 becomes 2, and the version
	 * is ignored.
	 */
	bool ParseSignLibrary(std::string_view json, SignLibrary &out, std::string *error = nullptr);

	/*
	 * @brief Writes a sign library as JSON: {"version": 1, "signs": [{"name", "text", "size"}]}, with a 4-space
	 * indent and a trailing newline.
	 */
	std::string WriteSignLibrary(const SignLibrary &library);
}

// -------------------------------------------------------
