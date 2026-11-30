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
	using XPlane::SignColor;
	using EditorTheme::ToStyle;
	using EditorTheme::ToU32;
	namespace Palette = EditorTheme::Palette;

	namespace
	{
		constexpr const char *LOG_TAG = "SignEditor";
		constexpr float WIDE_LAYOUT_WIDTH = 900.0f;		// Three columns from this width (at 100 % UI scale)
		constexpr int FLOAT_SETTLE_FRAMES = 120;		// --sign-editor-float holds the window this long per size

		// The elevation, flat colours (sRGB)
		constexpr ImVec4 SKY_TOP = { 0.357f, 0.529f, 0.710f, 1.0f };				// #5B87B5
		constexpr ImVec4 SKY_HORIZON = { 0.663f, 0.761f, 0.847f, 1.0f };			// #A9C2D8
		constexpr ImVec4 GROUND_TOP = { 0.349f, 0.396f, 0.290f, 1.0f };				// #59654A
		constexpr ImVec4 GROUND_BOTTOM = { 0.275f, 0.314f, 0.227f, 1.0f };			// #46503A
		constexpr ImVec4 PAD = { 0.710f, 0.690f, 0.643f, 1.0f };					// #B5B0A4 concrete
		constexpr ImVec4 PAD_EDGE = { 0.420f, 0.404f, 0.369f, 1.0f };				// #6B675E
		constexpr ImVec4 LEG = { 0.231f, 0.231f, 0.231f, 1.0f };					// #3B3B3B
		constexpr ImVec4 HOUSING = { 0.290f, 0.290f, 0.290f, 1.0f };				// #4A4A4A
		constexpr ImVec4 HOUSING_UNDERSIDE = { 0.173f, 0.173f, 0.173f, 1.0f };		// #2C2C2C
		constexpr ImVec4 FACE_EMPTY = { 0.102f, 0.102f, 0.102f, 1.0f };				// #1A1A1A the dark panel
		constexpr ImVec4 TAG_BACK = { 0.0f, 0.0f, 0.0f, 0.78f };
		constexpr ImVec4 TAG_TEXT = { 0.949f, 0.949f, 0.949f, 1.0f };
		constexpr ImVec4 VALID = { 0.420f, 0.769f, 0.471f, 1.0f };					// #6BC478

		// Glyph boxes (no atlas) and the face strips' chips
		constexpr ImVec4 SIGN_YELLOW = { 0.949f, 0.761f, 0.188f, 1.0f };
		constexpr ImVec4 SIGN_RED = { 0.769f, 0.086f, 0.110f, 1.0f };
		constexpr ImVec4 SIGN_BLACK = { 0.067f, 0.067f, 0.067f, 1.0f };
		constexpr ImVec4 SIGN_WHITE = { 0.949f, 0.949f, 0.949f, 1.0f };
		constexpr ImVec4 SIGN_SYMBOL = { 0.431f, 0.431f, 0.431f, 1.0f };

		/* @brief The requests of the command line flags, taken by the panel. */
		std::optional<std::string> s_RequestedText;
		float s_FloatWidth = 0.0f;

		/* @brief Background and text of a glyph's box; location glyphs are framed in yellow. */
		struct BoxColors
		{
			ImVec4 background;
			ImVec4 text;
			bool framed = false;
		};

		/* @brief The colours a glyph of a colour is drawn in. */
		BoxColors ColorsOf(const SignColor color)
		{
			switch (color)
			{
				case SignColor::Yellow:		return { SIGN_YELLOW, SIGN_BLACK };
				case SignColor::Red:		return { SIGN_RED, SIGN_WHITE };
				case SignColor::Location:	return { SIGN_BLACK, SIGN_YELLOW, true };
				case SignColor::Distance:	return { SIGN_BLACK, SIGN_WHITE };
				default:					return { SIGN_SYMBOL, SIGN_WHITE };
			}
		}

		/* @brief Colours whose runs have margins at their ends (location frames and symbols have none). */
		bool HasMargins(const SignColor color)
		{
			return color == SignColor::Yellow || color == SignColor::Red || color == SignColor::Distance;
		}

		/* @brief Text on a dark rounded backing, its top-left at pos. */
		void DrawTag(ImDrawList *draw, const ImVec2 &pos, const char *text, const ImVec4 &color, const float pad)
		{
			const ImVec2 size = ImGui::CalcTextSize(text);
			draw->AddRectFilled(ImVec2(pos.x - pad, pos.y - pad * 0.5f),
				ImVec2(pos.x + size.x + pad, pos.y + size.y + pad * 0.5f), ToU32(TAG_BACK), 3.0f);
			draw->AddText(pos, ToU32(color), text);
		}

		/* @brief Text in the bottom-right corner of a view. */
		void DrawCornerTag(ImDrawList *draw, const ImVec2 &max, const std::string &text, const float scale)
		{
			const ImVec2 size = ImGui::CalcTextSize(text.c_str());
			DrawTag(draw, ImVec2(max.x - size.x - 10.0f * scale, max.y - size.y - 6.0f * scale), text.c_str(), TAG_TEXT,
				4.0f * scale);
		}

		/* @brief A rectangle's outline drawn inside it. */
		void DrawOutline(ImDrawList *draw, const ImVec2 &min, const ImVec2 &max, const ImVec4 &color,
			const float thickness)
		{
			const float half = thickness * 0.5f;
			draw->AddRect(ImVec2(min.x + half, min.y + half), ImVec2(max.x - half, max.y - half), ToU32(color), 0.0f, 0,
				thickness);
		}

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

	bool SignEditorPanel::IsEmptySign() const
	{
		// The parser's own wording for "nothing on the sign", so this never drifts from it
		static const std::string emptyText = XPlane::ParseSignText("").errors.front().message;
		static const std::string noGlyphs = XPlane::ParseSignText("{@Y}").errors.front().message;
		const XPlane::SignText &parsed = m_Working.parsed;
		if (!parsed.front.glyphs.empty() || !parsed.back.glyphs.empty())
			return false;
		return std::ranges::all_of(parsed.errors, [](const XPlane::SignError &error)
		{
			return error.message == emptyText || error.message == noGlyphs;
		});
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

	void SignEditorPanel::DrawFaceView(const char *id, const bool back, const ImVec2 size)
	{
		const float scale = UiScale();
		const ImVec2 min = ImGui::GetCursorScreenPos();
		const ImVec2 max(min.x + size.x, min.y + size.y);
		ImGui::InvisibleButton(id, size);
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
			SetActiveFace(back);
		EditorUI::ItemTooltip(back ? Text("Click to edit the back") : Text("Click to edit the front"));

		ImDrawList *draw = ImGui::GetWindowDrawList();
		draw->PushClipRect(min, max, true);
		DrawElevation(draw, min, max, back, false, 0.0f);
		DrawCornerTag(draw, max, GetViewLabel(back, false), scale);
		draw->PopClipRect();
		const bool active = m_BackActive == back;
		DrawOutline(draw, min, max, active ? Palette::Accent : Palette::Border,
			active ? std::max(1.0f, std::round(2.0f * scale)) : 1.0f);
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
		const float accent = std::max(1.0f, std::round(2.0f * scale));
		draw->PushClipRect(min, max, true);
		DrawElevation(draw, min, max, false, false, insetMax.y - min.y);
		DrawCornerTag(draw, max, GetViewLabel(false, false), scale);
		draw->PushClipRect(insetMin, insetMax, true);
		DrawElevation(draw, insetMin, insetMax, true, true, 0.0f);
		DrawTag(draw, ImVec2(insetMin.x + 4.0f * scale, insetMin.y + 3.0f * scale), GetViewLabel(true, true).c_str(),
			TAG_TEXT, 2.0f * scale);
		draw->PopClipRect();
		DrawOutline(draw, insetMin, insetMax, m_BackActive ? Palette::Accent : Palette::Border,
			m_BackActive ? accent : 1.0f);
		draw->PopClipRect();
		DrawOutline(draw, min, max, m_BackActive ? Palette::Border : Palette::Accent, m_BackActive ? 1.0f : accent);
	}

	void SignEditorPanel::DrawElevation(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const bool back,
		const bool inset, const float reserveTop) const
	{
		const float scale = UiScale();
		const float width = max.x - min.x;
		const float height = max.y - min.y;
		const float groundY = std::floor(min.y + height * 0.8f);
		const ImU32 skyTop = ToU32(SKY_TOP), skyHorizon = ToU32(SKY_HORIZON);
		const ImU32 groundTop = ToU32(GROUND_TOP), groundBottom = ToU32(GROUND_BOTTOM);
		draw->AddRectFilledMultiColor(min, ImVec2(max.x, groundY), skyTop, skyTop, skyHorizon, skyHorizon);
		draw->AddRectFilledMultiColor(ImVec2(min.x, groundY), max, groundTop, groundTop, groundBottom, groundBottom);

		if (!m_Working.parsed.IsValid() && !IsEmptySign())
		{
			DrawErrors(draw, ImVec2(min.x, min.y + reserveTop), ImVec2(max.x, groundY));
			return;
		}

		// Both faces share the layout's width (an empty sign gets a stand-in), fitted with margins and sky above
		const XPlane::SignDimensions &size = m_Layout.dimensions;
		const float signWidth = m_Layout.width > 0.0f ? m_Layout.width : size.faceHeight * 2.0f;
		const float border = std::round((inset ? 2.0f : 5.0f) * scale);		// The housing beyond the face
		const float padHeight = std::max(2.0f, std::round((inset ? 2.0f : 4.0f) * scale));
		const float edge = std::max(1.0f, std::round(2.0f * scale));
		const float margin = std::max(8.0f * scale, width * 0.08f);
		const float top = min.y + reserveTop + height * (inset ? 0.06f : 0.10f);
		const float padTop = groundY - padHeight;
		float pixelsPerMetre = (width - 2.0f * (margin + border)) / signWidth;
		pixelsPerMetre = std::min(pixelsPerMetre, (padTop - top - 2.0f * border) / (size.faceBottom + size.faceHeight));
		pixelsPerMetre = std::max(pixelsPerMetre, 1.0f);

		const float faceWidth = signWidth * pixelsPerMetre;
		const float faceLeft = std::round(min.x + (width - faceWidth) * 0.5f);
		const float faceRight = faceLeft + faceWidth;
		const float faceBottom = std::round(padTop - size.faceBottom * pixelsPerMetre);
		const float faceTop = faceBottom - size.faceHeight * pixelsPerMetre;

		// The concrete pad's edge: a thin light strip over a darker line, a little wider than the housing
		const float padLeft = faceLeft - border - std::max(6.0f * scale, 0.25f * pixelsPerMetre);
		const float padRight = faceRight + (faceLeft - padLeft);
		draw->AddRectFilled(ImVec2(padLeft, padTop), ImVec2(padRight, groundY), ToU32(PAD));
		draw->AddRectFilled(ImVec2(padLeft, groundY), ImVec2(padRight, groundY + edge), ToU32(PAD_EDGE));

		// Two legs at 16 % and 84 % of the width, from the pad up to the housing
		const float legWidth = std::max(2.0f, 0.06f * pixelsPerMetre);
		if (faceBottom + border < padTop)
		{
			for (const float at : { 0.16f, 0.84f })
			{
				const float x = faceLeft + faceWidth * at;
				draw->AddRectFilled(ImVec2(std::round(x - legWidth * 0.5f), faceBottom + border),
					ImVec2(std::round(x + legWidth * 0.5f), padTop), ToU32(LEG));
			}
		}

		// The housing, a little larger than the face, with a darker strip along its underside
		draw->AddRectFilled(ImVec2(faceLeft - border, faceTop - border),
			ImVec2(faceRight + border, faceBottom + border), ToU32(HOUSING));
		draw->AddRectFilled(ImVec2(faceLeft - border, faceBottom), ImVec2(faceRight + border, faceBottom + border),
			ToU32(HOUSING_UNDERSIDE));

		DrawFace(draw, ImVec2(faceLeft, faceTop), ImVec2(faceRight, faceBottom), pixelsPerMetre, back, inset);
	}

	void SignEditorPanel::DrawFace(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const float pixelsPerMetre,
		const bool back, const bool inset) const
	{
		const XPlane::SignFaceLayout &face = back ? m_Layout.back : m_Layout.front;
		const XPlane::SignSide &side = back ? m_Working.parsed.back : m_Working.parsed.front;
		if (face.quads.empty())
		{
			draw->AddRectFilled(min, max, ToU32(FACE_EMPTY));
			const char *empty = Tr("Empty sign");
			const ImVec2 size = ImGui::CalcTextSize(empty);
			const ImVec2 at(std::round((min.x + max.x - size.x) * 0.5f), std::round((min.y + max.y - size.y) * 0.5f));
			if (!inset && size.x < max.x - min.x && size.y < max.y - min.y)
				draw->AddText(at, ToU32(Palette::TextDisabled), empty);
			return;
		}

		// X-Plane's art, the quads the 3D sign uses; rows are flipped on load, so t1 is the top of a quad
		const ImTextureID texture = m_Atlas ? UI::GetTextureID(m_Atlas.Get()) : ImTextureID_Invalid;
		if (texture != ImTextureID_Invalid)
		{
			for (const XPlane::SignQuad &quad : face.quads)
			{
				draw->AddImage(texture, ImVec2(min.x + quad.x0 * pixelsPerMetre, min.y),
					ImVec2(min.x + quad.x1 * pixelsPerMetre, max.y), ImVec2(quad.uv.s0, quad.uv.t1),
					ImVec2(quad.uv.s1, quad.uv.t0));
			}
			return;
		}

		// No atlas: a box per glyph in its colours with its name (r2 / r3 span several quads: one box); a run's margin
		// takes its run's colour, the fill that centres a shorter face stays dark
		const std::vector<XPlane::SignQuad> &quads = face.quads;
		const auto glyphOf = [&](const size_t q) -> const XPlane::SignGlyph *
		{
			const int glyph = quads[q].glyph;
			return glyph >= 0 && static_cast<size_t>(glyph) < side.glyphs.size() ? &side.glyphs[glyph] : nullptr;
		};
		for (size_t q = 0; q < quads.size();)
		{
			const XPlane::SignGlyph *glyph = glyphOf(q);
			size_t end = q + 1;
			while (glyph && end < quads.size() && quads[end].glyph == quads[q].glyph)
				++end;

			const XPlane::SignGlyph *before = q > 0 ? glyphOf(q - 1) : nullptr;
			const XPlane::SignGlyph *after = end < quads.size() ? glyphOf(end) : nullptr;
			BoxColors colors = { FACE_EMPTY, SIGN_WHITE };
			if (glyph)
				colors = ColorsOf(glyph->color);
			else if (before && HasMargins(before->color))
				colors = ColorsOf(before->color);
			else if (after && HasMargins(after->color))
				colors = ColorsOf(after->color);

			const ImVec2 boxMin(min.x + quads[q].x0 * pixelsPerMetre, min.y);
			const ImVec2 boxMax(min.x + quads[end - 1].x1 * pixelsPerMetre, max.y);
			draw->AddRectFilled(boxMin, boxMax, ToU32(colors.background));
			if (glyph)
			{
				if (colors.framed)
					draw->AddRect(ImVec2(boxMin.x + 1.0f, boxMin.y + 1.0f), ImVec2(boxMax.x - 1.0f, boxMax.y - 1.0f),
						ToU32(SIGN_YELLOW));
				const ImVec2 size = ImGui::CalcTextSize(glyph->name.c_str());
				if (size.x <= boxMax.x - boxMin.x && size.y <= boxMax.y - boxMin.y)
				{
					const ImVec2 at(std::round((boxMin.x + boxMax.x - size.x) * 0.5f),
						std::round((boxMin.y + boxMax.y - size.y) * 0.5f));
					draw->AddText(at, ToU32(colors.text), glyph->name.c_str());
				}
			}
			q = end;
		}
	}

	void SignEditorPanel::DrawErrors(ImDrawList *draw, const ImVec2 min, const ImVec2 max) const
	{
		const float scale = UiScale();
		const std::vector<XPlane::SignError> &errors = m_Working.parsed.errors;
		std::vector<std::string> lines;
		// TRANSLATORS: A problem in a sign's text and where it is: "Column 4: Unknown glyph"
		for (size_t i = 0; i < errors.size() && i < 3; ++i)
			lines.push_back(TrF("Column {}: {}", errors[i].column + 1, errors[i].message));
		if (const auto more = static_cast<int64_t>(errors.size()) - 3; more > 0)
			lines.push_back(TrNF("and {} more problem", "and {} more problems", more));

		const float step = ImGui::GetTextLineHeight() + 6.0f * scale;
		float y = std::round((min.y + max.y - step * static_cast<float>(lines.size())) * 0.5f);
		for (const std::string &line : lines)
		{
			const ImVec2 size = ImGui::CalcTextSize(line.c_str());
			const float x = std::max(min.x + 8.0f * scale, std::round((min.x + max.x - size.x) * 0.5f));
			DrawTag(draw, ImVec2(x, y), line.c_str(), Palette::Error, 4.0f * scale);
			y += step;
		}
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
			const BoxColors colors = ColorsOf(glyph.color);
			const float textWidth = ImGui::CalcTextSize(glyph.name.c_str()).x;
			const float chipWidth = std::max(chipHeight * 0.75f, textWidth + 8.0f * scale);
			const ImVec2 chipMin(x, min.y + 4.0f * scale);
			const ImVec2 chipMax(x + chipWidth, chipMin.y + chipHeight);
			draw->AddRectFilled(chipMin, chipMax, ToU32(colors.background), 2.0f);
			if (colors.framed)
				draw->AddRect(chipMin, chipMax, ToU32(SIGN_YELLOW), 2.0f);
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
		else if (IsEmptySign())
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
