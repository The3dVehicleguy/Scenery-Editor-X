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
 * sign_editor_tools.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "sign_editor_panel.h"
#include "sign_preview.h"
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_ui.h>
#include <algorithm>
#include <cmath>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>

// -------------------------------------------------------

/**
 * The SIGN EDITOR's glyph tools: the colour buttons and hint line under the face strips, the glyph palette and the
 * sign layout rows. Each runs an xp_sign edit through SignEditorPanel::ApplyEdit (or a helper built on it), and all of
 * them are disabled while the working text doesn't parse.
 */
namespace SceneryEditorX
{
	using XPlane::SignColor;
	using EditorTheme::ToStyle;
	using EditorTheme::ToU32;
	namespace Palette = EditorTheme::Palette;

	namespace
	{
		/* @brief The four sign colours a glyph can take: name, and what the colour buttons' tooltips say. */
		struct ColorInfo
		{
			SignColor color;
			Msg name;
			Msg tip;
		};

		constexpr ColorInfo COLORS[] =
		{
			{ SignColor::Yellow, Ctx("sign colour", "Yellow"),
				TrNoop("Yellow (@Y): directions. Typed glyphs take it; selected glyphs are recoloured") },
			{ SignColor::Red, Ctx("sign colour", "Red"),
				TrNoop("Red (@R): mandatory instructions. Typed glyphs take it; selected glyphs are recoloured") },
			{ SignColor::Location, Ctx("sign colour", "Location"),
				TrNoop("Location (@L): where the aircraft is, A-Z and 0-9. Typed glyphs take it; selected glyphs are "
					"recoloured") },
			{ SignColor::Distance, Ctx("sign colour", "Distance"),
				TrNoop("Distance remaining (@B): 0-9 only. Typed glyphs take it; selected glyphs are recoloured") },
		};

		/* @brief The palette's tabs: the four colours, then the symbols (which keep their own art). */
		struct PaletteTab
		{
			Msg label;
			SignColor color;
		};

		constexpr PaletteTab TABS[] =
		{
			{ Ctx("sign colour", "Yellow"), SignColor::Yellow }, { Ctx("sign colour", "Red"), SignColor::Red },
			{ Ctx("sign colour", "Location"), SignColor::Location },
			{ Ctx("sign colour", "Distance"), SignColor::Distance },
			{ Ctx("sign glyphs", "Symbols"), SignColor::Fixed }
		};

		/* @brief The sixth tab, shown while a sign kit with glyphs of its own draws the sign. */
		constexpr int KIT_TAB = static_cast<int>(std::size(TABS));
		constexpr Msg KIT_TAB_LABEL = Ctx("sign glyphs", "Kit");

		/* @brief A colour's name, for tooltips ("symbol" for a kit glyph with art of its own). */
		const char *ColorName(const SignColor color)
		{
			for (const PaletteTab &tab : TABS)
			{
				if (tab.color == color && color != SignColor::Fixed)
					return Tr(tab.label);
			}
			return Tr(Ctx("sign glyph colour", "symbol"));
		}

		/* @brief What a glyph that isn't a plain character is, for the palette's tooltips. */
		struct GlyphLabel
		{
			std::string_view name;
			Msg label;
		};

		constexpr GlyphLabel GLYPH_LABELS[] =
		{
			{ "^l", TrNoop("Arrow left") }, { "^r", TrNoop("Arrow right") }, { "^u", TrNoop("Arrow up") },
			{ "^d", TrNoop("Arrow down") }, { "^lu", TrNoop("Arrow up and left") },
			{ "^ru", TrNoop("Arrow up and right") },
			{ "^ld", TrNoop("Arrow down and left") }, { "^rd", TrNoop("Arrow down and right") },
			{ "r1", TrNoop("Roman numeral I") }, { "r2", TrNoop("Roman numeral II") },
			{ "r3", TrNoop("Roman numeral III") },
			{ "|", TrNoop("Divider") }, { "_", TrNoop("Blank space") },
			{ "no-entry", TrNoop("No entry") }, { "critical", TrNoop("ILS critical area boundary") },
			{ "safety", TrNoop("Runway safety area boundary") }, { "hazard", TrNoop("Hazard") }
		};

		const Msg *FindGlyphLabel(const std::string_view name)
		{
			for (const GlyphLabel &entry : GLYPH_LABELS)
			{
				if (entry.name == name)
					return &entry.label;
			}
			return nullptr;
		}

		/* @brief How many roman numerals a glyph draws (r2, r3 repeat the atlas's one I), else 1. */
		int RepeatsOf(const std::string &name)
		{
			return name == "r2" ? 2 : name == "r3" ? 3 : 1;
		}

		ImVec4 Faded(ImVec4 color, const float alpha)
		{
			color.w *= alpha;
			return color;
		}

		/* @brief A colour's swatch: a box in its colours with a sample glyph; the current colour outlined in accent. */
		void DrawSwatch(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const SignColor color, const bool current,
			const bool hovered, const bool enabled, const float scale)
		{
			const SignPreview::BoxColors colors = SignPreview::ColorsOf(color);
			const float alpha = enabled ? 1.0f : 0.4f;
			const float inset = std::round(3.0f * scale);
			const ImVec2 boxMin(min.x + inset, min.y + inset);
			const ImVec2 boxMax(max.x - inset, max.y - inset);
			draw->AddRectFilled(boxMin, boxMax, ToU32(Faded(colors.background, alpha)), 2.0f);
			if (colors.framed)
				draw->AddRect(boxMin, boxMax, ToU32(Faded(SignPreview::SignYellow(), alpha)), 2.0f);
			const char *sample = color == SignColor::Distance ? "1" : color == SignColor::Fixed ? "!" : "A";
			const ImVec2 text = ImGui::CalcTextSize(sample);
			draw->AddText(ImVec2(std::round((boxMin.x + boxMax.x - text.x) * 0.5f),
				std::round((boxMin.y + boxMax.y - text.y) * 0.5f)), ToU32(Faded(colors.text, alpha)), sample);
			if (current)
				draw->AddRect(min, max, ToU32(Palette::Accent), 3.0f, 0, std::max(1.0f, std::round(2.0f * scale)));
			else if (hovered && enabled)
				draw->AddRect(min, max, ToU32(Palette::TextLabel), 3.0f);
		}

		/* @brief The indices first..first+count of a run. */
		std::vector<size_t> IndicesOf(const XPlane::SignRun &run)
		{
			std::vector<size_t> indices;
			for (size_t i = 0; i < run.count; ++i)
				indices.push_back(run.first + i);
			return indices;
		}

		float ButtonWidth(const std::string &label)
		{
			return ImGui::CalcTextSize(label.c_str(), nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
		}
	}

	// -------------------------------------------------------
	// Colour bar and hint

	void SignEditorPanel::DrawEditBar()
	{
		const float scale = UiScale();
		const ImGuiStyle &style = ImGui::GetStyle();
		const bool editable = IsEditable();
		const float size = ImGui::GetFrameHeight();
		ImDrawList *draw = ImGui::GetWindowDrawList();

		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(Tr("Colour"));
		for (const ColorInfo &info : COLORS)
		{
			ImGui::SameLine(0.0f, std::round(3.0f * scale));
			ImGui::PushID(static_cast<int>(info.color));
			ImGui::BeginDisabled(!editable);
			const bool clicked = ImGui::InvisibleButton("##Colour", ImVec2(std::round(size * 1.3f), size));
			ImGui::EndDisabled();
			DrawSwatch(draw, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), info.color, info.color == m_Color,
				ImGui::IsItemHovered(), editable, scale);
			EditorUI::ItemTooltip(editable ? Text(info.tip) : Text("Fix or clear the sign text first"));
			if (clicked)
				ChooseColor(info.color);
			ImGui::PopID();
		}

		// Undo / redo of the working sign at the right end
		const std::string undo = std::string(SEDX_ICON_UNDO) + "##SignUndo";
		const std::string redo = std::string(SEDX_ICON_REPEAT) + "##SignRedo";
		const float buttons = ButtonWidth(undo) + ButtonWidth(redo) + style.ItemSpacing.x;
		ImGui::SameLine();
		const float room = ImGui::GetContentRegionAvail().x;
		if (room > buttons)
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room - buttons);
		ImGui::BeginDisabled(m_Undo.empty());
		if (ImGui::Button(undo.c_str()))
			UndoStep(false);
		ImGui::EndDisabled();
		EditorUI::ItemTooltip("Undo the last change to this sign (Ctrl+Z while this panel has focus)");
		ImGui::SameLine();
		ImGui::BeginDisabled(m_Redo.empty());
		if (ImGui::Button(redo.c_str()))
			UndoStep(true);
		ImGui::EndDisabled();
		EditorUI::ItemTooltip("Redo (Ctrl+Y)");

		DrawHintLine();
	}

	void SignEditorPanel::DrawHintLine()
	{
		if (!m_Hint.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(m_HintWarning ? Palette::Warning : Palette::TextLabel));
			ImGui::TextWrapped("%s %s", m_HintWarning ? SEDX_ICON_EXCLAMATION_TRIANGLE : SEDX_ICON_INFO_CIRCLE,
				m_Hint.c_str());
			ImGui::PopStyleColor();
			return;
		}
		const char *help = !IsEditable() ? Tr("Fix or clear the sign text first: the glyph tools are off") :
			m_KeyboardLive ? (m_BackActive ?
				Tr("Typing into the back: A-Z, 0-9, - . , / * | (a space types _); Tab switches faces, Esc stops") :
				Tr("Typing into the front: A-Z, 0-9, - . , / * | (a space types _); Tab switches faces, Esc stops")) :
			Tr("Click a face strip to type into it; click glyphs to select them, drag them to move them");
		ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(Palette::TextDisabled));
		ImGui::TextWrapped("%s", help);
		ImGui::PopStyleColor();
	}

	// -------------------------------------------------------
	// Palette

	void SignEditorPanel::DrawPalette()
	{
		// The Kit tab while a kit with glyphs of its own draws the sign; gone with it
		const bool kitTab = m_Kit.kit && !m_Kit.kit->GetGlyphNames().empty();
		if (!kitTab && m_PaletteTab == KIT_TAB)
			m_PaletteTab = static_cast<int>(m_Color);
		if (!ImGui::BeginTabBar("##GlyphTabs"))
			return;
		for (int i = 0; i < static_cast<int>(std::size(TABS)); ++i)
		{
			// The bar shows m_PaletteTab (each layout has a bar of its own, which opens on its own tab); only a click
			// chooses a tab, and a click on a colour tab, the open one too, does what that colour's button does
			const ImGuiTabItemFlags flags = i == m_PaletteTab ? ImGuiTabItemFlags_SetSelected : 0;
			const bool open = ImGui::BeginTabItem(TrL(TABS[i].label), nullptr, flags);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
			{
				m_PaletteTab = i;
				if (TABS[i].color != SignColor::Fixed)
					ChooseColor(TABS[i].color);
			}
			if (TABS[i].color != SignColor::Fixed)
				EditorUI::ItemTooltip(COLORS[i].tip);
			else
				EditorUI::ItemTooltip("Symbols with art of their own; they keep it whatever the colour");
			if (!open)
				continue;

			// Every glyph the parser knows (the symbols on their tab); those this colour can't show greyed out
			const SignColor color = TABS[i].color;
			const std::vector<std::string> names = XPlane::GetPaletteGlyphs(color == SignColor::Fixed ?
				SignColor::Fixed : SignColor::Yellow);
			const float height = std::round(30.0f * UiScale());
			const float spacing = std::round(3.0f * UiScale());
			const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
			float lastRight = 0.0f;
			for (size_t n = 0; n < names.size(); ++n)
			{
				const float width = PaletteTileWidth(names[n], color, height);
				if (n > 0 && lastRight + spacing + width <= right)
					ImGui::SameLine(0.0f, spacing);
				ImGui::PushID(static_cast<int>(n));
				DrawPaletteTile(names[n], color, height);
				ImGui::PopID();
				lastRight = ImGui::GetItemRectMax().x;
			}
			ImGui::EndTabItem();
		}
		// The kit's own glyphs, after X-Plane's
		if (kitTab)
		{
			const ImGuiTabItemFlags flags = m_PaletteTab == KIT_TAB ? ImGuiTabItemFlags_SetSelected : 0;
			const bool open = ImGui::BeginTabItem(TrL(KIT_TAB_LABEL), nullptr, flags);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
				m_PaletteTab = KIT_TAB;
			// TRANSLATORS: The SIGN EDITOR's Kit tab tooltip; {} is the name of the sign's kit
			EditorUI::ItemTooltip(TrF("The glyphs of the sign kit {} that X-Plane's signs don't have", m_Kit.name));
			if (open)
			{
				DrawKitPalette();
				ImGui::EndTabItem();
			}
		}
		ImGui::EndTabBar();
	}

	float SignEditorPanel::PaletteTileWidth(const std::string &name, const SignColor color, const float height) const
	{
		const float scale = UiScale();
		const float pad = std::round(4.0f * scale);
		float art = ImGui::CalcTextSize(name.c_str()).x + 4.0f * scale;		// Labelled boxes, greyed tiles
		if (m_Atlas && XPlane::CanShowGlyph(name, color))
		{
			const XPlane::SignAtlasRect uv = XPlane::GetGlyphAtlasRect(name, color);
			const float cell = (height - 2.0f * pad) * (uv.s1 - uv.s0) * m_AtlasAspect / std::max(1e-6f, uv.t1 - uv.t0);
			const int repeats = RepeatsOf(name);
			art = cell * static_cast<float>(repeats) - cell * (15.0f / 64.0f) * static_cast<float>(repeats - 1);
		}
		return std::max(std::round(height * 0.8f), std::round(art + 2.0f * pad));
	}

	void SignEditorPanel::DrawPaletteTile(const std::string &name, const SignColor color, const float height)
	{
		const float scale = UiScale();
		const bool editable = IsEditable();
		const bool showable = XPlane::CanShowGlyph(name, color);
		// With a sign kit, what it has art for in this colour at the sign's size
		std::string kitWhy;
		const bool kitShows = !showable || !m_Kit.kit ||
			XPlane::CanKitShowGlyph(*m_Kit.kit, name, color, m_Working.size, &kitWhy);
		const bool enabled = editable && showable && kitShows;
		const float width = PaletteTileWidth(name, color, height);

		ImGui::BeginDisabled(!enabled);
		const bool clicked = ImGui::InvisibleButton("##Tile", ImVec2(width, height));
		ImGui::EndDisabled();
		const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();

		ImDrawList *draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(min, max, ToU32(Faded(hovered && enabled ? Palette::FrameHovered : Palette::Frame,
			enabled ? 1.0f : 0.5f)), 3.0f);
		const float pad = std::round(4.0f * scale);
		const ImTextureID atlas = GetAtlasTexture();
		if (enabled && atlas != ImTextureID_Invalid)
		{
			// X-Plane's art, flipped rows like the views (t1 is the top); r2 / r3 repeat the I as the sign does
			const XPlane::SignAtlasRect uv = XPlane::GetGlyphAtlasRect(name, color);
			const float artHeight = height - 2.0f * pad;
			const float cell = artHeight * (uv.s1 - uv.s0) * m_AtlasAspect / std::max(1e-6f, uv.t1 - uv.t0);
			const int repeats = RepeatsOf(name);
			const float step = repeats > 1 ? cell * (1.0f - 15.0f / 64.0f) : cell;
			const float art = step * static_cast<float>(repeats - 1) + cell;
			float x = std::round(min.x + (width - art) * 0.5f);
			for (int k = 0; k < repeats; ++k, x += step)
			{
				draw->AddImage(atlas, ImVec2(x, min.y + pad), ImVec2(x + cell, max.y - pad), ImVec2(uv.s0, uv.t1),
					ImVec2(uv.s1, uv.t0));
			}
		}
		else
		{
			// No atlas: a box in the glyph's colours with its name; greyed: the name, dim
			const SignPreview::BoxColors colors = SignPreview::ColorsOf(color);
			const ImVec2 boxMin(min.x + pad * 0.5f, min.y + pad);
			const ImVec2 boxMax(max.x - pad * 0.5f, max.y - pad);
			if (enabled)
			{
				draw->AddRectFilled(boxMin, boxMax, ToU32(colors.background), 2.0f);
				if (colors.framed)
					draw->AddRect(boxMin, boxMax, ToU32(SignPreview::SignYellow()), 2.0f);
			}
			const ImVec2 text = ImGui::CalcTextSize(name.c_str());
			const ImVec2 textPos(std::round((min.x + max.x - text.x) * 0.5f),
				std::round((min.y + max.y - text.y) * 0.5f));
			draw->AddText(textPos, ToU32(enabled ? colors.text : Palette::TextDisabled), name.c_str());
		}
		if (hovered && enabled)
			draw->AddRect(min, max, ToU32(Palette::Accent), 3.0f);

		if (!editable)
			EditorUI::ItemTooltip("Fix or clear the sign text first");
		else if (!showable && color == SignColor::Location)
			EditorUI::ItemTooltip("Location signs show A-Z, 0-9 and the divider only");
		else if (!showable)
			EditorUI::ItemTooltip("Distance remaining signs show 0-9 only");
		else if (!kitShows)
		{
			// TRANSLATORS: A greyed glyph tile's tooltip; {} says, in English, why the sign's kit can't show it
			EditorUI::ItemTooltip(TrF("Not in this sign's kit: {}", XPlane::DescribeKitLayoutError(m_Kit.id, kitWhy)));
		}
		else if (hovered)
		{
			const Msg *label = FindGlyphLabel(name);
			// TRANSLATORS: A glyph tile's tooltip in the SIGN EDITOR: "Insert Arrow up and left (^lu) at the cursor"
			EditorUI::ItemTooltip(label ? TrF("Insert {} ({}) at the cursor", Tr(*label), name) :
				TrF("Insert {} at the cursor", name));
		}
		if (clicked && enabled)
			InsertAtCursor(name, color);
	}

	void SignEditorPanel::DrawKitPalette()
	{
		UpdateKitTiles();
		if (m_KitTiles.empty())
			return;
		const float scale = UiScale();
		const bool editable = IsEditable();
		const float height = std::round(30.0f * scale);
		const float spacing = std::round(3.0f * scale);
		const float pad = std::round(4.0f * scale);
		const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		const ImTextureID texture = GetKitTexture();
		ImDrawList *draw = ImGui::GetWindowDrawList();
		float lastRight = 0.0f;
		for (size_t n = 0; n < m_KitTiles.size(); ++n)
		{
			const KitTile &tile = m_KitTiles[n];
			const std::string braced = "{" + tile.name + "}";

			// As wide as the piece's art at the tile's height (its name when it has none)
			float art = ImGui::CalcTextSize(braced.c_str()).x + 4.0f * scale;
			if (tile.enabled && !tile.sign.elevation.front.glyphs.empty())
			{
				const XPlane::SignKitGlyphSpan &span = tile.sign.elevation.front.glyphs.front();
				if (span.y1 > span.y0)
					art = (height - 2.0f * pad) * (span.x1 - span.x0) / (span.y1 - span.y0);
			}
			const float width = std::max(std::round(height * 0.8f), std::round(art + 2.0f * pad));
			if (n > 0 && lastRight + spacing + width <= right)
				ImGui::SameLine(0.0f, spacing);
			ImGui::PushID(static_cast<int>(n));

			const bool enabled = editable && tile.enabled;
			ImGui::BeginDisabled(!enabled);
			const bool clicked = ImGui::InvisibleButton("##KitTile", ImVec2(width, height));
			ImGui::EndDisabled();
			const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
			const ImVec2 min = ImGui::GetItemRectMin();
			const ImVec2 max = ImGui::GetItemRectMax();
			draw->AddRectFilled(min, max, ToU32(Faded(hovered && enabled ? Palette::FrameHovered : Palette::Frame,
				enabled ? 1.0f : 0.5f)), 3.0f);
			const bool drawn = enabled &&
				SignPreview::DrawKitGlyph(draw, ImVec2(min.x + pad, min.y + pad), ImVec2(max.x - pad, max.y - pad),
					tile.sign, 0, texture);
			if (!drawn)
			{
				const ImVec2 text = ImGui::CalcTextSize(braced.c_str());
				draw->AddText(ImVec2(std::round((min.x + max.x - text.x) * 0.5f),
					std::round((min.y + max.y - text.y) * 0.5f)),
					ToU32(enabled ? Palette::Text : Palette::TextDisabled), braced.c_str());
			}
			if (hovered && enabled)
				draw->AddRect(min, max, ToU32(Palette::Accent), 3.0f);

			if (!editable)
				EditorUI::ItemTooltip("Fix or clear the sign text first");
			else if (!tile.enabled)
			{
				// TRANSLATORS: A greyed Kit tile's tooltip: the sign's size code, then why (in English)
				EditorUI::ItemTooltip(TrF("The kit can't show it at size {}: {}", m_Working.size, tile.why));
			}
			else if (hovered)
			{
				// TRANSLATORS: A Kit tile's tooltip: "Insert {half} (Distance) at the cursor" (the glyph as it is
				// written in the sign's text, the colour it goes in)
				EditorUI::ItemTooltip(TrF("Insert {} ({}) at the cursor", braced, ColorName(tile.color)));
			}
			if (clicked && enabled)
				InsertAtCursor(tile.name, tile.color);
			ImGui::PopID();
			lastRight = ImGui::GetItemRectMax().x;
		}
	}

	// -------------------------------------------------------
	// Sign layout rows

	void SignEditorPanel::DrawLayoutRows()
	{
		const bool editable = IsEditable();
		const std::string swap = EditorUI::IconLabel(SEDX_ICON_EXCHANGE, "Swap faces");
		const std::string clear = EditorUI::IconLabel(SEDX_ICON_ERASER, "Clear face");
		ImGui::BeginDisabled(!editable);
		if (ImGui::Button(swap.c_str()) && ApplyEdit([](XPlane::SignText &text) { return XPlane::SwapFaces(text); }))
		{
			m_Cursor = ActiveFace().glyphs.size();
			ClearSelection();
		}
		EditorUI::ItemTooltip(editable ? Text("Swap the front and the back") :
			Text("Fix or clear the sign text first"));
		if (ImGui::GetContentRegionAvail().x - ImGui::GetItemRectSize().x - ImGui::GetStyle().ItemSpacing.x >=
			ButtonWidth(clear))
			ImGui::SameLine();
		const bool back = m_BackActive;
		if (ImGui::Button(clear.c_str()) &&
			ApplyEdit([back](XPlane::SignText &text) { return XPlane::ClearFace(text, back); }))
		{
			m_Cursor = 0;
			ClearSelection();
		}
		if (!editable)
			EditorUI::ItemTooltip("Fix or clear the sign text first");
		else
			EditorUI::ItemTooltip(back ? Text("Remove every glyph of the back (the face being edited)") :
				Text("Remove every glyph of the front (the face being edited)"));
		ImGui::EndDisabled();

		// One row per run, the front's then the back's; a change stops the rows until the next frame
		for (const bool face : { false, true })
		{
			ImGui::Spacing();
			ImGui::TextDisabled("%s", face ? Tr("BACK") : Tr("FRONT"));
			const std::vector<XPlane::SignRun> runs = XPlane::GetSignRuns(FaceOf(face));
			if (runs.empty())
			{
				ImGui::Indent();
				ImGui::TextDisabled("%s", Tr("(empty)"));
				ImGui::Unindent();
			}
			for (size_t i = 0; i < runs.size(); ++i)
			{
				if (DrawRunRow(face, runs, i))
					return;
			}
		}
	}

	bool SignEditorPanel::DrawRunRow(const bool back, const std::vector<XPlane::SignRun> &runs, const size_t index)
	{
		const XPlane::SignRun run = runs[index];
		const std::vector<XPlane::SignGlyph> &glyphs = FaceOf(back).glyphs;
		if (run.first + run.count > glyphs.size())
			return true;
		const float scale = UiScale();
		const ImGuiStyle &style = ImGui::GetStyle();
		const bool editable = IsEditable();
		const bool symbol = run.color == SignColor::Fixed;
		const float height = ImGui::GetFrameHeight();
		const ImVec2 rowMin = ImGui::GetCursorScreenPos();
		const ImVec2 rowMax(rowMin.x + ImGui::GetContentRegionAvail().x, rowMin.y + height);
		ImDrawList *draw = ImGui::GetWindowDrawList();

		// The row under the mouse, its glyphs outlined in the strips and views too
		if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(rowMin, rowMax))
		{
			draw->AddRectFilled(rowMin, rowMax, ToU32(Palette::FrameHovered), 3.0f);
			m_HoveredRun = RunHighlight{ back, run.first, run.count };
		}
		ImGui::PushID(back ? 1 : 0);
		ImGui::PushID(static_cast<int>(index));
		bool changed = false;

		// Its colour (a list of the four; symbols keep theirs)
		ImGui::BeginDisabled(!editable || symbol);
		if (ImGui::InvisibleButton("##Colour", ImVec2(std::round(height * 1.3f), height)))
			ImGui::OpenPopup("##RunColours");
		ImGui::EndDisabled();
		const ImVec2 swatchMax = ImGui::GetItemRectMax();
		DrawSwatch(draw, ImGui::GetItemRectMin(), swatchMax, run.color, false, ImGui::IsItemHovered(),
			editable && !symbol, scale);
		if (editable && !symbol)
		{
			// A small corner arrow: the swatch opens a list
			const float arrow = std::round(4.0f * scale);
			draw->AddTriangleFilled(ImVec2(swatchMax.x - 1.0f, swatchMax.y - 1.0f - arrow),
				ImVec2(swatchMax.x - 1.0f, swatchMax.y - 1.0f), ImVec2(swatchMax.x - 1.0f - arrow, swatchMax.y - 1.0f),
				ToU32(Palette::Text));
		}
		if (!editable)
			EditorUI::ItemTooltip("Fix or clear the sign text first");
		else
			EditorUI::ItemTooltip(symbol ? Text("Symbols keep their own colours") :
				Text("Change this segment's colour"));
		if (ImGui::BeginPopup("##RunColours"))
		{
			for (const ColorInfo &info : COLORS)
			{
				if (ImGui::Selectable(TrL(info.name), info.color == run.color) && info.color != run.color)
				{
					RecolorGlyphs(back, IndicesOf(run), info.color);
					changed = true;
				}
			}
			ImGui::EndPopup();
		}

		// Its glyphs, in the room the buttons leave
		const float button = height;
		const float buttons = button * 3.0f + style.ItemSpacing.x * 2.0f;
		ImGui::SameLine(0.0f, std::round(6.0f * scale));
		const ImVec2 chipsMin = ImGui::GetCursorScreenPos();
		const float chipsWidth = std::max(1.0f, rowMax.x - chipsMin.x - buttons - style.ItemSpacing.x);
		ImGui::Dummy(ImVec2(chipsWidth, height));
		const float chipHeight = std::round(height - 6.0f * scale);
		draw->PushClipRect(chipsMin, ImVec2(chipsMin.x + chipsWidth, chipsMin.y + height), true);
		float x = chipsMin.x;
		for (size_t k = 0; !changed && k < run.count; ++k)		// A recolour may have taken a divider away
		{
			x += DrawGlyphChip(draw, ImVec2(x, chipsMin.y + std::round(3.0f * scale)), chipHeight,
				glyphs[run.first + k], editable ? 1.0f : 0.45f) + std::round(2.0f * scale);
		}
		draw->PopClipRect();

		// Move it before the previous run / after the next one, or delete it
		const std::string left = std::string(SEDX_ICON_CHEVRON_LEFT) + "##Left";
		const std::string right = std::string(SEDX_ICON_CHEVRON_RIGHT) + "##Right";
		const std::string remove = std::string(SEDX_ICON_TRASH_O) + "##Delete";
		ImGui::SameLine();
		ImGui::BeginDisabled(!editable || index == 0);
		if (ImGui::Button(left.c_str(), ImVec2(button, height)))
		{
			MoveGlyphsTo(back, IndicesOf(run), back, runs[index - 1].first);
			changed = true;
		}
		ImGui::EndDisabled();
		EditorUI::ItemTooltip(editable ? Text("Move this segment left") : Text("Fix or clear the sign text first"));
		ImGui::SameLine();
		ImGui::BeginDisabled(!editable || index + 1 >= runs.size());
		if (ImGui::Button(right.c_str(), ImVec2(button, height)))
		{
			MoveGlyphsTo(back, IndicesOf(run), back, runs[index + 1].first + runs[index + 1].count);
			changed = true;
		}
		ImGui::EndDisabled();
		EditorUI::ItemTooltip(editable ? Text("Move this segment right") : Text("Fix or clear the sign text first"));
		ImGui::SameLine();
		ImGui::BeginDisabled(!editable);
		if (ImGui::Button(remove.c_str(), ImVec2(button, height)))
		{
			const std::vector<size_t> indices = IndicesOf(run);
			if (ApplyEdit([&](XPlane::SignText &text) { return XPlane::RemoveGlyphs(text, back, indices); }))
			{
				SetActiveFace(back);
				m_Cursor = run.first;
				ClearSelection();
				ClampEditState();
			}
			changed = true;
		}
		ImGui::EndDisabled();
		EditorUI::ItemTooltip(editable ? Text("Delete this segment") : Text("Fix or clear the sign text first"));

		ImGui::PopID();
		ImGui::PopID();
		return changed;
	}
}

// -------------------------------------------------------
