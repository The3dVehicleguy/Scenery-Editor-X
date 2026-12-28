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
 * xp_terrain_edit.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "xp_terrain_edit.h"
#include "xp_terrain.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <unordered_set>

// Every corner and raster post of a tile is looked up: keep it optimized in MSVC debug builds too
#if defined(_MSC_VER) && !defined(__clang__) && !defined(NDEBUG)
#pragma optimize("gt", on)
#endif

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr double POSTS = TERRAIN_EDIT_POSTS_PER_DEGREE;
		constexpr int BLOCK = TERRAIN_EDIT_BLOCK_POSTS;
		constexpr double METERS_PER_DEGREE = 6371008.8 * std::numbers::pi / 180.0;
		constexpr int32_t MAX_ADD = static_cast<int32_t>(TERRAIN_EDIT_MAX_METERS * 1000.0);
		constexpr int RASTER_STEP_BITS = 7;				// The finest step an edited elevation raster gets: 1/128 m
		constexpr double RASTER_STEPS = 65535.0;		// Largest stored value of a 16-bit raster
		constexpr double ON_THE_OUTLINE = 0.001;		// Meters
		constexpr double BORDER_TOLERANCE = 8e-6;		// Degrees, 35 inches (0.9 m): a step of the coarsest pools seen, half a degree wide

		int32_t FloorDiv(const int32_t value, const int32_t divisor)
		{
			return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
		}

		uint64_t BlockKey(const int32_t x, const int32_t y)
		{
			return static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(y);
		}

		bool IsBlockEmpty(const TerrainHeightBlock &block)
		{
			static const TerrainPostGrid none{};
			return block.add == none && block.cover == none;
		}

		/** @brief A place as exact numbers: corners meet only where theirs are identical. */
		struct Place
		{
			double longitude = 0.0;
			double latitude = 0.0;

			bool operator==(const Place &) const = default;
		};

		struct PlaceHash
		{
			size_t operator()(const Place &place) const
			{
				const size_t a = std::hash<double>{}(place.longitude), b = std::hash<double>{}(place.latitude);
				return a ^ (b + 0x9e3779b97f4a7c15ull + (a << 6) + (a >> 2));
			}
		};

		/** @brief An outline on a plane around its own middle, meters east and north. */
		struct LocalRing
		{
			double latitude = 0.0;			// Its middle
			double longitude = 0.0;
			double metersPerLongitude = 0.0;
			std::vector<std::pair<double, double>> points;

			explicit LocalRing(const TerrainRing &ring)
			{
				double south = std::numeric_limits<double>::max(), west = south, north = -south, east = -south;
				for (const auto &[lat, lon] : ring)
				{
					south = std::min(south, lat);
					north = std::max(north, lat);
					west = std::min(west, lon);
					east = std::max(east, lon);
				}
				latitude = (south + north) / 2.0;
				longitude = (west + east) / 2.0;
				metersPerLongitude = METERS_PER_DEGREE * std::cos(latitude * std::numbers::pi / 180.0);
				for (const auto &[lat, lon] : ring)
					points.push_back(ToLocal(lat, lon));
			}

			[[nodiscard]] std::pair<double, double> ToLocal(const double lat, const double lon) const
			{
				return { (lon - longitude) * metersPerLongitude, (lat - latitude) * METERS_PER_DEGREE };
			}

			/** @brief How far inside the outline a point is, meters; negative outside. */
			[[nodiscard]] double GetDepth(const double x, const double y) const
			{
				bool inside = false;
				double nearest = std::numeric_limits<double>::max();
				for (size_t i = 0, j = points.size() - 1; i < points.size(); j = i++)
				{
					const auto &[ax, ay] = points[j];
					const auto &[bx, by] = points[i];
					if ((ay > y) != (by > y) && x < (bx - ax) * (y - ay) / (by - ay) + ax)
						inside = !inside;
					const double dx = bx - ax, dy = by - ay;
					const double length2 = dx * dx + dy * dy;
					const double t = length2 > 0.0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / length2, 0.0, 1.0) : 0.0;
					const double ox = x - (ax + t * dx), oy = y - (ay + t * dy);
					nearest = std::min(nearest, ox * ox + oy * oy);
				}
				return inside ? std::sqrt(nearest) : -std::sqrt(nearest);
			}
		};

		/** @brief Places that count as the same when they are BORDER_TOLERANCE apart: neighboring tiles store a corner each in their own steps. */
		class NearbyPlaces
		{
		public:
			explicit NearbyPlaces(const TerrainShore &places)
			{
				for (const auto &[latitude, longitude] : places)
					m_Cells[BlockKey(ToCell(longitude), ToCell(latitude))].push_back({ longitude, latitude });
			}

			[[nodiscard]] bool Contains(const double longitude, const double latitude) const
			{
				if (m_Cells.empty())
					return false;
				for (int32_t y = ToCell(latitude - BORDER_TOLERANCE); y <= ToCell(latitude + BORDER_TOLERANCE); ++y)
				{
					for (int32_t x = ToCell(longitude - BORDER_TOLERANCE); x <= ToCell(longitude + BORDER_TOLERANCE); ++x)
					{
						const auto cell = m_Cells.find(BlockKey(x, y));
						if (cell != m_Cells.end() && std::ranges::any_of(cell->second, [&](const Place &place)
						{
							return std::abs(place.longitude - longitude) <= BORDER_TOLERANCE && std::abs(place.latitude - latitude) <= BORDER_TOLERANCE;
						}))
							return true;
					}
				}
				return false;
			}

		private:
			static int32_t ToCell(const double degrees) { return static_cast<int32_t>(std::floor(degrees * 1e5)); }

			std::unordered_map<uint64_t, std::vector<Place>> m_Cells;
		};

		double Lerp(const double a, const double b, const double t)
		{
			return a + (b - a) * t;			// Exactly a where both ends are the same
		}

		/**
		 * @brief Makes sure an elevation raster can store its values: whole-number cells get steps of a power of two of a meter
		 * from a whole meter up, on which the whole meters X-Plane's tiles have lie as well. A raster whose steps are that
		 * fine already, and floating point ones, stay as they are.
		 */
		void FitRasterSteps(DsfRaster &raster)
		{
			if ((raster.flags & 3) == 0 || raster.values.empty())
				return;
			const auto [low, high] = std::ranges::minmax(raster.values);
			const bool isSigned = (raster.flags & 3) == 1;
			const double largest = std::ldexp(1.0, raster.bytesPerPixel * 8 - (isSigned ? 1 : 0)) - 1.0;
			const double smallest = isSigned ? -largest - 1.0 : 0.0;
			const double step = std::abs(static_cast<double>(raster.scale));
			const bool fits = step > 0.0 && (low - raster.offset) / raster.scale >= smallest && (high - raster.offset) / raster.scale <= largest;
			if (fits && step <= 1.0 / 64.0)
				return;

			const double offset = std::floor(static_cast<double>(low));
			double fitted = std::ldexp(1.0, -RASTER_STEP_BITS);
			while ((high - offset) / fitted > RASTER_STEPS)
				fitted *= 2.0;
			if (fits && fitted >= step)
				return;
			raster.bytesPerPixel = 2;
			raster.flags = static_cast<uint16_t>((raster.flags & ~3) | 2);
			raster.scale = static_cast<float>(fitted);
			raster.offset = static_cast<float>(offset);
		}
	}

	// -------------------------------------------------------

	bool IsTerrainBlockOnGlobe(const int32_t x, const int32_t y)
	{
		return x >= -180 * TERRAIN_EDIT_POSTS_PER_DEGREE / BLOCK - 1 && x <= 180 * TERRAIN_EDIT_POSTS_PER_DEGREE / BLOCK &&
			   y >= -90 * TERRAIN_EDIT_POSTS_PER_DEGREE / BLOCK - 1 && y <= 90 * TERRAIN_EDIT_POSTS_PER_DEGREE / BLOCK;
	}

	void TerrainHeightStack::Add(TerrainHeights heights)
	{
		Layer layer;
		layer.minX = layer.minY = std::numeric_limits<int32_t>::max();
		layer.maxX = layer.maxY = std::numeric_limits<int32_t>::min();
		layer.heights = std::move(heights);
		for (size_t i = 0; i < layer.heights.size(); ++i)
		{
			const TerrainHeightBlock &block = layer.heights[i];
			if (!IsTerrainBlockOnGlobe(block.x, block.y) || !layer.blocks.emplace(BlockKey(block.x, block.y), static_cast<uint32_t>(i)).second)
				continue;					// A place given twice (a bad merge) counts once
			for (int row = 0; row < BLOCK; ++row)
			{
				for (int column = 0; column < BLOCK; ++column)
				{
					if (block.add[row][column] == 0 && block.cover[row][column] == 0)
						continue;
					layer.minX = std::min(layer.minX, block.x * BLOCK + column);
					layer.maxX = std::max(layer.maxX, block.x * BLOCK + column);
					layer.minY = std::min(layer.minY, block.y * BLOCK + row);
					layer.maxY = std::max(layer.maxY, block.y * BLOCK + row);
				}
			}
		}
		if (layer.minX <= layer.maxX)
			m_Layers.push_back(std::move(layer));
	}

	bool TerrainHeightStack::Holds(const std::vector<const TerrainHeights *> &layers) const
	{
		size_t at = 0;
		for (const TerrainHeights *heights : layers)
		{
			if (std::ranges::none_of(*heights, [](const TerrainHeightBlock &block) { return IsTerrainBlockOnGlobe(block.x, block.y) && !IsBlockEmpty(block); }))
				continue;
			if (at == m_Layers.size() || m_Layers[at].heights != *heights)
				return false;
			++at;
		}
		return at == m_Layers.size();
	}

	TerrainHeightChange TerrainHeightStack::At(const double longitude, const double latitude) const
	{
		TerrainHeightChange total;
		const double px = longitude * POSTS, py = latitude * POSTS;
		const double fx = std::floor(px), fy = std::floor(py);
		const double tx = px - fx, ty = py - fy;
		for (const Layer &layer : m_Layers)
		{
			if (px <= layer.minX - 1.0 || px >= layer.maxX + 1.0 || py <= layer.minY - 1.0 || py >= layer.maxY + 1.0)
				continue;
			const auto x = static_cast<int32_t>(fx), y = static_cast<int32_t>(fy);
			TerrainHeightChange corners[2][2];
			for (int32_t j = 0; j < 2; ++j)
			{
				for (int32_t i = 0; i < 2; ++i)
				{
					const int32_t blockX = FloorDiv(x + i, BLOCK), blockY = FloorDiv(y + j, BLOCK);
					const auto found = layer.blocks.find(BlockKey(blockX, blockY));
					if (found == layer.blocks.end())
						continue;
					const TerrainHeightBlock &block = layer.heights[found->second];
					const int32_t column = x + i - blockX * BLOCK, row = y + j - blockY * BLOCK;
					corners[j][i].keep = 1.0 - std::clamp(block.cover[row][column], 0, TERRAIN_EDIT_FULL_COVER) / static_cast<double>(TERRAIN_EDIT_FULL_COVER);
					corners[j][i].add = block.add[row][column] / 1000.0;
				}
			}
			const double keep = Lerp(Lerp(corners[0][0].keep, corners[0][1].keep, tx), Lerp(corners[1][0].keep, corners[1][1].keep, tx), ty);
			const double add = Lerp(Lerp(corners[0][0].add, corners[0][1].add, tx), Lerp(corners[1][0].add, corners[1][1].add, tx), ty);
			total.keep *= keep;
			total.add = total.add * keep + add;
		}
		return total;
	}

	std::vector<std::pair<int, int>> TerrainHeightStack::GetTiles() const
	{
		const auto floorDivide = [](const int32_t a, const int32_t b) { return a / b - (a % b < 0 ? 1 : 0); };
		std::set<std::pair<int, int>> tiles;
		for (const Layer &layer : m_Layers)
		{
			for (const TerrainHeightBlock &block : layer.heights)
			{
				if (!IsTerrainBlockOnGlobe(block.x, block.y))
					continue;
				std::array<int32_t, 4> last{ std::numeric_limits<int32_t>::max() };		// Most posts reach the same tiles as the one before
				for (int32_t row = 0; row < TERRAIN_EDIT_BLOCK_POSTS; ++row)
				{
					for (int32_t column = 0; column < TERRAIN_EDIT_BLOCK_POSTS; ++column)
					{
						if (block.add[row][column] == 0 && block.cover[row][column] == 0)
							continue;
						// A post's change fades to nothing at its neighbors, so only one on the border itself reaches both tiles
						const int32_t x = block.x * TERRAIN_EDIT_BLOCK_POSTS + column, y = block.y * TERRAIN_EDIT_BLOCK_POSTS + row;
						const int32_t west = floorDivide(x, TERRAIN_EDIT_POSTS_PER_DEGREE), south = floorDivide(y, TERRAIN_EDIT_POSTS_PER_DEGREE);
						const bool onWest = x % TERRAIN_EDIT_POSTS_PER_DEGREE == 0, onSouth = y % TERRAIN_EDIT_POSTS_PER_DEGREE == 0;
						const std::array<int32_t, 4> reached{ west, south, onWest ? 1 : 0, onSouth ? 1 : 0 };
						if (reached == last)
							continue;
						last = reached;
						for (int32_t v = south - (onSouth ? 1 : 0); v <= south; ++v)
						{
							for (int32_t u = west - (onWest ? 1 : 0); u <= west; ++u)
							{
								if (v >= -90 && v < 90)
									tiles.emplace(v, u >= 180 ? u - 360 : u < -180 ? u + 360 : u);
							}
						}
					}
				}
			}
		}
		return { tiles.begin(), tiles.end() };
	}

	bool TerrainHeightStack::GetBounds(double &west, double &south, double &east, double &north) const
	{
		if (m_Layers.empty())
			return false;
		west = south = std::numeric_limits<double>::max();
		east = north = -std::numeric_limits<double>::max();
		for (const Layer &layer : m_Layers)
		{
			// A post reaches to the ones around it
			west = std::min(west, (layer.minX - 1) / POSTS);
			south = std::min(south, (layer.minY - 1) / POSTS);
			east = std::max(east, (layer.maxX + 1) / POSTS);
			north = std::max(north, (layer.maxY + 1) / POSTS);
		}
		return true;
	}

	// -------------------------------------------------------

	TerrainFillResult FillTerrainHeights(TerrainHeights &heights, const TerrainRing &ring, const TerrainFill &fill)
	{
		if (ring.size() < 3)
			return TerrainFillResult::TooFewCorners;
		if (!std::isfinite(fill.meters) || std::abs(fill.meters) > TERRAIN_EDIT_MAX_METERS || !std::isfinite(fill.blendMeters) || fill.blendMeters < 0.0)
			return TerrainFillResult::OutOfRange;
		double south = 90.0, west = 180.0, north = -90.0, east = -180.0;
		for (const auto &[lat, lon] : ring)
		{
			if (!std::isfinite(lat) || !std::isfinite(lon) || std::abs(lat) > 90.0 || std::abs(lon) > 180.0)
				return TerrainFillResult::OffGlobe;
			south = std::min(south, lat);
			north = std::max(north, lat);
			west = std::min(west, lon);
			east = std::max(east, lon);
		}
		if ((east - west) * POSTS * (north - south) * POSTS > static_cast<double>(TERRAIN_EDIT_MAX_FILL_POSTS))
			return TerrainFillResult::TooLarge;

		std::map<std::pair<int32_t, int32_t>, TerrainHeightBlock> blocks;	// By row, then column: the order a layer keeps
		for (TerrainHeightBlock &block : heights)
			blocks.try_emplace({ block.y, block.x }, block);

		const LocalRing local(ring);
		const auto firstX = static_cast<int32_t>(std::ceil(west * POSTS)), lastX = static_cast<int32_t>(std::floor(east * POSTS));
		const auto firstY = static_cast<int32_t>(std::ceil(south * POSTS)), lastY = static_cast<int32_t>(std::floor(north * POSTS));
		for (int32_t y = firstY; y <= lastY; ++y)
		{
			TerrainHeightBlock *block = nullptr;
			for (int32_t x = firstX; x <= lastX; ++x)
			{
				const auto [px, py] = local.ToLocal(y / POSTS, x / POSTS);
				const double depth = local.GetDepth(px, py);
				if (depth <= ON_THE_OUTLINE)
					continue;				// A whole tile's border is its neighbor's as well
				double weight = 1.0;
				if (depth < fill.blendMeters)
				{
					const double t = depth / fill.blendMeters;
					weight = t * t * (3.0 - 2.0 * t);
				}
				const int32_t blockX = FloorDiv(x, BLOCK), blockY = FloorDiv(y, BLOCK);
				if (!block || block->x != blockX)
				{
					block = &blocks[{ blockY, blockX }];
					block->x = blockX;
					block->y = blockY;
				}
				int32_t &add = block->add[y - blockY * BLOCK][x - blockX * BLOCK];
				int32_t &cover = block->cover[y - blockY * BLOCK][x - blockX * BLOCK];
				double raised = add;
				if (fill.mode == TerrainFill::Mode::Raise)
				{
					raised += fill.meters * 1000.0 * weight;
				}
				else
				{
					const double kept = (1.0 - static_cast<double>(cover) / TERRAIN_EDIT_FULL_COVER) * (1.0 - weight);
					cover = static_cast<int32_t>(std::lround((1.0 - kept) * TERRAIN_EDIT_FULL_COVER));
					raised = raised * (1.0 - weight) + fill.meters * 1000.0 * weight;
				}
				add = static_cast<int32_t>(std::lround(std::clamp(raised, -static_cast<double>(MAX_ADD), static_cast<double>(MAX_ADD))));
			}
		}

		heights.clear();
		for (auto &[place, block] : blocks)
		{
			if (!IsBlockEmpty(block))
				heights.push_back(block);
		}
		return TerrainFillResult::Done;
	}

	TerrainHeightsSummary SummarizeTerrainHeights(const TerrainHeights &heights)
	{
		TerrainHeightsSummary summary;
		for (const TerrainHeightBlock &block : heights)
		{
			for (int row = 0; row < BLOCK; ++row)
			{
				for (int column = 0; column < BLOCK; ++column)
				{
					const int32_t cover = block.cover[row][column];
					const double add = block.add[row][column] / 1000.0;
					if (cover == 0 && add == 0.0)
						continue;
					++summary.posts;
					if (cover == 0)
					{
						summary.lowestRaise = summary.raises ? std::min(summary.lowestRaise, add) : add;
						summary.highestRaise = summary.raises ? std::max(summary.highestRaise, add) : add;
						summary.raises = true;
					}
					else if (cover >= TERRAIN_EDIT_FULL_COVER)
					{
						summary.lowestLevel = summary.levels ? std::min(summary.lowestLevel, add) : add;
						summary.highestLevel = summary.levels ? std::max(summary.highestLevel, add) : add;
						summary.levels = true;
					}
				}
			}
		}
		return summary;
	}

	std::string CheckTerrainHeights(const TerrainHeights &heights)
	{
		const auto name = [](const TerrainHeightBlock &block) { return "block " + std::to_string(block.x) + ", " + std::to_string(block.y); };
		std::unordered_set<uint64_t> seen;
		for (const TerrainHeightBlock &block : heights)
		{
			if (!IsTerrainBlockOnGlobe(block.x, block.y))
				return name(block) + " isn't on the globe";
			if (!seen.insert(BlockKey(block.x, block.y)).second)
				return name(block) + " is there twice";
			for (int row = 0; row < BLOCK; ++row)
			{
				for (int column = 0; column < BLOCK; ++column)
				{
					if (block.cover[row][column] < 0 || block.cover[row][column] > TERRAIN_EDIT_FULL_COVER)
						return name(block) + " has a cover of " + std::to_string(block.cover[row][column]) + " (0 to " + std::to_string(TERRAIN_EDIT_FULL_COVER) + ")";
					if (block.add[row][column] < -MAX_ADD || block.add[row][column] > MAX_ADD)
						return name(block) + " has a height of " + std::to_string(block.add[row][column]) + " mm, which is out of range";
				}
			}
		}
		return {};
	}

	// -------------------------------------------------------

	void AddTerrainBorderShore(const DsfFile &tile, TerrainShore &shore)
	{
		std::unordered_set<Place, PlaceHash> added;
		for (const DsfTerrainPatch &patch : tile.terrainPatches)
		{
			if (patch.planes < 3 || patch.definition >= tile.terrainDefinitions.size() || !IsDsfWaterTerrain(tile.terrainDefinitions[patch.definition]))
				continue;
			for (uint32_t i = 0; i < patch.GetPointCount(); ++i)
			{
				const double longitude = patch.GetPoint(i)[0], latitude = patch.GetPoint(i)[1];
				const bool onEdge = longitude <= tile.west + BORDER_TOLERANCE || longitude >= tile.east - BORDER_TOLERANCE ||
									latitude <= tile.south + BORDER_TOLERANCE || latitude >= tile.north - BORDER_TOLERANCE;
				if (onEdge && added.insert({ longitude, latitude }).second)
					shore.emplace_back(latitude, longitude);
			}
		}
	}

	TerrainHeightsReport ApplyTerrainHeights(DsfFile &tile, const TerrainHeightStack &heights, const TerrainShore &neighborShore)
	{
		TerrainHeightsReport report;
		double west, south, east, north;
		if (!heights.GetBounds(west, south, east, north))
			return report;
		const auto reaches = [&](const double longitude, const double latitude)
		{
			return longitude > west && longitude < east && latitude > south && latitude < north;
		};

		std::unordered_set<Place, PlaceHash> shore;
		for (const DsfTerrainPatch &patch : tile.terrainPatches)
		{
			if (patch.planes < 3 || patch.definition >= tile.terrainDefinitions.size() || !IsDsfWaterTerrain(tile.terrainDefinitions[patch.definition]))
				continue;
			for (uint32_t i = 0; i < patch.GetPointCount(); ++i)
			{
				const double *point = patch.GetPoint(i);
				if (reaches(point[0], point[1]))
					shore.insert({ point[0], point[1] });
			}
		}
		const NearbyPlaces shoreNextDoor(neighborShore);

		// The raster first, on a copy: corners that take their height from it need it as it was
		const auto elevation = std::ranges::find(tile.rasters, std::string_view("elevation"), &DsfRaster::name);
		const bool hasElevation = elevation != tile.rasters.end() && elevation->width > 0 && elevation->height > 0 &&
								  elevation->values.size() >= static_cast<size_t>(elevation->width) * elevation->height && tile.east > tile.west && tile.north > tile.south;
		DsfRaster edited;
		if (hasElevation)
		{
			edited = *elevation;
			const bool posts = edited.IsPostCentric() && edited.width > 1 && edited.height > 1;
			const auto place = [posts](const uint32_t cell, const uint32_t cells, const double low, const double high)
			{
				return posts ? low + (high - low) * cell / (cells - 1) : low + (high - low) * (cell + 0.5) / cells;
			};
			for (uint32_t row = 0; row < edited.height; ++row)
			{
				const double latitude = place(row, edited.height, tile.south, tile.north);
				if (latitude <= south || latitude >= north)
					continue;
				for (uint32_t column = 0; column < edited.width; ++column)
				{
					const double longitude = place(column, edited.width, tile.west, tile.east);
					if (longitude <= west || longitude >= east)
						continue;
					const TerrainHeightChange change = heights.At(longitude, latitude);
					if (change.IsNone())
						continue;
					float &value = edited.values[static_cast<size_t>(row) * edited.width + column];
					const auto height = static_cast<float>(std::clamp(change.Apply(value), -TERRAIN_EDIT_MAX_METERS, TERRAIN_EDIT_MAX_METERS));
					report.posts += height != value ? 1 : 0;
					value = height;
				}
			}
		}

		// A changed post of the raster reaches to the posts around it
		const double cellEast = hasElevation ? (tile.east - tile.west) / std::max(1u, edited.width - 1) : 0.0;
		const double cellNorth = hasElevation ? (tile.north - tile.south) / std::max(1u, edited.height - 1) : 0.0;
		std::unordered_set<Place, PlaceHash> moved, kept;
		for (DsfTerrainPatch &patch : tile.terrainPatches)
		{
			if (patch.planes < 3)
				continue;
			const bool water = patch.definition < tile.terrainDefinitions.size() && IsDsfWaterTerrain(tile.terrainDefinitions[patch.definition]);
			for (uint32_t i = 0; i < patch.GetPointCount(); ++i)
			{
				double *point = patch.points.data() + static_cast<size_t>(i) * patch.planes;
				const double longitude = point[0], latitude = point[1];
				if (longitude < west - cellEast || longitude > east + cellEast || latitude < south - cellNorth || latitude > north + cellNorth)
					continue;
				const bool fromRaster = point[2] <= DSF_ELEVATION_FROM_RASTER + 0.5;
				if (fromRaster && !hasElevation)
					continue;				// No height to start from
				const double height = fromRaster ? elevation->Sample(longitude, latitude, tile.west, tile.south, tile.east, tile.north) : point[2];
				TerrainHeightChange change = reaches(longitude, latitude) ? heights.At(longitude, latitude) : TerrainHeightChange{};
				if (!change.IsNone() && (water || shore.contains({ longitude, latitude }) || shoreNextDoor.Contains(longitude, latitude)))
				{
					if (!water)
						kept.insert({ longitude, latitude });
					change = TerrainHeightChange{};
				}
				const double target = std::clamp(change.Apply(height), -TERRAIN_EDIT_MAX_METERS, TERRAIN_EDIT_MAX_METERS);
				if (change.IsNone() || target == height)
				{
					if (fromRaster && edited.Sample(longitude, latitude, tile.west, tile.south, tile.east, tile.north) != height)
						point[2] = height;
					continue;
				}
				point[2] = target;

				// A normal of its own turns with the slope the edit adds; 0, 0 stands for the raster's slope, which has followed
				if (patch.planes >= 5 && (point[3] != 0.0 || point[4] != 0.0))
				{
					const double up = std::sqrt(std::max(1e-6, 1.0 - point[3] * point[3] - point[4] * point[4]));
					const double reach = 0.5 / POSTS;
					const double metersNorth = METERS_PER_DEGREE * 2.0 * reach;
					const double metersEast = metersNorth * std::max(0.01, std::cos(latitude * std::numbers::pi / 180.0));
					const auto slope = [height](const TerrainHeightChange &from, const TerrainHeightChange &to, const double meters)
					{
						return ((to.keep - from.keep) * height + (to.add - from.add)) / meters;
					};
					const double slopeEast = -point[3] / up * change.keep + slope(heights.At(longitude - reach, latitude), heights.At(longitude + reach, latitude), metersEast);
					const double slopeNorth = -point[4] / up * change.keep + slope(heights.At(longitude, latitude - reach), heights.At(longitude, latitude + reach), metersNorth);
					const double length = std::sqrt(slopeEast * slopeEast + slopeNorth * slopeNorth + 1.0);
					point[3] = -slopeEast / length;
					point[4] = -slopeNorth / length;
				}
				if (moved.insert({ longitude, latitude }).second)
				{
					report.lowestChange = moved.size() == 1 ? target - height : std::min(report.lowestChange, target - height);
					report.highestChange = moved.size() == 1 ? target - height : std::max(report.highestChange, target - height);
				}
			}
		}
		report.corners = moved.size();
		report.shoreCorners = kept.size();
		if (report.posts > 0)
		{
			FitRasterSteps(edited);
			*elevation = std::move(edited);
		}
		return report;
	}

	// -------------------------------------------------------

	void SetTerrainProject(DsfFile &tile, const std::string_view project)
	{
		if (GetTerrainProject(tile) != project)
			tile.properties.emplace_back(TERRAIN_PROJECT_PROPERTY, project);
	}

	std::string_view GetTerrainProject(const DsfFile &tile)
	{
		for (auto it = tile.properties.rbegin(); it != tile.properties.rend(); ++it)
		{
			if (it->first == TERRAIN_PROJECT_PROPERTY)
				return it->second;
		}
		return {};
	}

	bool HasTerrainOfProject(const DsfFile &tile, const std::string_view project)
	{
		return !project.empty() && std::ranges::any_of(tile.properties, [project](const std::pair<std::string, std::string> &property)
		{
			return property.first == TERRAIN_PROJECT_PROPERTY && property.second == project;
		});
	}

	bool IsInTerrainRing(const TerrainRing &ring, const double latitude, const double longitude)
	{
		bool inside = false;
		for (size_t i = 0, j = ring.size() - 1; ring.size() >= 3 && i < ring.size(); j = i++)
		{
			const auto &[aLat, aLon] = ring[j];
			const auto &[bLat, bLon] = ring[i];
			if ((aLat > latitude) != (bLat > latitude) && longitude < (bLon - aLon) * (latitude - aLat) / (bLat - aLat) + aLon)
				inside = !inside;
		}
		return inside;
	}

	double GetTerrainRingArea(const TerrainRing &ring)
	{
		if (ring.size() < 3)
			return 0.0;
		const LocalRing local(ring);
		double twice = 0.0;
		for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++)
			twice += local.points[j].first * local.points[i].second - local.points[i].first * local.points[j].second;
		return std::abs(twice) / 2.0;
	}

	bool IsTerrainRingCrossed(const TerrainRing &ring)
	{
		const size_t count = ring.size();
		const auto side = [&ring](const size_t a, const size_t b, const size_t p)
		{
			const double cross = (ring[b].second - ring[a].second) * (ring[p].first - ring[a].first) - (ring[b].first - ring[a].first) * (ring[p].second - ring[a].second);
			return cross > 0.0 ? 1 : cross < 0.0 ? -1 : 0;
		};
		const auto between = [&ring](const size_t a, const size_t b, const size_t p)
		{
			return ring[p].first >= std::min(ring[a].first, ring[b].first) && ring[p].first <= std::max(ring[a].first, ring[b].first) &&
				   ring[p].second >= std::min(ring[a].second, ring[b].second) && ring[p].second <= std::max(ring[a].second, ring[b].second);
		};
		for (size_t i = 0; i < count; ++i)
		{
			const size_t iNext = (i + 1) % count;
			for (size_t j = i + 1; j < count; ++j)
			{
				const size_t jNext = (j + 1) % count;
				if (j == iNext || jNext == i)
				{
					// Neighbors share a point: they overlap only when one turns straight back along the other
					const size_t shared = j == iNext ? j : i, before = j == iNext ? i : j, after = j == iNext ? jNext : iNext;
					if (count > 2 && side(before, shared, after) == 0 && (between(before, shared, after) || between(shared, after, before)))
						return true;
					continue;
				}
				const int a = side(i, iNext, j), b = side(i, iNext, jNext), c = side(j, jNext, i), d = side(j, jNext, iNext);
				if (a * b < 0 && c * d < 0)
					return true;
				if ((a == 0 && between(i, iNext, j)) || (b == 0 && between(i, iNext, jNext)) || (c == 0 && between(j, jNext, i)) || (d == 0 && between(j, jNext, iNext)))
					return true;
			}
		}
		return false;
	}
}

// -------------------------------------------------------
