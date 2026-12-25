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
 * terrain_overlay_view.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "editor_terrain.h"
#include <string>
#include <vector>
#include <SceneryEditorX/xplane/xp_terrain_mesh.h>

// -------------------------------------------------------

namespace SceneryEditorX::TerrainOverlayView
{
	/**
	 * What the viewport colors and draws over the ground (Renderer::SetTerrainOverlay): makes the mesh the renderer wants
	 * from the terrain shown, again when that changed, and knows what the colors stand for. EditorTerrain::Tick runs it.
	 */

	/** @brief A land class of the terrain shown. */
	struct LandClass
	{
		std::string definition;				// The tile's terrain definition ("lib/g10/terrain10/apt.ter")
		TerrainOverlayColor color;
		double squareMeters = 0.0;
	};

	/**
	 * @brief Gives the renderer the overlay some settings ask for, or none.
	 * @param layer The selected layer, for View::changesOfLayer.
	 */
	void Update(const EditorTerrain::View &view, const ProjectFile::TerrainLayer *layer);

	void Shutdown();

	/** @brief The land classes of the terrain shown while they are colored, the largest first. */
	[[nodiscard]] const std::vector<LandClass> &GetLandClasses();

	/** @brief The elevations the elevation colors run between, feet above sea level. */
	void GetElevationRange(float &lowFeet, float &highFeet);

	/** @brief The change, up or down in feet, the last change colors stand for: the largest one shown, rounded up. */
	[[nodiscard]] float GetChangeRange();

	/** @brief The color a land class gets, the same everywhere. */
	[[nodiscard]] TerrainOverlayColor GetLandClassColor(const std::string &definition);

	/** @brief The water's depth at a point of a water part, meters. @param triangle The part's triangle the point is on (TerrainHit::triangle). */
	[[nodiscard]] double GetWaterDepth(const XPlane::TerrainMeshPart &part, uint32_t triangle, double x, double z);
}

// -------------------------------------------------------
