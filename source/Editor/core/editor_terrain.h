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
 * editor_terrain.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include "viewport_view.h"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <SceneryEditorX/project/scenery_project.h>
#include <SceneryEditorX/renderer/terrain_overlay.h>
#include <SceneryEditorX/scene/view_framing.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;
}

namespace SceneryEditorX::EditorTerrain
{
	/**
	 * Editing X-Plane's terrain (issue 146): the open project's edit areas and their layers of edits, which the TERRAIN
	 * panel lists and the viewport outlines. Every change is one undo step on the project; what it does to the ground is
	 * given to the scene (SceneTerrain::SetEdits) on the next Tick, and everything standing on the ground follows.
	 *
	 * An area's outline is drawn and reshaped in the viewport. While that goes on, left clicks on the image go there before
	 * any tool, as for a sign being placed (SignPlacement); the camera keeps its buttons.
	 *
	 * An area remembers which tile its edits were made on, from its first edit on. When X-Plane draws another one there (an
	 * update, another scenery pack), the edits are applied to it all the same and the panel says so.
	 */

	/** @brief What the viewport shows of the terrain. */
	struct View
	{
		TerrainOverlaySettings overlay;		// What is colored and drawn over the ground
		bool outlines = true;				// The edit areas' outlines
		bool original = false;				// The terrain without the edits (before / after)
		bool changesOfLayer = false;		// overlay.changes: only what the selected layer does
		bool fitElevation = true;			// The elevation colors span what is loaded
	};

	/** @brief The ground under the cursor. */
	struct Readout
	{
		double latitude = 0.0;
		double longitude = 0.0;
		double elevation = 0.0;				// Meters above sea level
		double slope = 0.0;					// Rise over run
		bool water = false;
		double depth = 0.0;					// Of water, meters
		std::string landClass;				// The tile's terrain definition; empty over water
		std::string tile;					// "+42-072"
		std::string pack;					// The scenery pack it is in
	};

	/** @brief How the tile under an area differs from the one its edits were made on. */
	struct TileChange
	{
		enum class Kind : uint8_t
		{
			Updated,						// The same scenery pack has another tile now
			OtherPack,						// Another scenery pack's tile is drawn there
			Missing							// No scenery pack has the tile
		};

		Kind kind = Kind::Updated;
		std::string tile;					// "+42-072"
		std::string was;					// Scenery packs
		std::string now;
	};

	/** @brief What the pointer does in the viewport. */
	enum class Mode : uint8_t
	{
		None,
		Draw,								// Clicks add the corners of a new area
		Reshape								// The selected area's corners are dragged, added and removed
	};

	/* @brief Every frame after the airport's and the project's own: gives the project's edits to the scene. */
	void Tick(EditorContext *context);

	/** @brief EditorProjects, before it puts a project into the scene: its terrain is loaded with its edits right away. */
	void OnProjectLoading();

	/** @brief EditorProjects, once a project's things are out of the scene: the terrain goes back to X-Plane's. */
	void OnProjectUnloaded();

	void Shutdown();

	/**
	 * @brief Reads the command line (a capture aid): --terrain-overlay <names> switches overlays on, "contours,slope". The
	 * names are outlines, contours, wireframe, elevation, slope, water, changes, classes and before; those switched on this
	 * way are in --capture-png's picture as well, but for the outlines, which are drawn over the image.
	 */
	void Init();

	View &GetView();

	/** @brief The open project's edit areas (empty without a project). */
	[[nodiscard]] const std::vector<ProjectFile::TerrainEditArea> &GetAreas();

	/** @brief The area and the layer the panel and the tools work on; null when there is none. */
	[[nodiscard]] const ProjectFile::TerrainEditArea *GetSelectedArea();
	[[nodiscard]] const ProjectFile::TerrainLayer *GetSelectedLayer();
	void SelectArea(const std::string &areaId);
	void SelectLayer(const std::string &areaId, const std::string &layerId);

	// Edits, one undo step each. False (with a line in the log) when nothing was done.

	/** @brief Adds an area with one empty layer and selects both. @param error Why none was added, for the user. */
	bool AddArea(XPlane::TerrainRing ring, std::string name = {}, std::string *error = nullptr);

	/** @brief Adds a square area around a place. @param feet Length of its sides. */
	bool AddSquareArea(double latitude, double longitude, double feet, std::string *error = nullptr);

	/** @brief Adds an area that is the whole 1 x 1 degree tile a place is in. */
	bool AddTileArea(double latitude, double longitude, std::string *error = nullptr);

	bool RemoveArea(const std::string &areaId);
	bool RenameArea(const std::string &areaId, const std::string &name);
	bool SetAreaRing(const std::string &areaId, XPlane::TerrainRing ring);

	/** @brief Takes the tile X-Plane draws now as the one the area's edits belong to (GetTileChanges). */
	bool AcceptTiles(const std::string &areaId);

	/** @brief Adds an empty layer above the selected one (at the top without) and selects it. */
	bool AddLayer(const std::string &areaId);
	bool RemoveLayer(const std::string &areaId, const std::string &layerId);
	bool RenameLayer(const std::string &areaId, const std::string &layerId, const std::string &name);
	bool SetLayerHidden(const std::string &areaId, const std::string &layerId, bool hidden);
	bool SetLayerLocked(const std::string &areaId, const std::string &layerId, bool locked);

	/** @brief Moves a layer to another place in its area's list. @param to Counted from the bottom, 0. */
	bool MoveLayer(const std::string &areaId, const std::string &layerId, size_t to);

	/** @brief Raises, lowers or levels the ground of the whole area in a layer. @param error Why nothing was changed. */
	bool FillLayer(const std::string &areaId, const std::string &layerId, const XPlane::TerrainFill &fill, std::string *error = nullptr);

	/** @brief Takes a layer's edits out again. */
	bool ClearLayer(const std::string &areaId, const std::string &layerId);

	// The scene

	/** @brief The edits of all the project's shown layers, also while the terrain is shown without them. Never null. */
	[[nodiscard]] std::shared_ptr<const XPlane::TerrainHeightStack> GetShownHeights();

	/** @brief Whether an area is in the terrain shown; not when it is too far from the place the scene is at, or no tile was found. */
	[[nodiscard]] bool IsShown(const ProjectFile::TerrainEditArea &area);

	/** @brief What became of the tiles an area's edits were made on; empty while nothing did. */
	[[nodiscard]] const std::vector<TileChange> &GetTileChanges(const std::string &areaId);

	/** @brief The tiles an area is on, "+42-072 (Global Scenery)": those its edits were made on, or while it has none, those shown. */
	[[nodiscard]] std::vector<std::string> GetTileNames(const ProjectFile::TerrainEditArea &area);

	/** @brief Reads the terrain again from its files. */
	void Reload();

	/** @brief The ground under the cursor, as the viewport saw it this frame; nothing off the terrain. */
	[[nodiscard]] const std::optional<Readout> &GetReadout();

	/** @brief Tells the viewport that something shows the readout this frame. It is worked out only then. */
	void RequestReadout();

	/** @brief The place the middle of the viewport looks at. */
	bool GetViewCenter(double &latitude, double &longitude);

	/** @brief Moves the viewport's camera to see an area. */
	void FrameArea(const std::string &areaId);

	/** @brief What F frames: the area being worked on in the viewport (Mode). False when there is none. */
	bool GetFrameBox(ViewFraming::Box &box);

	// The viewport

	[[nodiscard]] Mode GetMode();

	/** @brief Whether an area can be drawn: the viewport shows a place, which a new project has none of. */
	[[nodiscard]] bool CanDraw();

	/** @brief Starts drawing a new area. */
	void StartDrawing();

	/** @brief Starts reshaping the selected area. */
	void StartReshaping();

	/** @brief Whether left clicks on the image go here. */
	[[nodiscard]] inline bool IsArmed() { return GetMode() != Mode::None; }

	/** @brief Whether a corner is being dragged. */
	[[nodiscard]] bool IsDragging();

	/** @brief The viewport's input, before any tool. @return True when it takes the mouse this frame. */
	bool HandleViewport(EditorContext *context, const ViewportView &view, bool imageHovered);

	/** @brief Draws the outlines, the corners being worked on and the readout over the image. */
	void DrawViewport(const ViewportView &view, bool imageHovered);

	/** @brief Enter closes the outline, Backspace takes its last corner back. @return True when a key was taken. */
	bool HandleShortcuts();

	/** @brief Del: removes the corner under the cursor or last touched. */
	bool DeleteCorner();

	/** @brief A quick right click: closes the outline, or ends reshaping. */
	void OnRightClick();

	/** @brief Esc: takes a drag back, else stops drawing or reshaping. */
	void Cancel();

	/** @brief The viewport's help line while armed. */
	[[nodiscard]] std::string GetHint();
}

// -------------------------------------------------------
