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
 * traffic_panel.h
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#pragma once
#include <array>
#include <Editor/core/editor_context.h>
#include <SceneryEditorX/renderer/ui/editor_panel.h>
#include <SceneryEditorX/renderer/ui/source/imgui/imgui.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/**
	 * @class TrafficPanel
	 * @brief "TRAFFIC" panel (issue #145): tests the open airport's setup for X-Plane 12's AI aircraft and ground trucks.
	 * What the traffic checks found, by kind (a click shows it in the viewport), a taxi route between a ramp start and
	 * a runway end, the traffic flow some weather picks, and what the viewport's traffic overlay draws.
	 */
	class TrafficPanel : public UI::EditorPanel
	{
	public:
		explicit TrafficPanel(EditorContext *context);

		void OnUIRender(bool &isOpen) override;

	private:
		void DrawOverlayOptions();
		void DrawProblems();
		void DrawRouteTest();
		void DrawFlow();

		EditorContext *m_Context = nullptr;
		bool m_Warnings = true;				// List warnings too
		bool m_Wide = false;				// Drawn in two columns
		std::array<float, 5> m_OptionWidths{};	// The overlay switches' widths, last frame's
		int m_ShownProblem = -1;			// The picked problem the list last scrolled to
		ImGuiTextFilter m_ProblemFilter;
		ImGuiTextFilter m_RampFilter;
	};
}

// -------------------------------------------------------
