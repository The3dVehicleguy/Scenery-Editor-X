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
 * sign_editor_panel.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "sign_editor_panel.h"
#include "sign_preview.h"
#include <Editor/core/editor_airports.h>
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_ui.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/resources/fonts.h>
#include <SceneryEditorX/renderer/ui/source/imgui/misc/cpp/imgui_stdlib.h>
#include <SceneryEditorX/renderer/ui/ui_impl.h>
#include <SceneryEditorX/xplane/xp_airport_document.h>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_apt.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>
#include <SceneryEditorX/xplane/xp_texture_loader.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	using EditorTheme::ToStyle;
	using EditorTheme::ToU32;
	namespace Palette = EditorTheme::Palette;

	namespace
	{
		constexpr const char *LOG_TAG = "SignEditor";
		constexpr float WIDE_LAYOUT_WIDTH = 900.0f;		// Three columns from this width (at 100 % UI scale)
		constexpr int FLOAT_SETTLE_FRAMES = 120;		// --sign-editor-float holds the window this long per size
		constexpr ImVec4 VALID = { 0.420f, 0.769f, 0.471f, 1.0f };	// #6BC478, the status line of a valid sign

		/* @brief The requests of the command line flags, taken by the panel. */
		std::optional<std::string> s_RequestedText;
		float s_FloatWidth = 0.0f;

		/* @brief Dim placeholder text that wraps in a narrow panel. */
		void Placeholder(const Text text)
		{
			ImGui::PushTextWrapPos(0.0f);
			EditorUI::EmptyState(text);
			ImGui::PopTextWrapPos();
		}

		/* @brief "2 · Medium taxiway": a size code and X-Plane's name for it. */
		std::string SizeLabel(const int size)
		{
			return std::format("{} \xC2\xB7 {}", size, XPlane::GetSignSizeName(size));
		}
	}

	// -------------------------------------------------------

	SignEditorPanel::SignEditorPanel(EditorContext *context) : m_Context(context)
	{
		m_Title = "SIGN EDITOR";
		m_Working.name = Tr("New sign");
		SetText("");
	}

	void SignEditorPanel::RequestText(std::string text)
	{
		s_RequestedText = std::move(text);
	}

	void SignEditorPanel::RequestFloat(const float width)
	{
		s_FloatWidth = std::max(0.0f, width);
	}

	float SignEditorPanel::UiScale()
	{
		return ImGui::GetFontSize() / 15.0f;
	}

	void SignEditorPanel::OnUIRender(bool &isOpen)
	{
		ApplyFloatRequest();
		if (EditorUI::BeginPanel("SIGN EDITOR###SignEditor", &isOpen))
		{
			ConsumeRequests();
			RefreshAtlas();
			FollowSelection();
			ClampEditState();
			DrawToolbar();
			if (ImGui::GetContentRegionAvail().x >= WIDE_LAYOUT_WIDTH * UiScale())
				DrawWideLayout();
			else
				DrawCompactLayout();
		}
		EditorUI::EndPanel();
	}

	// -------------------------------------------------------
	// The working sign

	void SignEditorPanel::ApplyFloatRequest()
	{
		if (s_FloatWidth <= 0.0f)
			return;
		// Held in place until the main window has kept its size for a while (captures resize it after startup)
		const ImGuiViewport *viewport = ImGui::GetMainViewport();
		if (viewport->WorkSize.x != m_FloatViewport.x || viewport->WorkSize.y != m_FloatViewport.y)
		{
			m_FloatViewport = viewport->WorkSize;
			m_FloatFrames = 0;
		}
		if (m_FloatFrames >= FLOAT_SETTLE_FRAMES)
			return;
		++m_FloatFrames;
		const ImVec2 work = viewport->WorkSize;
		const float width = std::max(200.0f, std::min(s_FloatWidth, work.x - 40.0f));
		const float height = std::max(200.0f, std::min(work.y - 60.0f, std::max(560.0f, width * 0.5f)));
		ImGui::SetNextWindowDockID(0, ImGuiCond_Always);
		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + (work.x - width) * 0.5f,
			viewport->WorkPos.y + (work.y - height) * 0.5f), ImGuiCond_Always);
		ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
	}

	void SignEditorPanel::ConsumeRequests()
	{
		if (!s_RequestedText)
			return;
		m_Working = WorkingSign{};
		m_Working.name = Tr("Command line sign");
		m_Working.size = 2;
		m_Working.dirty = true;		// Nothing in the scene holds it: a selection doesn't replace it unasked
		SetText(std::move(*s_RequestedText));
		s_RequestedText.reset();
		m_SourceDocument = nullptr;
		ResetEditState();
	}

	void SignEditorPanel::RefreshAtlas()
	{
		const uint64_t generation = XPlane::LibraryManager::GetGeneration();
		if (m_AtlasResolved && generation == m_AtlasGeneration)
			return;
		m_AtlasResolved = true;
		m_AtlasGeneration = generation;

		const XPlane::SceneAirports::SignAtlasFiles files = XPlane::SceneAirports::FindSignAtlas();
		m_AtlasMissing = files.missing;
		if (files.texture == m_AtlasFile && (m_Atlas || files.texture.empty()))
			return;
		m_AtlasFile = files.texture;
		m_Atlas = nullptr;
		if (files.texture.empty())
			return;
		XPlane::TextureInfo info;
		m_Atlas = XPlane::TextureLoader::Load(files.texture, XPlane::TextureUsage::Albedo, &info);
		if (!m_Atlas)
		{
			m_AtlasMissing = VFS::ToUtf8(files.texture);
			EDITOR_WARN_TAG(LOG_TAG, "Could not read the sign atlas {}: previews use labelled boxes", m_AtlasMissing);
		}
	}

	void SignEditorPanel::FollowSelection()
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();

		// A source sign that is gone (another airport, an undo that shrank the list) is forgotten
		if (m_Working.source && (!document || document != m_SourceDocument ||
			document->airport.id != m_Working.sourceAirport || *m_Working.source >= document->airport.signs.size()))
		{
			m_Working.source.reset();
			m_SourceDocument = nullptr;
		}

		m_SelectedSign.reset();
		const XPlane::AirportElementComponent *element = EditorAirports::GetSelectedElement(m_Context);
		if (element && document && element->kind == XPlane::AirportElementKind::Sign &&
			element->index < document->airport.signs.size())
			m_SelectedSign = element->index;
		const bool newSelection = m_SelectedSign != m_LastSelectedSign;
		m_LastSelectedSign = m_SelectedSign;

		// A newly selected sign replaces a working sign without changes; with changes the bar offers it instead
		if (newSelection && m_SelectedSign && m_SelectedSign != m_Working.source && !m_Working.dirty)
		{
			LoadSceneSign(*m_SelectedSign);
			return;
		}

		// Without changes of its own the working sign follows its source (PROPERTIES edits, undo / redo)
		if (m_Working.source && !m_Working.dirty)
		{
			const XPlane::AptSign &sign = document->airport.signs[*m_Working.source];
			if (sign.size != m_Working.size)
				SetSize(sign.size);
			if (sign.text != m_Working.text)
				SetText(sign.text);
		}
	}

	void SignEditorPanel::LoadSceneSign(const uint32_t index)
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || index >= document->airport.signs.size())
			return;
		const XPlane::AptSign &sign = document->airport.signs[index];
		m_Working = WorkingSign{};
		// TRANSLATORS: The name a sign loaded from the scene starts with: "Sign 37 of KHVN" (its row, the airport)
		m_Working.name = TrF("Sign {} of {}", index + 1, document->airport.id);
		m_Working.size = sign.size;
		m_Working.source = index;
		m_Working.sourceAirport = document->airport.id;
		m_SourceDocument = document;
		SetText(sign.text);
		ResetEditState();
	}

	void SignEditorPanel::SetText(std::string text)
	{
		m_Working.text = std::move(text);
		m_Working.parsed = XPlane::ParseSignText(m_Working.text);
		UpdateLayout();
	}

	void SignEditorPanel::SetSize(const int size)
	{
		m_Working.size = size;
		UpdateLayout();
	}

	void SignEditorPanel::UpdateLayout()
	{
		m_Layout = XPlane::LayoutSign(m_Working.parsed, m_Working.size);
	}

	void SignEditorPanel::SetActiveFace(const bool back)
	{
		if (back == m_BackActive)
			return;
		m_BackActive = back;
		m_Cursor = (back ? m_Working.parsed.back : m_Working.parsed.front).glyphs.size();
		m_Selection.clear();
	}

	void SignEditorPanel::ResetEditState()
	{
		m_BackActive = false;
		m_Cursor = m_Working.parsed.front.glyphs.size();
		m_Selection.clear();
	}

	void SignEditorPanel::ClampEditState()
	{
		const size_t count = (m_BackActive ? m_Working.parsed.back : m_Working.parsed.front).glyphs.size();
		m_Cursor = std::min(m_Cursor, count);
		std::erase_if(m_Selection, [count](const size_t index) { return index >= count; });
	}

	// -------------------------------------------------------
	// Arrangement

	void SignEditorPanel::DrawToolbar()
	{
		const float scale = UiScale();
		const ImGuiStyle &style = ImGui::GetStyle();
		const char *nameLabel = Tr("Name");
		const char *sizeLabel = Tr("Size");
		const std::string custom = EditorUI::IconLabel(SEDX_ICON_PUZZLE_PIECE, "Custom set\xE2\x80\xA6");
		const float comboWidth = 190.0f * scale;
		const float customWidth = ImGui::CalcTextSize(custom.c_str(), nullptr, true).x + style.FramePadding.x * 2.0f;
		const float sizeRow = ImGui::CalcTextSize(sizeLabel).x + comboWidth + customWidth + style.ItemSpacing.x * 2.0f;
		const float nameRoom = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(nameLabel).x - sizeRow -
			style.ItemSpacing.x * 2.0f;
		const bool oneRow = nameRoom >= 160.0f * scale;

		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(nameLabel);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(oneRow ? nameRoom : -FLT_MIN);
		ImGui::InputTextWithHint("##Name", Tr("Sign name"), &m_Working.name);
		EditorUI::ItemTooltip("The sign's name in the sign library and on its preview");
		if (oneRow)
			ImGui::SameLine();

		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(sizeLabel);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(comboWidth);
		if (ImGui::BeginCombo("##Size", SizeLabel(m_Working.size).c_str()))
		{
			for (int code = 1; code <= 5; ++code)
			{
				if (ImGui::Selectable(SizeLabel(code).c_str(), code == m_Working.size) && code != m_Working.size)
				{
					SetSize(code);
					m_Working.dirty = true;
				}
			}
			ImGui::EndCombo();
		}
		EditorUI::ItemTooltip("The apt.dat sign size: taxiway signs 1 to 3, distance remaining signs 4 and 5");
		ImGui::SameLine();
		ImGui::BeginDisabled();
		ImGui::Button(custom.c_str());
		ImGui::EndDisabled();
		EditorUI::ItemTooltip("Custom sign sets (your own atlas or OBJ parts) come in a later version");

		if (!m_Atlas)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(Palette::Warning));
			ImGui::TextWrapped("%s %s", SEDX_ICON_EXCLAMATION_TRIANGLE,
				TrF("X-Plane's sign art wasn't found: {}", m_AtlasMissing).c_str());
			ImGui::PopStyleColor();
		}
	}

	void SignEditorPanel::DrawWideLayout()
	{
		const float scale = UiScale();
		const ImGuiStyle &style = ImGui::GetStyle();
		const float leftWidth = std::clamp(ImGui::GetContentRegionAvail().x * 0.26f, 250.0f * scale, 380.0f * scale);
		if (ImGui::BeginChild("##SignTools", ImVec2(leftWidth, 0.0f), ImGuiChildFlags_Borders))
			DrawSections(false);
		ImGui::EndChild();
		ImGui::SameLine();

		if (ImGui::BeginChild("##SignViews", ImVec2(0.0f, 0.0f)))
		{
			// Both views as large as the footer leaves room for, at most a little wider than high
			const ImVec2 avail = ImGui::GetContentRegionAvail();
			const float viewWidth = std::floor((avail.x - style.ItemSpacing.x) * 0.5f);
			const float stripHeight = ImGui::GetFontSize() + 14.0f * scale + style.ItemSpacing.y;
			const float footerHeight = ImGui::GetFrameHeightWithSpacing() * 6.0f + style.ItemSpacing.y * 2.0f;
			const float smallest = 160.0f * scale;
			const float viewHeight = std::min(std::max(avail.y - stripHeight - footerHeight, smallest),
				std::max(smallest, viewWidth * 0.62f));
			const ImVec2 viewSize(viewWidth, viewHeight);

			ImGui::BeginGroup();
			DrawFaceView("##FrontView", false, viewSize);
			DrawFaceStrip(false, viewWidth);
			ImGui::EndGroup();
			ImGui::SameLine();
			ImGui::BeginGroup();
			DrawFaceView("##BackView", true, viewSize);
			DrawFaceStrip(true, viewWidth);
			ImGui::EndGroup();

			ImGui::Separator();
			DrawFooter();
		}
		ImGui::EndChild();
	}

	void SignEditorPanel::DrawCompactLayout()
	{
		const float scale = UiScale();
		const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);	// Invisible buttons can't be empty
		DrawCompactPreview(ImVec2(width, std::clamp(width * 0.72f, 150.0f * scale, 340.0f * scale)));
		DrawFaceStrip(false, width);
		DrawFaceStrip(true, width);
		ImGui::Separator();
		DrawFooter();
		DrawSections(true);
	}

	void SignEditorPanel::DrawSections(const bool compact)
	{
		const auto layout = []
		{
			if (EditorUI::SectionHeader("SIGN LAYOUT"))
				Placeholder("One row per coloured segment of each face, to recolour, move or delete it: coming next");
		};
		const auto glyphs = []
		{
			if (EditorUI::SectionHeader("GLYPHS"))
				Placeholder("Glyph tiles in yellow, red, location, distance and symbols: coming next");
		};
		if (compact)
		{
			glyphs();
			layout();
		}
		else
		{
			layout();
			glyphs();
		}
		if (EditorUI::SectionHeader("SIGN LIBRARY"))
			Placeholder("Your saved signs, the same in every project: coming next");
	}

	// -------------------------------------------------------
	// Views

	ImTextureID SignEditorPanel::GetAtlasTexture() const
	{
		return m_Atlas ? UI::GetTextureID(m_Atlas.Get()) : ImTextureID_Invalid;
	}

	void SignEditorPanel::DrawFaceView(const char *id, const bool back, const ImVec2 size)
	{
		const ImVec2 min = ImGui::GetCursorScreenPos();
		const ImVec2 max(min.x + size.x, min.y + size.y);
		ImGui::InvisibleButton(id, size);
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
			SetActiveFace(back);
		EditorUI::ItemTooltip(back ? Text("Click to edit the back") : Text("Click to edit the front"));

		const std::string label = GetViewLabel(back, false);
		SignPreview::Options options;
		options.back = back;
		options.scale = UiScale();
		options.label = label;
		options.outline = m_BackActive == back ? SignPreview::Outline::Active : SignPreview::Outline::Normal;
		SignPreview::DrawSignElevation(ImGui::GetWindowDrawList(), min, max, m_Working.parsed, m_Layout,
			GetAtlasTexture(), options);
	}

	void SignEditorPanel::DrawCompactPreview(const ImVec2 size)
	{
		const float scale = UiScale();
		const ImVec2 min = ImGui::GetCursorScreenPos();
		const ImVec2 max(min.x + size.x, min.y + size.y);
		const ImVec2 insetMin(min.x + std::round(6.0f * scale), min.y + std::round(6.0f * scale));
		const ImVec2 insetMax(insetMin.x + std::round(size.x * 0.36f), insetMin.y + std::round(size.y * 0.32f));
		ImGui::InvisibleButton("##SignPreview", size);
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
		{
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			const bool inInset = mouse.x >= insetMin.x && mouse.x < insetMax.x && mouse.y >= insetMin.y &&
				mouse.y < insetMax.y;
			SetActiveFace(inInset);
		}
		EditorUI::ItemTooltip("Click the sign to edit the front, the corner view to edit the back");

		// The front, its sign kept clear of the inset; then the back, small, in the top-left corner
		ImDrawList *draw = ImGui::GetWindowDrawList();
		const ImTextureID atlas = GetAtlasTexture();
		const std::string frontLabel = GetViewLabel(false, false);
		SignPreview::Options front;
		front.scale = scale;
		front.reserveTop = insetMax.y - min.y;
		front.label = frontLabel;
		front.outline = m_BackActive ? SignPreview::Outline::Normal : SignPreview::Outline::Active;
		SignPreview::DrawSignElevation(draw, min, max, m_Working.parsed, m_Layout, atlas, front);

		const std::string backLabel = GetViewLabel(true, true);
		SignPreview::Options back;
		back.back = true;
		back.inset = true;
		back.scale = scale;
		back.label = backLabel;
		back.outline = m_BackActive ? SignPreview::Outline::Active : SignPreview::Outline::Normal;
		SignPreview::DrawSignElevation(draw, insetMin, insetMax, m_Working.parsed, m_Layout, atlas, back);
	}

	std::string SignEditorPanel::GetViewLabel(const bool back, const bool inset) const
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!inset && m_Working.source && document && *m_Working.source < document->airport.signs.size())
		{
			const double heading = document->airport.signs[*m_Working.source].heading + (back ? 180.0 : 0.0);
			const double wrapped = std::fmod(std::fmod(heading, 360.0) + 360.0, 360.0);
			const int degrees = static_cast<int>(std::lround(wrapped)) % 360;
			// TRANSLATORS: The SIGN EDITOR's views: the face shown and the heading its viewer looks along ("091°")
			return back ? TrF("BACK \xC2\xB7 seen looking {:03}\xC2\xB0", degrees) :
				TrF("FRONT \xC2\xB7 seen looking {:03}\xC2\xB0", degrees);
		}
		// TRANSLATORS: The faces of a sign, in the SIGN EDITOR's views and face strips
		return back ? Tr("BACK") : Tr("FRONT");
	}

	void SignEditorPanel::DrawFaceStrip(const bool back, const float width)
	{
		const float scale = UiScale();
		const float chipHeight = ImGui::GetFontSize() + 6.0f * scale;
		const float height = chipHeight + 8.0f * scale;
		const ImVec2 min = ImGui::GetCursorScreenPos();
		const ImVec2 max(min.x + width, min.y + height);
		ImGui::InvisibleButton(back ? "##BackStrip" : "##FrontStrip", ImVec2(width, height));
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
			SetActiveFace(back);
		EditorUI::ItemTooltip(back ? Text("The back's glyphs: click to edit the back") :
			Text("The front's glyphs: click to edit the front"));

		ImDrawList *draw = ImGui::GetWindowDrawList();
		const bool active = m_BackActive == back;
		draw->AddRectFilled(min, max, ToU32(Palette::Frame), 3.0f);
		draw->AddRect(min, max, ToU32(active ? Palette::Accent : Palette::Border), 3.0f, 0,
			active ? std::max(1.0f, std::round(2.0f * scale)) : 1.0f);
		draw->PushClipRect(min, max, true);

		const float textY = std::round(min.y + (height - ImGui::GetFontSize()) * 0.5f);
		const ImU32 labelColor = ToU32(active ? Palette::Text : Palette::TextLabel);
		float x = min.x + 8.0f * scale;
		draw->AddText(ImVec2(x, textY), labelColor, back ? Tr("BACK") : Tr("FRONT"));
		x += std::max(ImGui::CalcTextSize(Tr("FRONT")).x, ImGui::CalcTextSize(Tr("BACK")).x) + 10.0f * scale;

		const std::vector<XPlane::SignGlyph> &glyphs = (back ? m_Working.parsed.back : m_Working.parsed.front).glyphs;
		if (glyphs.empty())
			draw->AddText(ImVec2(x, textY), ToU32(Palette::TextDisabled), Tr("(empty)"));
		for (const XPlane::SignGlyph &glyph : glyphs)
		{
			const SignPreview::BoxColors colors = SignPreview::ColorsOf(glyph.color);
			const float textWidth = ImGui::CalcTextSize(glyph.name.c_str()).x;
			const float chipWidth = std::max(chipHeight * 0.75f, textWidth + 8.0f * scale);
			const ImVec2 chipMin(x, min.y + 4.0f * scale);
			const ImVec2 chipMax(x + chipWidth, chipMin.y + chipHeight);
			draw->AddRectFilled(chipMin, chipMax, ToU32(colors.background), 2.0f);
			if (colors.framed)
				draw->AddRect(chipMin, chipMax, ToU32(SignPreview::SignYellow()), 2.0f);
			draw->AddText(ImVec2(std::round(x + (chipWidth - textWidth) * 0.5f), textY), ToU32(colors.text),
				glyph.name.c_str());
			x += chipWidth + 2.0f * scale;
		}
		draw->PopClipRect();
	}

	// -------------------------------------------------------
	// Footer

	void SignEditorPanel::DrawFooter()
	{
		// Name, the face's size in metres and the size code
		UI::Fonts::PushFont("SemiBold");
		ImGui::TextUnformatted(m_Working.name.empty() ? Tr("Unnamed sign") : m_Working.name.c_str());
		UI::Fonts::PopFont();
		ImGui::SameLine();
		const float faceHeight = m_Layout.dimensions.faceHeight;
		if (m_Layout.width > 0.0f)
			ImGui::TextDisabled("%s", TrF("{:.2f} m \xC3\x97 {:.2f} m", m_Layout.width, faceHeight).c_str());
		else
			ImGui::TextDisabled("%s", TrF("{:.2f} m high", faceHeight).c_str());
		EditorUI::ItemTooltip("The face's width and height (the housing is a little larger)");
		ImGui::SameLine();
		ImGui::TextDisabled("%s", SizeLabel(m_Working.size).c_str());

		// The text X-Plane reads (apt.dat row 20), read-only but selectable
		std::string shown = m_Working.parsed.IsValid() ? XPlane::WriteSignText(m_Working.parsed) : m_Working.text;
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(Palette::TextLabel));
		ImGui::InputText("##SignText", &shown, ImGuiInputTextFlags_ReadOnly);
		ImGui::PopStyleColor();
		EditorUI::ItemTooltip("The sign's text as written to apt.dat (row 20): select it to copy");

		if (m_Working.parsed.IsValid())
			ImGui::TextColored(ToStyle(VALID), "%s %s", SEDX_ICON_CHECK, Tr("Valid X-Plane sign"));
		else if (XPlane::IsEmptySign(m_Working.parsed))
			ImGui::TextDisabled("%s", Tr("Empty sign: nothing to draw yet"));
		else
		{
			const XPlane::SignError &error = m_Working.parsed.errors.front();
			ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(Palette::Error));
			ImGui::TextWrapped("%s %s", SEDX_ICON_EXCLAMATION_TRIANGLE,
				TrF("Column {}: {}", error.column + 1, error.message).c_str());
			ImGui::PopStyleColor();
		}

		DrawEditingBar();

		// Writing to the scene comes with the placement tool: drawn, not yet enabled
		const std::string update = EditorUI::IconLabel(SEDX_ICON_REFRESH, "Update selected sign");
		const std::string place = EditorUI::IconLabel(SEDX_ICON_MAP_MARKER, "Place in scene");
		ImGui::BeginDisabled();
		ImGui::Button(update.c_str());
		ImGui::EndDisabled();
		EditorUI::ItemTooltip("Write this sign's text and size into the sign selected in the scene (one undo step)");
		ImGui::SameLine();
		ImGui::BeginDisabled();
		ImGui::Button(place.c_str());
		ImGui::EndDisabled();
		EditorUI::ItemTooltip("Click on the ground in the viewport to add this sign there (one undo step)");
	}

	void SignEditorPanel::DrawEditingBar()
	{
		const bool otherSelected = m_SelectedSign && m_SelectedSign != m_Working.source;
		const bool offerLoad = m_Working.dirty && otherSelected;
		if (!m_Working.source && !offerLoad)
			return;

		ImGui::PushStyleColor(ImGuiCol_ChildBg, ToStyle(Palette::AccentDim));
		const ImGuiChildFlags flags = ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding;
		if (ImGui::BeginChild("##EditingBar", ImVec2(0.0f, 0.0f), flags))
		{
			ImGui::AlignTextToFramePadding();
			if (m_Working.source)
			{
				const uint32_t number = *m_Working.source + 1;
				const std::string &airport = m_Working.sourceAirport;
				// TRANSLATORS: The SIGN EDITOR's bar while it edits a sign of the scene: "Sign 37 of KHVN"
				const std::string bar = m_Working.dirty ?
					TrF("Currently editing: Sign {} of {} (changed)", number, airport) :
					TrF("Currently editing: Sign {} of {}", number, airport);
				ImGui::TextUnformatted(bar.c_str());
			}
			else
				ImGui::TextUnformatted(Tr("Another sign is selected in the scene"));
			if (offerLoad)
			{
				const char *load = TrL("Load selected sign");
				const ImGuiStyle &style = ImGui::GetStyle();
				const float button = ImGui::CalcTextSize(load, nullptr, true).x + style.FramePadding.x * 2.0f;
				if (ImGui::GetContentRegionAvail().x - ImGui::GetItemRectSize().x - style.ItemSpacing.x >= button)
					ImGui::SameLine();
				if (ImGui::Button(load))
					LoadSceneSign(*m_SelectedSign);
				EditorUI::ItemTooltip("Replace the working sign, and its changes, with the sign selected in the scene");
			}
		}
		ImGui::EndChild();
		ImGui::PopStyleColor();
	}
}

// -------------------------------------------------------
