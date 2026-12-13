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
 * light_tiles.h
 * -------------------------------------------------------
 * Created: 13/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/*
	 * Tiled lights (plan Phase 14, TASK-087 to 089; XP12: light_transform, light_tile): the CPU half, standard library
	 * only and unit tested.
	 *
	 * The light table (Renderer::UpdateLights) holds the sun in slot 0, then every light the light pass must loop over for
	 * every pixel (shadowed, volumetric, area and directional lights: "global" lights), then the lights the tiles take
	 * (point and spot lights with a range and no shadows: airport spill lights), nearest the camera first. Two compute
	 * passes (light_tile.slang) then build one storage buffer of uints:
	 *
	 *   [0, LIGHT_TILE_HEADER_WORDS)         header: [0] tiled lights in view after the cull pass
	 *   then LIGHT_TILE_MAX_TILED entries     the cull pass's list: LIGHT_TILE_CULL_WORDS uints each, the light's bounding
	 *                                         sphere (x, y, z, radius as float bits) and its index in the light table
	 *   then one LIGHT_TILE_WORDS record      per 16 x 16 pixel tile of the light pass, row by row: [0] the view depth that
	 *                                         splits the tile's two depth slices (float bits), [1] the near slice's end and
	 *                                         the far slice's start in the list (16 bits each), [2] the lights stored, [3]
	 *                                         the lights that reached the tile before the cap, then the list itself, two
	 *                                         16-bit light table indices to a uint
	 *
	 * A tile's list holds the lights reaching only its near slice, then those reaching both, then those reaching only its
	 * far slice, each group in table order (nearest the camera first); the near slice reads the first two groups, the far
	 * slice the last two. A tile keeps LIGHT_TILE_MAX_LIGHTS of them (X-Plane 12's light_tile_list_t holds 512 as well);
	 * the rest are left out, far-only ones first. The light pass (light.slang) then lights each pixel with the global
	 * lights and its own tile slice's list only.
	 */

	/** @brief Pixels on a side of a light tile; one compute group of LIGHT_TILE_SIZE x LIGHT_TILE_SIZE threads each. */
	inline constexpr uint32_t LIGHT_TILE_SIZE = 16;

	/** @brief Lights a tile keeps for its two depth slices together. */
	inline constexpr uint32_t LIGHT_TILE_MAX_LIGHTS = 512;

	/** @brief Tiled lights the passes can take: the light table's size (MAX_ARRAY_SIZE, render_data.h). */
	inline constexpr uint32_t LIGHT_TILE_MAX_TILED = 16384;

	/** @brief uints before the cull list. */
	inline constexpr uint32_t LIGHT_TILE_HEADER_WORDS = 16;

	/** @brief uints per light in the cull list: sphere x, y, z, radius, light table index, three unused. */
	inline constexpr uint32_t LIGHT_TILE_CULL_WORDS = 8;

	/** @brief uints at the start of a tile's record: split depth, slice ranges, lights stored, lights before the cap. */
	inline constexpr uint32_t LIGHT_TILE_RECORD_HEADER = 4;

	/** @brief uints per tile record: its header and LIGHT_TILE_MAX_LIGHTS 16-bit indices. */
	inline constexpr uint32_t LIGHT_TILE_WORDS = LIGHT_TILE_RECORD_HEADER + LIGHT_TILE_MAX_LIGHTS / 2;

	/** @brief uint at which the first tile record starts. */
	inline constexpr uint32_t LIGHT_TILE_RECORDS_OFFSET = LIGHT_TILE_HEADER_WORDS + LIGHT_TILE_MAX_TILED * LIGHT_TILE_CULL_WORDS;

	static_assert(LIGHT_TILE_MAX_TILED <= 65536, "tile lists hold 16-bit light table indices");
	static_assert(LIGHT_TILE_MAX_TILED % (32 * LIGHT_TILE_SIZE * LIGHT_TILE_SIZE) == 0, "each tile thread owns whole words of the light masks");
	static_assert(LIGHT_TILE_MAX_LIGHTS % 2 == 0, "two indices to a uint");

	/** @brief The tiles covering a light pass of a given size. */
	struct LightTileGrid
	{
		uint32_t tilesX = 0;
		uint32_t tilesY = 0;

		/** @brief Tiles in all. */
		[[nodiscard]] uint32_t TileCount() const { return tilesX * tilesY; }

		/** @brief uints the buffer needs for this grid: header, cull list and every tile record. */
		[[nodiscard]] uint64_t BufferWords() const
		{
			return static_cast<uint64_t>(LIGHT_TILE_RECORDS_OFFSET) + static_cast<uint64_t>(TileCount()) * LIGHT_TILE_WORDS;
		}

		/** @brief The tile holding a pixel of the light pass. */
		[[nodiscard]] uint32_t TileOf(const uint32_t x, const uint32_t y) const
		{
			return (y / LIGHT_TILE_SIZE) * tilesX + x / LIGHT_TILE_SIZE;
		}
	};

	/**
	 * @brief The tiles covering a light pass of width x height pixels (partial tiles at the right and bottom edges count).
	 * @param width The light pass's width in pixels.
	 * @param height The light pass's height in pixels.
	 * @return The grid; empty for an empty pass.
	 */
	[[nodiscard]] inline LightTileGrid GetLightTileGrid(const uint32_t width, const uint32_t height)
	{
		LightTileGrid grid;
		grid.tilesX = (width + LIGHT_TILE_SIZE - 1) / LIGHT_TILE_SIZE;
		grid.tilesY = (height + LIGHT_TILE_SIZE - 1) / LIGHT_TILE_SIZE;
		return grid;
	}

	/** @brief What decides whether a light goes through the tiles (the renderer's Light component, reduced). */
	struct LightTileCandidate
	{
		bool point = false;					// LightType::Point
		bool spot = false;					// LightType::Spot
		bool shadows = false;				// LightFlags::Shadows
		bool screenSpaceShadows = false;	// LightFlags::ShadowsScreenSpace
		bool volumetric = false;			// LightFlags::Volumetric
		float range = 0.0f;					// meters; the light reaches no farther (light.slang's attenuation window)
	};

	/**
	 * @brief Whether a light can go through the tiles: a point or spot light with a range, no shadows and no volumetrics.
	 * The others (the sun, area lights, shadowed or volumetric lights) are looped over for every pixel.
	 * @param light The light.
	 * @return True for a tiled light.
	 */
	[[nodiscard]] inline bool IsTiledLight(const LightTileCandidate &light)
	{
		return (light.point || light.spot) && !light.shadows && !light.screenSpaceShadows && !light.volumetric &&
			std::isfinite(light.range) && light.range > 0.0f;
	}

	/** @brief A light's bounding sphere in world space. */
	struct LightTileSphere
	{
		float center[3] = { 0.0f, 0.0f, 0.0f };
		float radius = 0.0f;
	};

	/**
	 * @brief The sphere bounding everything a light can reach. A point light reaches a ball of its range; a spot light a
	 * spherical sector of its range and its outer half angle (light.slang: cos(angle) is the cone's edge), whose smallest
	 * bounding sphere passes through its apex and the rim of its cap below 45 degrees, and is the rim's circle from 45 to
	 * 90 degrees. light_tile.slang (light_tile_bounds) computes the same.
	 * @param position The light's position.
	 * @param direction The direction a spot light shines in (unit length; ignored for a point light).
	 * @param range How far the light reaches (meters).
	 * @param angle A spot light's outer half angle (radians).
	 * @param spot True for a spot light.
	 * @return The bounding sphere.
	 */
	[[nodiscard]] inline LightTileSphere GetLightTileBounds(const float position[3], const float direction[3], const float range, const float angle, const bool spot)
	{
		LightTileSphere sphere;
		std::copy_n(position, 3, sphere.center);
		sphere.radius = range;
		if (!spot || !(angle < std::numbers::pi_v<float> * 0.5f))
			return sphere;

		float offset = 0.0f;
		if (angle >= std::numbers::pi_v<float> * 0.25f)
		{
			offset = range * std::cos(angle);
			sphere.radius = range * std::sin(angle);
		}
		else
		{
			offset = range / (2.0f * std::cos(angle));
			sphere.radius = offset;
		}
		for (int i = 0; i < 3; ++i)
			sphere.center[i] = position[i] + direction[i] * offset;
		return sphere;
	}

	/** @brief Where a tile's two depth slices read its list. */
	struct LightTileRanges
	{
		uint32_t nearEnd = 0;	// the near slice reads [0, nearEnd)
		uint32_t farBegin = 0;	// the far slice reads [farBegin, stored)
		uint32_t stored = 0;	// lights kept
	};

	/**
	 * @brief A tile's slice ranges once its lights are written near-only, both, far-only and capped at LIGHT_TILE_MAX_LIGHTS.
	 * @param nearOnly Lights reaching only the near slice.
	 * @param both Lights reaching both slices.
	 * @param farOnly Lights reaching only the far slice.
	 * @return The ranges.
	 */
	[[nodiscard]] inline LightTileRanges GetLightTileRanges(const uint32_t nearOnly, const uint32_t both, const uint32_t farOnly)
	{
		LightTileRanges ranges;
		ranges.nearEnd = std::min(nearOnly + both, LIGHT_TILE_MAX_LIGHTS);
		ranges.farBegin = std::min(nearOnly, LIGHT_TILE_MAX_LIGHTS);
		ranges.stored = std::min(nearOnly + both + farOnly, LIGHT_TILE_MAX_LIGHTS);
		return ranges;
	}
}

// -------------------------------------------------------
