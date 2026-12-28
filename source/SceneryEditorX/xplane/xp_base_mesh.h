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
#include "xp_library.h"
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
	 * @param except A pack to pass over: the one an export is about to write, whose tile is a copy of an earlier one. May be empty.
	 * @return False (with the reason) when no pack has the tile, or one that might be the base mesh can't be read: taking
	 * the next one instead would quietly give other terrain than X-Plane's.
	 */
	bool FindBaseMesh(const std::vector<LibraryPackage> &packages, int latitude, int longitude, const std::filesystem::path &except, std::filesystem::path &file,
		std::string *error = nullptr);

	/* @brief Whether a DSF file is an overlay (true) or a base mesh (false). False is returned when it can't be read. */
	bool ReadIsOverlay(const std::filesystem::path &file, bool &overlay, std::string *error = nullptr);

	/* @brief The scenery pack a tile's file is in ("<pack>/Earth nav data/+40-130/+47-123.dsf"), or an empty path when it isn't in one. */
	std::filesystem::path GetTilePack(const std::filesystem::path &tileFile);
}

// -------------------------------------------------------
