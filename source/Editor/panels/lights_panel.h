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
 * lights_panel.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <Editor/core/editor_context.h>
#include <string>
#include <SceneryEditorX/renderer/ui/editor_panel.h>
#include <SceneryEditorX/xplane/xp_light_edit.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/**
	 * @class LightsPanel
	 * @brief "LIGHTS" (Lighting Editor workspace): the open object's lights in file order (kind, name, position, how many
	 * LOD copies, animation group), picked here or in the viewport; delete, duplicate, add a custom light; with the
	 * Custom light state, the object's datarefs to set by hand.
	 */
	class LightsPanel : public UI::EditorPanel
	{
	public:
		explicit LightsPanel(EditorContext *context);

		void OnUIRender(bool &isOpen) override;

	private:
		EditorContext *m_Context = nullptr;
		int m_ScrollTo = -1;		// The selection made in the viewport, scrolled into view once
		int m_LastSelected = -1;
	};

	/**
	 * @class LightPropertiesPanel
	 * @brief "LIGHT PROPERTIES" (Lighting Editor workspace): the selected light's command, name, position and arguments
	 * (labelled with lights.txt's parameter names), and what it resolved to.
	 */
	class LightPropertiesPanel : public UI::EditorPanel
	{
	public:
		explicit LightPropertiesPanel(EditorContext *context);

		void OnUIRender(bool &isOpen) override;

	private:
		void DrawLight(int index);
		/* @brief A lights.txt name for a named / parameterized light (switching between the two as the definition needs). */
		void DrawNamePicker(int index, const XPlane::EditableLight &light);
		/* @brief The arguments: colors, directions, cone widths and candela intensities as such, the rest as numbers. */
		void DrawArguments(int index, const XPlane::EditableLight &light);
		void DrawResolved(int index);

		EditorContext *m_Context = nullptr;
		std::string m_NameFilter;
	};
}

// -------------------------------------------------------
