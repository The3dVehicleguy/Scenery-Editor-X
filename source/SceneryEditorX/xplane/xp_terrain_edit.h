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
 * xp_terrain_edit.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_dsf.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * Height edits of X-Plane's terrain, kept apart from the tile they were made on: what a terrain edit layer holds, how
	 * layers add up, and how they are applied to a tile's base mesh.
	 *
	 * Edits lie on a grid of posts fixed to the globe, TERRAIN_EDIT_POSTS_PER_DEGREE to a degree of latitude and longitude
	 * (101 ft, 31 m, north to south), bilinear between posts. The change at a place therefore depends on nothing but its
	 * longitude and latitude: corners that patches and neighboring tiles share get the same height, and an edit stays where
	 * it is when X-Plane's tile is replaced by a newer one.
	 *
	 * Each post says how much of the ground's own height is replaced and what is added, so a layer that raises the ground
	 * follows a changed tile, while one that levels it keeps its elevation. Standard library only.
	 */

	/** @brief Posts per degree: one arc second. */
	inline constexpr int TERRAIN_EDIT_POSTS_PER_DEGREE = 3600;

	/** @brief Posts along a side of a block, the unit edits are stored in. */
	inline constexpr int TERRAIN_EDIT_BLOCK_POSTS = 32;

	/** @brief TerrainHeightBlock::cover of a post that replaces the ground's height altogether. */
	inline constexpr int32_t TERRAIN_EDIT_FULL_COVER = 1000000;

	/**
	 * @brief The DSF property an exported base mesh names its project in, by uuid. The project's edits are in that tile already:
	 * when it looks for the terrain to apply them to, it passes over the tile and takes the one X-Plane would draw without it.
	 */
	inline constexpr const char *TERRAIN_PROJECT_PROPERTY = "sedx/project";

	/** @brief The largest change or elevation a post may hold, meters. */
	inline constexpr double TERRAIN_EDIT_MAX_METERS = 20000.0;

	/** @brief Posts the box around an outline may hold for FillTerrainHeights: a whole tile with its edges. */
	inline constexpr size_t TERRAIN_EDIT_MAX_FILL_POSTS = static_cast<size_t>(TERRAIN_EDIT_POSTS_PER_DEGREE + 1) * (TERRAIN_EDIT_POSTS_PER_DEGREE + 1);

	/** @brief A value per post of a block: rows from south to north, each from west to east. */
	using TerrainPostGrid = std::array<std::array<int32_t, TERRAIN_EDIT_BLOCK_POSTS>, TERRAIN_EDIT_BLOCK_POSTS>;

	/** @brief A closed outline as latitude / longitude pairs in degrees, the first point not repeated. */
	using TerrainRing = std::vector<std::pair<double, double>>;

	/**
	 * @brief A block of edited posts. The ground's height h becomes h * (1 - cover) + add at a post; 0 and 0 leave it alone.
	 */
	struct TerrainHeightBlock
	{
		int32_t x = 0;						// Its south-west post is x * TERRAIN_EDIT_BLOCK_POSTS posts east of longitude 0
		int32_t y = 0;						// and y * TERRAIN_EDIT_BLOCK_POSTS posts north of the equator
		TerrainPostGrid add{};				// Millimeters
		TerrainPostGrid cover{};			// Millionths, 0 .. TERRAIN_EDIT_FULL_COVER

		bool operator==(const TerrainHeightBlock &) const = default;
	};

	/** @brief A layer's edited blocks, south to north, then west to east, one per place and none without a change. */
	using TerrainHeights = std::vector<TerrainHeightBlock>;

	/** @brief Whether a block's place is on the globe. Others (a bad merge, a hand edit) change nothing. */
	[[nodiscard]] bool IsTerrainBlockOnGlobe(int32_t x, int32_t y);

	/** @brief What edits do to the ground's height at a place. */
	struct TerrainHeightChange
	{
		double keep = 1.0;					// Share of the ground's own height that stays
		double add = 0.0;					// Meters

		[[nodiscard]] bool IsNone() const { return keep == 1.0 && add == 0.0; }

		/** @brief The new height; the very same number where nothing changes. */
		[[nodiscard]] double Apply(const double height) const { return IsNone() ? height : height * keep + add; }
	};

	/**
	 * @class TerrainHeightStack
	 * @brief The height edits of several layers, one on top of the other, for lookups at any place. Reading it from several
	 * threads is safe once it is complete.
	 */
	class TerrainHeightStack
	{
	public:
		/** @brief Puts a layer on top of the ones added before. A layer without edits is left out. */
		void Add(TerrainHeights heights);

		[[nodiscard]] bool IsEmpty() const { return m_Layers.empty(); }

		/** @brief Whether it was made of these layers, in this order. Ones without edits don't count. */
		[[nodiscard]] bool Holds(const std::vector<const TerrainHeights *> &layers) const;

		/** @brief All layers' change at a place, from the bottom layer to the top one. */
		[[nodiscard]] TerrainHeightChange At(double longitude, double latitude) const;

		/** @brief The box outside which nothing changes (degrees). @return False when there are no edits. */
		bool GetBounds(double &west, double &south, double &east, double &north) const;

		/** @brief The tiles whose ground the edits reach, as the latitude / longitude of their south-west corners, south to north, then west to east. */
		[[nodiscard]] std::vector<std::pair<int, int>> GetTiles() const;

	private:
		struct Layer
		{
			TerrainHeights heights;
			std::unordered_map<uint64_t, uint32_t> blocks;	// By place: index into heights
			int32_t minX = 0, minY = 0, maxX = 0, maxY = 0;	// Posts, the outermost ones that hold a change
		};

		std::vector<Layer> m_Layers;
	};

	/** @brief How FillTerrainHeights changes the ground inside an outline. */
	struct TerrainFill
	{
		enum class Mode : uint8_t
		{
			Raise,							// meters higher (lower when negative) than it was
			Level							// at meters above sea level
		};

		Mode mode = Mode::Raise;
		double meters = 0.0;
		double blendMeters = 0.0;			// Width of the slope inside the outline over which the change fades to nothing at its edge
	};

	/** @brief What came of FillTerrainHeights. Anything but Done changed nothing. */
	enum class TerrainFillResult : uint8_t
	{
		Done,
		TooFewCorners,						// Less than three
		OffGlobe,							// A corner isn't on the globe
		OutOfRange,							// The height or the width of the blend
		TooLarge							// More than TERRAIN_EDIT_MAX_FILL_POSTS
	};

	/**
	 * @brief Changes the ground inside an outline, on top of the edits a layer has already. Ground outside keeps its height,
	 * and so does the outline itself.
	 */
	[[nodiscard]] TerrainFillResult FillTerrainHeights(TerrainHeights &heights, const TerrainRing &ring, const TerrainFill &fill);

	/** @brief What a layer changes, for lists and warnings. */
	struct TerrainHeightsSummary
	{
		size_t posts = 0;					// Posts with a change
		bool raises = false;				// Some add to the ground's own height
		double lowestRaise = 0.0;			// Meters, of the posts that keep the ground's own height
		double highestRaise = 0.0;
		bool levels = false;				// Some replace it
		double lowestLevel = 0.0;			// Meters above sea level, of the posts that replace it altogether
		double highestLevel = 0.0;
	};

	[[nodiscard]] TerrainHeightsSummary SummarizeTerrainHeights(const TerrainHeights &heights);

	/** @brief The first thing wrong with a layer's blocks (a bad merge, a hand edit), or an empty string. */
	[[nodiscard]] std::string CheckTerrainHeights(const TerrainHeights &heights);

	/** @brief Places on the edges of tiles where the water has corners, as latitude / longitude pairs in degrees. */
	using TerrainShore = std::vector<std::pair<double, double>>;

	/** @brief Adds the places on a tile's edges where its water has corners. */
	void AddTerrainBorderShore(const DsfFile &tile, TerrainShore &shore);

	/** @brief What ApplyTerrainHeights did. */
	struct TerrainHeightsReport
	{
		size_t corners = 0;					// Corners of terrain patches moved
		size_t shoreCorners = 0;			// Corners on the water's edge that kept their height although the edits reach them
		size_t posts = 0;					// Posts of the elevation raster changed
		double lowestChange = 0.0;			// Meters, over the corners moved
		double highestChange = 0.0;
	};

	/**
	 * @brief Applies height edits to a base mesh. Corners get the height the edits give them, whether they had one of their own
	 * or took the elevation raster's, and the raster follows, since X-Plane shades by its slope. Corners without a change
	 * stay as they are, so what isn't edited is written back unchanged.
	 *
	 * Water keeps its level, and with it every corner on its shore: land and water meet there, and moving only one of them
	 * would tear the mesh. Two tiles share the corners on the edge between them, so one that is on the shore in either of them
	 * has to stay in both. Corners that take the raster's height and aren't meant to move get the height they had once the
	 * raster around them changes.
	 *
	 * An elevation raster of whole meters gets finer steps when it is edited (1/128 m where the tile's range allows), which
	 * its unedited posts lie on as well.
	 * @param tile The tile with its terrain and elevation raster, whole or an area of it.
	 * @param neighborShore The shore of the tiles around it (AddTerrainBorderShore), at least of those the edits reach.
	 */
	TerrainHeightsReport ApplyTerrainHeights(DsfFile &tile, const TerrainHeightStack &heights, const TerrainShore &neighborShore = {});

	/** @brief Names the project that exports a tile in it, after any whose export it was made from. */
	void SetTerrainProject(DsfFile &tile, std::string_view project);

	/** @brief The project that exported a tile (TERRAIN_PROJECT_PROPERTY), or an empty string. */
	[[nodiscard]] std::string_view GetTerrainProject(const DsfFile &tile);

	/** @brief Whether a tile has a project's edits in it already: its own export, or one another project made from that. */
	[[nodiscard]] bool HasTerrainOfProject(const DsfFile &tile, std::string_view project);

	/** @brief Whether a place (degrees) is inside an outline. */
	[[nodiscard]] bool IsInTerrainRing(const TerrainRing &ring, double latitude, double longitude);

	/** @brief The area an outline encloses, square meters, whichever way round it goes. */
	[[nodiscard]] double GetTerrainRingArea(const TerrainRing &ring);

	/** @brief Whether edges of the outline cross or touch each other anywhere but at their shared points. */
	[[nodiscard]] bool IsTerrainRingCrossed(const TerrainRing &ring);
}

// -------------------------------------------------------
