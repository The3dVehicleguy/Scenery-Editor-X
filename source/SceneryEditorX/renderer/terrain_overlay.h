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
 * terrain_overlay.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/*
	 * The terrain overlay (Renderer::SetTerrainOverlay, terrain_overlay.slang): contours, the triangles' edges and colors
	 * for elevation, slope, land class, water depth and height changes, drawn over the finished picture. This header holds
	 * what the pass, the panel's legend and the unit tests share, standard library only. The shader repeats the constants,
	 * ramps and formulas below; EnvironmentTests (tag [terrain-overlay]) compares the two.
	 *
	 * The overlay draws a mesh made for it, not the scene's terrain parts, so its heights are exact and its colors depend
	 * on neither the exposure nor the time of day. The mesh is a plain Mesh of Vertex_PosTexNorTan in scene coordinates
	 * (meters from the datum, x east, y up, z south), three vertices of its own per triangle, one layer of ground:
	 *
	 *   pos    the corner in the scene
	 *   tex.x  height change by the edit layers in meters, edited minus original
	 *   tex.y  water depth in meters, 0 or more at all three corners of a water triangle, negative at those of a land one
	 *   nor    the triangle's own normal, unit length and facing up, the same at its three corners
	 *   tan.x  land class color (PackColor), the same at its three corners; negative for a triangle without one
	 *   tan.y  0, 1 and 2 at the three corners, from which the wireframe finds the edges
	 *   tan.z  0
	 *
	 * Fills are blended in a fixed order, each over the ones before: elevation, slope, land classes, water depth, changes;
	 * then the contours and the wireframe. Elevation, slope and contours leave water alone, water depth leaves land alone.
	 */

	/** @brief What the terrain overlay shows and how; nothing is drawn until one of the switches is on. */
	struct TerrainOverlaySettings
	{
		bool contours = false;
		bool wireframe = false;
		bool elevation = false;
		bool slope = false;
		bool landClasses = false;
		bool waterDepth = false;
		bool changes = false;				// What the edit layers raise and lower
		float contourFeet = 10.0f;			// Height between contours; no contours are drawn at 0 or less
		int contourIndexEvery = 5;			// Every how many contours one is drawn thicker (an index contour); 0 or less: none
		float elevationLowFeet = 0.0f;		// Above mean sea level: the first color of the elevation ramp
		float elevationHighFeet = 1000.0f;	// and its last one
		float slopeHighDegrees = 30.0f;		// Slope of the last color of its ramp, whose first is level ground
		float waterDeepFeet = 100.0f;		// Depth of the last color of its ramp, whose first is the surface
		float changeFeet = 10.0f;			// Change, up or down, of the last colors of the change ramp
		float opacity = 0.6f;				// Of the colors, 0 - 1; contours and wireframe have their own
		double datumElevationM = 0.0;		// Elevation above mean sea level of the scene's y = 0, meters
		bool inCaptures = false;			// Drawn before a frame capture reads the picture, so it is in the file

		/** @brief True when something is switched on. */
		[[nodiscard]] bool IsAny() const { return contours || wireframe || elevation || slope || landClasses || waterDepth || changes; }

		bool operator==(const TerrainOverlaySettings &) const = default;
	};

	/** @brief A color as shown on screen (sRGB), each channel 0 - 1. */
	struct TerrainOverlayColor
	{
		float r = 0.0f;
		float g = 0.0f;
		float b = 0.0f;

		bool operator==(const TerrainOverlayColor &) const = default;
	};

	// Bits of the first shader constant, one per switch
	inline constexpr uint32_t TERRAIN_OVERLAY_CONTOURS = 1;
	inline constexpr uint32_t TERRAIN_OVERLAY_WIREFRAME = 2;
	inline constexpr uint32_t TERRAIN_OVERLAY_ELEVATION = 4;
	inline constexpr uint32_t TERRAIN_OVERLAY_SLOPE = 8;
	inline constexpr uint32_t TERRAIN_OVERLAY_LAND_CLASSES = 16;
	inline constexpr uint32_t TERRAIN_OVERLAY_WATER_DEPTH = 32;
	inline constexpr uint32_t TERRAIN_OVERLAY_CHANGES = 64;

	inline constexpr float TERRAIN_OVERLAY_METERS_PER_FOOT = 0.3048f;

	/** @brief Mean earth radius in meters: the scene's plane leaves sea level by distance squared / (2 x radius). */
	inline constexpr float TERRAIN_OVERLAY_EARTH_RADIUS = 6371008.8f;

	/** @brief Changes up to this many meters (0.4 in) are left uncolored: no more than the rounding of a tile's heights. */
	inline constexpr float TERRAIN_OVERLAY_LEAST_CHANGE = 0.01f;

	// Lines, in pixels: half the width of their core, the band of the other brightness around it, and how close together
	// they may get. Lines closer than FADE_GONE aren't drawn, from FADE_FULL on they are at full strength: a slope seen
	// from far away stays readable instead of filling up.
	inline constexpr float TERRAIN_OVERLAY_CONTOUR_HALF_WIDTH = 0.75f;
	inline constexpr float TERRAIN_OVERLAY_INDEX_HALF_WIDTH = 1.5f;
	inline constexpr float TERRAIN_OVERLAY_WIRE_HALF_WIDTH = 0.4f;
	inline constexpr float TERRAIN_OVERLAY_LINE_EDGE = 1.0f;
	inline constexpr float TERRAIN_OVERLAY_FADE_GONE = 4.0f;
	inline constexpr float TERRAIN_OVERLAY_FADE_FULL = 10.0f;

	// Ground this level (rise over run) carries no contour: a leveled field lying exactly at a contour's height would be
	// covered by it. Contours come in between 1 ft in 5,000 and 1 ft in 2,500.
	inline constexpr float TERRAIN_OVERLAY_LEVEL_GONE = 0.0002f;
	inline constexpr float TERRAIN_OVERLAY_LEVEL_FULL = 0.0004f;

	inline constexpr float TERRAIN_OVERLAY_CONTOUR_OPACITY = 0.9f;
	inline constexpr float TERRAIN_OVERLAY_CONTOUR_EDGE_OPACITY = 0.4f;
	inline constexpr float TERRAIN_OVERLAY_WIRE_OPACITY = 0.8f;
	inline constexpr float TERRAIN_OVERLAY_WIRE_EDGE_OPACITY = 0.35f;

	// How far behind the scene's own surface the overlay's ground may lie and still be drawn over it. The pavement and
	// roads drawn on terrain lie an inch or two above it and are drawn up to 0.05 % of their distance nearer; what stands
	// on the ground hides it. BASE and SHARE are along the line of sight; CLEARANCE is a height above the ground, which a
	// flat line of sight stretches. Waves lift the drawn water farther than pavement (WATER_CLEARANCE). Ground seen from
	// below keeps the BACK pair, enough for rounding only, or the far side of a ridge would show through its crest.
	inline constexpr float TERRAIN_OVERLAY_BASE_FEET = 1.0f;
	inline constexpr float TERRAIN_OVERLAY_DISTANCE_SHARE = 0.001f;
	inline constexpr float TERRAIN_OVERLAY_CLEARANCE_FEET = 0.25f;
	inline constexpr float TERRAIN_OVERLAY_WATER_CLEARANCE_FEET = 6.0f;
	inline constexpr float TERRAIN_OVERLAY_LEAST_FACING = 0.01f;
	inline constexpr float TERRAIN_OVERLAY_BACK_FEET = 0.1f;
	inline constexpr float TERRAIN_OVERLAY_BACK_DISTANCE_SHARE = 0.0002f;

	/** @brief The colors of contours and wireframe: a core, and an edge that keeps it readable where the ground is as bright. */
	inline constexpr TerrainOverlayColor TERRAIN_OVERLAY_CONTOUR_COLOR{ 0.13f, 0.08f, 0.04f };
	inline constexpr TerrainOverlayColor TERRAIN_OVERLAY_CONTOUR_EDGE_COLOR{ 1.0f, 0.98f, 0.92f };
	inline constexpr TerrainOverlayColor TERRAIN_OVERLAY_WIRE_COLOR{ 0.8f, 0.95f, 1.0f };
	inline constexpr TerrainOverlayColor TERRAIN_OVERLAY_WIRE_EDGE_COLOR{ 0.03f, 0.08f, 0.13f };

	// Color ramps: stops at equal steps from 0 to 1, blended as shown on screen. Each gets steadily lighter or darker
	// from one stop to the next (the slope's from its middle on), so its order reads without telling its hues apart.
	inline constexpr std::array<TerrainOverlayColor, 6> TERRAIN_OVERLAY_ELEVATION_RAMP{ {
		{ 0.06f, 0.20f, 0.30f },	// Lowest: deep blue-green
		{ 0.10f, 0.40f, 0.35f },
		{ 0.38f, 0.56f, 0.26f },
		{ 0.80f, 0.68f, 0.30f },
		{ 0.93f, 0.78f, 0.64f },
		{ 0.99f, 0.97f, 0.95f },	// Highest: near white
	} };
	inline constexpr std::array<TerrainOverlayColor, 3> TERRAIN_OVERLAY_SLOPE_RAMP{ {
		{ 0.16f, 0.70f, 0.55f },	// Level: a light green on the blue side, which no kind of color vision takes for the dark red
		{ 0.98f, 0.87f, 0.27f },
		{ 0.60f, 0.04f, 0.10f },	// Steepest
	} };
	inline constexpr std::array<TerrainOverlayColor, 3> TERRAIN_OVERLAY_WATER_RAMP{ {
		{ 0.76f, 0.92f, 0.97f },	// Shallow
		{ 0.29f, 0.61f, 0.85f },
		{ 0.03f, 0.16f, 0.40f },	// Deep
	} };

	// Lowered and raised ground each run from a light color for the smallest change to a dark one. They don't meet in a
	// shared gray, so a small change shows its direction as well.
	inline constexpr std::array<TerrainOverlayColor, 3> TERRAIN_OVERLAY_LOWERED_RAMP{ {
		{ 0.70f, 0.86f, 0.98f },
		{ 0.27f, 0.58f, 0.87f },
		{ 0.03f, 0.22f, 0.53f },
	} };
	inline constexpr std::array<TerrainOverlayColor, 3> TERRAIN_OVERLAY_RAISED_RAMP{ {
		{ 1.00f, 0.86f, 0.62f },
		{ 0.95f, 0.55f, 0.13f },
		{ 0.58f, 0.22f, 0.01f },
	} };

	/**
	 * @brief A ramp's color.
	 * @param ramp Its stops, two or more at equal steps from 0 to 1.
	 * @param value Where to read it; values outside 0 - 1 (and no number at all) get the nearest end's color (the first).
	 * @return The color between the two stops around value.
	 */
	[[nodiscard]] constexpr TerrainOverlayColor GetRampColor(const std::span<const TerrainOverlayColor> ramp, const float value)
	{
		const float place = (value > 0.0f ? std::min(value, 1.0f) : 0.0f) * static_cast<float>(ramp.size() - 1);
		const size_t first = std::min(static_cast<size_t>(place), ramp.size() - 2);
		const float share = place - static_cast<float>(first);
		const TerrainOverlayColor &from = ramp[first];
		const TerrainOverlayColor &to = ramp[first + 1];
		const float rest = 1.0f - share;
		return { from.r * rest + to.r * share, from.g * rest + to.g * share, from.b * rest + to.b * share };
	}

	/** @brief The elevation fill's color, 0 at TerrainOverlaySettings::elevationLowFeet, 1 at elevationHighFeet. */
	[[nodiscard]] constexpr TerrainOverlayColor GetElevationColor(const float value) { return GetRampColor(TERRAIN_OVERLAY_ELEVATION_RAMP, value); }

	/** @brief The slope fill's color, 0 on level ground, 1 at TerrainOverlaySettings::slopeHighDegrees. */
	[[nodiscard]] constexpr TerrainOverlayColor GetSlopeColor(const float value) { return GetRampColor(TERRAIN_OVERLAY_SLOPE_RAMP, value); }

	/** @brief The water depth fill's color, 0 at the surface, 1 at TerrainOverlaySettings::waterDeepFeet. */
	[[nodiscard]] constexpr TerrainOverlayColor GetWaterDepthColor(const float value) { return GetRampColor(TERRAIN_OVERLAY_WATER_RAMP, value); }

	/**
	 * @brief The change fill's color.
	 * @param value 0 lowered by TerrainOverlaySettings::changeFeet, 0.5 unchanged, 1 raised by it.
	 * @return Blue below 0.5, orange from there on. Ground that hasn't changed isn't colored: a legend leaves a gap there.
	 */
	[[nodiscard]] constexpr TerrainOverlayColor GetChangeColor(const float value)
	{
		return value < 0.5f ? GetRampColor(TERRAIN_OVERLAY_LOWERED_RAMP, 1.0f - 2.0f * value) : GetRampColor(TERRAIN_OVERLAY_RAISED_RAMP, 2.0f * value - 1.0f);
	}

	/** @brief A land class color as the one number a vertex's tan.x holds: red x 65536 + green x 256 + blue, exact in a float. */
	[[nodiscard]] constexpr float PackColor(const uint8_t r, const uint8_t g, const uint8_t b)
	{
		return static_cast<float>((static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b));
	}

	/** @brief The color PackColor() made a number of. */
	[[nodiscard]] constexpr TerrainOverlayColor UnpackColor(const float packed)
	{
		const uint32_t bits = packed > 0.0f ? static_cast<uint32_t>(std::min(packed, 16777215.0f)) : 0u;
		return { static_cast<float>(bits >> 16) / 255.0f, static_cast<float>((bits >> 8) & 255u) / 255.0f, static_cast<float>(bits & 255u) / 255.0f };
	}

	/**
	 * @brief What the pass hands the shader, as the 12 floats of its push constants:
	 *   [0] TERRAIN_OVERLAY_* switches   [1] feet between contours   [2] index contour every, 0 none    [3] opacity
	 *   [4] contour phase, feet          [5] elevation low, feet     [6] 1 / elevation range, 1 / feet  [7] 1 / slope high, 1 / degrees
	 *   [8] 1 / water deep, 1 / meters   [9] 1 / change, 1 / meters  [10], [11] 0
	 *
	 * The shader counts elevation from the datum, whose own would cost a float its fine steps at a high airport. [5] is
	 * above the datum too. [4] is how far the datum lies above an index contour: a contour runs where height above the
	 * datum + phase is a multiple of [1], and an index contour where it is one of [1] x [2].
	 */
	using TerrainOverlayConstants = std::array<float, 12>;

	/**
	 * @brief The shader constants for some settings. Values that can't be drawn with are replaced: a range that is empty or
	 * upside down becomes a step at its low end, and contours without a height between them are switched off.
	 * @param settings The settings.
	 * @return The constants, every one a finite number; [0] is 0 when there is nothing to draw.
	 */
	[[nodiscard]] inline TerrainOverlayConstants MakeTerrainOverlayConstants(const TerrainOverlaySettings &settings)
	{
		const auto within = [](const float value, const float low, const float high, const float otherwise)
		{
			return std::isfinite(value) ? std::clamp(value, low, high) : otherwise;
		};
		constexpr float leastFeet = 0.01f;		// The narrowest range of a ramp
		constexpr float mostFeet = 100000.0f;	// Beyond any terrain
		const float contourFeet = within(settings.contourFeet, 0.0f, mostFeet, 0.0f);
		const bool contours = settings.contours && contourFeet >= leastFeet;
		const int indexEvery = std::clamp(settings.contourIndexEvery, 0, 1000);
		const double datumFeet = std::isfinite(settings.datumElevationM) ? settings.datumElevationM / 0.3048 : 0.0;
		const float lowFeet = within(settings.elevationLowFeet, -mostFeet, mostFeet, 0.0f);
		const float highFeet = within(settings.elevationHighFeet, -mostFeet, mostFeet, lowFeet);

		uint32_t switches = contours ? TERRAIN_OVERLAY_CONTOURS : 0u;
		switches |= settings.wireframe ? TERRAIN_OVERLAY_WIREFRAME : 0u;
		switches |= settings.elevation ? TERRAIN_OVERLAY_ELEVATION : 0u;
		switches |= settings.slope ? TERRAIN_OVERLAY_SLOPE : 0u;
		switches |= settings.landClasses ? TERRAIN_OVERLAY_LAND_CLASSES : 0u;
		switches |= settings.waterDepth ? TERRAIN_OVERLAY_WATER_DEPTH : 0u;
		switches |= settings.changes ? TERRAIN_OVERLAY_CHANGES : 0u;

		TerrainOverlayConstants constants{};
		constants[0] = static_cast<float>(switches);
		constants[3] = within(settings.opacity, 0.0f, 1.0f, 0.0f);
		constants[5] = static_cast<float>(lowFeet - datumFeet);
		constants[6] = 1.0f / std::max(highFeet - lowFeet, leastFeet);
		constants[7] = 1.0f / within(settings.slopeHighDegrees, 0.1f, 90.0f, 90.0f);
		constants[8] = 1.0f / (within(settings.waterDeepFeet, leastFeet, mostFeet, mostFeet) * TERRAIN_OVERLAY_METERS_PER_FOOT);
		constants[9] = 1.0f / (within(settings.changeFeet, leastFeet, mostFeet, mostFeet) * TERRAIN_OVERLAY_METERS_PER_FOOT);
		if (contours)
		{
			const double period = static_cast<double>(contourFeet) * std::max(indexEvery, 1);
			constants[1] = contourFeet;
			constants[2] = static_cast<float>(indexEvery);
			constants[4] = static_cast<float>(datumFeet - period * std::floor(datumFeet / period));
		}
		return constants;
	}

	/** @brief How strongly a pixel shows a line's core and the edge around it, 0 - 1 each before their opacity. */
	struct TerrainOverlayLine
	{
		float core = 0.0f;
		float edge = 0.0f;
	};

	/**
	 * @brief A line as wide on screen near and far, softened over a pixel (terrain_overlay.slang, line_strength).
	 * @param distancePixels From the line's middle.
	 * @param halfWidth Half the width of its core in pixels.
	 * @param spacingPixels To the next line, or across the triangle whose edge it is: too close and it fades away.
	 */
	[[nodiscard]] constexpr TerrainOverlayLine GetTerrainOverlayLine(const float distancePixels, const float halfWidth, const float spacingPixels)
	{
		const float strength = std::clamp((spacingPixels - TERRAIN_OVERLAY_FADE_GONE) / (TERRAIN_OVERLAY_FADE_FULL - TERRAIN_OVERLAY_FADE_GONE), 0.0f, 1.0f);
		return {
			std::clamp(halfWidth + 0.5f - distancePixels, 0.0f, 1.0f) * strength,
			std::clamp(halfWidth + TERRAIN_OVERLAY_LINE_EDGE + 0.5f - distancePixels, 0.0f, 1.0f) * strength };
	}

	/**
	 * @brief The contour a pixel of land shows (terrain_overlay.slang, contour_strength).
	 * @param constants MakeTerrainOverlayConstants() with contours switched on.
	 * @param heightFeet The ground's height there above the datum, the earth's curve included.
	 * @param feetPerPixel How much that height changes from one pixel to the next.
	 * @param slope The ground's rise over run against sea level.
	 */
	[[nodiscard]] inline TerrainOverlayLine GetTerrainOverlayContour(const TerrainOverlayConstants &constants, const float heightFeet, const float feetPerPixel, const float slope)
	{
		const float interval = constants[1];
		const float every = constants[2];
		const float level = (heightFeet + constants[4]) / interval;
		const float nearest = std::round(level);
		const float perPixel = std::max(feetPerPixel, 1.0e-6f);
		const bool index = every > 0.0f && std::abs(nearest / every - std::round(nearest / every)) * every < 0.5f;
		TerrainOverlayLine line = GetTerrainOverlayLine(std::abs(level - nearest) * interval / perPixel,
			index ? TERRAIN_OVERLAY_INDEX_HALF_WIDTH : TERRAIN_OVERLAY_CONTOUR_HALF_WIDTH, interval * (index ? every : 1.0f) / perPixel);
		const float sloping = std::clamp((slope - TERRAIN_OVERLAY_LEVEL_GONE) / (TERRAIN_OVERLAY_LEVEL_FULL - TERRAIN_OVERLAY_LEVEL_GONE), 0.0f, 1.0f);
		line.core *= sloping;
		line.edge *= sloping;
		return line;
	}

	/**
	 * @brief How far behind the scene's surface, along the line of sight, the overlay is still drawn over it
	 * (terrain_overlay.slang, allowance).
	 * @param distance From the camera to the overlay's ground, meters.
	 * @param facing Cosine between the ground's normal and the direction to the camera; 0 or less when seen from below.
	 * @param water The ground is water and so is what the scene shows there.
	 * @return Meters.
	 */
	[[nodiscard]] constexpr float GetTerrainOverlayAllowance(const float distance, const float facing, const bool water)
	{
		if (facing <= 0.0f)
			return TERRAIN_OVERLAY_BACK_FEET * TERRAIN_OVERLAY_METERS_PER_FOOT + TERRAIN_OVERLAY_BACK_DISTANCE_SHARE * distance;
		const float clearance = (water ? TERRAIN_OVERLAY_WATER_CLEARANCE_FEET : TERRAIN_OVERLAY_CLEARANCE_FEET) / std::max(facing, TERRAIN_OVERLAY_LEAST_FACING);
		return (TERRAIN_OVERLAY_BASE_FEET + clearance) * TERRAIN_OVERLAY_METERS_PER_FOOT + TERRAIN_OVERLAY_DISTANCE_SHARE * distance;
	}
}

// -------------------------------------------------------
