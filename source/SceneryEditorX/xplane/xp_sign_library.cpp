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
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		/* ordered_json keeps keys in the order they were read or written (the default map would sort them) */
		using Json = nlohmann::ordered_json;

		/* replace: invalid UTF-8 in a name or text is written as U+FFFD instead of throwing */
		std::string Dump(const Json &json, const int indent)
		{
			return json.dump(indent, ' ', false, Json::error_handler_t::replace);
		}

		/* @brief Clears the output, reports the reason when asked, and returns false. */
		bool Refuse(SignLibrary &out, std::string *error, const char *reason)
		{
			out = {};
			if (error)
				*error = reason;
			return false;
		}

		/* @brief The object's fields besides `known`, as JSON text; empty when there are none. */
		std::string OtherFields(const Json &object, const std::initializer_list<std::string_view> known)
		{
			Json other = Json::object();
			for (const auto &[key, value] : object.items())
			{
				if (std::find(known.begin(), known.end(), key) == known.end())
					other[key] = value;
			}
			return other.empty() ? std::string() : Dump(other, -1);
		}

		/* @brief Fields kept as JSON text; an empty object when the text is empty or not a JSON object. */
		Json ParseFields(const std::string &other)
		{
			if (other.empty())
				return Json::object();
			Json fields = Json::parse(other, nullptr, false);
			return fields.is_discarded() || !fields.is_object() ? Json::object() : fields;
		}

		/* @brief Adds the kept fields to object, leaving out the ones named in `written`. */
		void AddOtherFields(Json &object, const Json &fields, const std::initializer_list<std::string_view> written)
		{
			for (const auto &[key, value] : fields.items())
			{
				if (std::find(written.begin(), written.end(), key) == written.end())
					object[key] = value;
			}
		}

		/* @brief Fields kept as JSON text without the named keys (empty when none are left). */
		std::string WithoutFields(const std::string &other, const std::initializer_list<std::string_view> keys)
		{
			Json fields = ParseFields(other);
			for (const std::string_view key : keys)
				fields.erase(std::string(key));
			return fields.empty() ? std::string() : Dump(fields, -1);
		}

		/* @brief A "kit-padding" value: "default", "start" or "end"; false for anything else. */
		bool ReadPadding(const Json &value, AptSignKitPadding &out)
		{
			if (!value.is_string())
				return false;
			const std::string text = value.get<std::string>();
			if (text == "default")
				out = AptSignKitPadding::Default;
			else if (text == "start")
				out = AptSignKitPadding::Start;
			else if (text == "end")
				out = AptSignKitPadding::End;
			else
				return false;
			return true;
		}

		const char *PaddingText(const AptSignKitPadding padding)
		{
			return padding == AptSignKitPadding::Start ? "start" : padding == AptSignKitPadding::End ? "end" :
				"default";
		}
	}

	bool ParseSignLibrary(std::string_view json, SignLibrary &out, std::string *error)
	{
		out = {};
		if (error)
			error->clear();

		/* allow_exceptions = false: malformed input comes back discarded instead of throwing */
		const Json root = Json::parse(json, nullptr, false);
		if (root.is_discarded())
			return Refuse(out, error, "not JSON");

		const auto signs = root.find("signs");
		if (!root.is_object() || signs == root.end() || !signs->is_array())
			return Refuse(out, error, "expected an object with a \"signs\" array");

		// A version this build can't use reads as 1 and stays in `other`, so it is written back as it was
		const auto version = root.find("version");
		bool versionRead = version == root.end();
		if (version != root.end() && version->is_number_integer())
		{
			const std::int64_t value = version->get<std::int64_t>();
			if (value >= 1 && value <= std::numeric_limits<int>::max())
			{
				out.version = static_cast<int>(value);
				versionRead = true;
			}
		}
		out.other = versionRead ? OtherFields(root, { "version", "signs" }) : OtherFields(root, { "signs" });

		for (const Json &item : *signs)
		{
			const auto name = item.is_object() ? item.find("name") : item.end();
			const auto text = item.is_object() ? item.find("text") : item.end();
			if (!item.is_object() || name == item.end() || !name->is_string() || text == item.end() ||
				!text->is_string())
			{
				out.unreadEntries.push_back(Dump(item, -1));
				continue;
			}

			SignLibraryEntry entry;
			entry.name = name->get<std::string>();
			entry.text = text->get<std::string>();

			// A size this build can't use reads as 2 and stays in `other`, so it is written back as it was
			const auto size = item.find("size");
			bool sizeRead = size == item.end();
			if (size != item.end() && size->is_number_integer())
			{
				const std::int64_t value = size->get<std::int64_t>();
				if (value >= 1 && value <= 5)
				{
					entry.size = static_cast<int>(value);
					sizeRead = true;
				}
			}
			// So are a kit that isn't a string and a padding this build doesn't know
			const auto kit = item.find("kit");
			const bool kitRead = kit == item.end() || kit->is_string();
			if (kit != item.end() && kit->is_string())
				entry.kit = kit->get<std::string>();
			const auto padding = item.find("kit-padding");
			const bool paddingRead = padding == item.end() || ReadPadding(*padding, entry.kitPadding);

			Json other = Json::object();
			for (const auto &[key, value] : item.items())
			{
				const bool known = key == "name" || key == "text" || (key == "size" && sizeRead) ||
					(key == "kit" && kitRead) || (key == "kit-padding" && paddingRead);
				if (!known)
					other[key] = value;
			}
			entry.other = other.empty() ? std::string() : Dump(other, -1);
			out.signs.push_back(std::move(entry));
		}
		return true;
	}

	std::string WriteSignLibrary(const SignLibrary &library)
	{
		Json signs = Json::array();
		for (const SignLibraryEntry &entry : library.signs)
		{
			const Json other = ParseFields(entry.other);
			const auto keptSize = other.find("size");

			Json sign;
			sign["name"] = entry.name;
			sign["text"] = entry.text;
			sign["size"] = keptSize != other.end() ? *keptSize : Json(entry.size);
			// The kit and padding, unless a kept one this build couldn't read takes their place (written below)
			if (!entry.kit.empty() && !other.contains("kit"))
				sign["kit"] = entry.kit;
			if (entry.kitPadding != AptSignKitPadding::Default && !other.contains("kit-padding"))
				sign["kit-padding"] = PaddingText(entry.kitPadding);
			AddOtherFields(sign, other, { "name", "text", "size" });
			signs.push_back(std::move(sign));
		}
		for (const std::string &unread : library.unreadEntries)
		{
			Json item = Json::parse(unread, nullptr, false);
			if (!item.is_discarded())
				signs.push_back(std::move(item));
		}

		const Json other = ParseFields(library.other);
		const auto keptVersion = other.find("version");

		Json root;
		root["version"] = keptVersion != other.end() ? *keptVersion : Json(std::max(library.version, 1));
		root["signs"] = std::move(signs);
		AddOtherFields(root, other, { "version", "signs" });
		return Dump(root, 4) + "\n";
	}

	std::string_view SkipByteOrderMark(std::string_view text)
	{
		if (text.size() >= 3 && text.substr(0, 3) == "\357\273\277")
			text.remove_prefix(3);
		return text;
	}

	std::string TrimSignName(std::string_view name)
	{
		const auto blank = [](const char c) { return static_cast<unsigned char>(c) <= ' ' || c == 0x7F; };
		while (!name.empty() && blank(name.front()))
			name.remove_prefix(1);
		while (!name.empty() && blank(name.back()))
			name.remove_suffix(1);
		return std::string(name);
	}

	bool SameSignName(const std::string_view a, const std::string_view b)
	{
		if (a.size() != b.size())
			return false;
		const auto fold = [](const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
		for (size_t i = 0; i < a.size(); ++i)
		{
			if (fold(a[i]) != fold(b[i]))
				return false;
		}
		return true;
	}

	size_t FindSignLibraryName(const SignLibrary &library, const std::string_view name, const size_t ignore)
	{
		for (size_t i = 0; i < library.signs.size(); ++i)
		{
			if (i != ignore && SameSignName(library.signs[i].name, name))
				return i;
		}
		return static_cast<size_t>(-1);
	}

	bool IsSignLibraryChanged(const SignLibraryChange change)
	{
		return change == SignLibraryChange::Added || change == SignLibraryChange::Replaced ||
			change == SignLibraryChange::Renamed || change == SignLibraryChange::Removed;
	}

	SignLibraryChange PutSignLibraryEntry(SignLibrary &library, const SignLibraryEntry &entry)
	{
		std::string name = TrimSignName(entry.name);
		if (name.empty())
			return SignLibraryChange::EmptyName;
		const size_t existing = FindSignLibraryName(library, name);
		// The size and kit given are the ones written: ones kept from the file (this build couldn't use them) go
		if (existing != static_cast<size_t>(-1))
		{
			SignLibraryEntry &replaced = library.signs[existing];
			replaced.text = entry.text;
			replaced.size = entry.size;
			replaced.kit = entry.kit;
			replaced.kitPadding = entry.kitPadding;
			replaced.other = WithoutFields(replaced.other, { "size", "kit", "kit-padding" });
			return SignLibraryChange::Replaced;
		}
		library.signs.push_back({ std::move(name), entry.text, entry.size,
			WithoutFields(entry.other, { "size", "kit", "kit-padding" }), entry.kit, entry.kitPadding });
		return SignLibraryChange::Added;
	}

	SignLibraryChange RenameSignLibraryEntry(SignLibrary &library, const std::string_view from,
		const std::string_view to)
	{
		const size_t index = FindSignLibraryName(library, from);
		if (index == static_cast<size_t>(-1))
			return SignLibraryChange::Missing;
		std::string name = TrimSignName(to);
		if (name.empty())
			return SignLibraryChange::EmptyName;
		if (FindSignLibraryName(library, name, index) != static_cast<size_t>(-1))
			return SignLibraryChange::NameTaken;
		library.signs[index].name = std::move(name);
		return SignLibraryChange::Renamed;
	}

	SignLibraryChange RemoveSignLibraryEntry(SignLibrary &library, const std::string_view name)
	{
		const size_t index = FindSignLibraryName(library, name);
		if (index == static_cast<size_t>(-1))
			return SignLibraryChange::Missing;
		library.signs.erase(library.signs.begin() + static_cast<std::ptrdiff_t>(index));
		return SignLibraryChange::Removed;
	}
}

// -------------------------------------------------------
