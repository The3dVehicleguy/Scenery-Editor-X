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
#include <SceneryEditorX/renderer/ui/ui_impl.h>
#include <SceneryEditorX/xplane/xp_light_info.h>
#include <SceneryEditorX/xplane/xp_object.h>
#include <SceneryEditorX/xplane/xp_scene.h>
#include <SceneryEditorX/xplane/xp_text.h>
#include <string_view>
#include <vector>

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
				// A row's menu edits the list only after the table is drawn: the rows read the document as it is
				int duplicate = -1;
				int remove = -1;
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
							duplicate = i;
						if (ImGui::MenuItem(Tr("Delete"), "Del"))
							remove = i;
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
				if (duplicate >= 0)
					LightingEditor::DuplicateLight(duplicate);
				if (remove >= 0)
					LightingEditor::DeleteLight(remove);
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
				DrawNamePicker(index, light);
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

			DrawArguments(index, light);
			EditorUI::EndPropertyGrid();
		}
		ImGui::EndDisabled();
		if (light.readOnly)
			ImGui::TextDisabled("%s", Tr("Legacy LIGHTS entries are read-only"));
	}

	namespace
	{
		constexpr float RAD_TO_DEG = 57.29577951308232f;

		/* @brief An argument's number ("150cd" reads 150); 0 when it isn't one. */
		float ArgValue(const std::string &arg)
		{
			std::string_view word = arg;
			if (word.size() > 2 && word.ends_with("cd"))
				word.remove_suffix(2);
			return XPlane::ParseFloat(word);
		}

		/* @brief A number written back the way the argument was ("cd" kept on candela values). */
		std::string ArgText(const float value, const std::string &like)
		{
			const bool candela = like.size() > 2 && like.ends_with("cd");
			return XPlane::FormatLightNumber(value) + (candela ? "cd" : "");
		}

		/* @brief Writes arguments [first, first + count) of a light as one undo step (merged while the widget stays active). */
		void SetArgs(const int index, const size_t first, const float *values, const size_t count, const char *label)
		{
			LightingEditor::Edit(label, [index, first, count, values = std::vector<float>(values, values + count)](XPlane::LightDocument &document)
			{
				std::vector<std::string> &args = document.lights[static_cast<size_t>(index)].args;
				for (size_t i = 0; i < count && first + i < args.size(); ++i)
					args[first + i] = ArgText(values[i], args[first + i]);
				return true;
			}, ImGui::GetItemID());
		}

		void EndEdit()
		{
			if (ImGui::IsItemDeactivated())
				LightingEditor::BreakCoalesce();
		}

		/* @brief Where a parameter name sits in a definition's list (-1 when it doesn't). */
		int Find(const std::vector<std::string> &params, const char *name, const size_t from = 0)
		{
			for (size_t i = from; i < params.size(); ++i)
			{
				if (params[i] == name)
					return static_cast<int>(i);
			}
			return -1;
		}

		/* @brief A WIDTH's meaning in a tooltip: the cone it makes (photometric: cosine of the half angle). */
		std::string ConeText(const float width)
		{
			if (width >= 1.0f)
				return Tr("No cone: seen from every side");
			if (width <= -1.0f)
				return Tr("All around");
			return TrF("A {:.0f} degree cone (photometric lights; older lights use it as a falloff term)", 2.0f * std::acos(width) * RAD_TO_DEG);
		}

		/* @brief Rows for the arguments named by `params` (a lights.txt definition, or the fixed LIGHT_CUSTOM layouts). */
		void DrawNamedArgs(const int index, const XPlane::EditableLight &light, const std::vector<std::string> &params)
		{
			std::vector<bool> drawn(light.args.size(), false);
			const auto numbers = [&light](const size_t first, const size_t count, float *out)
			{
				for (size_t i = 0; i < count; ++i)
					out[i] = first + i < light.args.size() ? ArgValue(light.args[first + i]) : 0.0f;
			};

			// R G B (and A right after them): one color
			if (const int r = Find(params, "R"); r >= 0 && Find(params, "G") == r + 1 && Find(params, "B") == r + 2 && static_cast<size_t>(r + 2) < light.args.size())
			{
				const bool alpha = Find(params, "A") == r + 3 && static_cast<size_t>(r + 3) < light.args.size();
				float color[4];
				numbers(static_cast<size_t>(r), alpha ? 4 : 3, color);
				EditorUI::PropertyLabel(alpha ? Text("Color (R G B A)") : Text("Color (R G B)"));
				ImGui::SetNextItemWidth(-FLT_MIN);
				const ImGuiColorEditFlags flags = ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR;
				if (alpha ? ImGui::ColorEdit4("##Color", color, flags) : ImGui::ColorEdit3("##Color", color, flags))
					SetArgs(index, static_cast<size_t>(r), color, alpha ? 4 : 3, "Light color");
				EndEdit();
				EditorUI::ItemTooltip("The tint; light adds up, so alpha only dims it. Values above 1 brighten");
				for (int i = 0; i < (alpha ? 4 : 3); ++i)
					drawn[static_cast<size_t>(r + i)] = true;
			}

			// DX DY DZ: a direction
			if (const int dx = Find(params, "DX"); dx >= 0 && Find(params, "DY") == dx + 1 && Find(params, "DZ") == dx + 2 && static_cast<size_t>(dx + 2) < light.args.size())
			{
				float direction[3];
				numbers(static_cast<size_t>(dx), 3, direction);
				EditorUI::PropertyLabel("Direction");
				const float button = ImGui::CalcTextSize(Tr("Normalize")).x + ImGui::GetStyle().FramePadding.x * 2.0f;
				ImGui::SetNextItemWidth(-(button + ImGui::GetStyle().ItemSpacing.x));
				if (ImGui::DragFloat3("##Direction", direction, 0.01f, -10.0f, 10.0f, "%.3f"))
					SetArgs(index, static_cast<size_t>(dx), direction, 3, "Light direction");
				EndEdit();
				EditorUI::ItemTooltip("Where it shines (0 0 1 is south, the front of a light). Older lights scale it to sharpen the beam");
				ImGui::SameLine();
				if (ImGui::Button(Tr("Normalize")))
				{
					const float length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
					if (length > 1e-6f)
					{
						for (float &d : direction)
							d /= length;
						LightingEditor::BreakCoalesce();
						SetArgs(index, static_cast<size_t>(dx), direction, 3, "Normalize light direction");
						LightingEditor::BreakCoalesce();
					}
				}
				for (int i = 0; i < 3; ++i)
					drawn[static_cast<size_t>(dx + i)] = true;
			}

			// The rest, one number each, labelled by name
			for (size_t a = 0; a < light.args.size(); ++a)
			{
				if (drawn[a])
					continue;
				const std::string name = a < params.size() ? params[a] : "Argument " + std::to_string(a + 1);
				ImGui::PushID(static_cast<int>(a));
				EditorUI::PropertyLabel(name);
				const std::string &arg = light.args[a];
				float value = ArgValue(arg);
				float numeric = 0.0f;
				const bool isNumber = XPlane::TryParseFloat(arg.size() > 2 && arg.ends_with("cd") ? std::string_view(arg).substr(0, arg.size() - 2) : std::string_view(arg), numeric);
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (!isNumber)
				{
					// A dataref or another word: as text
					std::string text = arg;
					if (ImGui::InputText("##Word", &text, ImGuiInputTextFlags_EnterReturnsTrue) && !text.empty())
					{
						LightingEditor::Edit("Edit light", [index, a, text](XPlane::LightDocument &document)
						{
							document.lights[static_cast<size_t>(index)].args[a] = text;
							return true;
						});
					}
				}
				else
				{
					const bool candela = name == "INTENSITY" || (arg.size() > 2 && arg.ends_with("cd"));
					const char *format = candela ? "%.0f cd" : "%.3f";
					const float speed = candela ? 10.0f : 0.01f;
					if (ImGui::DragFloat("##Value", &value, speed, 0.0f, 0.0f, format))
						SetArgs(index, a, &value, 1, "Edit light");
					EndEdit();
					if (name == "WIDTH" || name == "semi")
						EditorUI::ItemTooltip(ConeText(value));
					else if (candela)
						EditorUI::ItemTooltip("Photometric intensity in candela (X-Plane 12)");
				}
				ImGui::PopID();
			}
		}
	}

	void LightPropertiesPanel::DrawNamePicker(const int index, const XPlane::EditableLight &light)
	{
		const std::shared_ptr<const XPlane::LightCatalog> catalog = LightingEditor::GetCatalog();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (!catalog || !ImGui::BeginCombo("##LightName", light.name.c_str(), ImGuiComboFlags_HeightLarge))
			return;
		if (ImGui::IsWindowAppearing())
		{
			m_NameFilter.clear();
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##NameFilter", Tr("Search lights"), &m_NameFilter);
		const std::string filter = XPlane::ToLower(m_NameFilter);
		for (const XPlane::LightDefinition *definition : catalog->GetDefinitions())
		{
			if (!filter.empty() && XPlane::ToLower(definition->name).find(filter) == std::string::npos)
				continue;
			if (ImGui::Selectable(definition->name.c_str(), definition->name == light.name) && definition->name != light.name)
			{
				// Another definition: LIGHT_PARAM when it takes parameters (theirs by default), LIGHT_NAMED otherwise
				const std::string name = definition->name;
				const bool param = !definition->params.empty();
				const std::vector<std::string> args = param ? XPlane::DefaultLightArgs(*definition) : std::vector<std::string>();
				LightingEditor::Edit("Change light to " + name, [index, name, param, args](XPlane::LightDocument &document)
				{
					XPlane::EditableLight &target = document.lights[static_cast<size_t>(index)];
					target.kind = param ? XPlane::Obj8Light::Kind::Param : XPlane::Obj8Light::Kind::Named;
					target.name = name;
					target.args = args;
					return true;
				});
			}
		}
		ImGui::EndCombo();
	}

	void LightPropertiesPanel::DrawArguments(const int index, const XPlane::EditableLight &light)
	{
		switch (light.kind)
		{
			case XPlane::Obj8Light::Kind::Param:
			{
				const std::shared_ptr<const XPlane::LightCatalog> catalog = LightingEditor::GetCatalog();
				const XPlane::LightDefinition *definition = catalog ? catalog->Find(light.name) : nullptr;
				DrawNamedArgs(index, light, definition ? definition->params : std::vector<std::string>());
				if (definition && definition->params.size() != light.args.size())
					ImGui::TextColored(EditorTheme::Palette::Warning, "%s",
						TrF("lights.txt gives {} parameters, the object {}", definition->params.size(), light.args.size()).c_str());
				break;
			}
			case XPlane::Obj8Light::Kind::Custom:
				// LIGHT_CUSTOM x y z r g b a s s1 t1 s2 t2 dataref: s1..t2 cut the sprite out of the object's own texture
				DrawNamedArgs(index, light, { "R", "G", "B", "A", "SIZE", "s1", "t1", "s2", "t2", "dataref" });
				break;
			case XPlane::Obj8Light::Kind::SpillCustom:
				// LIGHT_SPILL_CUSTOM x y z r g b a size dx dy dz semi dataref
				DrawNamedArgs(index, light, { "R", "G", "B", "A", "SIZE", "DX", "DY", "DZ", "semi", "dataref" });
				break;
			default:
				break;
		}
	}

	void LightPropertiesPanel::DrawResolved(const int index)
	{
		const XPlane::ResolvedLight *resolved = LightingEditor::GetResolved(index);
		if (!resolved || !EditorUI::SectionHeader("WHAT IT DRAWS"))
			return;
		// The first sprite as the lights texture holds it
		for (const XPlane::LightBillboardSpec &billboard : resolved->billboards)
		{
			if (billboard.customTexture)
				continue;
			const Ref<ImageResource> atlas = XPlane::ObjectAsset::GetLightTexture();
			const ImTextureID texture = atlas ? UI::GetTextureID(atlas.Get()) : ImTextureID_Invalid;
			if (texture == ImTextureID_Invalid)
				break;
			const float size = 64.0f * ImGui::GetStyle().FontScaleDpi;
			const ImVec2 start = ImGui::GetCursorScreenPos();
			ImGui::GetWindowDrawList()->AddRectFilled(start, ImVec2(start.x + size, start.y + size), IM_COL32(0, 0, 0, 255), 3.0f);
			ImGui::GetWindowDrawList()->AddImage(texture, start, ImVec2(start.x + size, start.y + size), ImVec2(billboard.uv[0], 1.0f - billboard.uv[3]),
				ImVec2(billboard.uv[2], 1.0f - billboard.uv[1]));
			ImGui::Dummy(ImVec2(size, size));
			EditorUI::ItemTooltip("Its sprite in X-Plane's lights texture (1000_lights_close), before its tint");
			break;
		}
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
				// TRANSLATORS: a light's intensity in candelas
				ImGui::TextUnformatted(TrF("{:.0f} cd", intensity).c_str());
			}
			EditorUI::EndPropertyGrid();
		}
	}
}

// -------------------------------------------------------
