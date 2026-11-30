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
 * lights_panel.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "lights_panel.h"
#include <Editor/core/editor_commands.h>
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_ui.h>
#include <Editor/core/editor_xplane.h>
#include <Editor/core/lighting_editor.h>
#include <Editor/core/lighting_stage.h>
#include <cmath>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/source/imgui/misc/cpp/imgui_stdlib.h>
#include <SceneryEditorX/xplane/xp_light_info.h>
#include <SceneryEditorX/xplane/xp_scene.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	namespace
	{
		const char *KindName(const XPlane::Obj8Light::Kind kind)
		{
			switch (kind)
			{
				case XPlane::Obj8Light::Kind::Named:		return "LIGHT_NAMED";
				case XPlane::Obj8Light::Kind::Param:		return "LIGHT_PARAM";
				case XPlane::Obj8Light::Kind::Custom:		return "LIGHT_CUSTOM";
				case XPlane::Obj8Light::Kind::SpillCustom:	return "LIGHT_SPILL_CUSTOM";
				case XPlane::Obj8Light::Kind::Legacy:		return "LIGHTS";
			}
			return "";
		}

		std::string DisplayName(const XPlane::EditableLight &light)
		{
			if (!light.name.empty())
				return light.name;
			switch (light.kind)
			{
				case XPlane::Obj8Light::Kind::Custom:		return Tr("Custom light");
				case XPlane::Obj8Light::Kind::SpillCustom:	return Tr("Custom spill");
				case XPlane::Obj8Light::Kind::Legacy:		return Tr("Legacy light");
				default:									return "?";
			}
		}

		/* @brief Where a new custom light goes: half a meter above the selected light, else on top of the object. */
		void NewLightPosition(float out[3])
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
				out[0] = 0.5f * (min[0] + max[0]);
				out[1] = max[1];
				out[2] = 0.5f * (min[2] + max[2]);
			}
		}

		bool NoDocument(EditorContext *context)
		{
			if (!LightingEditor::IsActive())
			{
				EditorUI::EmptyState("Lights are edited in the Lighting Editor (Plugins > Lighting Editor)");
				EditorCommands::MenuItem("lighting.editor", context);
				return true;
			}
			if (!LightingEditor::GetDocument())
			{
				EditorUI::EmptyState("Open an object: drag one from the X-PLANE LIBRARY onto the viewport, or open an .obj file");
				EditorCommands::MenuItem("lighting.open", context);
				return true;
			}
			return false;
		}
	}

	// LIGHTS -------------------------------------------------

	LightsPanel::LightsPanel(EditorContext *context) : m_Context(context)
	{
	}

	void LightsPanel::OnUIRender(bool &isOpen)
	{
		if (EditorUI::BeginPanel("LIGHTS###Lights", &isOpen) && !NoDocument(m_Context))
		{
			const XPlane::LightDocument &document = *LightingEditor::GetDocument();
			const std::string file = LightingEditor::GetFile().filename().string() + (LightingEditor::HasUnsavedChanges() ? " *" : "");
			ImGui::TextUnformatted(EditorUI::IconLabel(SEDX_ICON_LIGHTBULB_O, file).c_str());
			EditorUI::ItemTooltip(LightingEditor::GetFile().string());
			ImGui::SameLine();
			ImGui::TextDisabled("%s", TrF("{} lights", document.lights.size()).c_str());

			// Actions on the selection
			const int selected = LightingEditor::GetSelected();
			const bool editable = selected >= 0 && !document.lights[static_cast<size_t>(selected)].readOnly;
			ImGui::BeginDisabled(!editable);
			if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_CLONE, "Duplicate").c_str()))
				LightingEditor::DuplicateLight(selected);
			ImGui::SameLine();
			if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_TRASH, "Delete").c_str()))
				LightingEditor::DeleteLight(selected);
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_PLUS, "Custom").c_str()))
				ImGui::OpenPopup("##AddCustomLight");
			EditorUI::ItemTooltip("Add a LIGHT_CUSTOM sprite or a LIGHT_SPILL_CUSTOM spill (lights.txt's lights come from the LIGHT LIBRARY)");
			if (ImGui::BeginPopup("##AddCustomLight"))
			{
				float position[3];
				NewLightPosition(position);
				if (ImGui::MenuItem(Tr("Custom sprite (LIGHT_CUSTOM)")))
					LightingEditor::AddCustomLight(XPlane::Obj8Light::Kind::Custom, position);
				if (ImGui::MenuItem(Tr("Custom spill (LIGHT_SPILL_CUSTOM)")))
					LightingEditor::AddCustomLight(XPlane::Obj8Light::Kind::SpillCustom, position);
				ImGui::EndPopup();
			}

			if (selected != m_LastSelected)
			{
				m_ScrollTo = selected;
				m_LastSelected = selected;
			}

			// The lights, in file order
			const bool custom = LightingEditor::GetLightState() == LightingEditor::LightState::Custom;
			const float tableHeight = custom ? ImGui::GetContentRegionAvail().y * 0.55f : 0.0f;
			constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
											  ImGuiTableFlags_SizingStretchProp;
			if (ImGui::BeginTable("##LightsTable", 3, flags, ImVec2(0.0f, tableHeight)))
			{
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableSetupColumn(Tr("Light"), ImGuiTableColumnFlags_WidthStretch, 0.5f);
				ImGui::TableSetupColumn(Tr("Position"), ImGuiTableColumnFlags_WidthStretch, 0.35f);
				ImGui::TableSetupColumn(Tr("LODs"), ImGuiTableColumnFlags_WidthStretch, 0.15f);
				ImGui::TableHeadersRow();
				for (int i = 0; i < static_cast<int>(document.lights.size()); ++i)
				{
					const XPlane::EditableLight &light = document.lights[static_cast<size_t>(i)];
					ImGui::PushID(i);
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					if (light.readOnly)
						ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Palette::TextDisabled);
					const std::string label = DisplayName(light) + (light.node >= 0 ? std::string("  ") + SEDX_ICON_REPEAT : std::string());
					if (ImGui::Selectable(label.c_str(), i == selected, ImGuiSelectableFlags_SpanAllColumns))
						LightingEditor::Select(i);
					if (light.readOnly)
						ImGui::PopStyleColor();
					if (i == m_ScrollTo)
					{
						ImGui::SetScrollHereY(0.5f);
						m_ScrollTo = -1;
					}
					if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
					{
						std::string tip = std::string(KindName(light.kind)) + (light.name.empty() ? std::string() : " " + light.name);
						if (light.node >= 0)
							tip += "\n" + TrF("In animation group {}: it moves with it", light.node);
						if (light.readOnly)
							tip += std::string("\n") + Tr("Legacy LIGHTS entries are read-only");
						ImGui::SetTooltip("%s", tip.c_str());
					}
					if (ImGui::BeginPopupContextItem("##LightMenu"))
					{
						LightingEditor::Select(i);
						ImGui::BeginDisabled(light.readOnly);
						if (ImGui::MenuItem(Tr("Duplicate")))
							LightingEditor::DuplicateLight(i);
						if (ImGui::MenuItem(Tr("Delete"), "Del"))
							LightingEditor::DeleteLight(i);
						ImGui::EndDisabled();
						ImGui::EndPopup();
					}
					ImGui::TableNextColumn();
					ImGui::TextDisabled("%.2f, %.2f, %.2f", light.position[0], light.position[1], light.position[2]);
					ImGui::TableNextColumn();
					if (light.lines.size() > 1)
						ImGui::TextDisabled("%zu", light.lines.size());
					else
						ImGui::TextDisabled("%s", light.lods.empty() || light.lods.front() < 0 ? "-" : std::to_string(light.lods.front()).c_str());
					ImGui::PopID();
				}
				ImGui::EndTable();
			}

			// The Custom light state: the object's datarefs, set on the stage's copy only
			if (custom && EditorUI::SectionHeader("DATAREFS"))
			{
				XPlane::XPlaneObjectComponent *object = LightingStage::GetObjectComponent();
				if (object && object->asset && object->asset->IsReady() && !object->asset->GetData().datarefs.empty())
					EditorXPlane::DrawDatarefTable("##LightingDatarefs", &object->asset->GetData().datarefs, &object->datarefOverrides);
				else
					ImGui::TextDisabled("%s", Tr("The object reads no datarefs"));
			}
		}
		EditorUI::EndPanel();
	}

	// LIGHT PROPERTIES ---------------------------------------

	LightPropertiesPanel::LightPropertiesPanel(EditorContext *context) : m_Context(context)
	{
	}

	void LightPropertiesPanel::OnUIRender(bool &isOpen)
	{
		if (EditorUI::BeginPanel("LIGHT PROPERTIES###LightProperties", &isOpen) && !NoDocument(m_Context))
		{
			const int selected = LightingEditor::GetSelected();
			if (selected < 0)
				EditorUI::EmptyState("Select a light: click its icon in the viewport or its row in LIGHTS");
			else
			{
				DrawLight(selected);
				DrawResolved(selected);
			}
		}
		EditorUI::EndPanel();
	}

	void LightPropertiesPanel::DrawLight(const int index)
	{
		const XPlane::EditableLight light = LightingEditor::GetDocument()->lights[static_cast<size_t>(index)];
		if (!EditorUI::SectionHeader("LIGHT"))
			return;
		ImGui::BeginDisabled(light.readOnly);
		if (EditorUI::BeginPropertyGrid("##LightGrid"))
		{
			EditorUI::PropertyLabel("Command");
			ImGui::TextUnformatted(KindName(light.kind));

			if (light.kind == XPlane::Obj8Light::Kind::Named || light.kind == XPlane::Obj8Light::Kind::Param)
			{
				EditorUI::PropertyLabel("Name");
				ImGui::TextUnformatted(light.name.c_str());
			}

			EditorUI::PropertyLabel(light.node >= 0 ? Text("Position (in its group)") : Text("Position"));
			float position[3] = { light.position[0], light.position[1], light.position[2] };
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::DragFloat3("##Position", position, 0.01f, 0.0f, 0.0f, "%.3f"))
			{
				LightingEditor::Edit("Move light", [index, &position](XPlane::LightDocument &document)
				{
					std::copy_n(position, 3, document.lights[static_cast<size_t>(index)].position);
					return true;
				}, ImGui::GetItemID());
			}
			if (ImGui::IsItemDeactivated())
				LightingEditor::BreakCoalesce();
			EditorUI::ItemTooltip("Meters in the object's space: +X east, +Y up, +Z south");

			// Arguments as written (Task 9 labels them with lights.txt's parameter names)
			for (size_t a = 0; a < light.args.size(); ++a)
			{
				EditorUI::PropertyLabel(std::string("Argument ") + std::to_string(a + 1));
				std::string value = light.args[a];
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::PushID(static_cast<int>(a));
				if (ImGui::InputText("##Arg", &value, ImGuiInputTextFlags_EnterReturnsTrue) && !value.empty())
				{
					LightingEditor::Edit("Edit light", [index, a, value](XPlane::LightDocument &document)
					{
						document.lights[static_cast<size_t>(index)].args[a] = value;
						return true;
					});
				}
				ImGui::PopID();
			}
			EditorUI::EndPropertyGrid();
		}
		ImGui::EndDisabled();
		if (light.readOnly)
			ImGui::TextDisabled("%s", Tr("Legacy LIGHTS entries are read-only"));
	}

	void LightPropertiesPanel::DrawResolved(const int index)
	{
		const XPlane::ResolvedLight *resolved = LightingEditor::GetResolved(index);
		if (!resolved || !EditorUI::SectionHeader("WHAT IT DRAWS"))
			return;
		if (resolved->billboards.empty() && resolved->spills.empty())
		{
			ImGui::TextColored(EditorTheme::Palette::Warning, "%s", Tr("Nothing: the name isn't in lights.txt, or its arguments don't resolve"));
			return;
		}
		const XPlane::LightShapes shapes = XPlane::ComputeLightShapes(*resolved);
		if (EditorUI::BeginPropertyGrid("##ResolvedGrid"))
		{
			EditorUI::PropertyLabel("Sprites");
			ImGui::Text("%zu", resolved->billboards.size());
			EditorUI::PropertyLabel("Spill lights");
			ImGui::Text("%zu", resolved->spills.size());
			if (shapes.hasReach)
			{
				EditorUI::PropertyLabel("Reach");
				ImGui::Text("%.1f m", shapes.reach);
				EditorUI::PropertyLabel("Spill cone");
				if (shapes.reachHalfAngleDeg >= 179.0f)
					ImGui::TextUnformatted(Tr("All around"));
				else
					ImGui::Text("%.0f\xC2\xB0", 2.0f * shapes.reachHalfAngleDeg);
			}
			if (shapes.hasBeam)
			{
				EditorUI::PropertyLabel("Beam");
				ImGui::Text("%.0f\xC2\xB0", 2.0f * shapes.beamHalfAngleDeg);
			}
			float intensity = 0.0f;
			for (const XPlane::LightBillboardSpec &billboard : resolved->billboards)
				intensity = std::max(intensity, billboard.intensity);
			for (const XPlane::LightSpillSpec &spill : resolved->spills)
				intensity = std::max(intensity, spill.intensity);
			if (intensity > 0.0f)
			{
				EditorUI::PropertyLabel("Intensity");
				ImGui::Text("%.0f cd", intensity);
			}
			EditorUI::EndPropertyGrid();
		}
	}
}

// -------------------------------------------------------
