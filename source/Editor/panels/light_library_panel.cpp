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
 * light_library_panel.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "light_library_panel.h"
#include <Editor/core/editor_commands.h>
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_ui.h>
#include <Editor/core/lighting_editor.h>
#include <Editor/core/lighting_overlay.h>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/source/imgui/misc/cpp/imgui_stdlib.h>
#include <SceneryEditorX/renderer/ui/ui_impl.h>
#include <SceneryEditorX/xplane/xp_object.h>
#include <SceneryEditorX/xplane/xp_text.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	namespace
	{
		/* @brief Where a double-clicked light goes: half a meter above the selected light, else the object's center. */
		void DefaultPosition(float out[3])
		{
			out[0] = out[1] = out[2] = 0.0f;
			if (LightingEditor::GetLightWorld(LightingEditor::GetSelected(), out))
			{
				out[1] += 0.5f;
				return;
			}
			float min[3], max[3];
			if (LightingEditor::GetObjectBounds(min, max))
			{
				for (int i = 0; i < 3; ++i)
					out[i] = 0.5f * (min[i] + max[i]);
				out[1] = max[1];
			}
		}

		bool Matches(const XPlane::LightSummary &light, const std::string &filter)
		{
			if (filter.empty())
				return true;
			return XPlane::ToLower(light.name).find(filter) != std::string::npos || XPlane::ToLower(light.group).find(filter) != std::string::npos;
		}
	}

	LightLibraryPanel::LightLibraryPanel(EditorContext *context) : m_Context(context)
	{
	}

	void LightLibraryPanel::OnUIRender(bool &isOpen)
	{
		if (EditorUI::BeginPanel("LIGHT LIBRARY###LightLibrary", &isOpen))
		{
			if (!LightingEditor::IsActive())
			{
				EditorUI::EmptyState("The light library belongs to the Lighting Editor (Plugins > Lighting Editor)");
				EditorCommands::MenuItem("lighting.editor", m_Context);
			}
			else if (const std::shared_ptr<const XPlane::LightCatalog> catalog = LightingEditor::GetCatalog(); !catalog)
			{
				EditorUI::EmptyState("X-Plane's lights.txt wasn't found: set the X-Plane 12 folder (X-Plane menu) to list its lights");
			}
			else
			{
				if (catalog.get() != m_Summarized)
				{
					m_Lights = XPlane::SummarizeCatalog(*catalog);
					m_Summarized = catalog.get();
				}

				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::InputTextWithHint("##LightSearch", Tr("Search lights"), &m_Filter);
				const std::string filter = XPlane::ToLower(m_Filter);
				ImGui::TextDisabled("%s", TrF("{} lights. Drag one onto the object, or double-click to add it", m_Lights.size()).c_str());

				if (ImGui::BeginChild("##LightLibraryList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None))
				{
					size_t i = 0;
					while (i < m_Lights.size())
					{
						const std::string &group = m_Lights[i].group;
						size_t end = i;
						size_t shown = 0;
						while (end < m_Lights.size() && m_Lights[end].group == group)
							shown += Matches(m_Lights[end++], filter) ? 1 : 0;
						if (shown > 0)
						{
							const std::string header = group + " (" + std::to_string(shown) + ")###group_" + group;
							const ImGuiTreeNodeFlags flags = !filter.empty() ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
							if (!filter.empty())
								ImGui::SetNextItemOpen(true, ImGuiCond_Always);
							if (ImGui::TreeNodeEx(header.c_str(), flags | ImGuiTreeNodeFlags_SpanAvailWidth))
							{
								for (size_t k = i; k < end; ++k)
								{
									if (Matches(m_Lights[k], filter))
										DrawRow(m_Lights[k]);
								}
								ImGui::TreePop();
							}
						}
						i = end;
					}
				}
				ImGui::EndChild();
			}
		}
		EditorUI::EndPanel();
	}

	void LightLibraryPanel::DrawRow(const XPlane::LightSummary &light)
	{
		ImGui::PushID(light.name.c_str());
		const float size = ImGui::GetTextLineHeight() * 1.4f;

		// The sprite cell from the lights texture (lower-left origin: flipped for ImGui)
		const Ref<ImageResource> atlas = XPlane::ObjectAsset::GetLightTexture();
		const ImTextureID texture = atlas && light.hasCell ? UI::GetTextureID(atlas.Get()) : ImTextureID_Invalid;
		const ImVec2 start = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddRectFilled(start, ImVec2(start.x + size, start.y + size), IM_COL32(0, 0, 0, 255), 2.0f);
		if (texture != ImTextureID_Invalid)
			ImGui::GetWindowDrawList()->AddImage(texture, start, ImVec2(start.x + size, start.y + size), ImVec2(light.cell[0], 1.0f - light.cell[3]),
				ImVec2(light.cell[2], 1.0f - light.cell[1]));
		ImGui::Dummy(ImVec2(size, size));
		ImGui::SameLine();

		std::string flags;
		if (light.spill)
			flags += SEDX_ICON_SUN_O;
		if (light.directional)
			flags += std::string(" ") + SEDX_ICON_CROSSHAIRS;
		if (light.flashing)
			flags += std::string(" ") + SEDX_ICON_BOLT;
		ImGui::AlignTextToFramePadding();
		const bool clicked = ImGui::Selectable(light.name.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, size));
		if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
		{
			ImGui::SetDragDropPayload(LightingOverlay::LIGHT_PAYLOAD, light.name.c_str(), light.name.size() + 1);
			ImGui::TextUnformatted(EditorUI::IconLabel(SEDX_ICON_LIGHTBULB_O, light.name).c_str());
			ImGui::EndDragDropSource();
		}
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		{
			std::string tip = light.name + "\n";
			tip += light.params.empty() ? "LIGHT_NAMED" : "LIGHT_PARAM";
			if (light.billboard)
				tip += std::string(", ") + Tr("sprite");
			if (light.spill)
				tip += std::string(", ") + Tr("spill (lights its surroundings)");
			if (light.photometric)
				tip += std::string(", ") + Tr("photometric (candela)");
			if (light.directional)
				tip += std::string(", ") + Tr("directional");
			if (light.flashing)
				tip += std::string(", ") + Tr("flashing");
			if (light.dataref)
				tip += std::string(", ") + Tr("dataref driven");
			if (!light.params.empty())
			{
				tip += "\n";
				tip += Tr("Parameters:");
				for (const std::string &param : light.params)
					tip += " " + param;
			}
			ImGui::SetTooltip("%s", tip.c_str());
		}
		if (clicked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && LightingEditor::GetDocument())
		{
			float position[3];
			DefaultPosition(position);
			LightingEditor::AddLight(light.name, position);
		}
		if (!flags.empty())
		{
			ImGui::SameLine();
			ImGui::TextColored(EditorTheme::Palette::TextLabel, "%s", flags.c_str());
		}
		ImGui::PopID();
	}
}

// -------------------------------------------------------
