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
 * sign_editor_library.cpp
 * -------------------------------------------------------
 * Created: 30/11/2026
 * -------------------------------------------------------
 */
#include "sign_editor_panel.h"
#include "sign_preview.h"
#include <Editor/core/editor_project.h>
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_ui.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/source/imgui/misc/cpp/imgui_stdlib.h>
#include <SceneryEditorX/xplane/xp_apt.h>

// -------------------------------------------------------

/**
 * The SIGN EDITOR's sign library: the user's saved signs, one file (user:/sign_library.json, the editor's settings
 * folder) shared by every project and by every editor running at once. Read when the panel first draws, and again
 * before every change: Save, Rename and Delete apply their one change (by the entry's name, never an index) to the
 * file as it is then, write the whole file through the VFS (an atomic write) and only then show it, so editors don't
 * drop each other's saved signs. A file that doesn't parse is copied to sign_library.broken.json (or .broken.1.json,
 * ...: never over an earlier copy) and removed, so the next save starts a new one without losing the old; when it
 * can't be copied it is left alone and saving is switched off.
 */
namespace SceneryEditorX
{
	using EditorTheme::ToStyle;
	using EditorTheme::ToU32;
	namespace Palette = EditorTheme::Palette;

	namespace
	{
		constexpr const char *LOG_TAG = "SignEditor";
		constexpr const char *LIBRARY_FILE = "user:/sign_library.json";
		constexpr float CARD_MIN_WIDTH = 118.0f;		// At 100 % UI scale; cards share the width left over

		struct KindInfo
		{
			XPlane::SignKind kind;
			Msg name;
		};

		constexpr Msg ALL_SIGNS = Ctx("sign library filter", "All");
		constexpr KindInfo KINDS[] =
		{
			{ XPlane::SignKind::Location, Ctx("sign kind", "Location") },
			{ XPlane::SignKind::Direction, Ctx("sign kind", "Direction") },
			{ XPlane::SignKind::Mandatory, Ctx("sign kind", "Mandatory") },
			{ XPlane::SignKind::Distance, Ctx("sign kind", "Distance") },
			{ XPlane::SignKind::Symbols, Ctx("sign kind", "Symbols") }
		};

		const Msg &KindName(const XPlane::SignKind kind)
		{
			for (const KindInfo &info : KINDS)
			{
				if (info.kind == kind)
					return info.name;
			}
			return KINDS[0].name;
		}

		std::string Lower(std::string_view text)
		{
			std::string out(text);
			for (char &c : out)
			{
				if (c >= 'A' && c <= 'Z')
					c = static_cast<char>(c - 'A' + 'a');
			}
			return out;
		}

		/* @brief The file a virtual path is, for messages. */
		std::string PhysicalName(const std::string_view virtualPath)
		{
			const std::optional<std::filesystem::path> path = VFS::Get().Resolve(virtualPath);
			return path ? VFS::ToUtf8(*path) : std::string(virtualPath);
		}

		/* @brief The first sign_library.broken[.n].json that doesn't exist yet. */
		std::string FreeBrokenName()
		{
			const VFS::FileSystem &vfs = VFS::Get();
			std::string name = "user:/sign_library.broken.json";
			for (int n = 1; vfs.Exists(name) && n < 10000; ++n)
				name = std::format("user:/sign_library.broken.{}.json", n);
			return name;
		}

		std::string LastPart(const std::string &virtualPath)
		{
			const size_t slash = virtualPath.find_last_of('/');
			return slash == std::string::npos ? virtualPath : virtualPath.substr(slash + 1);
		}

		/* @brief The open project's kit with this id, when it lists it (usable or not); nullptr otherwise. */
		const ProjectFile::ProjectSignKit *FindProjectKit(const std::string &id)
		{
			const ProjectFile::ProjectSignKits *kits = EditorProjects::GetSignKits();
			return kits && !id.empty() ? kits->Find(id) : nullptr;
		}
	}

	// -------------------------------------------------------
	// Loading and saving

	void SignEditorPanel::LoadLibrary()
	{
		m_LibraryLoaded = true;
		XPlane::SignLibrary library;
		if (ReadLibraryFile(library, nullptr))
			ShowLibrary(std::move(library));
		else
		{
			m_LibraryLocked = true;		// A file that couldn't be read is never written over
			ShowLibrary({});
		}
	}

	bool SignEditorPanel::ReadLibraryFile(XPlane::SignLibrary &out, bool *setAside)
	{
		out = {};
		if (setAside)
			*setAside = false;
		const VFS::FileSystem &vfs = VFS::Get();
		if (!vfs.Exists(LIBRARY_FILE))
			return true;	// Nothing saved yet (or another editor's copy was set aside): an empty library

		std::string bytes, error;
		if (!vfs.Read(LIBRARY_FILE, bytes, &error))
		{
			EDITOR_WARN_TAG(LOG_TAG, "Could not read the sign library {}: {}", PhysicalName(LIBRARY_FILE), error);
			m_LibraryNote = TrF("Your sign library couldn't be read: {}", error);
			return false;
		}

		if (XPlane::ParseSignLibrary(XPlane::SkipByteOrderMark(bytes), out, &error))
			return true;

		// Damaged: keep the file under another name (never over an earlier copy), then start empty
		const std::string broken = FreeBrokenName();
		std::string copyError;
		if (!vfs.Copy(LIBRARY_FILE, broken, false, &copyError))
		{
			EDITOR_WARN_TAG(LOG_TAG, "The sign library {} is damaged ({}) and could not be copied to {}: {}; it is "
				"left as it is and saving is off", PhysicalName(LIBRARY_FILE), error, PhysicalName(broken), copyError);
			m_LibraryLocked = true;
			m_LibraryNote = TrF("Your sign library couldn't be read and couldn't be set aside: saving is off so it "
				"isn't overwritten ({})", error);
			return false;
		}
		std::string removeError;
		if (!vfs.Remove(LIBRARY_FILE, &removeError))
			EDITOR_WARN_TAG(LOG_TAG, "Could not remove the damaged sign library {}: {}", PhysicalName(LIBRARY_FILE),
				removeError);
		EDITOR_WARN_TAG(LOG_TAG, "The sign library {} is damaged ({}): kept as {}, starting with an empty library",
			PhysicalName(LIBRARY_FILE), error, PhysicalName(broken));
		m_LibraryNote = TrF("Your sign library couldn't be read: it was kept as {}", LastPart(broken));
		if (setAside)
			*setAside = true;
		out = {};
		return true;
	}

	std::optional<XPlane::SignLibraryChange> SignEditorPanel::ChangeLibrary(
		const std::function<XPlane::SignLibraryChange(XPlane::SignLibrary &)> &change)
	{
		if (m_LibraryLocked)
		{
			SetHint(Tr("Saving is off: the sign library file couldn't be read or set aside, and saving would "
				"overwrite it"), true);
			return std::nullopt;
		}
		// The file as it is now: another editor may have saved, renamed or deleted signs since it was last read
		// (unreadable: this change is refused and nothing is written; damaged and not set aside: saving goes off)
		XPlane::SignLibrary library;
		bool setAside = false;
		if (!ReadLibraryFile(library, &setAside))
		{
			SetHint(m_LibraryNote, true);
			return std::nullopt;
		}

		const XPlane::SignLibraryChange result = change(library);
		if (!XPlane::IsSignLibraryChanged(result))
		{
			ShowLibrary(std::move(library));	// Nothing written: the list shows the file as it is
			return result;
		}

		std::string error;
		if (!VFS::Get().Write(LIBRARY_FILE, XPlane::WriteSignLibrary(library), &error))
		{
			EDITOR_WARN_TAG(LOG_TAG, "Could not write the sign library {}: {}", PhysicalName(LIBRARY_FILE), error);
			SetHint(TrF("The sign library couldn't be saved: {}", error), true);
			if (setAside)
				ShowLibrary({});	// The damaged file was set aside just now: there is no library on disk
			return std::nullopt;
		}
		if (!setAside)
			m_LibraryNote.clear();		// A damaged file set aside just now stays noted
		ShowLibrary(std::move(library));
		return result;
	}

	void SignEditorPanel::ShowLibrary(XPlane::SignLibrary library)
	{
		m_Library = std::move(library);
		RebuildLibraryCards();
	}

	void SignEditorPanel::RebuildLibraryCards()
	{
		m_LibraryCards.clear();
		m_LibraryCards.reserve(m_Library.signs.size());
		for (const XPlane::SignLibraryEntry &entry : m_Library.signs)
		{
			LibraryCard card;
			card.entry = entry;
			// A sign saved with a kit the open project has reads with the kit's glyph names; the card shows X-Plane's
			// art either way, its kit as a badge
			const ProjectFile::ProjectSignKit *kit = FindProjectKit(entry.kit);
			card.parsed = XPlane::ParseSignText(entry.text, kit ? kit->parse : XPlane::SignParseOptions{});
			card.layout = XPlane::LayoutSign(card.parsed, entry.size);
			if (XPlane::IsXPlaneSignKitId(entry.kit))
				card.kitName = Tr(Ctx("sign kit choice", "X-Plane"));
			else if (kit)
				card.kitName = kit->kit && !kit->kit->name.empty() ? kit->kit->name : kit->reference.name;
			if (card.kitName.empty())
				card.kitName = entry.kit;
			card.kind = XPlane::ClassifySign(card.parsed);
			card.backFace = card.parsed.front.glyphs.empty() && !card.parsed.back.glyphs.empty();
			card.searchKey = Lower(entry.name) + "\n" + Lower(entry.text);
			m_LibraryCards.push_back(std::move(card));
		}
	}

	// -------------------------------------------------------
	// Gestures

	bool SignEditorPanel::CanSaveToLibrary(const char **why) const
	{
		const char *reason = nullptr;
		if (m_LibraryLocked)
			reason = Tr("Saving is off: the sign library file couldn't be read or set aside, and saving would "
				"overwrite it");
		else if (XPlane::IsEmptySign(m_Working.parsed))
			reason = Tr("The sign is empty: add glyphs to it first");
		else if (!m_Working.parsed.IsValid())
			reason = Tr("Fix the sign's text first: X-Plane can't read it");
		else if (XPlane::TrimSignName(m_Working.name).empty())
			reason = Tr("Give the sign a name first: the library keeps signs by name");
		if (why)
			*why = reason;
		return reason == nullptr;
	}

	void SignEditorPanel::SaveToLibrary()
	{
		if (!CanSaveToLibrary(nullptr))
			return;
		// The sign's kit choice goes with it (the library names it; a project that has it gives it back)
		const XPlane::SignLibraryEntry entry{ XPlane::TrimSignName(m_Working.name),
			XPlane::WriteSignText(m_Working.parsed), m_Working.size, {}, m_Working.kit, m_Working.kitPadding };
		const std::optional<XPlane::SignLibraryChange> result = ChangeLibrary([&entry](XPlane::SignLibrary &library)
			{ return XPlane::PutSignLibraryEntry(library, entry); });
		if (result == XPlane::SignLibraryChange::Replaced)
			SetHint(TrF("Replaced \"{}\" in the sign library", entry.name), false);
		else if (result == XPlane::SignLibraryChange::Added)
			SetHint(TrF("Saved \"{}\" to the sign library", entry.name), false);
	}

	void SignEditorPanel::LoadFromLibrary(const size_t index)
	{
		if (index >= m_Library.signs.size())
			return;
		const XPlane::SignLibraryEntry entry = m_Library.signs[index];
		// The sign being worked on is one Ctrl+Z away
		PushUndo(TakeSnapshot());
		m_Working.name = entry.name;
		m_Working.size = std::clamp(entry.size, 1, 5);
		// Its kit when the open project has it (or X-Plane's sign); else the airport's default, saying so
		const bool missing = !entry.kit.empty() && !XPlane::IsXPlaneSignKitId(entry.kit) &&
			!FindProjectKit(entry.kit);
		TakeKit(missing ? std::string() : entry.kit, entry.kitPadding);
		SetText(entry.text);
		m_Working.source.reset();
		m_Working.dirty = false;
		m_NameEdit.reset();
		ResetEditState();
		if (missing)
		{
			// TRANSLATORS: Loading a saved sign whose sign kit (its id) the open project doesn't have
			SetHint(TrF("Loaded \"{}\" from the sign library. It was saved with the sign kit '{}', which this project "
				"doesn't have: it uses the airport's default kit", entry.name, entry.kit), true);
		}
		else
			SetHint(TrF("Loaded \"{}\" from the sign library", entry.name), false);
	}

	bool SignEditorPanel::RenameLibrarySign(const std::string &from, const std::string &name)
	{
		const std::string trimmed = XPlane::TrimSignName(name);
		const std::optional<XPlane::SignLibraryChange> result = ChangeLibrary([&](XPlane::SignLibrary &library)
			{ return XPlane::RenameSignLibraryEntry(library, from, trimmed); });
		if (!result)
		{
			m_LibraryRenameError = m_Hint;		// Not read or not written: why
			return false;
		}
		switch (*result)
		{
			case XPlane::SignLibraryChange::Renamed:
				m_LibraryRenameError.clear();
				SetHint(TrF("Renamed to \"{}\"", trimmed), false);
				return true;
			case XPlane::SignLibraryChange::EmptyName:
				m_LibraryRenameError = Tr("A sign needs a name");
				break;
			case XPlane::SignLibraryChange::NameTaken:
				m_LibraryRenameError = Tr("Another saved sign already has that name");
				break;
			default:
				// TRANSLATORS: Renaming or deleting a saved sign that another running editor renamed or deleted
				m_LibraryRenameError = TrF("\"{}\" isn't in your sign library any more: another editor changed it",
					from);
				break;
		}
		SetHint(m_LibraryRenameError, true);
		return false;
	}

	void SignEditorPanel::DeleteLibrarySign(const std::string &name)
	{
		const std::optional<XPlane::SignLibraryChange> result = ChangeLibrary([&name](XPlane::SignLibrary &library)
			{ return XPlane::RemoveSignLibraryEntry(library, name); });
		if (result == XPlane::SignLibraryChange::Removed)
			SetHint(TrF("Deleted \"{}\" from the sign library", name), false);
		else if (result == XPlane::SignLibraryChange::Missing)
			SetHint(TrF("\"{}\" isn't in your sign library any more: another editor changed it", name), true);
	}

	// -------------------------------------------------------
	// Drawing

	void SignEditorPanel::DrawLibrary()
	{
		const ImGuiStyle &style = ImGui::GetStyle();

		// Save current sign to library
		const char *why = nullptr;
		const bool canSave = CanSaveToLibrary(&why);
		const std::string save = EditorUI::IconLabel(SEDX_ICON_FLOPPY_O, "Save current sign to library");
		ImGui::BeginDisabled(!canSave);
		const bool savePressed = ImGui::Button(save.c_str(), ImVec2(-FLT_MIN, 0.0f));
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("%s", canSave ? Tr("Keep this sign under its name in your sign library, the same in "
				"every project (a sign with the same name is replaced)") : why);
		if (savePressed && canSave)
			SaveToLibrary();

		if (!m_LibraryNote.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(Palette::Warning));
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(m_LibraryNote.c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopStyleColor();
		}

		// Search (name or text) and the kind chips
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##LibrarySearch", Tr("Search saved signs"), &m_LibrarySearch);
		if (ImGui::IsItemActivated())
			DropKeyboard();		// Typing goes to the field, not the face strips
		EditorUI::ItemTooltip("Search the saved signs by name or sign text");

		const float available = ImGui::GetContentRegionAvail().x;
		float used = 0.0f;
		const auto chip = [&](const Msg &name, const int filter)
		{
			ImGui::PushID(filter);		// Each chip its own ID, whatever its translated label
			const char *label = TrL(name);
			const float width = ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2.0f;
			if (used > 0.0f)
			{
				if (used + style.ItemSpacing.x + width <= available)
				{
					ImGui::SameLine();
					used += style.ItemSpacing.x;
				}
				else
					used = 0.0f;
			}
			used += width;
			const bool active = m_LibraryFilter == filter;
			if (active)
			{
				ImGui::PushStyleColor(ImGuiCol_Button, ToStyle(Palette::Accent));
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ToStyle(Palette::AccentHovered));
				ImGui::PushStyleColor(ImGuiCol_ButtonActive, ToStyle(Palette::Accent));
			}
			if (ImGui::SmallButton(label))
				m_LibraryFilter = filter;
			if (active)
				ImGui::PopStyleColor(3);
			ImGui::PopID();
		};
		chip(ALL_SIGNS, -1);
		for (const KindInfo &info : KINDS)
			chip(info.name, static_cast<int>(info.kind));

		ImGui::Spacing();
		DrawLibraryCards();
	}

	void SignEditorPanel::DrawLibraryCards()
	{
		if (m_LibraryCards.empty())
		{
			ImGui::PushTextWrapPos(0.0f);
			EditorUI::EmptyState("No saved signs yet: build a sign, give it a name and choose Save current sign to "
				"library");
			ImGui::PopTextWrapPos();
		}

		const float scale = UiScale();
		const ImGuiStyle &style = ImGui::GetStyle();
		const float spacing = style.ItemSpacing.x;
		const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
		const int columns = std::max(1, static_cast<int>((width + spacing) / (CARD_MIN_WIDTH * scale + spacing)));
		const float cardWidth = std::floor((width - spacing * static_cast<float>(columns - 1)) /
			static_cast<float>(columns));
		const float pad = std::round(4.0f * scale);
		const float previewHeight = std::round(cardWidth * 0.5f);
		const float lineHeight = ImGui::GetTextLineHeight();
		const ImVec2 cardSize(cardWidth, previewHeight + lineHeight * 2.0f + pad * 3.0f);

		const std::string search = Lower(m_LibrarySearch);
		ImDrawList *draw = ImGui::GetWindowDrawList();
		const ImTextureID atlas = GetAtlasTexture();
		std::optional<size_t> toLoad;
		std::optional<std::string> toDelete;
		int shown = 0;
		for (size_t i = 0; i < m_LibraryCards.size(); ++i)
		{
			const LibraryCard &card = m_LibraryCards[i];
			if (m_LibraryFilter >= 0 && static_cast<int>(card.kind) != m_LibraryFilter)
				continue;
			if (!search.empty() && card.searchKey.find(search) == std::string::npos)
				continue;
			if (shown % columns != 0)
				ImGui::SameLine(0.0f, spacing);
			++shown;

			ImGui::PushID(static_cast<int>(i));
			const ImVec2 min = ImGui::GetCursorScreenPos();
			const ImVec2 max(min.x + cardSize.x, min.y + cardSize.y);
			ImGui::InvisibleButton("##Card", cardSize);
			const bool hovered = ImGui::IsItemHovered();
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
				toLoad = i;
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
			{
				ImGui::BeginTooltip();
				ImGui::TextUnformatted(card.entry.name.c_str());
				ImGui::TextDisabled("%s \xC2\xB7 %d \xC2\xB7 %s", Tr(KindName(card.kind)), card.entry.size,
					XPlane::GetSignSizeName(card.entry.size));
				ImGui::TextDisabled("%s", card.entry.text.c_str());
				if (!card.kitName.empty())
				{
					// TRANSLATORS: A saved sign's tooltip: the sign kit it was saved with
					ImGui::TextDisabled("%s %s", SEDX_ICON_PUZZLE_PIECE, TrF("Sign kit: {}", card.kitName).c_str());
				}
				ImGui::TextUnformatted(Tr("Click to load it into the editor; right-click to rename or delete"));
				ImGui::EndTooltip();
			}

			// Drawn only when in view (a long library scrolls): the layout above still advances for every card
			if (ImGui::IsRectVisible(min, max))
			{
				draw->AddRectFilled(min, max, ToU32(hovered ? Palette::FrameHovered : Palette::Frame), 4.0f);
				draw->AddRect(min, max, ToU32(hovered ? Palette::Accent : Palette::Border), 4.0f);
				SignPreview::Options options;
				options.back = card.backFace;
				options.inset = true;
				options.scale = scale;
				SignPreview::DrawSignElevation(draw, ImVec2(min.x + pad, min.y + pad),
					ImVec2(max.x - pad, min.y + pad + previewHeight), card.parsed, card.layout, atlas, options);
				// A sign saved with a kit: its badge in the preview's top-right corner
				if (!card.kitName.empty())
				{
					const ImVec2 badge = ImGui::CalcTextSize(SEDX_ICON_PUZZLE_PIECE);
					SignPreview::DrawTag(draw, ImVec2(max.x - pad * 2.0f - badge.x - std::round(4.0f * scale),
						min.y + pad * 2.0f), SEDX_ICON_PUZZLE_PIECE, Palette::Accent, std::round(2.0f * scale));
				}

				// The name, then the kind and the size code ("Direction · 2")
				const float textTop = min.y + pad * 2.0f + previewHeight;
				const std::string kind = std::format("{} \xC2\xB7 {}", Tr(KindName(card.kind)), card.entry.size);
				draw->PushClipRect(ImVec2(min.x + pad, textTop), ImVec2(max.x - pad, max.y), true);
				draw->AddText(ImVec2(min.x + pad, textTop), ToU32(Palette::Text), card.entry.name.c_str());
				draw->AddText(ImVec2(min.x + pad, textTop + lineHeight), ToU32(Palette::TextDisabled), kind.c_str());
				draw->PopClipRect();
			}

			if (ImGui::BeginPopupContextItem("##CardMenu"))
			{
				ImGui::BeginDisabled(m_LibraryLocked);
				if (ImGui::MenuItem(TrL("Rename\xE2\x80\xA6##LibraryRename")))
				{
					m_LibraryRenameFrom = card.entry.name;
					m_LibraryRenameText = card.entry.name;
					m_LibraryRenameError.clear();
					m_LibraryOpenRename = true;
				}
				if (ImGui::MenuItem(TrL("Delete##LibraryDelete")))
					toDelete = card.entry.name;
				ImGui::EndDisabled();
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}

		if (shown == 0 && !m_LibraryCards.empty())
		{
			ImGui::PushTextWrapPos(0.0f);
			EditorUI::EmptyState("No saved sign matches the search");
			ImGui::PopTextWrapPos();
		}

		// Rename: a small popup with the name in a text field
		if (m_LibraryOpenRename)
		{
			ImGui::OpenPopup("##LibraryRenamePopup");
			m_LibraryOpenRename = false;
		}
		if (ImGui::BeginPopup("##LibraryRenamePopup"))
		{
			// The entry is named, not counted: another editor's changes (read before each change) don't move it
			ImGui::TextUnformatted(Tr("Rename sign"));
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(220.0f * scale);
			const bool entered = ImGui::InputText("##LibraryRenameField", &m_LibraryRenameText,
				ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::SameLine();
			const bool pressed = ImGui::Button(TrL("Rename##LibraryRenameOk"));
			if ((entered || pressed) && RenameLibrarySign(m_LibraryRenameFrom, m_LibraryRenameText))
				ImGui::CloseCurrentPopup();
			if (!m_LibraryRenameError.empty())
			{
				ImGui::PushStyleColor(ImGuiCol_Text, ToStyle(Palette::Warning));
				ImGui::TextUnformatted(m_LibraryRenameError.c_str());
				ImGui::PopStyleColor();
			}
			ImGui::EndPopup();
		}

		if (toDelete)
			DeleteLibrarySign(*toDelete);
		else if (toLoad)
			LoadFromLibrary(*toLoad);
	}
}

// -------------------------------------------------------
