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
#include "xp_apt.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * Every editor instance shares one library file, whatever its version. So what a build can't read is kept as JSON
	 * text and written back as it was: a newer build's entries and fields survive an older build's save.
	 */

	/*
	 * @brief One saved sign: a name for the library, the sign text (apt.dat row 20), its size code (1 to 5) and the
	 * sign kit it was saved with (a project's: the file only names it, as AptSign::kit and kitPadding do).
	 */
	struct SignLibraryEntry
	{
		std::string name;
		std::string text;
		int size = 2;
		/*
		 * The entry's other fields as a JSON object, or empty when it has none. A "size" here is the file's own, one
		 * this build can't use (not a whole number from 1 to 5, so `size` reads 2): it is written instead of `size`
		 * until a new size is put (PutSignLibraryEntry). So are a "kit" that isn't a string and a "kit-padding" that
		 * isn't "default", "start" or "end".
		 */
		std::string other = {};
		std::string kit = {};			/* "kit": "" none (the airport's default), XPLANE_SIGN_KIT_ID, or a kit id */
		AptSignKitPadding kitPadding = AptSignKitPadding::Default;	/* "kit-padding": "start" or "end" */
	};

	/* @brief The user's saved signs, in the order they were saved. */
	struct SignLibrary
	{
		std::vector<SignLibraryEntry> signs;
		std::vector<std::string> unreadEntries = {};	/* Entries without a string name and text, as JSON */
		/*
		 * Top-level fields besides "version" and "signs" as a JSON object, or empty. A "version" here is the file's
		 * own, one this build can't use (not a whole number from 1 to INT_MAX, so `version` reads 1): it is written
		 * instead of `version`.
		 */
		std::string other = {};
		int version = 1;			/* The file's version (1 when it has none or one this build can't use) */
	};

	/*
	 * @brief Reads a sign library from JSON text. Clears out first. Returns false (out left as SignLibrary{}, *error
	 * set when error is non-null) for malformed JSON or a top level that is not an object with a "signs" array.
	 * Entries without a string name or text go to unreadEntries, fields it doesn't know to `other`, a size that isn't
	 * a whole number from 1 to 5 reads as 2 (the file's own goes to the entry's `other`), and a version that isn't a
	 * whole number from 1 to INT_MAX reads as 1 (the file's own goes to the library's `other`).
	 */
	bool ParseSignLibrary(std::string_view json, SignLibrary &out, std::string *error = nullptr);

	/*
	 * @brief Writes a sign library as JSON: {"version", "signs": [{"name", "text", "size", "kit", "kit-padding", other
	 * fields}], other fields}, with a 4-space indent and a trailing newline; "kit" only when it isn't empty and
	 * "kit-padding" only when it isn't the default (older builds keep both as fields they don't know). The unread
	 * entries follow the signs, an entry's kept "size" (and "kit", "kit-padding") is written as its own and a kept
	 * "version" as the version. Other fields named like the written ones ("signs", "name", "text") and kept text that
	 * isn't JSON are left out.
	 */
	std::string WriteSignLibrary(const SignLibrary &library);

	/* @brief The text without a leading UTF-8 byte order mark (Notepad writes one). */
	std::string_view SkipByteOrderMark(std::string_view text);

	/* @brief A library name without the spaces and control characters around it. */
	std::string TrimSignName(std::string_view name);

	/* @brief Library names are the same when they differ only in the case of A-Z (ASCII folding is enough). */
	bool SameSignName(std::string_view a, std::string_view b);

	/* @brief The index of the entry named name (SameSignName), skipping entry `ignore`; npos when there is none. */
	size_t FindSignLibraryName(const SignLibrary &library, std::string_view name,
		size_t ignore = static_cast<size_t>(-1));

	/**
	 * The changes the SIGN EDITOR makes to a library, one at a time on the file as it was just read (several editors
	 * may share it). Each names its entry by name (SameSignName), never by an index another editor may have shifted,
	 * and leaves the library as it was when it refuses.
	 */

	/* @brief What a library change did, or why it changed nothing. */
	enum class SignLibraryChange : uint8_t
	{
		Added,		/* A new entry, after the others */
		Replaced,	/* The entry of that name took the new text and size (its name and place kept) */
		Renamed,
		Removed,
		Missing,	/* No entry has that name (another editor renamed or deleted it) */
		NameTaken,	/* Another entry already has the new name */
		EmptyName	/* The name is empty once trimmed (TrimSignName) */
	};

	/* @brief True for the outcomes that changed the library. */
	bool IsSignLibraryChanged(SignLibraryChange change);

	/*
	 * @brief Adds a sign under its trimmed name (with its other fields), or gives the entry of that name its text,
	 * size and kit (keeping the entry's other fields). Either way the size and kit given are the ones written: a kept
	 * "size", "kit" or "kit-padding" goes.
	 */
	SignLibraryChange PutSignLibraryEntry(SignLibrary &library, const SignLibraryEntry &entry);

	/* @brief Renames the entry named `from` to the trimmed `to` (a change of case only is allowed). */
	SignLibraryChange RenameSignLibraryEntry(SignLibrary &library, std::string_view from, std::string_view to);

	/* @brief Removes the entry named name. */
	SignLibraryChange RemoveSignLibraryEntry(SignLibrary &library, std::string_view name);
}

// -------------------------------------------------------
