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
 * sign_editor_strips.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "sign_editor_panel.h"
#include "sign_preview.h"
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_ui.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <SceneryEditorX/renderer/ui/source/imgui/imgui_internal.h>

// -------------------------------------------------------

/**
 * The SIGN EDITOR's face strips: the glyphs of each face as chips with the cursor between them, the keyboard and the
 * drag that moves glyphs.
 *
 * Keyboard routing. A strip takes the keyboard when it (or a view) is clicked and keeps it while the panel has focus
 * and no text field is active. While it has it, the panel does what a focused InputText does at the end of each frame
 * (ClaimKeyboard): it sets the platform IME data's WantTextInput, so io.WantTextInput is true the next frame (and the
 * SDL3 backend starts text input, which sends the characters), and it owns the keys it reads (SetKeyOwner, kept into
 * the next frame's NewFrame), so ImGui's keyboard navigation (Tab, arrows, Space, Enter, Esc) and Shortcut() routes
 * (Delete and Esc are the viewport's global routes) can't see them. The strip then reads keys only in frames where
 * io.WantTextInput is true: EditorLayer::HandleShortcuts runs before the panels in the same frame and every viewport
 * handler it calls (EditorTools' Q W E R V B X, Ctrl+A / Ctrl+D, Delete, Esc; EditorCamera's F and views;
 * EditorVisibility; ViewportCamera's W A S D Q E; the Space hotbox) returns on that same flag, so a key the strip
 * takes has already been passed over by all of them. Characters come from io.InputQueueCharacters.
 */
namespace SceneryEditorX
{
	using EditorTheme::ToU32;
	namespace Palette = EditorTheme::Palette;

	namespace
	{
		/* @brief The keys a strip with the keyboard owns: the ones it reads and the ones ImGui's navigation would. */
		constexpr ImGuiKey STRIP_KEYS[] =
		{
			ImGuiKey_Backspace, ImGuiKey_Delete, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow,
			ImGuiKey_DownArrow, ImGuiKey_Home, ImGuiKey_End, ImGuiKey_Tab, ImGuiKey_Escape, ImGuiKey_Space,
			ImGuiKey_Enter, ImGuiKey_KeypadEnter
		};

		/* @brief What a strip types, once a-z are capitals and a space is '_'. */
		constexpr std::string_view TYPED_GLYPHS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.,/*_|";

		/* @brief Where a strip's chips are on screen this frame. */
		struct StripLayout
		{
			float left = 0.0f;			// The chips' visible range
			float right = 0.0f;
			float top = 0.0f;			// Their row
			float bottom = 0.0f;
			std::vector<float> x0;		// Each glyph's chip
			std::vector<float> x1;

			/* @brief The x of slot (0..size): between two chips, before the first or after the last. */
			[[nodiscard]] float SlotX(const size_t slot) const
			{
				if (x0.empty())
					return left;
				if (slot == 0)
					return x0.front() - 1.0f;
				if (slot >= x0.size())
					return x1.back() + 1.0f;
				return std::round((x1[slot - 1] + x0[slot]) * 0.5f);
			}

			[[nodiscard]] size_t NearestSlot(const float x) const
			{
				size_t best = 0;
				float bestDistance = FLT_MAX;
				for (size_t slot = 0; slot <= x0.size(); ++slot)
				{
					const float distance = std::abs(SlotX(slot) - x);
					if (distance < bestDistance)
					{
						best = slot;
						bestDistance = distance;
					}
				}
				return best;
			}

			[[nodiscard]] std::optional<size_t> GlyphAt(const ImVec2 point) const
			{
				if (point.y < top || point.y >= bottom || point.x < left || point.x >= right)
					return std::nullopt;
				for (size_t i = 0; i < x0.size(); ++i)
				{
					if (point.x >= x0[i] && point.x < x1[i])
						return i;
				}
				return std::nullopt;
			}
		};

		ImVec4 Faded(ImVec4 color, const float alpha)
		{
			color.w *= alpha;
			return color;
		}
	}

	// -------------------------------------------------------
	// Keyboard

	void SignEditorPanel::TakeKeyboard()
	{
		if (!IsEditable())
			return;
		m_Keyboard = true;
		m_KeyboardLive = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows |
			ImGuiFocusedFlags_NoPopupHierarchy);
	}

	void SignEditorPanel::UpdateKeyboard()
	{
		if (m_Keyboard)
		{
			// Focus elsewhere (the viewport, another panel), a text field (this panel's too), text the tools can't take
			const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
			const bool textField = ImGui::GetInputTextState(ImGui::GetActiveID()) != nullptr;
			if (!focused || textField || !IsEditable())
				DropKeyboard();
		}
		// The panel's own popups (the size list, a row's colours) pause typing without ending it
		m_KeyboardLive = m_Keyboard && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows |
			ImGuiFocusedFlags_NoPopupHierarchy);
	}

	void SignEditorPanel::DropKeyboard()
	{
		m_Keyboard = false;
		m_KeyboardLive = false;
		ClearSelection();
	}

	void SignEditorPanel::HandleKeyboard()
	{
		const ImGuiIO &io = ImGui::GetIO();
		if (!m_KeyboardLive || !io.WantTextInput)
			return;
		const auto pressed = [this](const ImGuiKey key, const bool repeat)
		{
			return ImGui::IsKeyPressed(key, repeat ? ImGuiInputFlags_Repeat : ImGuiInputFlags_None, m_KeyOwner);
		};

		// The characters first (a burst typed in one frame keeps its order), then the editing keys
		const std::vector<ImWchar> typed(io.InputQueueCharacters.begin(), io.InputQueueCharacters.end());
		for (const ImWchar character : typed)
			TypeCharacter(character);
		if (pressed(ImGuiKey_Backspace, true))
			DeleteAtCursor(false);
		if (pressed(ImGuiKey_Delete, true))
			DeleteAtCursor(true);

		// The cursor keys: a gesture that edits nothing, so the last edit's hint goes
		const size_t count = ActiveFace().glyphs.size();
		const auto moveTo = [this](const size_t slot)
		{
			m_Cursor = slot;
			ClearSelection();
			SetHint("", false);
		};
		if (pressed(ImGuiKey_LeftArrow, true))
			moveTo(m_Cursor > 0 ? m_Cursor - 1 : 0);
		if (pressed(ImGuiKey_RightArrow, true))
			moveTo(std::min(m_Cursor + 1, count));
		if (pressed(ImGuiKey_Home, false))
			moveTo(0);
		if (pressed(ImGuiKey_End, false))
			moveTo(count);
		if (pressed(ImGuiKey_Tab, false))
		{
			SetActiveFace(!m_BackActive);
			SetHint("", false);
		}
		// Esc clears the selection, and with nothing selected gives the keyboard back
		if (pressed(ImGuiKey_Escape, false))
		{
			if (!m_Selection.empty())
				ClearSelection();
			else
				DropKeyboard();
			SetHint("", false);
		}
		ClampEditState();
	}

	void SignEditorPanel::ClaimKeyboard()
	{
		UpdateKeyboard();		// A text field activated this frame takes the keys back at once
		if (!m_Keyboard)
			return;
		// What an active InputText asks for: text input next frame (io.WantTextInput), the IME at the cursor. Also
		// while the panel's own popup pauses typing: a selection may be shown, and Delete / Esc stay off the scene
		ImGuiPlatformImeData &ime = ImGui::GetCurrentContext()->PlatformImeData;
		ime.WantVisible = true;
		ime.WantTextInput = true;
		ime.InputPos = m_Caret;
		ime.InputLineHeight = ImGui::GetFontSize();
		ime.ViewportId = ImGui::GetWindowViewport()->ID;
		if (!m_KeyboardLive)
			return;			// The popup keeps its own keys (Esc closes it)
		for (const ImGuiKey key : STRIP_KEYS)
			ImGui::SetKeyOwner(key, m_KeyOwner);
	}

	void SignEditorPanel::TypeCharacter(unsigned int character)
	{
		if (character < 0x20)
			return;			// Control characters: the keys above handle what matters
		if (character >= 'a' && character <= 'z')
			character -= 'a' - 'A';
		if (character == ' ')
			character = '_';
		if (character < 0x80 && TYPED_GLYPHS.find(static_cast<char>(character)) != std::string_view::npos)
		{
			InsertAtCursor(std::string(1, static_cast<char>(character)), m_Color);
			return;
		}
		SetHint(Tr("Signs take A-Z, 0-9 and - . , / * | (a space types _)"), true);
	}

	// -------------------------------------------------------
	// Mouse

	void SignEditorPanel::PressStrip(const bool back, const std::optional<size_t> glyph, const size_t slot)
	{
		SetActiveFace(back);
		TakeKeyboard();
		m_Press = {};
		if (!IsEditable())
			return;
		SetHint("", false);		// A new gesture: the last edit's hint goes
		m_Press.active = true;
		m_Press.back = back;
		m_Press.glyph = glyph;
		m_Press.version = m_TextVersion;
		if (!glyph)
		{
			m_Cursor = slot;
			ClearSelection();
			return;
		}

		const ImGuiIO &io = ImGui::GetIO();
		const size_t index = *glyph;
		const auto found = std::lower_bound(m_Selection.begin(), m_Selection.end(), index);
		const bool selected = found != m_Selection.end() && *found == index;
		if (io.KeyCtrl)
		{
			if (selected)
				m_Selection.erase(found);
			else
				m_Selection.insert(found, index);
			m_Anchor = index;
		}
		else if (io.KeyShift && m_Anchor)
		{
			const size_t from = std::min(*m_Anchor, index);
			const size_t to = std::max(*m_Anchor, index);
			m_Selection.clear();
			for (size_t i = from; i <= to; ++i)
				m_Selection.push_back(i);
		}
		else if (selected)
			m_Press.selectOnRelease = true;		// The selection is kept for a drag; a plain click selects only it
		else
			SelectOnly(index);
		m_Cursor = index + 1;
	}

	void SignEditorPanel::ReleaseStrip(const bool back)
	{
		if (!m_Press.active || m_Press.back != back)
			return;
		if (m_Press.selectOnRelease && !m_Press.dragged && m_Press.glyph)
			SelectOnly(*m_Press.glyph);
		m_Press = {};
	}

	void SignEditorPanel::UpdateDrag()
	{
		if (!m_Drag.active)
			return;
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			m_Drag = {};		// Let go outside both strips
			return;
		}
		std::string names;
		const std::vector<XPlane::SignGlyph> &glyphs = FaceOf(m_Drag.back).glyphs;
		for (const size_t index : m_Drag.indices)
		{
			if (index >= glyphs.size())
				continue;
			if (!names.empty())
				names += ' ';
			names += glyphs[index].name;
		}
		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		// TRANSLATORS: The tooltip while glyphs are dragged in the SIGN EDITOR's face strips; {1} lists them ("A | B")
		ImGui::SetTooltip("%s", TrNF("Moving {0} glyph: {1}", "Moving {0} glyphs: {1}",
			static_cast<int64_t>(m_Drag.indices.size()), names).c_str());
	}

	// -------------------------------------------------------
	// Strips

	float SignEditorPanel::GlyphChipWidth(const XPlane::SignGlyph &glyph, const float height)
	{
		const float textWidth = ImGui::CalcTextSize(glyph.name.c_str()).x;
		return std::max(std::round(height * 0.75f), std::round(textWidth + height * 0.4f));
	}

	float SignEditorPanel::DrawGlyphChip(ImDrawList *draw, const ImVec2 pos, const float height,
		const XPlane::SignGlyph &glyph, const float alpha)
	{
		const SignPreview::BoxColors colors = SignPreview::ColorsOf(glyph.color);
		const float width = GlyphChipWidth(glyph, height);
		const ImVec2 max(pos.x + width, pos.y + height);
		draw->AddRectFilled(pos, max, ToU32(Faded(colors.background, alpha)), 2.0f);
		if (colors.framed)
			draw->AddRect(pos, max, ToU32(Faded(SignPreview::SignYellow(), alpha)), 2.0f);
		const ImVec2 text = ImGui::CalcTextSize(glyph.name.c_str());
		draw->AddText(ImVec2(std::round(pos.x + (width - text.x) * 0.5f), std::round(pos.y + (height - text.y) * 0.5f)),
			ToU32(Faded(colors.text, alpha)), glyph.name.c_str());
		return width;
	}

	void SignEditorPanel::DrawFaceStrip(const bool back, const float width)
	{
		const float scale = UiScale();
		const float chipHeight = ImGui::GetFontSize() + 6.0f * scale;
		const float height = chipHeight + 8.0f * scale;
		const float gap = std::round(2.0f * scale);
		const ImVec2 min = ImGui::GetCursorScreenPos();
		const ImVec2 max(min.x + width, min.y + height);
		const bool editable = IsEditable();
		const float labelWidth = std::max(ImGui::CalcTextSize(Tr("FRONT")).x, ImGui::CalcTextSize(Tr("BACK")).x);

		ImGui::InvisibleButton(back ? "##BackStrip" : "##FrontStrip", ImVec2(width, height));
		const bool pressed = ImGui::IsItemActivated();
		const bool held = ImGui::IsItemActive();
		const bool released = ImGui::IsItemDeactivated();
		if (!editable)
			EditorUI::ItemTooltip("Fix or clear the sign text first");
		else
			EditorUI::ItemTooltip(back ?
				Text("The back: click to type into it; click glyphs to select them (Shift, Ctrl add), drag to move") :
				Text("The front: click to type into it; click glyphs to select them (Shift, Ctrl add), drag to move"));

		// The chips from the label on, scrolled so the cursor of the face being edited stays in sight
		const std::vector<XPlane::SignGlyph> &glyphs = FaceOf(back).glyphs;
		const auto layoutChips = [&]
		{
			StripLayout layout;
			layout.left = min.x + 8.0f * scale + labelWidth + 10.0f * scale;
			layout.right = std::max(layout.left, max.x - 6.0f * scale);
			layout.top = min.y + 4.0f * scale;
			layout.bottom = layout.top + chipHeight;
			std::vector<float> widths;
			float content = 2.0f;
			for (const XPlane::SignGlyph &glyph : FaceOf(back).glyphs)
			{
				widths.push_back(GlyphChipWidth(glyph, chipHeight));
				content += widths.back() + gap;
			}
			const float visible = layout.right - layout.left;
			float &scroll = m_StripScroll[back ? 1 : 0];
			if (m_BackActive == back)
			{
				float caret = 1.0f;
				for (size_t i = 0; i < std::min(m_Cursor, widths.size()); ++i)
					caret += widths[i] + gap;
				const float margin = 8.0f * scale;
				if (caret - scroll < margin)
					scroll = caret - margin;
				if (caret - scroll > visible - margin)
					scroll = caret - visible + margin;
			}
			scroll = std::clamp(scroll, 0.0f, std::max(0.0f, content - visible));
			float x = layout.left + 1.0f - scroll;
			for (const float chip : widths)
			{
				layout.x0.push_back(x);
				layout.x1.push_back(x + chip);
				x += chip + gap;
			}
			return layout;
		};

		StripLayout layout = layoutChips();
		if (pressed)
		{
			const ImVec2 mouse = ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left];
			PressStrip(back, editable ? layout.GlyphAt(mouse) : std::nullopt, layout.NearestSlot(mouse.x));
		}

		// Dragging the selection: started once the press on a selected glyph moves past the drag threshold
		if (held && m_Press.active && m_Press.back == back && m_Press.glyph && !m_Press.dragged && !m_Drag.active &&
			ImGui::IsMouseDragging(ImGuiMouseButton_Left) &&
			std::binary_search(m_Selection.begin(), m_Selection.end(), *m_Press.glyph))
		{
			m_Drag.active = true;
			m_Drag.back = back;
			m_Drag.indices = m_Selection;
			m_Drag.version = m_TextVersion;
			m_Press.dragged = true;
			m_Press.selectOnRelease = false;
		}

		// ... and dropped on a slot of this strip (from either strip)
		std::optional<size_t> dropSlot;
		if (m_Drag.active && editable && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
			ImGui::IsMouseHoveringRect(min, max))
		{
			dropSlot = layout.NearestSlot(ImGui::GetIO().MousePos.x);
			if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
			{
				const GlyphDrag drag = std::move(m_Drag);
				m_Drag = {};
				MoveGlyphsTo(drag.back, drag.indices, back, *dropSlot);
				dropSlot.reset();
			}
		}
		if (released)
			ReleaseStrip(back);
		layout = layoutChips();		// The press or drop may have changed the face, the cursor or the scroll

		// The strip: its frame (accent while its face is edited), the face's name, then the chips
		ImDrawList *draw = ImGui::GetWindowDrawList();
		const bool active = m_BackActive == back;
		const bool typing = active && m_KeyboardLive;
		draw->AddRectFilled(min, max, ToU32(typing ? Palette::FrameHovered : Palette::Frame), 3.0f);
		draw->AddRect(min, max, ToU32(active ? Palette::Accent : Palette::Border), 3.0f, 0,
			active ? std::max(1.0f, std::round(2.0f * scale)) : 1.0f);
		const float textY = std::round(min.y + (height - ImGui::GetFontSize()) * 0.5f);
		draw->AddText(ImVec2(min.x + 8.0f * scale, textY), ToU32(active ? Palette::Text : Palette::TextLabel),
			back ? Tr("BACK") : Tr("FRONT"));

		draw->PushClipRect(ImVec2(layout.left - 2.0f * scale, min.y), ImVec2(layout.right + 2.0f * scale, max.y), true);
		if (glyphs.empty())
		{
			const char *empty = typing ? Tr("Type to add glyphs") : Tr("(empty)");
			draw->AddText(ImVec2(layout.left + 4.0f * scale, textY), ToU32(Palette::TextDisabled), empty);
		}
		const float outline = std::max(1.0f, std::round(2.0f * scale));
		for (size_t i = 0; i < glyphs.size() && i < layout.x0.size(); ++i)
		{
			const bool dragged = m_Drag.active && m_Drag.back == back &&
				std::binary_search(m_Drag.indices.begin(), m_Drag.indices.end(), i);
			const float alpha = !editable ? 0.45f : dragged ? 0.4f : 1.0f;
			const ImVec2 chipMin(layout.x0[i], layout.top);
			const ImVec2 chipMax(layout.x1[i], layout.bottom);
			DrawGlyphChip(draw, chipMin, chipHeight, glyphs[i], alpha);
			const bool selected = active && std::binary_search(m_Selection.begin(), m_Selection.end(), i);
			const bool highlighted = m_ShownRun && m_ShownRun->back == back && i >= m_ShownRun->first &&
				i < m_ShownRun->first + m_ShownRun->count;
			if (selected)
				SignPreview::DrawOutline(draw, ImVec2(chipMin.x - 2.0f, chipMin.y - 2.0f),
					ImVec2(chipMax.x + 2.0f, chipMax.y + 2.0f), Palette::Accent, outline);
			else if (highlighted)
				SignPreview::DrawOutline(draw, ImVec2(chipMin.x - 1.0f, chipMin.y - 1.0f),
					ImVec2(chipMax.x + 1.0f, chipMax.y + 1.0f), Palette::Text, 1.0f);
		}

		// The cursor (blinking while typing) or, during a drag, where the glyphs would land
		if (dropSlot)
		{
			const float x = layout.SlotX(*dropSlot);
			draw->AddRectFilled(ImVec2(x - outline, layout.top - 3.0f * scale), ImVec2(x + outline,
				layout.bottom + 3.0f * scale), ToU32(Palette::Accent));
		}
		else if (active && editable)
		{
			const bool blinkOn = std::fmod(ImGui::GetTime(), 1.1) < 0.75;
			if (!typing || blinkOn)
			{
				const float x = layout.SlotX(m_Cursor);
				draw->AddLine(ImVec2(x, layout.top - 1.0f), ImVec2(x, layout.bottom + 1.0f),
					ToU32(typing ? Palette::Accent : Palette::TextDisabled), outline);
			}
		}
		draw->PopClipRect();
		if (active)
			m_Caret = ImVec2(layout.SlotX(m_Cursor), layout.top);
	}
}

// -------------------------------------------------------
