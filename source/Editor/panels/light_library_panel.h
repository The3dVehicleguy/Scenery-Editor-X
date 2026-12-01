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
 * light_library_panel.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <Editor/core/editor_context.h>
#include <string>
#include <vector>
#include <SceneryEditorX/renderer/ui/editor_panel.h>
#include <SceneryEditorX/xplane/xp_light_info.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/**
	 * @class LightLibraryPanel
	 * @brief "LIGHT LIBRARY" (Lighting Editor workspace): every light of the user's X-Plane lights.txt, grouped by name
	 * prefix and searchable, each with its sprite cell from the lights texture and what it does (sprite, spill,
	 * photometric, directional, flashing, dataref driven). Drag one onto the object in the viewport to add it where it
	 * lands; double-click adds it at the selected light (or the object's center).
	 */
	class LightLibraryPanel : public UI::EditorPanel
	{
	public:
		explicit LightLibraryPanel(EditorContext *context);

		void OnUIRender(bool &isOpen) override;

	private:
		void DrawRow(const XPlane::LightSummary &light);

		EditorContext *m_Context = nullptr;
		std::string m_Filter;
		const void *m_Summarized = nullptr;				// The catalog m_Lights was made from
		std::vector<XPlane::LightSummary> m_Lights;
	};
}

// -------------------------------------------------------
