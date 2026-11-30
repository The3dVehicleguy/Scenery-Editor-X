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
 * xp_sign_library.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "xp_sign_library.h"
#include <nlohmann/json.hpp>
#include <cstdint>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		/* @brief Clears the output, reports the reason when asked, and returns false. */
		bool Refuse(SignLibrary &out, std::string *error, const char *reason)
		{
			out.signs.clear();
			if (error)
				*error = reason;
			return false;
		}
	}

	bool ParseSignLibrary(std::string_view json, SignLibrary &out, std::string *error)
	{
		out.signs.clear();
		if (error)
			error->clear();

		/* allow_exceptions = false: malformed input comes back discarded instead of throwing */
		const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);
		if (root.is_discarded())
			return Refuse(out, error, "not JSON");

		const auto signs = root.find("signs");
		if (!root.is_object() || signs == root.end() || !signs->is_array())
			return Refuse(out, error, "expected an object with a \"signs\" array");

		for (const nlohmann::json &item : *signs)
		{
			if (!item.is_object())
				continue;

			const auto name = item.find("name");
			const auto text = item.find("text");
			if (name == item.end() || !name->is_string() || text == item.end() || !text->is_string())
				continue;

			SignLibraryEntry entry;
			entry.name = name->get<std::string>();
			entry.text = text->get<std::string>();

			const auto size = item.find("size");
			if (size != item.end() && size->is_number_integer())
			{
				const std::int64_t value = size->get<std::int64_t>();
				if (value >= 1 && value <= 5)
					entry.size = static_cast<int>(value);
			}
			out.signs.push_back(std::move(entry));
		}
		return true;
	}

	std::string WriteSignLibrary(const SignLibrary &library)
	{
		/* ordered_json keeps the keys in the documented order (the default map would sort them) */
		nlohmann::ordered_json signs = nlohmann::ordered_json::array();
		for (const SignLibraryEntry &entry : library.signs)
		{
			nlohmann::ordered_json sign;
			sign["name"] = entry.name;
			sign["text"] = entry.text;
			sign["size"] = entry.size;
			signs.push_back(std::move(sign));
		}

		nlohmann::ordered_json root;
		root["version"] = 1;
		root["signs"] = std::move(signs);

		/* replace: invalid UTF-8 in a name or text is written as U+FFFD instead of throwing */
		return root.dump(4, ' ', false, nlohmann::ordered_json::error_handler_t::replace) + "\n";
	}
}

// -------------------------------------------------------
