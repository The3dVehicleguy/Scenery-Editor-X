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
 * xp_light_info.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_lights.h"
#include <string>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * What the Lighting Editor shows about lights (issue #110): lights.txt as a browsable library, and the shapes its
	 * debug overlay draws for a resolved light. Standard library only (unit tested).
	 */

	/* @brief One lights.txt light as the library lists it. */
	struct LightSummary
	{
		std::string name;
		std::string group;					// Text before the first '_' ("airplane", "inset", "taxi"...), "other" without one
		std::vector<std::string> params;	// LIGHT_PARAM_DEF names, empty for named lights
		bool billboard = false;				// Draws a sprite
		bool spill = false;					// Lights its surroundings
		bool photometric = false;			// X-Plane 12 candela intensities
		bool directional = false;			// A beam (direction) or a spot spill
		bool flashing = false;				// FREQ, or a strobe / rabbit / wig-wag processor
		bool dataref = false;				// BILLBOARD_SW / SPILL_SW: driven by a dataref
		bool hasCell = false;				// A sprite cell from the lights texture
		float cell[4] = { 0.0f, 0.0f, 1.0f, 1.0f };	// First billboard's s0 t0 s1 t1 (lower-left origin)
	};

	/* @brief Every light of a catalog, sorted by group, then name (LIGHT_PARAM lights resolved with DefaultLightArgs()). */
	std::vector<LightSummary> SummarizeCatalog(const LightCatalog &catalog);

	/* @brief The group a light name falls in (its prefix before the first '_', "other" without one). */
	std::string GetLightGroup(const std::string &name);

	/* @brief The debug shapes of a resolved light, in object space (directions unit length). */
	struct LightShapes
	{
		bool hasReach = false;					// It casts spill
		float reach = 0.0f;						// Meters the farthest spill reaches
		float reachHalfAngleDeg = 180.0f;		// 180: a sphere; less: a spot cone
		float reachDirection[3] = { 0.0f, 0.0f, 1.0f };
		float falloff = 0.0f;					// Half the reach: where the spill is 4 times as bright as at its edge
		bool hasBeam = false;					// A directional billboard
		float beamDirection[3] = { 0.0f, 0.0f, 1.0f };
		float beamHalfAngleDeg = 0.0f;			// Where the sprite fades out
	};

	/**
	 * @brief The shapes the overlay draws: the spill reaching farthest (a sphere, or a cone of half angle acos(width) for a
	 * spot), and the first directional billboard's beam (photometric: width is the cosine of its half angle; legacy: it
	 * shows where dot(direction, toCamera) + width > 0, i.e. up to acos(-width / |direction|)).
	 */
	LightShapes ComputeLightShapes(const ResolvedLight &light);

}

// -------------------------------------------------------
