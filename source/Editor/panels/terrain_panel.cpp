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
 * terrain_panel.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "terrain_panel.h"
#include <Editor/core/editor_project.h>
#include <Editor/core/editor_terrain.h>
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_ui.h>
#include <Editor/core/project_dialogs.h>
#include <Editor/core/terrain_overlay_view.h>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/project/project_document.h>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/source/imgui/misc/cpp/imgui_stdlib.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>
#include <SceneryEditorX/xplane/xp_terrain_scene.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX
{
	using namespace ProjectFile;
	using XPlane::SceneTerrain;

	namespace
	{
		constexpr double METERS_PER_FOOT = 0.3048;
		constexpr double SQUARE_METERS_PER_SQUARE_MILE = 1609.344 * 1609.344;
		constexpr float LABEL_WIDTH = 96.0f;

		std::string Icon(const char *icon, const char *id)
		{
			return std::string(icon) + "##" + id;
		}

		/** @brief A square button with an icon. */
		bool IconButton(const char *icon, const char *id, const Text tooltip, const bool enabled = true)
		{
			const float size = ImGui::GetFrameHeight();
			ImGui::BeginDisabled(!enabled);
			const bool clicked = ImGui::Button(Icon(icon, id).c_str(), ImVec2(size, size));
			ImGui::EndDisabled();
			EditorUI::ItemTooltip(tooltip);
			return clicked;
		}

		/** @brief Puts a checkbox or radio button beside the last item, or on its own line where the panel is too narrow. */
		void SameLineIfRoom(const char *label)
		{
			const ImGuiStyle &style = ImGui::GetStyle();
			const float width = ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x;
			if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
				ImGui::SameLine();
		}

		/** @brief Text in a warning's color, wrapped. */
		void Warning(const std::string &text)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::ToStyle(EditorTheme::Palette::Warning));
			ImGui::TextWrapped("%s  %s", SEDX_ICON_EXCLAMATION_TRIANGLE, text.c_str());
			ImGui::PopStyleColor();
		}

		/** @brief What a layer does to the ground: "+10.0 ft", "-3.0 to +12.5 ft", "at 19.7 ft". */
		std::string Describe(const XPlane::TerrainHeightsSummary &summary)
		{
			std::string text;
			const auto feet = [](const double meters) { return meters / METERS_PER_FOOT; };
			if (summary.raises)
			{
				// A blend leaves everything between nothing and the full change: name the ends that count
				const double low = feet(summary.lowestRaise), high = feet(summary.highestRaise);
				if (low >= 0.0 || high <= 0.0)
					text = TrF("{:+.1f} ft", high > 0.0 ? high : low);
				else
					text = TrF("{:+.1f} to {:+.1f} ft", low, high);
			}
			if (summary.levels)
			{
				const double low = feet(summary.lowestLevel), high = feet(summary.highestLevel);
				// TRANSLATORS: A layer of terrain edits levels the ground at an elevation above sea level
				const std::string level = high - low < 0.05 ? TrF("at {:.1f} ft", high) : TrF("at {:.1f} to {:.1f} ft", low, high);
				text += (text.empty() ? "" : ", ") + level;
			}
			return text;
		}

		/** @brief A color ramp with a text at either end. */
		template <typename Ramp>
		void Legend(const std::string &low, const std::string &high, const Ramp &ramp)
		{
			const float dpi = ImGui::GetStyle().FontScaleDpi;
			ImGui::Indent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
			ImGui::TextDisabled("%s", low.c_str());
			ImGui::SameLine();
			const float width = std::clamp(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(high.c_str()).x - ImGui::GetStyle().ItemSpacing.x, 40.0f * dpi, 220.0f * dpi);
			const ImVec2 at = ImGui::GetCursorScreenPos();
			const float height = ImGui::GetTextLineHeight();
			constexpr int STEPS = 24;
			for (int i = 0; i < STEPS; ++i)
			{
				const TerrainOverlayColor color = ramp((static_cast<float>(i) + 0.5f) / STEPS);
				ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x + width * static_cast<float>(i) / STEPS, at.y + height * 0.15f),
					ImVec2(at.x + width * static_cast<float>(i + 1) / STEPS, at.y + height * 0.85f), EditorTheme::ToU32({ color.r, color.g, color.b, 1.0f }));
			}
			ImGui::Dummy(ImVec2(width, height));
			ImGui::SameLine();
			ImGui::TextDisabled("%s", high.c_str());
			ImGui::Unindent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
		}

		/** @brief A number in feet beside a checkbox. */
		void FeetField(const char *id, float &feet, const float low, const float high)
		{
			ImGui::SameLine();
			ImGui::SetNextItemWidth(70.0f * ImGui::GetStyle().FontScaleDpi);
			ImGui::InputFloat(id, &feet, 0.0f, 0.0f, "%.0f");
			if (ImGui::IsItemDeactivatedAfterEdit())
				feet = std::clamp(feet, low, high);
			ImGui::SameLine();
			// TRANSLATORS: Feet, after a number
			ImGui::TextUnformatted(Tr("ft"));
		}
	}

	TerrainPanel::TerrainPanel(EditorContext *context) : m_Context(context)
	{
		m_Title = "TERRAIN";
	}

	void TerrainPanel::OnUIRender(bool &isOpen)
	{
		if (EditorUI::BeginPanel("TERRAIN###Terrain", &isOpen))
		{
			EditorTerrain::RequestReadout();
			if (!SceneTerrain::IsEnabled())
				Warning(Tr("The terrain is switched off in the RENDERER panel"));
			if (!EditorProjects::GetDocument())
				ImGui::TextWrapped("%s", Tr("Open a project to edit the terrain. What the viewport shows of it can be chosen below."));
			else
			{
				DrawArea();
				if (!EditorTerrain::GetAreas().empty())
					DrawExport();
			}
			DrawView();
			DrawReadout();
		}
		EditorUI::EndPanel();
	}

	void TerrainPanel::DrawNewArea()
	{
		if (ImGui::Button((EditorUI::IconLabel(SEDX_ICON_PLUS, "New area") + "###NewArea").c_str()))
		{
			ImGui::OpenPopup("##NewArea");
			m_AreaError.clear();
			EditorTerrain::GetViewCenter(m_Latitude, m_Longitude);
		}
		EditorUI::ItemTooltip("An edit area is where the project changes X-Plane's terrain. The terrain there is loaded and can be edited");
		if (!ImGui::BeginPopup("##NewArea"))
			return;
		if (ImGui::MenuItem(EditorUI::IconLabel(SEDX_ICON_PENCIL, "Draw it in the viewport").c_str(), nullptr, false, EditorTerrain::CanDraw()))
			EditorTerrain::StartDrawing();
		if (!EditorTerrain::CanDraw())
			EditorUI::ItemTooltip("The project has no place in the world yet: its first area goes around the coordinates below");
		ImGui::Separator();
		// TRANSLATORS: Heading over latitude, longitude and size of a new terrain edit area
		ImGui::TextUnformatted(Tr("Around a place"));
		const float width = 130.0f * ImGui::GetStyle().FontScaleDpi;
		ImGui::SetNextItemWidth(width);
		ImGui::InputDouble(TrL("Latitude"), &m_Latitude, 0.0, 0.0, "%.6f");
		ImGui::SetNextItemWidth(width);
		ImGui::InputDouble(TrL("Longitude"), &m_Longitude, 0.0, 0.0, "%.6f");
		ImGui::SetNextItemWidth(width);
		ImGui::InputFloat(TrL("Size (ft)"), &m_SizeFeet, 0.0f, 0.0f, "%.0f");
		m_SizeFeet = std::clamp(m_SizeFeet, 0.0f, 200000.0f);
		if (ImGui::Button(TrL("Add square")) && EditorTerrain::AddSquareArea(m_Latitude, m_Longitude, std::max(m_SizeFeet, 100.0f), &m_AreaError))
			ImGui::CloseCurrentPopup();
		ImGui::SameLine();
		if (ImGui::Button(TrL("Add whole tile")) && EditorTerrain::AddTileArea(m_Latitude, m_Longitude, &m_AreaError))
			ImGui::CloseCurrentPopup();
		EditorUI::ItemTooltip("The 1 x 1 degree tile the place is in. It takes a while to load and a lot of memory to show");
		if (!m_AreaError.empty())
		{
			ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 300.0f * ImGui::GetStyle().FontScaleDpi);
			Warning(m_AreaError);
			ImGui::PopTextWrapPos();
		}
		ImGui::EndPopup();
	}

	void TerrainPanel::DrawArea()
	{
		if (!EditorUI::SectionHeader("EDIT AREA"))
			return;
		DrawNewArea();
		ImGui::SameLine();
		if (IconButton(SEDX_ICON_REFRESH, "Reload", "Read the terrain again from its files", SceneTerrain::IsLoaded() || SceneTerrain::HasFailed()))
			EditorTerrain::Reload();
		if (EditorTerrain::GetMode() == EditorTerrain::Mode::Draw)
		{
			ImGui::TextWrapped("%s", EditorTerrain::GetHint().c_str());
			if (ImGui::Button(TrL("Stop drawing")))
				EditorTerrain::Cancel();
		}

		const std::vector<TerrainEditArea> &areas = EditorTerrain::GetAreas();
		const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
		if (!area)
		{
			if (EditorTerrain::GetMode() != EditorTerrain::Mode::Draw)
				ImGui::TextWrapped("%s", Tr("The project doesn't change X-Plane's terrain yet. Add an edit area where it should."));
			return;
		}
		const std::string areaId = area->id;
		if (EditorUI::BeginPropertyGrid("##Area", LABEL_WIDTH))
		{
			EditorUI::PropertyLabel("Area");
			const float buttons = 3.0f * (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x);
			ImGui::SetNextItemWidth(-buttons);
			if (ImGui::BeginCombo("##Areas", area->name.c_str()))
			{
				for (const TerrainEditArea &entry : areas)
				{
					if (ImGui::Selectable((entry.name + "###" + entry.id).c_str(), entry.id == areaId))
						EditorTerrain::SelectArea(entry.id);
				}
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			if (IconButton(SEDX_ICON_CROSSHAIRS, "Frame", "Show the area in the viewport"))
				EditorTerrain::FrameArea(areaId);
			ImGui::SameLine();
			const bool reshaping = EditorTerrain::GetMode() == EditorTerrain::Mode::Reshape;
			if (reshaping)
				ImGui::PushStyleColor(ImGuiCol_Button, EditorTheme::ToStyle(EditorTheme::Palette::Accent));
			if (IconButton(SEDX_ICON_PENCIL, "Reshape", "Change the outline in the viewport: drag its corners and sides"))
				reshaping ? EditorTerrain::Cancel() : EditorTerrain::StartReshaping();
			if (reshaping)
				ImGui::PopStyleColor();
			ImGui::SameLine();
			const bool removed = IconButton(SEDX_ICON_TRASH, "RemoveArea", "Remove the area and its layers from the project");

			EditorUI::PropertyLabel("Name");
			std::string name = m_NameOf == areaId ? m_Name : area->name;
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::InputText("##AreaName", &name))
			{
				m_NameOf = areaId;
				m_Name = name;
			}
			if (ImGui::IsItemDeactivated() && m_NameOf == areaId)
			{
				m_NameOf.clear();
				EditorTerrain::RenameArea(areaId, m_Name);
				area = EditorTerrain::GetSelectedArea();
			}

			EditorUI::PropertyLabel("Tile");
			std::string tiles;
			for (const std::string &tile : EditorTerrain::GetTileNames(*area))
				tiles += (tiles.empty() ? "" : "\n") + tile;
			ImGui::TextWrapped("%s", tiles.empty() ? "-" : tiles.c_str());
			EditorUI::PropertyLabel("Size");
			ImGui::TextUnformatted(TrF("{:.2f} sq mi ({:.0f} acres)", XPlane::GetTerrainRingArea(area->ring) / SQUARE_METERS_PER_SQUARE_MILE,
				XPlane::GetTerrainRingArea(area->ring) / 4046.8564224).c_str());
			EditorUI::EndPropertyGrid();
			if (removed)
			{
				EditorTerrain::RemoveArea(areaId);
				return;
			}
		}
		if (!EditorTerrain::IsShown(*area) && SceneTerrain::IsEnabled())
		{
			Warning(SceneTerrain::IsLoaded() ? Tr("The area isn't shown: it is too far from the place shown, or no scenery pack has terrain there") :
				Tr("No terrain is loaded. X-Plane's Global Scenery may not be installed there"));
		}
		else if (SceneTerrain::IsSceneryLimited())
			ImGui::TextWrapped("%s", TrF("The edit areas are larger than {:.0f} square miles together: they are shown without the tile's trees, buildings and roads.",
				SceneTerrain::MAX_SCENERY_SQUARE_MILES).c_str());
		DrawTileChanges(*area);
		if ((area = EditorTerrain::GetSelectedArea()))
			DrawLayers(*area);
		if ((area = EditorTerrain::GetSelectedArea()))
			DrawGround(*area);
	}

	void TerrainPanel::DrawTileChanges(const TerrainEditArea &area)
	{
		const std::vector<EditorTerrain::TileChange> &changes = EditorTerrain::GetTileChanges(area.id);
		if (changes.empty())
			return;
		bool acceptable = false;
		for (const EditorTerrain::TileChange &change : changes)
		{
			using Kind = EditorTerrain::TileChange::Kind;
			acceptable |= change.kind != Kind::Missing;
			switch (change.kind)
			{
				case Kind::Updated:
					Warning(TrF("Tile {} of {} has changed since these edits were made. They are applied to the new one: check them.", change.tile, change.now));
					break;
				case Kind::OtherPack:
					Warning(TrF("Tile {} comes from {} now. These edits were made on the one of {} and are applied to the new one: check them.", change.tile, change.now, change.was));
					break;
				case Kind::Missing:
					Warning(TrF("Tile {}, which these edits were made on ({}), is in no scenery pack or can't be read.", change.tile, change.was));
					break;
			}
		}
		if (acceptable && ImGui::Button(TrL("Use the new tile")))
			EditorTerrain::AcceptTiles(area.id);
	}

	void TerrainPanel::DrawLayers(const TerrainEditArea &area)
	{
		if (!EditorUI::SectionHeader("LAYERS"))
			return;
		const std::string areaId = area.id;
		if (const uint64_t revision = EditorProjects::GetDocument()->GetTerrainRevision(); revision != m_SummariesRevision)
		{
			m_SummariesRevision = revision;
			m_Summaries.clear();
		}
		const TerrainLayer *selected = EditorTerrain::GetSelectedLayer();
		const size_t count = area.layers.size();
		const size_t place = selected ? static_cast<size_t>(selected - area.layers.data()) : count;
		// One change a frame: each may replace the list drawn from
		enum class Change { None, Add, Remove, Up, Down, Hide, Lock, Rename } change = Change::None;
		std::string changed = selected ? selected->id : std::string();
		if (IconButton(SEDX_ICON_PLUS, "AddLayer", "Add a layer above the selected one"))
			change = Change::Add;
		ImGui::SameLine();
		if (IconButton(SEDX_ICON_TRASH, "RemoveLayer", "Remove the layer with its edits", selected && !selected->locked))
			change = Change::Remove;
		ImGui::SameLine();
		if (IconButton(SEDX_ICON_ARROW_UP, "LayerUp", "Move the layer up: its edits are applied after those below it", selected && place + 1 < count))
			change = Change::Up;
		ImGui::SameLine();
		if (IconButton(SEDX_ICON_ARROW_DOWN, "LayerDown", "Move the layer down", selected && place > 0))
			change = Change::Down;

		// The top layer first, as they lie on each other
		const float square = ImGui::GetFrameHeight();
		if (ImGui::BeginTable("##Layers", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupColumn("##Shown", ImGuiTableColumnFlags_WidthFixed, square);
			ImGui::TableSetupColumn("##Locked", ImGuiTableColumnFlags_WidthFixed, square);
			ImGui::TableSetupColumn("##Name", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("##Does", ImGuiTableColumnFlags_WidthStretch, 0.8f);
			for (size_t i = count; i-- > 0;)
			{
				const TerrainLayer &layer = area.layers[i];
				ImGui::PushID(layer.id.c_str());
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if (IconButton(layer.hidden ? SEDX_ICON_EYE_SLASH : SEDX_ICON_EYE, "Shown", layer.hidden ? Text("Show the layer") : Text("Hide the layer: the ground is as if it weren't there")))
				{
					change = Change::Hide;
					changed = layer.id;
				}
				ImGui::TableNextColumn();
				if (IconButton(layer.locked ? SEDX_ICON_LOCK : SEDX_ICON_UNLOCK, "Locked", layer.locked ? Text("Unlock the layer") : Text("Lock the layer against changes")))
				{
					change = Change::Lock;
					changed = layer.id;
				}
				ImGui::TableNextColumn();
				if (m_NameOf == layer.id)
				{
					ImGui::SetNextItemWidth(-FLT_MIN);
					if (m_FocusName)
						ImGui::SetKeyboardFocusHere();
					ImGui::InputText("##LayerName", &m_Name, ImGuiInputTextFlags_AutoSelectAll);
					if (!m_FocusName && ImGui::IsItemDeactivated())
					{
						change = Change::Rename;
						changed = layer.id;
					}
					m_FocusName = false;
				}
				else
				{
					ImGui::AlignTextToFramePadding();
					if (layer.hidden)
						ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
					if (ImGui::Selectable((layer.name + "###Layer").c_str(), selected == &layer, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, square)))
					{
						EditorTerrain::SelectLayer(areaId, layer.id);
						if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
						{
							m_NameOf = layer.id;
							m_Name = layer.name;
							m_FocusName = true;
						}
					}
					if (layer.hidden)
						ImGui::PopStyleColor();
					EditorUI::ItemTooltip("Double-click to rename");
				}
				ImGui::TableNextColumn();
				ImGui::AlignTextToFramePadding();
				auto summary = m_Summaries.find(layer.id);
				if (summary == m_Summaries.end())
					summary = m_Summaries.emplace(layer.id, XPlane::SummarizeTerrainHeights(layer.heights)).first;
				ImGui::TextDisabled("%s", Describe(summary->second).c_str());
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		const TerrainLayer *layer = area.FindLayer(changed);
		switch (change)
		{
			case Change::None:		break;
			case Change::Add:		EditorTerrain::AddLayer(areaId); break;
			case Change::Remove:	EditorTerrain::RemoveLayer(areaId, changed); break;
			case Change::Up:		EditorTerrain::MoveLayer(areaId, changed, place + 1); break;
			case Change::Down:		EditorTerrain::MoveLayer(areaId, changed, place - 1); break;
			case Change::Hide:		EditorTerrain::SetLayerHidden(areaId, changed, layer && !layer->hidden); break;
			case Change::Lock:		EditorTerrain::SetLayerLocked(areaId, changed, layer && !layer->locked); break;
			case Change::Rename:
				m_NameOf.clear();
				EditorTerrain::RenameLayer(areaId, changed, m_Name);
				break;
		}
	}

	void TerrainPanel::DrawGround(const TerrainEditArea &area)
	{
		if (!EditorUI::SectionHeader("GROUND"))
			return;
		const TerrainLayer *layer = EditorTerrain::GetSelectedLayer();
		if (!layer)
		{
			ImGui::TextWrapped("%s", Tr("Add a layer to change the ground"));
			return;
		}
		if (EditorUI::BeginPropertyGrid("##Ground", LABEL_WIDTH))
		{
			EditorUI::PropertyLabel("Change");
			if (ImGui::RadioButton(TrL("Raise or lower"), !m_Level))
				m_Level = false;
			SameLineIfRoom(TrL("Level"));
			if (ImGui::RadioButton(TrL("Level"), m_Level))
				m_Level = true;
			if (m_Level)
			{
				EditorUI::PropertyLabel("At (ft MSL)");
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::InputFloat("##Level", &m_LevelFeet, 1.0f, 10.0f, "%.1f");
			}
			else
			{
				EditorUI::PropertyLabel("By (ft)");
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::InputFloat("##Raise", &m_RaiseFeet, 1.0f, 10.0f, "%+.1f");
				EditorUI::ItemTooltip("Below zero lowers the ground");
			}
			EditorUI::PropertyLabel("Blend (ft)");
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::InputFloat("##Blend", &m_BlendFeet, 10.0f, 100.0f, "%.0f");
			m_BlendFeet = std::max(m_BlendFeet, 0.0f);
			EditorUI::ItemTooltip("Width of the slope along the inside of the outline, over which the ground gets back to its old height");
			EditorUI::EndPropertyGrid();
		}
		const bool usable = !layer->locked && !layer->hidden;
		ImGui::BeginDisabled(!usable);
		const std::string areaId = area.id, layerId = layer->id;
		if (m_ErrorOf != layerId)
			m_Error.clear();
		if (ImGui::Button(TrL("Apply to the area")))
		{
			XPlane::TerrainFill fill;
			fill.mode = m_Level ? XPlane::TerrainFill::Mode::Level : XPlane::TerrainFill::Mode::Raise;
			fill.meters = (m_Level ? m_LevelFeet : m_RaiseFeet) * METERS_PER_FOOT;
			fill.blendMeters = m_BlendFeet * METERS_PER_FOOT;
			m_Error.clear();
			m_ErrorOf = layerId;
			EditorTerrain::FillLayer(areaId, layerId, fill, &m_Error);
			layer = EditorTerrain::GetSelectedLayer();
		}
		ImGui::EndDisabled();
		if (!usable)
			EditorUI::ItemTooltip(layer->locked ? Text("The layer is locked") : Text("The layer is hidden"));
		ImGui::SameLine();
		ImGui::BeginDisabled(!layer || layer->locked || layer->heights.empty());
		if (ImGui::Button(TrL("Clear the layer")))
			EditorTerrain::ClearLayer(areaId, layerId);
		ImGui::EndDisabled();
		if (!m_Error.empty())
			Warning(m_Error);
		if (const uint32_t shore = SceneTerrain::GetStats().shoreCorners; shore > 0)
			ImGui::TextDisabled("%s", TrNF("{} corner at the water's edge keeps its height", "{} corners at the water's edge keep their height", static_cast<std::int64_t>(shore)).c_str());
	}

	void TerrainPanel::DrawExport()
	{
		if (!EditorUI::SectionHeader("MESH PACK", false))
			return;
		const ProjectInfo &info = EditorProjects::GetDocument()->GetProject().info;
		if (m_PackOf != info.uuid)
		{
			m_PackOf = info.uuid;
			// The name of a folder, which stays the same in every language
			m_PackName = VFS::MakePortableName(info.name + " Mesh");
			m_PackError.clear();
		}
		ImGui::TextWrapped("%s", Tr("Writes the tiles the shown layers change, whole, as a scenery pack that X-Plane draws in place of its own terrain. Exporting again replaces the pack's tiles."));
		if (EditorUI::BeginPropertyGrid("##Pack", LABEL_WIDTH))
		{
			// TRANSLATORS: The name of the scenery pack (a folder in X-Plane's Custom Scenery) the terrain is exported to
			EditorUI::PropertyLabel("Pack");
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::InputText("##PackName", &m_PackName);
			EditorUI::ItemTooltip("Its folder in X-Plane's Custom Scenery");
			EditorUI::EndPropertyGrid();
		}
		const ProjectDialogs::MeshExportStatus &status = ProjectDialogs::GetMeshExportStatus();
		const std::filesystem::path root = XPlane::LibraryManager::GetInstallPath();
		const std::string badName = m_PackName.empty() ? std::string(Tr("Name the pack")) : VFS::CheckPortableName(m_PackName);
		ImGui::BeginDisabled(status.running || root.empty() || !badName.empty());
		if (ImGui::Button(TrL("Export")))
		{
			m_PackError.clear();
			ProjectDialogs::ExportTerrain(VFS::GetCustomSceneryFolder(root) / VFS::FromUtf8(m_PackName), &m_PackError);
		}
		ImGui::EndDisabled();
		if (status.running)
		{
			ImGui::SameLine();
			ImGui::TextUnformatted(Tr("Writing the tiles..."));
		}
		if (root.empty())
			ImGui::TextWrapped("%s", Tr("Choose the X-Plane 12 folder in the X-PLANE LIBRARY panel first."));
		else if (!badName.empty())
			Warning(badName);
		else if (!m_PackError.empty())
			Warning(m_PackError);
		else if (!status.text.empty() && status.failed)
			Warning(status.text);
		else if (!status.text.empty())
			ImGui::TextWrapped("%s", status.text.c_str());
	}

	void TerrainPanel::DrawView()
	{
		if (!EditorUI::SectionHeader("VIEW"))
			return;
		EditorTerrain::View &view = EditorTerrain::GetView();
		TerrainOverlaySettings &overlay = view.overlay;
		if (!SceneTerrain::IsLoaded() && EditorTerrain::GetAreas().empty())
			ImGui::TextWrapped("%s", Tr("Open an airport, or a project with an edit area, to see its terrain."));

		ImGui::BeginDisabled(EditorTerrain::GetAreas().empty());
		ImGui::Checkbox(TrL("Outlines of the edit areas"), &view.outlines);
		ImGui::Checkbox(TrL("Terrain before the edits"), &view.original);
		EditorUI::ItemTooltip("Shows X-Plane's own terrain without the project's layers. Nothing in the project changes");
		ImGui::EndDisabled();

		ImGui::Checkbox(TrL("Contours every"), &overlay.contours);
		FeetField("##ContourFeet", overlay.contourFeet, 1.0f, 5000.0f);
		ImGui::Checkbox(TrL("Wireframe"), &overlay.wireframe);
		ImGui::Checkbox(TrL("Elevation"), &overlay.elevation);
		if (overlay.elevation)
		{
			float low = overlay.elevationLowFeet, high = overlay.elevationHighFeet;
			if (view.fitElevation)
				TerrainOverlayView::GetElevationRange(low, high);
			Legend(TrF("{:.0f} ft", low), TrF("{:.0f} ft", high), &GetElevationColor);
		}
		ImGui::Checkbox(TrL("Slope"), &overlay.slope);
		if (overlay.slope)
		{
			const double steepest = std::tan(overlay.slopeHighDegrees * 0.017453292519943295) * 100.0;
			Legend("0%", TrF("{:.0f}% ({:.0f} degrees)", steepest, overlay.slopeHighDegrees), &GetSlopeColor);
		}
		ImGui::Checkbox(TrL("Water depth"), &overlay.waterDepth);
		if (overlay.waterDepth)
			Legend(TrF("{:.0f} ft", 0.0f), TrF("{:.0f} ft", overlay.waterDeepFeet), &GetWaterDepthColor);
		ImGui::Checkbox(TrL("Changes"), &overlay.changes);
		EditorUI::ItemTooltip("What the layers raise and lower");
		if (overlay.changes)
		{
			SameLineIfRoom(TrL("All layers"));
			if (ImGui::RadioButton(TrL("All layers"), !view.changesOfLayer))
				view.changesOfLayer = false;
			SameLineIfRoom(TrL("Selected layer"));
			if (ImGui::RadioButton(TrL("Selected layer"), view.changesOfLayer))
				view.changesOfLayer = true;
			const float most = TerrainOverlayView::GetChangeRange();
			Legend(TrF("{:+.0f} ft", -most), TrF("{:+.0f} ft", most), &GetChangeColor);
		}
		ImGui::Checkbox(TrL("Land classes"), &overlay.landClasses);
		if (overlay.landClasses)
		{
			const std::vector<TerrainOverlayView::LandClass> &classes = TerrainOverlayView::GetLandClasses();
			double all = 0.0;
			for (const TerrainOverlayView::LandClass &landClass : classes)
				all += landClass.squareMeters;
			const float height = std::min(static_cast<float>(classes.size()), 8.0f) * ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y * 2.0f;
			if (!classes.empty() && ImGui::BeginChild("##LandClasses", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
			{
				ImGuiListClipper clipper;
				clipper.Begin(static_cast<int>(classes.size()));
				while (clipper.Step())
				{
					for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
					{
						const TerrainOverlayView::LandClass &landClass = classes[static_cast<size_t>(i)];
						const float side = ImGui::GetTextLineHeight();
						const ImVec2 at = ImGui::GetCursorScreenPos();
						ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(at.x + side, at.y + side), EditorTheme::ToU32({ landClass.color.r, landClass.color.g, landClass.color.b, 1.0f }));
						ImGui::Dummy(ImVec2(side, side));
						ImGui::SameLine();
						ImGui::Text("%4.1f%%  %s", all > 0.0 ? 100.0 * landClass.squareMeters / all : 0.0, landClass.definition.c_str());
					}
				}
			}
			if (!classes.empty())
				ImGui::EndChild();
		}
		if (overlay.elevation || overlay.slope || overlay.waterDepth || overlay.changes || overlay.landClasses)
		{
			ImGui::SetNextItemWidth(140.0f * ImGui::GetStyle().FontScaleDpi);
			float percent = overlay.opacity * 100.0f;
			if (ImGui::SliderFloat(TrL("Color strength"), &percent, 10.0f, 100.0f, "%.0f%%"))
				overlay.opacity = percent / 100.0f;
		}
	}

	void TerrainPanel::DrawReadout()
	{
		if (!EditorUI::SectionHeader("UNDER THE CURSOR"))
			return;
		const std::optional<EditorTerrain::Readout> &readout = EditorTerrain::GetReadout();
		if (!EditorUI::BeginPropertyGrid("##Readout", LABEL_WIDTH))
			return;
		EditorUI::PropertyLabel("Elevation");
		ImGui::TextUnformatted(readout ? TrF("{:.1f} ft MSL ({:.1f} m)", readout->elevation / METERS_PER_FOOT, readout->elevation).c_str() : "-");
		EditorUI::PropertyLabel("Slope");
		ImGui::TextUnformatted(readout && !readout->water ? TrF("{:.1f}% ({:.1f} degrees)", readout->slope * 100.0, std::atan(readout->slope) * 57.29577951308232).c_str() : "-");
		EditorUI::PropertyLabel("Land class");
		const std::string water = readout && readout->water ? TrF("Water, {:.0f} ft deep", readout->depth / METERS_PER_FOOT) : std::string();
		ImGui::TextWrapped("%s", !readout ? "-" : readout->water ? water.c_str() : readout->landClass.c_str());
		EditorUI::PropertyLabel("Tile");
		ImGui::TextWrapped("%s", readout ? (readout->tile + " (" + readout->pack + ")").c_str() : "-");
		EditorUI::PropertyLabel("Place");
		ImGui::TextUnformatted(readout ? TrF("{:.6f}, {:.6f}", readout->latitude, readout->longitude).c_str() : "-");
		EditorUI::EndPropertyGrid();
	}
}

// -------------------------------------------------------
