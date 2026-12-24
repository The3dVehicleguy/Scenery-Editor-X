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
#include <algorithm>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	namespace
	{
		constexpr int DEEPEST = 8;		// An autogen block's .agp's facade's object's decal library's texture, and some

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

		bool IsSpace(const char c) { return c == ' ' || c == '\t' || c == '\r'; }

		/** @brief True for a row's scales, offsets and ratios, which stand between its keyword and the file it names. */
		bool IsNumber(const std::string_view word)
		{
			return word.find_first_of("0123456789") != std::string_view::npos && word.find_first_not_of("+-.0123456789eE") == std::string_view::npos;
		}

		/** @brief True for a file name an art file may name. */
		bool IsArt(const std::string_view word)
		{
			static constexpr std::string_view EXTENSIONS[] = { ".png", ".dds", ".obj", ".agp", ".agb", ".ags", ".fac", ".for", ".pol", ".lin", ".str", ".dcl", ".pss" };
			const std::string lower = ToLowerAscii(word);
			return std::ranges::any_of(EXTENSIONS, [&lower](const std::string_view extension) { return lower.ends_with(extension); });
		}

		/** @brief True for the rows whose file name comes last but for numbers, spaces and all ("TEXTURE_NORMAL 1.0 my wall.png"). */
		bool TakesSpaces(const std::string_view keyword)
		{
			static constexpr std::string_view FAMILIES[] = { "TEXTURE", "DECAL", "NORMAL_DECAL", "WEATHER", "RUNWAY_" };
			static constexpr std::string_view ROWS[] = { "OBJECT", "OBJ", "FACADE", "VEGETATION", "PARTICLE_SYSTEM" };
			return std::ranges::any_of(FAMILIES, [keyword](const std::string_view family) { return keyword.starts_with(family); }) ||
				std::ranges::find(ROWS, keyword) != std::end(ROWS);
		}

		void Collect(const VFS::FileSystem &vfs, const std::string_view mount, const std::string &relative, std::set<std::string> &seen, std::vector<std::string> &files,
			std::vector<std::string> *outside, const int depth)
		{
			bool escaped = false;
			const std::string normalized = VFS::NormalizeRelative(relative, &escaped);
			if (escaped)
			{
				std::string path = relative;
				std::ranges::replace(path, '\\', '/');
				path = VFS::ToGenericUtf8(VFS::FromUtf8(path).lexically_normal());
				if (outside && seen.insert(ToLowerAscii(path)).second)
					outside->push_back(path);
				return;
			}
			if (normalized.empty() || !seen.insert(ToLowerAscii(normalized)).second || depth > DEEPEST)
				return;
			const std::string file = VFS::MakeVirtualPath(mount, normalized);
			if (!vfs.Exists(file) || vfs.IsDirectory(file))
				return;		// The twin of a texture, or a library file
			files.push_back(normalized);

			const std::string lower = ToLowerAscii(normalized);
			std::string text;
			if (lower.ends_with(".png") || lower.ends_with(".dds") || !vfs.Read(file, text))
				return;
			const size_t slash = normalized.rfind('/');
			const std::string folder = slash == std::string::npos ? std::string() : normalized.substr(0, slash + 1);
			for (const std::string &reference : FindArtReferences(normalized, text))
			{
				const std::string path = folder + reference;
				Collect(vfs, mount, path, seen, files, outside, depth + 1);
				// X-Plane loads foo.dds in place of foo.png (and the other way round) when it's there
				const std::string extension = ToLowerAscii(path.size() > 4 ? path.substr(path.size() - 4) : std::string());
				if (extension == ".png")
					Collect(vfs, mount, path.substr(0, path.size() - 4) + ".dds", seen, files, nullptr, depth + 1);
				else if (extension == ".dds")
					Collect(vfs, mount, path.substr(0, path.size() - 4) + ".png", seen, files, nullptr, depth + 1);
			}
		}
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

		const bool network = ToLowerAscii(path).ends_with(".net");
		std::vector<std::string> out;
		size_t start = 0;
		while (start < text.size())
		{
			const size_t end = std::min(text.find('\n', start), text.size());
			const std::string_view line = std::string_view(text).substr(start, end - start);
			start = end + 1;

			// The keyword, then the words
			std::vector<std::string_view> tokens;
			for (size_t i = 0; i < line.size();)
			{
				while (i < line.size() && IsSpace(line[i]))
					++i;
				const size_t from = i;
				while (i < line.size() && !IsSpace(line[i]))
					++i;
				if (i > from)
					tokens.push_back(line.substr(from, i - from));
			}
			if (tokens.size() < 2 || tokens[0].starts_with('#'))
				continue;
			const auto last = std::find_if(tokens.begin() + 1, tokens.end(), IsArt);
			if (last == tokens.end())
				continue;
			auto first = last;
			if (TakesSpaces(tokens[0]))
			{
				// "TEXTURE 747 tail.png" has no numbers of its own, but in a road network; "TEXTURE_MAP normal my wall.png"
				// says what the map is for
				first = tokens.begin() + (tokens[0] == "TEXTURE_MAP" && last - tokens.begin() > 1 ? 2 : 1);
				if (tokens[0] != "TEXTURE" || network)
					first = std::find_if_not(first, last, IsNumber);
			}
			out.emplace_back(first->data(), last->data() + last->size());
		}
		return out;
	}

	void CollectArt(const VFS::FileSystem &vfs, const std::string_view mount, const std::string &relative, std::set<std::string> &seen, std::vector<std::string> &files,
		std::vector<std::string> *outside)
	{
		Collect(vfs, mount, relative, seen, files, outside, 0);
	}
}

// -------------------------------------------------------
