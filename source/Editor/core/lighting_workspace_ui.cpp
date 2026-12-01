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
 * lighting_workspace_ui.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "lighting_workspace_ui.h"
#include "editor_project.h"
#include "editor_theme.h"
#include "editor_ui.h"
#include "lighting_editor.h"
#include "lighting_overlay.h"
#include "lighting_stage.h"
#include <string>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/source/imgui/misc/cpp/imgui_stdlib.h>

// -------------------------------------------------------

namespace SceneryEditorX::LightingWorkspaceUI
{
	namespace
	{
		constexpr const char *VARIANT_POPUP = "Save as Variant###LightingVariant";
		constexpr const char *LEAVE_POPUP = "Unsaved light edits###LightingLeave";

		struct State
		{
			bool variantRequested = false;
			std::string variantStem;
			bool usePlacement = true;
			std::string variantError;
		};

		State &S()
		{
			static State state;
			return state;
		}

		/* @brief A toolbar button that reads as pressed while `active`. */
		bool ToggleButton(const std::string &label, const bool active, const char *tooltip)
		{
			if (active)
			{
				ImGui::PushStyleColor(ImGuiCol_Button, EditorTheme::Palette::Accent);
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Palette::AccentHovered);
			}
			const bool pressed = ImGui::SmallButton(label.c_str());
			if (active)
				ImGui::PopStyleColor(2);
			EditorUI::ItemTooltip(tooltip);
			return pressed;
		}

		void Gap()
		{
			ImGui::SameLine(0.0f, 10.0f * ImGui::GetStyle().FontScaleDpi);
		}

		std::string VariantDestination()
		{
			if (LightingEditor::CanSaveInPlace())
				return TrF("Next to {}: it shares its textures", LightingEditor::GetFile().filename().string());
			if (EditorProjects::GetDocument())
				return TrF("The project's objects folder ({}), with the textures it uses copied beside it",
					VFS::ToUtf8(EditorProjects::GetProjectFolder() / "objects"));
			return Tr("A folder you choose next, with the textures it uses copied beside it");
		}
	}

	void DrawViewportToolbar(EditorContext *context, const ViewportView &view)
	{
		if (!LightingEditor::IsActive())
			return;
		const float dpi = ImGui::GetStyle().FontScaleDpi;
		// Under the viewport's camera readout (its top-left box: a text line, 4 px padding, 8 px from the edge)
		const float top = view.imageMin.y + 8.0f * dpi + ImGui::GetTextLineHeight() + 8.0f * dpi + 6.0f * dpi;
		ImGui::SetCursorScreenPos(ImVec2(view.imageMin.x + 8.0f * dpi, top));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.098f, 0.098f, 0.098f, 0.92f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * dpi, 4.0f * dpi));
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 3.0f * dpi);
		const ImGuiChildFlags flags = ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding;
		if (ImGui::BeginChild("##LightingToolbar", ImVec2(0.0f, 0.0f), flags, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
		{
			const bool open = LightingEditor::GetDocument() != nullptr;

			// The file
			if (ImGui::SmallButton(EditorUI::IconLabel(SEDX_ICON_FOLDER_OPEN, "Open").c_str()))
				LightingEditor::BrowseOpen();
			EditorUI::ItemTooltip("Open an X-Plane object (.obj); or drag one from the X-PLANE LIBRARY onto the viewport");
			ImGui::SameLine();
			ImGui::BeginDisabled(!open || !LightingEditor::CanSaveInPlace() || !LightingEditor::HasUnsavedChanges());
			if (ImGui::SmallButton(EditorUI::IconLabel(SEDX_ICON_FLOPPY_O, "Save").c_str()))
				LightingEditor::Save();
			ImGui::EndDisabled();
			if (open && !LightingEditor::CanSaveInPlace())
				EditorUI::ItemTooltip(LightingEditor::GetSaveInPlaceBlocker());
			else
				EditorUI::ItemTooltip("Write the light edits into the object (Ctrl+S)");
			ImGui::SameLine();
			ImGui::BeginDisabled(!open);
			if (ImGui::SmallButton(EditorUI::IconLabel(SEDX_ICON_CLONE, "Save as Variant").c_str()))
				RequestSaveVariant();
			ImGui::EndDisabled();
			EditorUI::ItemTooltip("Write the object with these lights under a new name (the original stays as it was)");

			// The light states
			using LightingEditor::LightState;
			const LightState state = LightingEditor::GetLightState();
			Gap();
			if (ToggleButton(EditorUI::IconLabel(SEDX_ICON_MOON_O, "Off"), state == LightState::Off, "Lights off, as in daylight"))
				LightingEditor::SetLightState(LightState::Off);
			ImGui::SameLine();
			if (ToggleButton(EditorUI::IconLabel(SEDX_ICON_LIGHTBULB_O, "On"), state == LightState::On, "Every light on, flashing ones held at full"))
				LightingEditor::SetLightState(LightState::On);
			ImGui::SameLine();
			if (ToggleButton(EditorUI::IconLabel(SEDX_ICON_BOLT, "Flashing"), state == LightState::Flashing, "Lights on and flashing as X-Plane runs them"))
				LightingEditor::SetLightState(LightState::Flashing);
			ImGui::SameLine();
			if (ToggleButton(EditorUI::IconLabel(SEDX_ICON_SLIDERS, "Custom"), state == LightState::Custom,
					"Flashing, with the object's datarefs set by hand in LIGHTS (hide / show rules, animated lights)"))
				LightingEditor::SetLightState(LightState::Custom);

			// What the overlay draws
			LightingOverlay::Options &options = LightingOverlay::GetOptions();
			Gap();
			if (ToggleButton(SEDX_ICON_CIRCLE_O, options.icons, "Light icons"))
				options.icons = !options.icons;
			ImGui::SameLine();
			if (ToggleButton(SEDX_ICON_SUN_O, options.reach, "Spill reach (solid) and falloff (dashed: four times as bright as at the edge)"))
				options.reach = !options.reach;
			ImGui::SameLine();
			if (ToggleButton(SEDX_ICON_CROSSHAIRS, options.beams, "Directional sprites' beams"))
				options.beams = !options.beams;
			ImGui::SameLine();
			if (ToggleButton(SEDX_ICON_SQUARE_O, options.sprites, "Sprite sizes at this distance"))
				options.sprites = !options.sprites;
			ImGui::SameLine();
			if (ToggleButton(SEDX_ICON_TH, options.allLights, "Shapes of every light (off: the selected light's only)"))
				options.allLights = !options.allLights;
			ImGui::SameLine();
			if (ToggleButton(EditorUI::IconLabel(SEDX_ICON_SQUARE_O, "Ground"), LightingStage::IsGroundVisible(), "A plain ground for spill to land on"))
				LightingStage::SetGroundVisible(!LightingStage::IsGroundVisible());

			Gap();
			ImGui::BeginDisabled(!open);
			if (ImGui::SmallButton(SEDX_ICON_EXPAND))
				LightingEditor::FrameObject();
			ImGui::EndDisabled();
			EditorUI::ItemTooltip("Frame the object and its lights (F)");
			ImGui::SameLine();
			if (ImGui::SmallButton(EditorUI::IconLabel(SEDX_ICON_SIGN_OUT, "Close").c_str()))
				LightingEditor::Leave(context);
			EditorUI::ItemTooltip("Leave the Lighting Editor: the scene and panels come back as they were");

			// What happened last
			const std::string &status = LightingEditor::GetStatus();
			if (!status.empty())
				ImGui::TextColored(EditorTheme::Palette::TextLabel, "%s", status.c_str());
		}
		ImGui::EndChild();
		ImGui::PopStyleVar(2);
		ImGui::PopStyleColor();
	}

	void RequestSaveVariant()
	{
		State &s = S();
		s.variantRequested = true;
		s.variantStem = LightingEditor::SuggestVariantStem();
		s.usePlacement = LightingEditor::CameFromProjectItem();
		s.variantError.clear();
	}

	void DrawModals(EditorContext *context)
	{
		State &s = S();
		if (s.variantRequested)
		{
			ImGui::OpenPopup(VARIANT_POPUP);
			s.variantRequested = false;
		}
		using LightingEditor::PendingAction;
		const PendingAction pending = LightingEditor::GetPendingAction();
		if (pending != PendingAction::None && !ImGui::IsPopupOpen(LEAVE_POPUP))
			ImGui::OpenPopup(LEAVE_POPUP);

		if (ImGui::BeginPopupModal(VARIANT_POPUP, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::TextUnformatted(Tr("Name of the new object (without .obj):"));
			ImGui::SetNextItemWidth(320.0f * ImGui::GetStyle().FontScaleDpi);
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			const bool enter = ImGui::InputText("##VariantStem", &s.variantStem, ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::TextDisabled("%s", VariantDestination().c_str());
			if (LightingEditor::CameFromProjectItem())
			{
				ImGui::Checkbox(Tr("Use the variant for this placement"), &s.usePlacement);
				EditorUI::ItemTooltip("When you leave the Lighting Editor, the project object you opened it from uses the variant (one step to undo)");
			}
			if (!s.variantError.empty())
				ImGui::TextColored(EditorTheme::Palette::Error, "%s", s.variantError.c_str());
			if (ImGui::Button(Tr("Save")) || enter)
			{
				std::string error;
				if (LightingEditor::SaveVariant(s.variantStem, s.usePlacement, &error))
					ImGui::CloseCurrentPopup();
				else
					s.variantError = error;
			}
			ImGui::SameLine();
			if (ImGui::Button(Tr("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}

		if (ImGui::BeginPopupModal(LEAVE_POPUP, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			// What the edits are saved or dropped for: leaving, opening another object or quitting
			const char *saveLabel = Tr("Save and leave");
			const char *discardLabel = Tr("Discard and leave");
			if (pending == PendingAction::Open)
			{
				saveLabel = Tr("Save and open");
				discardLabel = Tr("Discard and open");
			}
			else if (pending == PendingAction::Quit)
			{
				saveLabel = Tr("Save and quit");
				discardLabel = Tr("Discard and quit");
			}
			ImGui::TextUnformatted(TrF("{} has light edits that aren't saved.", LightingEditor::GetFile().filename().string()).c_str());
			if (pending == PendingAction::None)
				ImGui::CloseCurrentPopup();		// Answered another way
			if (LightingEditor::CanSaveInPlace())
			{
				if (ImGui::Button(saveLabel))
				{
					if (LightingEditor::Save())
						LightingEditor::ContinuePending(context);
					else
						LightingEditor::CancelPending();
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
			}
			if (ImGui::Button(Tr("Save as Variant...")))
			{
				LightingEditor::CancelPending();
				ImGui::CloseCurrentPopup();
				RequestSaveVariant();
			}
			ImGui::SameLine();
			if (ImGui::Button(discardLabel))
			{
				LightingEditor::ContinuePending(context);
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button(Tr("Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape))
			{
				LightingEditor::CancelPending();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}

	void HandleShortcuts(EditorContext *)
	{
		if (!LightingEditor::IsActive())
			return;
		if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_Repeat))
			LightingEditor::Undo();
		if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_Repeat) ||
			ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_Repeat))
			LightingEditor::Redo();
		if (ImGui::Shortcut(ImGuiKey_Delete, ImGuiInputFlags_RouteGlobal))
			LightingEditor::DeleteLight(LightingEditor::GetSelected());
		if (ImGui::Shortcut(ImGuiKey_Escape, ImGuiInputFlags_RouteGlobal))
			LightingEditor::Select(-1);
		if (ImGui::Shortcut(ImGuiKey_F, ImGuiInputFlags_RouteGlobal))
			LightingEditor::FrameObject();
		if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal) && LightingEditor::GetDocument())
		{
			if (LightingEditor::CanSaveInPlace())
				LightingEditor::Save();
			else
				RequestSaveVariant();
		}
	}
}

// -------------------------------------------------------
