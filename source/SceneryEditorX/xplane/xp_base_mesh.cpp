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
 * xp_base_mesh.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_base_mesh.h"
#include "xp_7z.h"
#include "xp_dsf.h"
#include <SceneryEditorX/filesystem/vfs.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace fs = std::filesystem;

	namespace
	{
		bool Fail(std::string *error, std::string message)
		{
			if (error)
				*error = std::move(message);
			return false;
		}

		// A DSF: its cookie and version, atoms (an id and a size that counts these eight bytes, then the content), an MD5 footer
		constexpr char DSF_COOKIE[] = { 'X', 'P', 'L', 'N', 'E', 'D', 'S', 'F' };
		constexpr char COMMANDS_ID[] = { 'S', 'D', 'M', 'C' };		// "CMDS", ids are stored back to front
		constexpr size_t FIRST_ATOM = 12;
		constexpr size_t ATOM_HEADER = 8;
		constexpr size_t DSF_FOOTER = 16;

		uint32_t GetAtomSize(const uint8_t *atom)
		{
			return static_cast<uint32_t>(atom[4]) | (static_cast<uint32_t>(atom[5]) << 8) | (static_cast<uint32_t>(atom[6]) << 16) | (static_cast<uint32_t>(atom[7]) << 24);
		}

		/** @brief Reads bytes from somewhere in a file. */
		bool ReadPart(std::ifstream &file, const uint64_t offset, uint8_t *out, const size_t count)
		{
			file.seekg(static_cast<std::streamoff>(offset));
			return static_cast<bool>(file.read(reinterpret_cast<char *>(out), static_cast<std::streamsize>(count)));
		}

		/** @brief Opens a file and tells its size. */
		bool OpenFile(const fs::path &path, std::ifstream &file, uint64_t &size)
		{
			file.open(path, std::ios::binary | std::ios::ate);
			const std::streamoff end = file ? static_cast<std::streamoff>(file.tellg()) : -1;
			size = end < 0 ? 0 : static_cast<uint64_t>(end);
			return end >= 0;
		}

		/**
		 * @brief Reads a plain DSF up to the end of its first atom, by jumping from atom to atom until the commands.
		 * @return False when they aren't found: a tile cut short must not pass for a whole one.
		 */
		bool ReadPlainStart(const fs::path &path, std::vector<uint8_t> &start)
		{
			std::ifstream file;
			uint64_t size = 0;
			if (!OpenFile(path, file, size) || size < FIRST_ATOM + ATOM_HEADER + DSF_FOOTER)
				return false;

			constexpr int MOST_ATOMS = 32;		// Tiles have five
			const uint64_t end = size - DSF_FOOTER;
			uint64_t firstEnd = 0;
			uint64_t position = FIRST_ATOM;
			for (int i = 0; i < MOST_ATOMS && end - position >= ATOM_HEADER; ++i)
			{
				uint8_t atom[ATOM_HEADER];
				if (!ReadPart(file, position, atom, sizeof(atom)))
					return false;
				const uint32_t atomSize = GetAtomSize(atom);
				if (atomSize < ATOM_HEADER || atomSize > end - position)
					return false;
				position += atomSize;
				if (firstEnd == 0)
					firstEnd = position;
				if (std::memcmp(atom, COMMANDS_ID, sizeof(COMMANDS_ID)) == 0)
				{
					start.resize(static_cast<size_t>(firstEnd));
					return ReadPart(file, 0, start.data(), start.size());
				}
			}
			return false;
		}

		/** @brief Unpacks a compressed DSF up to the end of its first atom; false when that takes unpacking all of it. */
		bool ReadPackedStart(const fs::path &path, std::vector<uint8_t> &start)
		{
			constexpr size_t START_SIZE = 4096;		// X-Plane's tiles have 163 bytes of properties, custom ones about 270
			if (!Extract7zFirstFileStart(path, START_SIZE, start) || start.size() < FIRST_ATOM + ATOM_HEADER)
				return false;
			const uint32_t atomSize = GetAtomSize(start.data() + FIRST_ATOM);
			if (atomSize < ATOM_HEADER || atomSize > start.size() - FIRST_ATOM)
				return false;
			start.resize(FIRST_ATOM + atomSize);
			return true;
		}

		/** @brief A tile's properties from its HEAD atom, which comes first. False when only the whole file tells. */
		bool ReadPropertiesFromStart(const fs::path &path, DsfFile &tile)
		{
			std::vector<uint8_t> dsf;
			if (!(IsDsfCompressed(path) ? ReadPackedStart(path, dsf) : ReadPlainStart(path, dsf)))
				return false;
			if (std::memcmp(dsf.data() + FIRST_ATOM, "DAEH", 4) != 0)
				return false;

			// With no commands and an empty footer it is a DSF of its own, which the DSF reader takes like any other
			dsf.insert(dsf.end(), std::begin(COMMANDS_ID), std::end(COMMANDS_ID));
			dsf.insert(dsf.end(), { ATOM_HEADER, 0, 0, 0 });
			dsf.resize(dsf.size() + DSF_FOOTER);
			return ReadDsf(dsf.data(), dsf.size(), tile);
		}
	}

	std::vector<fs::path> FindTileFiles(const std::vector<LibraryPackage> &packages, const int latitude, const int longitude)
	{
		std::vector<const LibraryPackage *> enabled;
		for (const LibraryPackage &package : packages)
		{
			if (package.enabledInSim && (package.source == PackageSource::CustomScenery || package.source == PackageSource::GlobalScenery))
				enabled.push_back(&package);
		}
		std::ranges::stable_sort(enabled, [](const LibraryPackage *a, const LibraryPackage *b)
		{
			// The demo areas' meshes are a subset of the Global Scenery's
			const bool demoA = a->name.find("Demo Areas") != std::string::npos, demoB = b->name.find("Demo Areas") != std::string::npos;
			if (demoA != demoB)
				return !demoA;
			return a->priority < b->priority;
		});

		std::vector<fs::path> files;
		for (const LibraryPackage *package : enabled)
		{
			if (std::optional<fs::path> found = VFS::FindCaseInsensitive(GetDsfTilePath(package->path, latitude + 0.5, longitude + 0.5)))
				files.push_back(std::move(*found));
		}
		return files;
	}

	bool ReadTileProperties(const fs::path &file, DsfFile &tile, std::string *error)
	{
		tile = DsfFile();
		if (ReadPropertiesFromStart(VFS::ResolveCase(file), tile))
			return true;

		// The whole tile, which also gives the reason when there is something wrong with it
		DsfReadOptions options;
		options.overlays = false;
		DsfFile whole;
		if (!LoadDsf(file, whole, options, error))
			return false;
		tile = DsfFile();
		tile.properties = std::move(whole.properties);
		return true;
	}

	bool ReadIsOverlay(const fs::path &file, bool &overlay, std::string *error)
	{
		DsfFile properties;
		if (!ReadTileProperties(file, properties, error))
			return false;
		overlay = properties.IsOverlay();
		return true;
	}

	bool ReadTileIdentity(const fs::path &tileFile, TileIdentity &identity, std::string *error)
	{
		const fs::path path = VFS::ResolveCase(tileFile);
		const std::string name = VFS::ToUtf8(path.filename()) + ": ";
		std::string reason;
		if (IsDsfCompressed(path))
		{
			std::optional<SevenZipFileInfo> info;
			if (!Read7zFirstFileInfo(path, info, &reason))
				return Fail(error, name + "The compressed DSF can't be unpacked: " + reason);
			if (!info)
			{
				std::string bytes;
				std::vector<uint8_t> dsf;
				if (!VFS::ReadFile(path, bytes, error))
					return false;
				if (!Extract7zFirstFile(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), dsf, &reason))
					return Fail(error, name + "The compressed DSF can't be unpacked: " + reason);
				info = SevenZipFileInfo{ dsf.size(), Crc32(dsf.data(), dsf.size()) };
			}
			char crc[16];
			std::snprintf(crc, sizeof(crc), "crc32:%08x", static_cast<unsigned int>(info->crc));
			identity = { info->size, crc };
			return true;
		}

		std::ifstream file;
		uint64_t size = 0;
		if (!OpenFile(path, file, size))
			return Fail(error, "Could not open " + VFS::ToUtf8(path));
		if (size < FIRST_ATOM + DSF_FOOTER)
			return Fail(error, name + "Not a DSF file (too small)");
		uint8_t cookie[sizeof(DSF_COOKIE)];
		uint8_t footer[DSF_FOOTER];
		if (!ReadPart(file, 0, cookie, sizeof(cookie)) || !ReadPart(file, size - DSF_FOOTER, footer, sizeof(footer)))
			return Fail(error, "Could not read " + VFS::ToUtf8(path));
		if (std::memcmp(cookie, DSF_COOKIE, sizeof(DSF_COOKIE)) != 0)
			return Fail(error, name + "Not a DSF file (bad signature)");

		std::string checksum = "md5:";
		for (const uint8_t byte : footer)
		{
			char digits[3];
			std::snprintf(digits, sizeof(digits), "%02x", static_cast<unsigned int>(byte));
			checksum += digits;
		}
		identity = { size, std::move(checksum) };
		return true;
	}

	fs::path GetTilePack(const fs::path &tileFile)
	{
		const fs::path navData = tileFile.parent_path().parent_path();
		if (navData.empty() || VFS::PathKey(navData) != VFS::PathKey(navData.parent_path() / "Earth nav data"))
		{
			// A disk that tells upper and lower case apart may still spell it in its own way
			std::string name = VFS::ToUtf8(navData.filename());
			std::ranges::transform(name, name.begin(), [](const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
			if (name != "earth nav data")
				return {};
		}
		return navData.parent_path();
	}

	bool FindBaseMesh(const std::vector<LibraryPackage> &packages, const int latitude, const int longitude, const fs::path &except, fs::path &file, std::string *error)
	{
		return FindBaseMesh(packages, latitude, longitude, std::vector<fs::path>{ except }, file, error);
	}

	bool FindBaseMesh(const std::vector<LibraryPackage> &packages, const int latitude, const int longitude, const std::vector<fs::path> &except, fs::path &file,
		std::string *error, bool *missing)
	{
		if (missing)
			*missing = false;
		for (const fs::path &found : FindTileFiles(packages, latitude, longitude))
		{
			if (std::ranges::any_of(except, [&found](const fs::path &pack) { return !pack.empty() && VFS::IsInside(found, pack); }))
				continue;
			bool overlay = false;
			std::string reason;
			if (!ReadIsOverlay(found, overlay, &reason))
				return Fail(error, "Can't tell which terrain X-Plane draws: " + VFS::ToUtf8(found) + " can't be read (" + reason + ")");
			if (overlay)
				continue;
			file = found;
			return true;
		}
		if (missing)
			*missing = true;
		return Fail(error, "No scenery pack has terrain for the tile " + GetDsfTileName(latitude + 0.5, longitude + 0.5));
	}
}

// -------------------------------------------------------
