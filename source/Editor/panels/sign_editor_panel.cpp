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
#include <Editor/core/sign_placement.h>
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
		// Floated for a capture: kept out of editor.ini, so the next start finds the panel docked where it was
		const ImGuiWindowFlags flags = s_FloatWidth > 0.0f ? ImGuiWindowFlags_NoSavedSettings : 0;
		if (EditorUI::BeginPanel("SIGN EDITOR###SignEditor", &isOpen, flags))
		{
			m_KeyOwner = ImGui::GetID("##SignEditorKeys");
			// The panel's own history while it has focus (Ctrl+Z elsewhere undoes the scene; an active text field
			// undoes its own text)
			if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, ImGuiInputFlags_Repeat))
				UndoStep(false);
			if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, ImGuiInputFlags_Repeat) ||
				ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiInputFlags_Repeat))
				UndoStep(true);

			ConsumeRequests();
			if (!m_LibraryLoaded)
				LoadLibrary();
			RefreshAtlas();
			RefreshKit();
			FollowPlacement();
			FollowSelection();
			ClampEditState();
			UpdateKeyboard();
			HandleKeyboard();
			m_ShownRun = m_HoveredRun;
			m_HoveredRun.reset();

			DrawToolbar();
			if (ImGui::GetContentRegionAvail().x >= WIDE_LAYOUT_WIDTH * UiScale())
				DrawWideLayout();
			else
				DrawCompactLayout();

			UpdateDrag();
			// A click on the panel's empty space takes the keyboard (and so the selection) away from the strips
			if (m_Keyboard && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
				ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows) && !ImGui::IsAnyItemHovered())
				DropKeyboard();
			ClaimKeyboard();
		}
		else
		{
			DropKeyboard();
			m_Press = {};
			m_Drag = {};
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
		TakeKit({}, XPlane::AptSignKitPadding::Default);
		SetText(std::move(*s_RequestedText));
		s_RequestedText.reset();
		ResetEditState();
		ClearHistory();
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
		else if (info.width > 0 && info.height > 0)
			m_AtlasAspect = static_cast<float>(info.width) / static_cast<float>(info.height);
	}

	void SignEditorPanel::FollowSelection()
	{
		using SignPlacement::SourceChange;
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();

		// The source sign is found again by what its row holds: deleting or restoring an earlier row shifts the rows,
		// and the row at its index may be another sign now. A source that is gone (deleted, another airport) is
		// forgotten; the working sign stays as it is, with its history.
		SourceChange change = SourceChange::Same;
		if (m_Working.source)
		{
			change = SignPlacement::FollowSource(*m_Working.source);
			if (change == SourceChange::Gone)
				m_Working.source.reset();
		}

		m_SelectedSign.reset();
		const XPlane::AirportElementComponent *element = EditorAirports::GetSelectedElement(m_Context);
		if (element && document && element->kind == XPlane::AirportElementKind::Sign &&
			element->index < document->airport.signs.size())
			m_SelectedSign = element->index;
		const bool newSelection = m_SelectedSign != m_LastSelectedSign;
		m_LastSelectedSign = m_SelectedSign;

		// A newly selected sign replaces a working sign without changes (one panel undo step); with changes the bar
		// offers it instead
		const bool selectedIsSource = m_SelectedSign && m_Working.source && *m_SelectedSign == m_Working.source->index;
		if (newSelection && m_SelectedSign && !selectedIsSource && !m_Working.dirty)
		{
			LoadSceneSign(*m_SelectedSign);
			return;
		}

		// Without changes of its own the working sign takes an edit of its source made elsewhere (PROPERTIES, scene
		// undo / redo). Its undo starts again then: it must never bring back text the scene has moved past.
		if (change == SourceChange::Edited && m_Working.source && !m_Working.dirty)
		{
			const XPlane::AptSign sign = m_Working.source->row;
			const bool kit = sign.kit != m_Working.kit || sign.kitPadding != m_Working.kitPadding;
			const bool follows = kit || sign.size != m_Working.size || sign.text != m_Working.text;
			if (kit)
				TakeKit(sign.kit, sign.kitPadding);
			if (sign.size != m_Working.size)
				SetSize(sign.size);
			if (kit || sign.text != m_Working.text)
				SetText(sign.text);
			if (follows)
				ClearHistory();
		}
	}

	std::optional<SignEditorPanel::WorkingSign> SignEditorPanel::MakeSceneSign(const uint32_t index)
	{
		std::optional<SignPlacement::SignSource> source = SignPlacement::RememberSign(index);
		if (!source)
			return std::nullopt;
		WorkingSign working;
		// TRANSLATORS: The name a sign loaded from the scene starts with: "Sign 37 of KHVN" (its row, the airport)
		working.name = TrF("Sign {} of {}", index + 1, source->airportId);
		working.text = source->row.text;
		working.size = source->row.size;
		working.kit = source->row.kit;
		working.kitPadding = source->row.kitPadding;
		working.source = std::move(source);
		return working;
	}

	void SignEditorPanel::LoadSceneSign(const uint32_t index)
	{
		std::optional<WorkingSign> sign = MakeSceneSign(index);
		if (!sign)
			return;
		// The sign it replaces is one Ctrl+Z away (a library card replaced by selecting the target first, say)
		PushUndo(TakeSnapshot());
		const std::string text = sign->text;
		m_Working = std::move(*sign);
		TakeKit(m_Working.kit, m_Working.kitPadding);		// Its kit reads its text
		SetText(text);
		ResetEditState();
		m_NameEdit.reset();
		SetHint("", false);
	}

	void SignEditorPanel::AdoptSceneSign(const uint32_t index)
	{
		std::optional<SignPlacement::SignSource> source = SignPlacement::RememberSign(index);
		if (!source)
			return;
		const XPlane::AptSign &sign = source->row;
		const bool kit = sign.kit != m_Working.kit || sign.kitPadding != m_Working.kitPadding;
		if (kit)
			TakeKit(sign.kit, sign.kitPadding);
		if (sign.size != m_Working.size)
			SetSize(sign.size);
		if (kit || sign.text != m_Working.text)
			SetText(sign.text);		// The spelling written to apt.dat, so following the source changes nothing
		m_Working.source = std::move(source);
		m_Working.dirty = false;
		ClampEditState();
	}

	void SignEditorPanel::FollowPlacement()
	{
		if (!m_Placing)
			return;
		// The sign the viewport added for this panel's placement: the working sign is that row from now on, while the
		// row still holds what was placed (the panel may have been hidden since, and the rows changed)
		if (const std::optional<SignPlacement::PlacedSign> placed = SignPlacement::TakePlaced())
		{
			if (SignPlacement::IsPlacedRow(*placed))
				AdoptSceneSign(placed->index);
		}
		if (!SignPlacement::IsArmed())
		{
			m_Placing = false;
			return;
		}
		// Still armed: the click places the sign as it is then, and only a valid sign in an open airport not locked
		std::string locked;
		if (!m_Working.parsed.IsValid() || !EditorAirports::GetDocument() || SignPlacement::IsAirportLocked(&locked))
		{
			SignPlacement::Cancel();
			m_Placing = false;
			if (!m_Working.parsed.IsValid())
				SetHint(Tr("Placing stopped: only a valid sign can go into the scene"), true);
			else if (!locked.empty())
				SetHint(locked, true);
			return;
		}
		SignPlacement::Arm(XPlane::WriteSignText(m_Working.parsed), m_Working.size, EffectiveKit(),
			EffectivePadding());
	}

	void SignEditorPanel::SetText(std::string text)
	{
		m_Working.text = std::move(text);
		m_Working.parsed = XPlane::ParseSignText(m_Working.text, m_Kit.parse);	// With the kit's glyph names
		++m_TextVersion;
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
		UpdateKitPreview();
	}

	void SignEditorPanel::SetActiveFace(const bool back)
	{
		if (back == m_BackActive)
			return;
		m_BackActive = back;
		m_Cursor = FaceOf(back).glyphs.size();
		m_Selection.clear();
		m_Anchor.reset();
	}

	void SignEditorPanel::ResetEditState()
	{
		m_BackActive = false;
		m_Cursor = m_Working.parsed.front.glyphs.size();
		m_Selection.clear();
		m_Anchor.reset();
		m_Press = {};
		m_Drag = {};
	}

	void SignEditorPanel::ClampEditState()
	{
		const bool editable = IsEditable();
		const size_t count = ActiveFace().glyphs.size();
		m_Cursor = std::min(m_Cursor, count);
		std::sort(m_Selection.begin(), m_Selection.end());
		m_Selection.erase(std::unique(m_Selection.begin(), m_Selection.end()), m_Selection.end());
		std::erase_if(m_Selection, [count](const size_t index) { return index >= count; });
		if (m_Anchor && *m_Anchor >= count)
			m_Anchor.reset();

		// A press or drag only outlives no change of the text: its indices would name other glyphs
		if (m_Press.active && (m_Press.version != m_TextVersion || !editable))
		{
			m_Press.glyph.reset();
			m_Press.selectOnRelease = false;
		}
		if (m_Drag.active && (m_Drag.version != m_TextVersion || !editable))
			m_Drag = {};

		for (std::optional<RunHighlight> *run : { &m_HoveredRun, &m_ShownRun })
		{
			if (*run && (*run)->first + (*run)->count > FaceOf((*run)->back).glyphs.size())
				run->reset();
		}

		// Glyphs are selected only while the strips have the keyboard, which keeps Delete / Esc off the scene
		if (!editable)
			DropKeyboard();
		if (!m_Keyboard)
			ClearSelection();
	}

	const XPlane::SignSide &SignEditorPanel::FaceOf(const bool back) const
	{
		return back ? m_Working.parsed.back : m_Working.parsed.front;
	}

	const XPlane::SignSide &SignEditorPanel::ActiveFace() const
	{
		return FaceOf(m_BackActive);
	}

	bool SignEditorPanel::IsEditable() const
	{
		return m_Working.parsed.errors.empty() || XPlane::IsEmptySign(m_Working.parsed);
	}

	// -------------------------------------------------------
	// Editing

	bool SignEditorPanel::ApplyEdit(const std::function<XPlane::SignEditResult(XPlane::SignText &)> &edit)
	{
		XPlane::SignText work = m_Working.parsed;
		const XPlane::SignEditResult result = edit(work);
		SetHint(result.message, !result.changed);
		if (!result.changed)
			return false;
		PushUndo(TakeSnapshot());
		SetText(XPlane::WriteSignText(work));
		m_Working.dirty = true;
		return true;
	}

	void SignEditorPanel::InsertAtCursor(const std::string_view name, const XPlane::SignColor color)
	{
		const bool back = m_BackActive;
		const size_t slot = m_Cursor;
		if (!ApplyEdit([&](XPlane::SignText &text)
			{ return XPlane::InsertGlyph(text, back, slot, name, color, m_Kit.parse); }))
			return;

		// The glyph is at the slot, or one before it when the divider before the slot had to go
		const std::vector<XPlane::SignGlyph> &glyphs = FaceOf(back).glyphs;
		const auto kitGlyph = std::ranges::find_if(m_Kit.parse.kitGlyphs,
			[name](const XPlane::SignKitGlyphName &glyph) { return glyph.name == name; });
		const bool fixed = kitGlyph != m_Kit.parse.kitGlyphs.end() ? kitGlyph->fixed :
			XPlane::CanShowGlyph(name, XPlane::SignColor::Fixed);
		const XPlane::SignColor expected = fixed ? XPlane::SignColor::Fixed : color;
		const auto isNew = [&](const size_t i)
		{
			return i < glyphs.size() && glyphs[i].name == name && (name == "|" || glyphs[i].color == expected);
		};
		const size_t at = !isNew(slot) && slot > 0 && isNew(slot - 1) ? slot - 1 : slot;
		m_Cursor = at + 1;
		ClearSelection();
		ClampEditState();
	}

	void SignEditorPanel::DeleteAtCursor(const bool forward)
	{
		const bool back = m_BackActive;
		const size_t count = ActiveFace().glyphs.size();
		std::vector<size_t> indices = m_Selection;
		size_t cursor = m_Cursor;
		if (!indices.empty())
			cursor = indices.front();
		else if (forward && m_Cursor < count)
			indices.push_back(m_Cursor);
		else if (!forward && m_Cursor > 0)
			indices.push_back(--cursor);
		else
			return;

		if (!ApplyEdit([&](XPlane::SignText &text) { return XPlane::RemoveGlyphs(text, back, indices); }))
			return;
		m_Cursor = cursor;
		ClearSelection();
		ClampEditState();
	}

	void SignEditorPanel::RecolorGlyphs(const bool back, std::vector<size_t> indices, const XPlane::SignColor color)
	{
		std::sort(indices.begin(), indices.end());
		indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
		if (indices.empty() || !ApplyEdit([&](XPlane::SignText &text)
			{ return XPlane::SetGlyphColor(text, back, indices, color, m_Kit.parse); }))
			return;
		m_BackActive = back;
		TakeKeyboard();		// A selection comes with the keyboard
		m_Selection = indices;
		m_Anchor = indices.front();
		m_Cursor = indices.back() + 1;
		ClampEditState();
	}

	void SignEditorPanel::MoveGlyphsTo(const bool fromBack, std::vector<size_t> indices, const bool toBack,
		const size_t slot)
	{
		std::sort(indices.begin(), indices.end());
		indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
		if (indices.empty() || !ApplyEdit([&](XPlane::SignText &text)
			{ return XPlane::MoveGlyphs(text, fromBack, indices, toBack, slot); }))
			return;

		// Where they landed: the slot, less the moved glyphs that stood before it on the same face
		size_t start = slot;
		if (fromBack == toBack)
			start -= static_cast<size_t>(std::count_if(indices.begin(), indices.end(),
				[slot](const size_t index) { return index < slot; }));
		m_BackActive = toBack;
		TakeKeyboard();		// A selection comes with the keyboard
		m_Selection.clear();
		for (size_t i = 0; i < indices.size(); ++i)
			m_Selection.push_back(start + i);
		m_Anchor = start;
		m_Cursor = start + indices.size();
		ClampEditState();
	}

	void SignEditorPanel::ChooseColor(const XPlane::SignColor color)
	{
		m_Color = color;
		m_PaletteTab = static_cast<int>(color);		// The colour tabs come in SignColor's order
		if (!m_Selection.empty() && IsEditable())
			RecolorGlyphs(m_BackActive, m_Selection, color);
	}

	void SignEditorPanel::SelectOnly(const size_t glyph)
	{
		m_Selection = { glyph };
		m_Anchor = glyph;
	}

	void SignEditorPanel::ClearSelection()
	{
		m_Selection.clear();
		m_Anchor.reset();
	}

	void SignEditorPanel::SetHint(std::string hint, const bool warning)
	{
		m_Hint = std::move(hint);
		m_HintWarning = warning && !m_Hint.empty();
	}

	// -------------------------------------------------------
	// Undo

	SignEditorPanel::Snapshot SignEditorPanel::TakeSnapshot() const
	{
		return { m_Working.name, m_Working.text, m_Working.size, m_BackActive, m_Cursor, m_Working.kit,
			m_Working.kitPadding };
	}

	void SignEditorPanel::PushUndo(Snapshot snapshot)
	{
		m_Undo.push_back(std::move(snapshot));
		if (m_Undo.size() > UNDO_LIMIT)
			m_Undo.erase(m_Undo.begin());
		m_Redo.clear();
	}

	void SignEditorPanel::UndoStep(const bool redo)
	{
		std::vector<Snapshot> &from = redo ? m_Redo : m_Undo;
		std::vector<Snapshot> &to = redo ? m_Undo : m_Redo;
		if (from.empty())
		{
			SetHint(redo ? Tr("Nothing to redo") : Tr("Nothing to undo"), false);
			return;
		}
		to.push_back(TakeSnapshot());
		if (to.size() > UNDO_LIMIT)
			to.erase(to.begin());
		const Snapshot snapshot = std::move(from.back());
		from.pop_back();
		Restore(snapshot);
		SetHint(redo ? Tr("Redone") : Tr("Undone"), false);
	}

	void SignEditorPanel::Restore(const Snapshot &snapshot)
	{
		// Undo keeps where the sign came from; it is a change of the working sign like any other
		m_Working.name = snapshot.name;
		m_Working.size = snapshot.size;
		TakeKit(snapshot.kit, snapshot.kitPadding);
		SetText(snapshot.text);
		m_Working.dirty = true;
		m_BackActive = snapshot.back;
		m_Cursor = snapshot.cursor;
		ClearSelection();
		m_Press = {};
		m_Drag = {};
		ClampEditState();
	}

	void SignEditorPanel::ClearHistory()
	{
		m_Undo.clear();
		m_Redo.clear();
		m_NameEdit.reset();
		SetHint("", false);
	}

	// -------------------------------------------------------
	// Arrangement

	void SignEditorPanel::DrawToolbar()
	{
		const float scale = UiScale();
		const ImGuiStyle &style = ImGui::GetStyle();
		const char *nameLabel = Tr(Ctx("sign name field", "Name"));
		const char *sizeLabel = Tr(Ctx("sign size field", "Size"));
		const std::string custom = GetKitButtonLabel();
		const float comboWidth = 190.0f * scale;
		const float customWidth = std::min(260.0f * scale,
			ImGui::CalcTextSize(custom.c_str(), nullptr, true).x + style.FramePadding.x * 2.0f);
		const float sizeRow = ImGui::CalcTextSize(sizeLabel).x + comboWidth + customWidth + style.ItemSpacing.x * 2.0f;
		const float nameRoom = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(nameLabel).x - sizeRow -
			style.ItemSpacing.x * 2.0f;
		const bool oneRow = nameRoom >= 160.0f * scale;

		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(nameLabel);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(oneRow ? nameRoom : -FLT_MIN);
		ImGui::InputTextWithHint("##Name", Tr("Sign name"), &m_Working.name);
		// One undo step per edit of the field, not per keystroke
		if (ImGui::IsItemActivated())
			m_NameEdit = TakeSnapshot();
		if (ImGui::IsItemDeactivated())
		{
			if (m_NameEdit && m_NameEdit->name != m_Working.name)
			{
				PushUndo(std::move(*m_NameEdit));
				m_Working.dirty = true;
			}
			m_NameEdit.reset();
		}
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
					PushUndo(TakeSnapshot());
					SetSize(code);
					m_Working.dirty = true;
				}
			}
			ImGui::EndCombo();
		}
		EditorUI::ItemTooltip("The apt.dat sign size: taxiway signs 1 to 3, distance remaining signs 4 and 5");
		ImGui::SameLine();
		// The sign kit: what draws the sign (a project's kits; outside a project X-Plane's own sign)
		ImGui::BeginDisabled(!m_Kit.available);
		if (ImGui::Button(custom.c_str(), ImVec2(customWidth, 0.0f)))
			ImGui::OpenPopup("##SignKitChoice");
		ImGui::EndDisabled();
		if (!m_Kit.available)
		{
			EditorUI::ItemTooltip("Sign kits need a project: open one of a project's airports, then choose a kit "
				"from its SIGN KITS (PROJECT panel). Outside a project a sign is X-Plane's own");
		}
		else
		{
			// TRANSLATORS: The SIGN EDITOR's sign kit button: what draws the sign (a kit's name, or X-Plane)
			EditorUI::ItemTooltip(TrF("Sign kit: {}. Choose what draws this sign: the airport's default kit, X-Plane's "
				"own sign or one of the project's sign kits", m_Kit.id.empty() ? std::string(Tr(Ctx("sign kit choice",
				"X-Plane"))) : m_Kit.name));
		}
		DrawKitPopup();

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
			// Both views as large as the edit bar and footer leave room for, at most a little wider than high
			const ImVec2 avail = ImGui::GetContentRegionAvail();
			const float viewWidth = std::floor((avail.x - style.ItemSpacing.x) * 0.5f);
			const float stripHeight = ImGui::GetFontSize() + 14.0f * scale + style.ItemSpacing.y;
			const float editBarHeight = ImGui::GetFrameHeightWithSpacing() +
				ImGui::GetTextLineHeightWithSpacing() * 2.0f;
			const float footerHeight = ImGui::GetFrameHeightWithSpacing() * 6.0f + style.ItemSpacing.y * 2.0f;
			const float smallest = 160.0f * scale;
			const float viewHeight = std::min(std::max(avail.y - stripHeight - editBarHeight - footerHeight, smallest),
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

			DrawEditBar();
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
		DrawEditBar();
		ImGui::Separator();
		DrawFooter();
		DrawSections(true);
	}

	void SignEditorPanel::DrawSections(const bool compact)
	{
		const auto layout = [this]
		{
			if (EditorUI::SectionHeader("SIGN LAYOUT"))
				DrawLayoutRows();
		};
		const auto glyphs = [this]
		{
			if (EditorUI::SectionHeader("GLYPHS"))
				DrawPalette();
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
			DrawLibrary();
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
		const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
		EditorUI::ItemTooltip(back ? Text("Click a glyph to select it, or the view to edit the back") :
			Text("Click a glyph to select it, or the view to edit the front"));

		const std::string label = GetViewLabel(back, false);
		SignPreview::Options options;
		options.back = back;
		options.scale = UiScale();
		options.label = label;
		options.outline = m_BackActive == back ? SignPreview::Outline::Active : SignPreview::Outline::Normal;
		ImDrawList *draw = ImGui::GetWindowDrawList();
		const SignPreview::FaceGeometry geometry = DrawFace(draw, min, max, options);
		if (clicked)
			ClickView(back, geometry);
		draw->PushClipRect(min, max, true);
		DrawGlyphMarks(draw, geometry, back);
		draw->PopClipRect();
	}

	SignPreview::FaceGeometry SignEditorPanel::DrawFace(ImDrawList *draw, const ImVec2 min, const ImVec2 max,
		const SignPreview::Options &options)
	{
		// A sign that reads, drawn with a kit: the kit's pieces, or why it can't draw it (the red "can't show")
		if (!m_Kit.id.empty() && m_Working.parsed.IsValid())
		{
			const std::string problem = GetKitProblem();
			if (problem.empty())
				return SignPreview::DrawKitSignElevation(draw, min, max, m_KitSign, GetKitTexture(), options);
			// TRANSLATORS: Over the SIGN EDITOR's view when the sign's kit can't draw it; {} is the kit's name
			std::vector<std::string> lines = { TrF("The sign kit {} can't show this sign:", m_Kit.name) };
			if (!m_Kit.kit)
				lines.push_back(problem);
			else
				lines.insert(lines.end(), m_KitSign.problems.begin(), m_KitSign.problems.end());
			SignPreview::DrawKitProblems(draw, min, max, lines, options);
			return {};
		}
		return SignPreview::DrawSignElevation(draw, min, max, m_Working.parsed, m_Layout, GetAtlasTexture(), options);
	}

	void SignEditorPanel::ClickView(const bool back, const SignPreview::FaceGeometry &geometry)
	{
		// The glyph under the mouse, anywhere in the face's band (a glyph's art may be lower than the face)
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		const float slack = std::round(4.0f * UiScale());
		for (const SignPreview::GlyphRect &rect : geometry.glyphs)
		{
			const float top = std::min(rect.min.y, geometry.faceMin.y) - slack;
			const float bottom = std::max(rect.max.y, geometry.faceMax.y) + slack;
			if (mouse.x >= rect.min.x && mouse.x < rect.max.x && mouse.y >= top && mouse.y < bottom)
			{
				// As a click on the strip: Shift / Ctrl select as there, a plain click selects only it
				PressStrip(back, rect.glyph, rect.glyph + 1);
				ReleaseStrip(back);
				return;
			}
		}
		SetActiveFace(back);
		TakeKeyboard();
	}

	void SignEditorPanel::DrawCompactPreview(const ImVec2 size)
	{
		const float scale = UiScale();
		const ImVec2 min = ImGui::GetCursorScreenPos();
		const ImVec2 max(min.x + size.x, min.y + size.y);
		const ImVec2 insetMin(min.x + std::round(6.0f * scale), min.y + std::round(6.0f * scale));
		const ImVec2 insetMax(insetMin.x + std::round(size.x * 0.36f), insetMin.y + std::round(size.y * 0.32f));
		ImGui::InvisibleButton("##SignPreview", size);
		const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
		EditorUI::ItemTooltip("Click a glyph to select it; click the sign to edit the front, the corner view to edit "
			"the back");

		// The front, its sign kept clear of the inset; then the back, small, in the top-left corner
		ImDrawList *draw = ImGui::GetWindowDrawList();
		const std::string frontLabel = GetViewLabel(false, false);
		SignPreview::Options front;
		front.scale = scale;
		front.reserveTop = insetMax.y - min.y;
		front.label = frontLabel;
		front.outline = m_BackActive ? SignPreview::Outline::Normal : SignPreview::Outline::Active;
		const SignPreview::FaceGeometry frontGeometry = DrawFace(draw, min, max, front);
		draw->PushClipRect(min, max, true);
		DrawGlyphMarks(draw, frontGeometry, false);
		draw->PopClipRect();

		const std::string backLabel = GetViewLabel(true, true);
		SignPreview::Options back;
		back.back = true;
		back.inset = true;
		back.scale = scale;
		back.label = backLabel;
		back.outline = m_BackActive ? SignPreview::Outline::Active : SignPreview::Outline::Normal;
		const SignPreview::FaceGeometry backGeometry = DrawFace(draw, insetMin, insetMax, back);
		draw->PushClipRect(insetMin, insetMax, true);
		DrawGlyphMarks(draw, backGeometry, true);
		draw->PopClipRect();

		if (clicked)
		{
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			const bool inInset = mouse.x >= insetMin.x && mouse.x < insetMax.x && mouse.y >= insetMin.y &&
				mouse.y < insetMax.y;
			ClickView(inInset, inInset ? backGeometry : frontGeometry);
		}
	}

	void SignEditorPanel::DrawGlyphMarks(ImDrawList *draw, const SignPreview::FaceGeometry &geometry,
		const bool back) const
	{
		if (!geometry.drawn)
			return;
		const float thickness = std::max(1.0f, std::round(2.0f * UiScale()));
		for (const SignPreview::GlyphRect &rect : geometry.glyphs)
		{
			const bool selected = back == m_BackActive &&
				std::binary_search(m_Selection.begin(), m_Selection.end(), rect.glyph);
			const bool highlighted = m_ShownRun && m_ShownRun->back == back && rect.glyph >= m_ShownRun->first &&
				rect.glyph < m_ShownRun->first + m_ShownRun->count;
			if (selected)
				SignPreview::DrawOutline(draw, rect.min, rect.max, Palette::Accent, thickness);
			else if (highlighted)
				SignPreview::DrawOutline(draw, rect.min, rect.max, Palette::Text, 1.0f);
		}
	}

	std::string SignEditorPanel::GetViewLabel(const bool back, const bool inset) const
	{
		if (!inset && m_Working.source)
		{
			const double heading = m_Working.source->row.heading + (back ? 180.0 : 0.0);
			const double wrapped = std::fmod(std::fmod(heading, 360.0) + 360.0, 360.0);
			const int degrees = static_cast<int>(std::lround(wrapped)) % 360;
			// TRANSLATORS: The SIGN EDITOR's views: the face shown and the heading its viewer looks along ("091°")
			return back ? TrF("BACK \xC2\xB7 seen looking {:03}\xC2\xB0", degrees) :
				TrF("FRONT \xC2\xB7 seen looking {:03}\xC2\xB0", degrees);
		}
		// TRANSLATORS: The faces of a sign, in the SIGN EDITOR's views and face strips
		return back ? Tr("BACK") : Tr("FRONT");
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
		// A kit sign is as wide as the kit lays it out and as high as its face pieces
		const bool kitDrawn = !m_Kit.id.empty() && m_Working.parsed.IsValid() && GetKitProblem().empty();
		const float faceHeight = kitDrawn ? m_KitSign.faceHeight : m_Layout.dimensions.faceHeight;
		const float signWidth = kitDrawn ? m_KitSign.layout.width : m_Layout.width;
		if (signWidth > 0.0f)
			ImGui::TextDisabled("%s", TrF("{:.2f} m \xC3\x97 {:.2f} m", signWidth, faceHeight).c_str());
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

		if (m_Working.parsed.IsValid() && m_Kit.id.empty())
			ImGui::TextColored(ToStyle(VALID), "%s %s", SEDX_ICON_CHECK, Tr("Valid X-Plane sign"));
		else if (m_Working.parsed.IsValid() && kitDrawn)
		{
			// TRANSLATORS: The SIGN EDITOR's status line; {} is the name of the sign kit that draws the sign
			ImGui::TextColored(ToStyle(VALID), "%s %s", SEDX_ICON_CHECK,
				TrF("Valid sign, drawn with the sign kit {}", m_Kit.name).c_str());
		}
		else if (m_Working.parsed.IsValid())
		{
			// The kit can't draw it: the scene shows the invalid sign marker, the export X-Plane's own sign
			ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(Palette::Warning));
			// TRANSLATORS: {} says, in English, why the sign's kit can't draw it ("kit 'x' can't show '.' in yellow")
			ImGui::TextWrapped("%s %s", SEDX_ICON_EXCLAMATION_TRIANGLE, TrF("The sign kit can't draw this sign ({}): "
				"the export writes it as X-Plane's own sign", GetKitProblem()).c_str());
			ImGui::PopStyleColor();
		}
		else if (XPlane::IsEmptySign(m_Working.parsed))
			ImGui::TextDisabled("%s", Tr("Empty sign: nothing to draw yet"));
		else
		{
			// Text the glyph tools can't take: start again from an empty sign (one undo step)
			const std::string clear = EditorUI::IconLabel(SEDX_ICON_ERASER, "Clear sign");
			if (ImGui::SmallButton(clear.c_str()))
			{
				PushUndo(TakeSnapshot());
				SetText("");
				m_Working.dirty = true;
				ResetEditState();
				SetHint("", false);
			}
			EditorUI::ItemTooltip("Start again from an empty sign (Ctrl+Z brings the text back)");
			ImGui::SameLine();
			const XPlane::SignError &error = m_Working.parsed.errors.front();
			ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(Palette::Error));
			// TRANSLATORS: A problem in a sign's text and where it is: the column number, then the parser's message
			// (the message is English)
			ImGui::TextWrapped("%s %s", SEDX_ICON_EXCLAMATION_TRIANGLE,
				TrF("Column {}: {}", error.column + 1, error.message).c_str());
			ImGui::PopStyleColor();
		}

		DrawEditingBar();
		DrawSceneButtons();
	}

	void SignEditorPanel::DrawEditingBar()
	{
		const bool otherSelected = m_SelectedSign && (!m_Working.source || *m_SelectedSign != m_Working.source->index);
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
				const uint32_t number = m_Working.source->index + 1;
				const std::string &airport = m_Working.source->airportId;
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

	void SignEditorPanel::DrawSceneButtons()
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		const bool valid = m_Working.parsed.IsValid();
		const bool empty = XPlane::IsEmptySign(m_Working.parsed);
		// TRANSLATORS: Why the SIGN EDITOR's Update selected sign / Place in scene buttons are off
		const Text notValid = empty ? Text("The sign is empty: add glyphs to it first") :
			Text("Fix the sign's text first: X-Plane can't read it");

		// Update selected sign: this text and size into the sign selected in the scene (the tooltip names it). Not into
		// a locked sign, and not into one that shows this already (its spelling stays as it is).
		const bool selected = document && m_SelectedSign;
		const std::string written = valid ? XPlane::WriteSignText(m_Working.parsed) : std::string();
		std::string readOnly;
		const bool locked = selected && SignPlacement::IsSignReadOnly(*m_SelectedSign, &readOnly);
		// With a project airport the kit is written too; elsewhere the sign keeps its own (none)
		const std::string kit = EffectiveKit();
		const XPlane::AptSignKitPadding padding = EffectivePadding();
		const bool same = selected && valid && (m_Kit.available ?
			SignPlacement::ShowsAlready(*m_SelectedSign, written, m_Working.size, kit, padding) :
			SignPlacement::ShowsAlready(*m_SelectedSign, written, m_Working.size));
		const bool canUpdate = valid && selected && !locked && !same;
		const std::string update = EditorUI::IconLabel(SEDX_ICON_REFRESH, "Update selected sign");
		ImGui::BeginDisabled(!canUpdate);
		const bool updatePressed = ImGui::Button(update.c_str());
		ImGui::EndDisabled();
		if (!selected)
			EditorUI::ItemTooltip("Select a sign in the scene to write this sign into it");
		else if (locked)
			EditorUI::ItemTooltip(readOnly);
		else if (!valid)
			EditorUI::ItemTooltip(notValid);
		else if (same)
			EditorUI::ItemTooltip("The selected sign already shows this");
		else if (m_Kit.available)
		{
			// TRANSLATORS: Update selected sign's tooltip: the row it writes into and the airport ("sign 38 of KHVN")
			EditorUI::ItemTooltip(TrF("Write into sign {} of {}, the sign selected in the scene: this sign's text, "
				"size and sign kit (one undo step)", *m_SelectedSign + 1, document->airport.id));
		}
		else
		{
			// TRANSLATORS: Update selected sign's tooltip: the row it writes into and the airport ("sign 38 of KHVN")
			EditorUI::ItemTooltip(TrF("Write into sign {} of {}, the sign selected in the scene: this sign's text and "
				"size (one undo step)", *m_SelectedSign + 1, document->airport.id));
		}
		if (updatePressed && canUpdate && (m_Kit.available ?
			SignPlacement::UpdateSign(*m_SelectedSign, written, m_Working.size, kit, padding) :
			SignPlacement::UpdateSign(*m_SelectedSign, written, m_Working.size)))
			AdoptSceneSign(*m_SelectedSign);
		ImGui::SameLine();

		// Place in scene: arms the viewport's placement; pressed again (or Esc, a right click there) it stops. Not
		// while the airport is locked: the new sign would be a row of it.
		const bool armed = SignPlacement::IsArmed();
		std::string airportLocked;
		const bool lockedAirport = document && SignPlacement::IsAirportLocked(&airportLocked);
		const bool canPlace = valid && document && XPlane::SceneAirports::IsLoaded() && !lockedAirport;
		const std::string place = (armed ?
			EditorUI::IconLabel(SEDX_ICON_MAP_MARKER, "Placing\xE2\x80\xA6 (Esc to cancel)") :
			EditorUI::IconLabel(SEDX_ICON_MAP_MARKER, "Place in scene")) + "###PlaceInScene";
		if (armed)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, ToStyle(Palette::Accent));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ToStyle(Palette::AccentHovered));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ToStyle(Palette::Accent));
		}
		ImGui::BeginDisabled(!armed && !canPlace);
		const bool placePressed = ImGui::Button(place.c_str());
		ImGui::EndDisabled();
		if (armed)
			ImGui::PopStyleColor(3);
		if (armed)
			EditorUI::ItemTooltip("Click on the ground in the viewport to add the sign there; click here, press Esc or "
				"right-click in the viewport to stop");
		else if (!document)
			EditorUI::ItemTooltip("Open an airport first: signs are placed in its scene");
		else if (lockedAirport)
			EditorUI::ItemTooltip(airportLocked);
		else if (!valid)
			EditorUI::ItemTooltip(notValid);
		else if (!canPlace)
			EditorUI::ItemTooltip("Wait for the airport's scene to load");
		else
			EditorUI::ItemTooltip("Then click on the ground in the viewport to add this sign there, its front read "
				"looking the way the view looks (one undo step)");
		if (!placePressed)
			return;
		if (armed)
		{
			SignPlacement::Cancel();
			m_Placing = false;
		}
		else if (canPlace)
		{
			SignPlacement::Arm(XPlane::WriteSignText(m_Working.parsed), m_Working.size, kit, padding);
			m_Placing = SignPlacement::IsArmed();
			DropKeyboard();		// Esc goes to the viewport now (it cancels the placement), not to the strips
		}
	}
}

// -------------------------------------------------------
