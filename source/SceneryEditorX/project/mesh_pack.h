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
 * mesh_pack.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <SceneryEditorX/xplane/xp_dsf.h>
#include <SceneryEditorX/xplane/xp_library.h>
#include <SceneryEditorX/xplane/xp_terrain_edit.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	/**
	 * Custom mesh packs: a 1 x 1 degree tile's terrain as a scenery pack of its own, which X-Plane draws in place of the
	 * tile it was made from. A base mesh DSF replaces the whole tile, so the pack's tile has everything the source has: the
	 * terrain patches, the raster layers, the forests, beaches, objects and roads, and the properties, unchanged (X-Plane
	 * decides by them, for example, whether it may flatten the terrain under airports).
	 *
	 * Art from libraries stays in its library. Art the source pack keeps in its own folder (the terrain types and
	 * orthophotos of a custom mesh) is copied beside the tile, since a DSF finds it relative to its own pack.
	 *
	 * An export never replaces a file: one that is in the folder already with the same contents stays, one with other
	 * contents (someone's mesh, or the overlay of an airport) stops the export before anything is written. The one exception
	 * is a tile the same project has exported before: it names the project (TERRAIN_PROJECT_PROPERTY) and carries the checksum
	 * of its own contents (TERRAIN_CONTENTS_PROPERTY), so one that another program has changed since is told apart and stays.
	 * Standard library only.
	 */

	/** @brief The DSF property a project's exported tile carries the checksum of its contents in: MD5, of the file without its footer and with zeros here. */
	inline constexpr const char *TERRAIN_CONTENTS_PROPERTY = "sedx/contents";

	struct MeshPackOptions
	{
		std::vector<std::filesystem::path> protectedFolders;	// Never written into (X-Plane's Global Scenery, Resources)
		std::function<bool(std::string_view)> isLibraryPath;	// True for a virtual path a library exports (the editor's library index)
		std::string project;									// Uuid of the project exporting; empty without one
		const std::atomic<bool> *cancel = nullptr;				// Set by another thread: the export stops at its next step or file and takes back what it wrote
	};

	struct MeshPackReport
	{
		std::filesystem::path source;						// The DSF it was made from
		std::filesystem::path tile;							// The DSF written
		bool replaced = false;								// In place of the project's export before
		bool missing = false;								// ExportEditedTile failed because no pack has terrain for the tile: there is nothing to edit
		XPlane::TerrainHeightsReport heights;				// What the project's edits changed
		std::vector<std::filesystem::path> written;			// Every file written (none when they were all there already)
		std::vector<std::string> warnings;					// Nothing failed, but X-Plane may miss something
		uint64_t tileBytes = 0;
		size_t patches = 0;
		size_t triangles = 0;
		size_t rasters = 0;
		size_t objects = 0;
		size_t polygons = 0;
		size_t roads = 0;
		size_t art = 0;										// Files of the source pack the tile needs, copied or there already
	};

	/**
	 * @brief Writes a base mesh tile as a scenery pack: <pack>/Earth nav data/+40-130/+47-123.dsf and the art it needs.
	 * The tile is read back and compared before it is written, so a pack is only made of a DSF that reads the same.
	 * @param tile The whole tile, terrain and rasters included, edited or not.
	 * @param sourceFile The file it was read from, in its scenery pack.
	 * @param packFolder The new pack's folder, usually <X-Plane 12>/Custom Scenery/<name>. Created as needed.
	 * @param report What was made; empty when the export failed.
	 * @return False with the reason: nothing was written, or what was written has been removed again (the reason names what couldn't be).
	 */
	bool ExportMeshPack(const XPlane::DsfFile &tile, const std::filesystem::path &sourceFile, const std::filesystem::path &packFolder, const MeshPackOptions &options,
		MeshPackReport &report, std::string *error = nullptr);

	/**
	 * @brief Writes a tile with a project's edits: the terrain X-Plane would draw there without the project's own exports,
	 * its heights changed by the project's layers, and the project named in it. Exporting again replaces that tile, unless it was
	 * changed by another program in between. The tiles around it are read as well where the edits reach them: corners on the
	 * shore in one of them have to stay in both.
	 * @param packages X-Plane's scenery packs, which the tile is looked for in.
	 * @param latitude The tile's southern edge, whole degrees.
	 * @param longitude The tile's western edge, whole degrees.
	 * @param options With the project's uuid.
	 */
	bool ExportEditedTile(const std::vector<XPlane::LibraryPackage> &packages, int latitude, int longitude, const XPlane::TerrainHeightStack &heights,
		const std::filesystem::path &packFolder, const MeshPackOptions &options, MeshPackReport &report, std::string *error = nullptr);

	/**
	 * @brief The tiles a pack has from a project's exports, as the latitude / longitude of their south-west corners, south to north,
	 * then west to east. One the project's edits no longer reach has to be written once more, without them.
	 */
	std::vector<std::pair<int, int>> FindExportedTiles(const std::filesystem::path &packFolder, const std::string &project);

	/**
	 * @brief The same for a tile as it is on disk, unedited. A project's export copied this way isn't the project's any more, and
	 * is never replaced.
	 */
	bool ExportMeshPack(const std::filesystem::path &sourceFile, const std::filesystem::path &packFolder, const MeshPackOptions &options, MeshPackReport &report,
		std::string *error = nullptr);
}

// -------------------------------------------------------
