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
 * project_panel.h
 * -------------------------------------------------------
 * Created: 19/10/2026
 * -------------------------------------------------------
 */
#pragma once
#include <string>
#include <Editor/core/editor_context.h>
#include <SceneryEditorX/project/scenery_project.h>
#include <SceneryEditorX/renderer/ui/editor_panel.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/**
	 * @class ProjectPanel
	 * @brief "PROJECT" panel: the open .edX / .sex project. Its header (name, author, target X-Plane version, pack),
	 * datum, airports (pick the one the airport editor shows), the scene hierarchy, the libraries it uses, its sign
	 * kits (imported, linked where they are or copied into the project), the library.txt it authors (library
	 * projects) and what validation found.
	 */
	class ProjectPanel : public UI::EditorPanel
	{
	public:
		explicit ProjectPanel(EditorContext *context);

		void OnUIRender(bool &isOpen) override;

		/* @brief --project-float <width>: the panel floats this wide, the window's height, centred (captures). */
		static void RequestFloat(float width);

		/* @brief Shows the panel, in front, with its SIGN KITS section open and scrolled into view (SIGN EDITOR). */
		static void RequestShowSignKits();

		/* @brief True once after RequestShowSignKits: the editor opens the panel and brings it to the front. */
		[[nodiscard]] static bool ConsumeShowRequest();

	private:
		void ApplyFloatRequest();
		void DrawToolbar();
		void DrawInfo(ProjectFile::SceneryProject &project);
		void DrawAirports(ProjectFile::SceneryProject &project);
		void DrawHierarchy(ProjectFile::SceneryProject &project);
		void DrawItem(ProjectFile::SceneryItem &item);
		void DrawLibraries(ProjectFile::SceneryProject &project);
		void DrawSignKits(const ProjectFile::SceneryProject &project);
		void DrawSignKitModals();			// Import sign kit... and the question before removing a kit in use
		void DrawLibraryExports(ProjectFile::SceneryProject &project);
		void DrawValidation();

		EditorContext *m_Context = nullptr;
		std::string m_SelectedItem;
		std::string m_PendingRemove;				// Removed after the tree is drawn (it holds references into the hierarchy)
		ImGuiTextFilter m_ExportFilter;
		ImVec2 m_FloatViewport = ImVec2(0.0f, 0.0f);	// The main window's size --project-float last placed it for
		int m_FloatFrames = 0;
	};
}

// -------------------------------------------------------
