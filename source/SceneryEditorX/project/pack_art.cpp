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
 * pack_art.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "pack_art.h"
#include <SceneryEditorX/xplane/xp_terrain.h>
#include <SceneryEditorX/xplane/xp_text.h>
#include <algorithm>
#include <optional>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	namespace
	{
		std::string ToLowerAscii(const std::string_view text)
		{
			std::string lower(text);
			for (char &c : lower)
			{
				if (c >= 'A' && c <= 'Z')
					c = static_cast<char>(c - 'A' + 'a');
			}
			return lower;
		}

		/** @brief True for a row's scales, offsets and ratios, some of them written with a decimal comma. */
		bool IsNumber(const std::string_view word)
		{
			return word.find_first_of("0123456789") != std::string_view::npos && word.find_first_not_of("+-.,0123456789eE") == std::string_view::npos;
		}

		/** @brief True for a file name an art file may name. */
		bool IsArt(const std::string_view word)
		{
			static constexpr std::string_view EXTENSIONS[] = { ".png", ".dds", ".obj", ".agp", ".agb", ".ags", ".fac", ".for", ".pol", ".lin", ".str", ".dcl", ".pss" };
			const std::string lower = ToLowerAscii(word);
			return std::ranges::any_of(EXTENSIONS, [&lower](const std::string_view extension) { return lower.ends_with(extension); });
		}

		/** @brief True for the rows that name one file, spaces and all ("TEXTURE_NORMAL 1.0 my wall.png"). */
		bool TakesSpaces(const std::string_view keyword)
		{
			static constexpr std::string_view FAMILIES[] = { "TEXTURE", "BASE_TEX", "NORMAL_TEX", "LIT_TEX", "BORDER_TEX", "COMPOSITE_", "DECAL", "NORMAL_DECAL", "WEATHER", "RUNWAY_" };
			static constexpr std::string_view ROWS[] = { "OBJECT", "OBJ", "FACADE", "VEGETATION", "PARTICLE_SYSTEM" };
			return std::ranges::any_of(FAMILIES, [keyword](const std::string_view family) { return keyword.starts_with(family); }) ||
				std::ranges::find(ROWS, keyword) != std::end(ROWS);
		}

		/** @brief How many numbers such a row has before its file at most. The others have none: "TEXTURE 747 tail.png" names "747 tail.png". */
		size_t CountNumbers(const std::string_view keyword, const std::string_view extension)
		{
			struct Row
			{
				std::string_view keyword;
				size_t numbers;
			};
			static constexpr Row ROWS[] = { { "TEXTURE_NORMAL", 1 }, { "TEXTURE_NORMAL_NOWRAP", 1 }, { "TEXTURE_DRAPED_NORMAL", 1 }, { "NORMAL_TEX", 1 }, { "NORMAL_TEX_NOWRAP", 1 },
				{ "TEXTURE_TERRAIN", 2 }, { "TEXTURE_TILE", 4 }, { "RUNWAY_TILE", 4 }, { "RUNWAY_MARKINGS", 4 }, { "DECAL", 1 }, { "DECAL_RGBA", 1 }, { "DECAL_KEYED", 14 },
				{ "DECAL_PARAMS", 14 }, { "DECAL_PARAMS_PROJ", 15 }, { "NORMAL_DECAL_PARAMS", 7 }, { "NORMAL_DECAL_PARAMS_PROJ", 8 } };
			if (extension == ".net" && (keyword == "TEXTURE" || keyword == "TEXTURE_BRIDGE"))
				return 1;	// The texture's number
			if (extension == ".str" && keyword == "OBJECT")
				return 2;	// Offset and heading
			const auto row = std::ranges::find(ROWS, keyword, &Row::keyword);
			return row != std::end(ROWS) ? row->numbers : 0;
		}

		/** @brief A file still to look at. */
		struct Named
		{
			std::string path;
			bool twin = false;		// Only looked for beside the texture that is named: it isn't missed outside of the pack
		};
	}

	std::vector<std::string> FindArtReferences(const std::string_view path, const std::string &text)
	{
		if (ToLowerAscii(path).ends_with(".ter"))
		{
			XPlane::TerrainAsset terrain;
			if (!XPlane::ParseTerrainAsset(text, terrain))
				return {};
			std::vector<std::string> files = terrain.GetTextures();
			if (!terrain.decalLibrary.empty())
				files.push_back(terrain.decalLibrary);
			return files;
		}

		const std::string extension = ToLowerAscii(path.substr(std::min(path.rfind('.'), path.size())));
		std::vector<std::string> out;
		std::vector<std::string_view> tokens;	// The keyword, then the words
		XPlane::LineReader lines(text);
		for (std::string_view line; lines.Next(line);)
		{
			XPlane::Tokenize(line, tokens);
			// Exporters leave the art's own name behind, in the library and in the pack ("EXPORT lib/cars/car.obj cars/car.obj")
			if (tokens.size() < 2 || tokens[0].starts_with('#') || tokens[0].starts_with("EXPORT"))
				continue;
			if (!TakesSpaces(tokens[0]))
			{
				// Names among other words, perhaps more than one ("FACADE_SCRAPER_MODEL base.obj tower.obj -14 2 ...")
				for (size_t i = 1; i < tokens.size(); ++i)
				{
					if (IsArt(tokens[i]))
						out.emplace_back(tokens[i]);
				}
				continue;
			}
			const auto last = std::find_if(tokens.begin() + 1, tokens.end(), IsArt);
			if (last == tokens.end())
				continue;
			// "TEXTURE_MAP normal my wall.png" says what the map is for
			auto first = tokens.begin() + (tokens[0] == "TEXTURE_MAP" && last - tokens.begin() > 1 ? 2 : 1);
			for (size_t numbers = CountNumbers(tokens[0], extension); numbers > 0 && first != last && IsNumber(*first); --numbers)
				++first;
			out.emplace_back(first->data(), last->data() + last->size());
		}
		return out;
	}

	void CollectArt(const VFS::FileSystem &vfs, const std::string_view mount, const std::string &relative, std::set<std::string> &seen, std::vector<std::string> &files,
		std::vector<std::string> *outside)
	{
		// The last one is next. A file is looked at once, so however long a chain is and wherever it closes, this ends
		std::vector<Named> open = { { relative } };
		while (!open.empty())
		{
			const Named next = std::move(open.back());
			open.pop_back();
			bool escaped = false;
			const std::string normalized = VFS::NormalizeRelative(next.path, &escaped);
			if (escaped)
			{
				std::string path = next.path;
				std::ranges::replace(path, '\\', '/');
				path = VFS::ToGenericUtf8(VFS::FromUtf8(path).lexically_normal());
				// Once however it is spelled, on every disk: these files aren't copied, the user is only told about them.
				// They start with "../", which neither a path in the pack nor a found file's full path (below) ever does
				if (outside && !next.twin && seen.insert(ToLowerAscii(path)).second)
					outside->push_back(path);
				continue;
			}
			// Each spelling once, then each file once: a disk that tells them apart may have both a.png and A.png
			if (normalized.empty() || !seen.insert(normalized).second)
				continue;
			const std::string file = VFS::MakeVirtualPath(mount, normalized);
			const std::optional<std::filesystem::path> found = vfs.Find(file);
			if (!found || vfs.IsDirectory(file) || !seen.insert(VFS::PathKey(*found)).second)
				continue;	// The twin of a texture, a library file, or a file listed in another spelling
			files.push_back(normalized);

			const std::string lower = ToLowerAscii(normalized);
			std::string text;
			if (lower.ends_with(".png") || lower.ends_with(".dds") || !vfs.Read(file, text))
				continue;
			const size_t slash = normalized.rfind('/'), first = open.size();
			const std::string folder = slash == std::string::npos ? std::string() : normalized.substr(0, slash + 1);
			for (const std::string &reference : FindArtReferences(normalized, text))
			{
				const std::string path = folder + reference;
				open.push_back({ path });
				// X-Plane loads foo.dds in place of foo.png (and the other way round) when it's there
				const std::string extension = ToLowerAscii(path.size() > 4 ? path.substr(path.size() - 4) : std::string());
				if (extension == ".png")
					open.push_back({ path.substr(0, path.size() - 4) + ".dds", true });
				else if (extension == ".dds")
					open.push_back({ path.substr(0, path.size() - 4) + ".png", true });
			}
			std::reverse(open.begin() + static_cast<std::ptrdiff_t>(first), open.end());
		}
	}
}

// -------------------------------------------------------
