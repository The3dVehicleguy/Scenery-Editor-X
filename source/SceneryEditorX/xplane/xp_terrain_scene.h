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
 * xp_terrain_scene.h
 * -------------------------------------------------------
 * Created: 22/10/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_terrain_edit.h"
#include "xp_terrain_mesh.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	class TerrainShift;

	/** @brief What a project does to the terrain: where it is edited, and how high its layers make it. */
	struct TerrainEdits
	{
		std::string project;								// Its uuid: tiles it exported are passed over (TERRAIN_PROJECT_PROPERTY)
		std::vector<TerrainRing> areas;						// Its edit areas: loaded with what Load() asks for
		std::shared_ptr<const TerrainHeightStack> heights;	// The layers shown; null for the terrain as it is in the tile
	};

	/**
	 * @class SceneTerrain
	 * @brief X-Plane's base terrain around the loaded airport (plan Phase 10): the DSF base mesh of the highest-priority
	 * scenery pack that has one for each tile (a custom mesh before the Global Scenery), cut down to an area (the airport
	 * property plus a mile), drawn with its .ter land classes (xp_terrain.slang), and the surface the airport, its
	 * overlays and objects are draped on. y = 0 is the terrain's height at the airport's datum. With it, the same tile's
	 * own scenery in that area (its forests, roads, beaches, buildings and autogen), minus what higher-priority
	 * overlays exclude (sim/exclude_*) and the trees and buildings inside the airport's boundary, cut off where the
	 * terrain ends. A project's edit areas are loaded along with it, and its height layers applied to it (SetEdits). Main
	 * thread only; one terrain at a time.
	 */
	class SceneTerrain
	{
	public:
		struct Stats
		{
			uint32_t tiles = 0;				// DSF tiles read
			uint32_t triangles = 0;
			uint32_t parts = 0;				// Drawn parts (a land class's base or border patches, water)
			uint32_t terrainTypes = 0;		// .ter files loaded
			uint32_t missingTypes = 0;		// Land classes whose .ter couldn't be resolved or read (not drawn)
			uint32_t textures = 0;
			double datumElevation = 0.0;	// Meters above sea level of y = 0
			double loadMilliseconds = 0.0;

			// The tile's scenery
			uint32_t sceneryPlacements = 0;	// Forests, roads, beaches, buildings ... kept in the area
			uint32_t sceneryExcluded = 0;	// Left out by exclusion zones or the airport's boundary
			uint32_t sceneryUnsupported = 0;	// Kinds not drawn
			uint32_t sceneryTriangles = 0;
			uint32_t sceneryObjects = 0;		// Autogen buildings and the tile's objects
			double sceneryMilliseconds = 0.0;

			// Height edits
			uint32_t editedCorners = 0;			// Corners of the terrain the layers moved
			uint32_t shoreCorners = 0;			// Corners at the water's edge that kept their height although the layers reach them
		};

		/** @brief A tile the terrain comes from. */
		struct TileInfo
		{
			int latitude = 0;					// Its south-west corner
			int longitude = 0;
			std::filesystem::path file;			// The DSF that was read
		};

		/** @brief Edit areas of more square miles than this in all are shown without the tile's own scenery, which would be too much. */
		static constexpr double MAX_SCENERY_SQUARE_MILES = 25.0;

		/** @brief Meters of terrain shown around an edit area. */
		static constexpr double EDIT_AREA_MARGIN = 804.672;

		/**
		 * @brief Replaces the terrain with the one in an area of a local frame. Nothing changes when the same frame and
		 * area are loaded already.
		 * @param area Where terrain is wanted, besides the edit areas (SetEdits). Without rings, just those.
		 * @param fallbackElevation Meters MSL of y = 0 when no elevation raster covers the frame's datum.
		 * @param grounds The airport's boundary rings (local meters): the tile's trees and buildings inside aren't drawn.
		 * @return True when terrain is shown. A load that fails, for want of memory too, leaves none (HasFailed()).
		 */
		static bool Load(const GeoProjection &projection, const TerrainArea &area, const std::string &name, double fallbackElevation,
						 const std::vector<std::vector<Point2>> &grounds = {});

		/**
		 * @brief The base mesh's season rasters at a place (Environment::DSF_SEASON_RASTERS order, days of the year, the
		 * nearest cell), read before an airport resolves any seasonal art so that it and the terrain are picked for the
		 * place's own seasons. With the terrain on, the tile's files stay unpacked for the next Load(), which reads them
		 * from there instead of the disk (the next Load or Unload drops them): the tile is still unpacked once.
		 * @return False when no base mesh with season rasters covers the place.
		 */
		static bool ReadSeasonRasters(double latitude, double longitude, std::array<float, 8> &days);

		/**
		 * @brief A place's seasons from its base DSF's season rasters at the datum, as X-Plane takes them (instead of the fixed
		 * dates by latitude), set before any of its art is resolved: its seasonal art and the terrain's are picked for them on
		 * the first try, and the terrain then reads the tile this unpacked instead of the disk.
		 * @param name What to call the place in the log.
		 */
		static void ApplyPlaceSeasons(const std::string &name, double elevationMeters, const GeoProjection &projection);

		/**
		 * @brief Sets the project's edits. Terrain that is loaded takes them up: with other areas it is read again, with other
		 * heights it moves, and with it all that stands on it (AddShiftListener). Kept over Unload(), for the next Load();
		 * a project that closes sets none. GetGeneration() tells whether the shown terrain changed, and GetSourceGeneration()
		 * whether what stands on it has to be built again, as when it couldn't be read any more, or may be with these edits.
		 */
		static void SetEdits(TerrainEdits edits);

		[[nodiscard]] static const TerrainEdits &GetEdits();

		/** @brief Reads the terrain shown, or that couldn't be shown, again from its files. */
		static void Reload();

		/**
		 * @brief Called after edits moved the terrain, for what stands on it. GetGeneration() has changed by then.
		 * @param listener Called from now on, for good: a plain function, so that it can't hold on to something that goes away.
		 */
		static void AddShiftListener(void (*listener)(const TerrainShift &shift));

		/** @brief The tiles the terrain comes from, south to north, then west to east. */
		[[nodiscard]] static std::vector<TileInfo> GetTiles();

		/** @brief The terrain's parts, in the order of TerrainHit::part: land classes, border patches (not in GetSurface()) and water. */
		[[nodiscard]] static const std::vector<TerrainMeshPart> &GetParts();

		/** @brief Index into GetTiles() of the tile a part comes from. */
		[[nodiscard]] static size_t GetPartTile(size_t part);

		/** @brief y of each vertex of a part without the edits, or an empty list when they don't change it. */
		[[nodiscard]] static const std::vector<float> &GetUneditedHeights(size_t part);

		/** @brief Whether edit areas are shown without the tile's scenery, being larger than MAX_SCENERY_SQUARE_MILES together. */
		[[nodiscard]] static bool IsSceneryLimited();

		/* @brief Removes the terrain from the scene (and the surface: drapes go flat). */
		static void Unload();

		[[nodiscard]] static bool IsLoaded();

		/** @brief Whether terrain was wanted here and the last Load() found none or couldn't show it. */
		[[nodiscard]] static bool HasFailed();

		/* @brief The physical terrain, empty when none is loaded. */
		[[nodiscard]] static const TerrainSurface &GetSurface();

		/* @brief The terrain's y under a point of the ground plane (scene local frame), 0 where there is none. */
		[[nodiscard]] static float GetHeight(double x, double z);

		/* @brief Meters above sea level that y = 0 stands for (the loaded frame's). */
		[[nodiscard]] static double GetDatumElevation();

		/**
		 * @brief y of a point at an elevation above sea level (the earth's curvature included, as the terrain has it).
		 */
		[[nodiscard]] static float ElevationToY(double elevationMsl, double x, double z);

		[[nodiscard]] static uint64_t GetRootId();

		/* @brief Changes whenever the terrain (and so the surface) is loaded or unloaded: what stands on it re-seats. */
		[[nodiscard]] static uint64_t GetGeneration();

		/**
		 * @brief Changes when the terrain was loaded again from other files, or from ones that may have changed, when it now ends
		 * elsewhere under something that stands on it, or when it couldn't be changed or loaded again. What is draped on it was cut along the
		 * triangles it had: it has to be built again rather than moved (AddShiftListener).
		 */
		[[nodiscard]] static uint64_t GetSourceGeneration();

		/* @brief True when the terrain was built in this frame (a datum within a centimeter of the projection's). */
		[[nodiscard]] static bool IsInFrame(const GeoProjection &projection);

		/* @brief True for the terrain's root and its part entities, and the tile scenery's. */
		[[nodiscard]] static bool Contains(uint64_t entityId);

		[[nodiscard]] static Stats GetStats();

		/* @brief Whether airports load terrain (--no-terrain / the RENDERER panel). Off unloads it. */
		static void SetEnabled(bool enabled);
		[[nodiscard]] static bool IsEnabled();

		/* @brief Whether the tile's scenery is drawn with the terrain (--no-terrain-scenery / the RENDERER panel). */
		[[nodiscard]] static bool IsSceneryEnabled();

		/* @brief Whether that scenery includes the tile's autogen (--no-autogen / the RENDERER panel). */
		[[nodiscard]] static bool IsAutogenEnabled();

		/**
		 * @brief Shows or removes the tile's scenery when its switch changed since the last call (no re-read). Terrain that
		 * couldn't be shown for an error gets another try when one did: GetSourceGeneration() changes. Per frame.
		 */
		static void Update();

		/* @brief Releases GPU resources. Call before the renderer shuts down. */
		static void Shutdown();

	private:
		/**
		 * @brief Load() without the cleaning up: what it built stays when it returns false or throws.
		 * @param broke Set when a tile's reading ended in an error, rather than that there is none.
		 */
		static bool LoadTiles(const GeoProjection &projection, const TerrainArea &area, const std::string &name, double fallbackElevation,
							  const std::vector<std::vector<Point2>> &grounds, bool &broke);
	};
}

// -------------------------------------------------------
