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
 * terrain_panel.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <Editor/core/editor_context.h>
#include <SceneryEditorX/project/scenery_project.h>
#include <SceneryEditorX/renderer/ui/editor_panel.h>
#include <SceneryEditorX/renderer/ui/source/imgui/imgui.h>
#include <SceneryEditorX/xplane/xp_terrain_edit.h>
#include <map>
#include <string>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/**
	 * @class TerrainPanel
	 * @brief "TERRAIN" panel (issue #146): the project's edit areas of X-Plane's terrain and their layers, changes to the
	 * ground of an area, what the viewport shows of the terrain, and the ground under the cursor.
	 */
	class TerrainPanel : public UI::EditorPanel
	{
	public:
		explicit TerrainPanel(EditorContext *context);

		void OnUIRender(bool &isOpen) override;

	private:
		void DrawNewArea();
		void DrawArea();
		void DrawTileChanges(const ProjectFile::TerrainEditArea &area);
		void DrawLayers(const ProjectFile::TerrainEditArea &area);
		void DrawGround(const ProjectFile::TerrainEditArea &area);
		void DrawExport();
		void DrawView();
		void DrawReadout();

		EditorContext *m_Context = nullptr;

		// New area around a place
		double m_Latitude = 0.0;
		double m_Longitude = 0.0;
		float m_SizeFeet = 5280.0f;
		std::string m_AreaError;

		// Names being typed: given to the project once they are done, as one undo step
		std::string m_NameOf;				// The area or layer
		std::string m_Name;
		bool m_FocusName = false;

		// What each layer does, by id: read from all its posts, so only when the project's terrain has changed
		std::map<std::string, XPlane::TerrainHeightsSummary> m_Summaries;
		uint64_t m_SummariesRevision = ~0ull;

		// Changes to the ground
		bool m_Level = false;
		float m_RaiseFeet = 10.0f;
		float m_LevelFeet = 0.0f;
		float m_BlendFeet = 200.0f;
		std::string m_Error;
		std::string m_ErrorOf;				// The layer it was about

		// The mesh pack
		std::string m_PackName;
		std::string m_PackOf;				// Uuid of the project it is for
		std::string m_PackError;
	};
}

// -------------------------------------------------------
