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
 * xp_base_mesh.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_dsf.h"
#include "xp_library.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * Where a 1 x 1 degree tile's terrain comes from. X-Plane draws one base mesh per tile: the first DSF of the enabled
	 * scenery packs, in priority order, that isn't an overlay (sim/overlay 1). Standard library only.
	 */

	/**
	 * @brief A tile's DSFs in the enabled scenery packs, highest priority first (custom scenery in scenery_packs.ini
	 * order, then the Global Scenery folders; the demo areas last).
	 * @param latitude The tile's southern edge, whole degrees.
	 * @param longitude The tile's western edge, whole degrees.
	 */
	std::vector<std::filesystem::path> FindTileFiles(const std::vector<LibraryPackage> &packages, int latitude, int longitude);

	/**
	 * @brief The DSF that holds the terrain X-Plane draws for a tile.
	 * @param except Packs to pass over: those the editor writes itself, whose tiles are copies of an earlier one, edited or not.
	 * Empty paths count for nothing.
	 * @param missing Whether no pack has terrain for the tile (open sea, most of the time), as opposed to one that can't be read.
	 * @return False (with the reason) when no pack has the tile, or one that might be the base mesh can't be read: taking
	 * the next one instead would quietly give other terrain than X-Plane's. How much of a tile that looks at, see ReadIsOverlay.
	 */
	bool FindBaseMesh(const std::vector<LibraryPackage> &packages, int latitude, int longitude, const std::vector<std::filesystem::path> &except,
		std::filesystem::path &file, std::string *error = nullptr, bool *missing = nullptr);

	/** @brief The same with one pack to pass over, or none (an empty path). */
	bool FindBaseMesh(const std::vector<LibraryPackage> &packages, int latitude, int longitude, const std::filesystem::path &except, std::filesystem::path &file,
		std::string *error = nullptr);

	/**
	 * @brief Reads a tile's properties alone, without the rest of it: about 0.1 ms.
	 * @param tile Gets the properties and nothing else.
	 * @note Damage further in the file goes unnoticed, as for ReadIsOverlay.
	 * @return False (with the reason) when the start can't be read, or the file was cut short.
	 */
	bool ReadTileProperties(const std::filesystem::path &file, DsfFile &tile, std::string *error = nullptr);

	/**
	 * @brief Whether a DSF file is an overlay (true) or a base mesh (false), from the properties at its start.
	 * @note Only as much of the tile is read as that takes, so damage further in goes unnoticed: LoadDsf reports it. A tile that was cut
	 * short is noticed, since the end of an archive and the atoms of a plain DSF are looked for.
	 * @return False (with the reason) when the start can't be read, or the file was cut short.
	 */
	bool ReadIsOverlay(const std::filesystem::path &file, bool &overlay, std::string *error = nullptr);

	/**
	 * @brief What tells a tile's file from another version of it, cheap enough to look up whenever the scenery changes. Two files with
	 * the same identity hold the same DSF, as surely as a size and a checksum can tell. The other way round it says less: a tile whose
	 * terrain is the same but was compressed, unpacked or written by another program since has another identity.
	 */
	struct TileIdentity
	{
		uint64_t size = 0;			// Bytes of the DSF, unpacked
		std::string checksum;		// "crc32:89abcdef" for a 7-zip compressed tile, "md5:" and 32 digits for a plain one

		bool operator==(const TileIdentity &) const = default;
	};

	/**
	 * @brief Reads a tile's identity from the few bytes that hold it: the end header of a 7-zip archive, the MD5 footer of a plain DSF.
	 * An archive whose header doesn't tell (none of X-Plane's) is unpacked.
	 * @note The checksum is the one the file carries. Whether the rest of the file agrees with it isn't checked.
	 * @param identity Left as it is when the file can't be read.
	 * @return False (with the reason) for a file that can't be read or is neither a 7-zip archive nor a DSF.
	 */
	bool ReadTileIdentity(const std::filesystem::path &file, TileIdentity &identity, std::string *error = nullptr);

	/* @brief The scenery pack a tile's file is in ("<pack>/Earth nav data/+40-130/+47-123.dsf"), or an empty path when it isn't in one. */
	std::filesystem::path GetTilePack(const std::filesystem::path &tileFile);
}

// -------------------------------------------------------
