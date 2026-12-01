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
 * sign_editor_kits.cpp
 * -------------------------------------------------------
 * Created: 30/11/2026
 * -------------------------------------------------------
 */
#include "sign_editor_panel.h"
#include "project_panel.h"
#include "sign_preview.h"
#include <Editor/core/editor_project.h>
#include <Editor/core/editor_ui.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <utility>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/ui_impl.h>
#include <SceneryEditorX/xplane/xp_texture_loader.h>

// -------------------------------------------------------

/**
 * The SIGN EDITOR's sign kit (issue 116 part 4): the working sign's kit choice as AptSign::kit makes it (the airport's
 * default, X-Plane's own sign or one of the open project's SIGN KITS) and its padding, resolved against the project
 * each frame; the kit's flat preview of the sign (SignPreview::BuildKitSign, made again only when the sign or the kit
 * changes) and its day texture; the toolbar's kit button and its popup; the Kit tab's tiles. Outside a project (an
 * airport opened from a pack, --sign-kit included) the choice is X-Plane's sign and the button is off.
 */
namespace SceneryEditorX
{
	namespace
	{
		constexpr const char *LOG_TAG = "SignEditor";

		/* @brief A kit as the panel names it: its own name, else the project's, else its id; "(missing)" unlisted. */
		std::string KitName(const ProjectFile::ProjectSignKits *kits, const std::string &id)
		{
			if (const ProjectFile::ProjectSignKit *kit = kits ? kits->Find(id) : nullptr)
			{
				if (kit->kit && !kit->kit->name.empty())
					return kit->kit->name;
				return kit->reference.name.empty() ? id : kit->reference.name;
			}
			// TRANSLATORS: {} is the id of a sign kit the project doesn't list (signs still name it)
			return TrF("{} (missing)", id);
		}

		const char *XPlaneLabel()
		{
			// TRANSLATORS: A sign kit choice: the sign is X-Plane's own (drawn from X-Plane's sign atlas)
			return Tr(Ctx("sign kit choice", "X-Plane"));
		}
	}

	// -------------------------------------------------------
	// The kit choice

	SignEditorPanel::KitChoice SignEditorPanel::ResolveKit() const
	{
		KitChoice choice;
		choice.defaultName = XPlaneLabel();
		const ProjectFile::ProjectAirport *airport = EditorProjects::GetShownProjectAirport();
		const ProjectFile::ProjectSignKits *kits = airport ? EditorProjects::GetSignKits() : nullptr;
		if (!airport || !kits)
			return choice;		// Kits are a project's: elsewhere a sign is X-Plane's own

		choice.available = true;
		const std::string defaultKit = XPlane::ResolveSignKit(XPlane::AptSign{}, airport->defaultSignKit);
		if (!defaultKit.empty())
			choice.defaultName = KitName(kits, defaultKit);
		XPlane::AptSign sign;
		sign.kit = m_Working.kit;
		choice.id = XPlane::ResolveSignKit(sign, airport->defaultSignKit);
		if (choice.id.empty())
			return choice;

		// The scene's words for a kit it can't use (ProjectSignKits::CheckSign)
		choice.name = KitName(kits, choice.id);
		const ProjectFile::ProjectSignKit *entry = kits->Find(choice.id);
		if (!entry)
			choice.problem = "kit '" + choice.id + "' isn't one of the project's sign kits";
		else if (!entry->kit)
			choice.problem = entry->problem;
		else
		{
			choice.kit = entry->kit;
			choice.parse = entry->parse;
		}
		return choice;
	}

	void SignEditorPanel::RefreshKit()
	{
		// Library cards read their signs with their kits' glyph names: again when the project's kits changed
		std::string seen;
		if (const ProjectFile::ProjectSignKits *kits = EditorProjects::GetSignKits())
		{
			for (const auto &[id, entry] : kits->kits)
				seen += std::format("{}\n{}\n", id, reinterpret_cast<uintptr_t>(entry.kit.get()));
		}
		if (seen != m_KitsSeen)
		{
			m_KitsSeen = std::move(seen);
			RebuildLibraryCards();
		}

		// Another kit (read again, listed, removed, another airport or default): the text is read again with its
		// glyph names and laid out again; nothing changes in the sign itself
		KitChoice next = ResolveKit();
		const bool reread = next.available != m_Kit.available || next.id != m_Kit.id || next.kit != m_Kit.kit;
		const bool relabel = next.name != m_Kit.name || next.problem != m_Kit.problem ||
			next.defaultName != m_Kit.defaultName;
		if (!reread && !relabel)
			return;
		m_Kit = std::move(next);
		if (reread)
			SetText(m_Working.text);
	}

	void SignEditorPanel::TakeKit(std::string kit, const XPlane::AptSignKitPadding padding)
	{
		m_Working.kit = std::move(kit);
		m_Working.kitPadding = padding;
		m_Kit = ResolveKit();
	}

	void SignEditorPanel::ChooseKit(std::string kit, const XPlane::AptSignKitPadding padding)
	{
		if (kit == m_Working.kit && padding == m_Working.kitPadding)
			return;
		PushUndo(TakeSnapshot());
		TakeKit(std::move(kit), padding);
		SetText(m_Working.text);		// Read with the new kit's glyph names
		m_Working.dirty = true;
		SetHint("", false);
		ClampEditState();
	}

	std::string SignEditorPanel::EffectiveKit() const
	{
		return m_Kit.available ? m_Working.kit : std::string();
	}

	XPlane::AptSignKitPadding SignEditorPanel::EffectivePadding() const
	{
		return m_Kit.available ? m_Working.kitPadding : XPlane::AptSignKitPadding::Default;
	}

	std::string SignEditorPanel::GetKitProblem() const
	{
		if (m_Kit.id.empty())
			return {};
		if (!m_Kit.kit)
			return m_Kit.problem;
		return m_KitSign.problems.empty() ? std::string() : m_KitSign.problems.front();
	}

	// -------------------------------------------------------
	// The kit's preview

	void SignEditorPanel::UpdateKitPreview()
	{
		m_KitSign = {};
		if (!m_Kit.kit)
		{
			// No kit draws the sign: its texture goes (never kept past the kit, nor past the device)
			m_KitTexture = nullptr;
			m_KitTextureFile.clear();
			return;
		}
		if (m_KitPiecesFor != m_Kit.kit.get())
		{
			m_KitPieces.Clear();		// Another kit, or the same one read again: its pieces may have changed
			m_KitPiecesFor = m_Kit.kit.get();
		}
		if (m_Kit.kit->textures.present)
			LoadKitTexture(m_Kit.kit->textures.day);
		if (!m_Working.parsed.IsValid())
			return;
		m_KitSign = SignPreview::BuildKitSign(*m_Kit.kit, m_Kit.id, m_Working.parsed, m_Working.size,
			EffectivePadding(), m_KitPieces);
		if (!m_KitSign.elevation.texture.empty())
			LoadKitTexture(m_KitSign.elevation.texture);
	}

	void SignEditorPanel::LoadKitTexture(const std::string &texture)
	{
		if (!m_Kit.kit || texture.empty())
			return;
		const std::filesystem::path file = XPlane::TextureLoader::ResolveTexturePath(m_Kit.kit->folder, texture);
		if (file == m_KitTextureFile)
			return;
		m_KitTextureFile = file;
		m_KitTexture = file.empty() ? nullptr : XPlane::TextureLoader::Load(file, XPlane::TextureUsage::Albedo);
		if (!m_KitTexture)
		{
			EDITOR_WARN_TAG(LOG_TAG, "Could not read the sign kit texture {} of '{}': its preview is drawn in greys",
				file.empty() ? texture : VFS::ToUtf8(file), m_Kit.id);
		}
	}

	ImTextureID SignEditorPanel::GetKitTexture() const
	{
		return m_KitTexture ? UI::GetTextureID(m_KitTexture.Get()) : ImTextureID_Invalid;
	}

	// -------------------------------------------------------
	// The toolbar's kit button

	std::string SignEditorPanel::GetKitButtonLabel() const
	{
		std::string label;
		if (!m_Kit.available || XPlane::IsXPlaneSignKitId(m_Working.kit))
			label = XPlaneLabel();
		else if (m_Working.kit.empty())
		{
			// TRANSLATORS: A sign kit choice: the kit the airport's signs use; {} names it (a kit, or X-Plane)
			label = TrF("Airport default ({})", m_Kit.defaultName);
		}
		else
			label = m_Kit.name;
		return EditorUI::IconLabel(SEDX_ICON_PUZZLE_PIECE, label) + "###SignKitButton";
	}

	void SignEditorPanel::DrawKitPopup()
	{
		if (!ImGui::BeginPopup("##SignKitChoice"))
			return;
		const ProjectFile::ProjectDocument *document = EditorProjects::GetDocument();
		const ProjectFile::ProjectSignKits *kits = m_Kit.available ? EditorProjects::GetSignKits() : nullptr;
		if (!document || !kits)
		{
			ImGui::CloseCurrentPopup();		// The project went away while it was open
			ImGui::EndPopup();
			return;
		}

		// What draws the sign: the airport's default, X-Plane's own sign, then the project's kits
		ImGui::TextDisabled("%s", Tr("SIGN KIT"));
		const XPlane::AptSignKitPadding padding = m_Working.kitPadding;
		// TRANSLATORS: A sign kit choice: the kit the airport's signs use; {} names it (a kit, or X-Plane)
		const std::string airportDefault = TrF("Airport default ({})", m_Kit.defaultName) + "###KitDefault";
		if (ImGui::Selectable(airportDefault.c_str(), m_Working.kit.empty()) && !m_Working.kit.empty())
			ChooseKit({}, padding);
		EditorUI::ItemTooltip("The kit the airport's signs are drawn with (its Default sign kit in PROPERTIES): this "
			"sign follows it");
		const bool xplane = XPlane::IsXPlaneSignKitId(m_Working.kit);
		const std::string xplaneLabel = std::string(XPlaneLabel()) + "###KitXPlane";
		if (ImGui::Selectable(xplaneLabel.c_str(), xplane) && !xplane)
			ChooseKit(XPlane::XPLANE_SIGN_KIT_ID, padding);
		EditorUI::ItemTooltip("X-Plane's own sign (apt.dat row 20), whatever the airport's default kit is");

		// The project's kits by name; the sign's own when the project doesn't list it (shown, never changed silently)
		std::vector<std::string> ids;
		for (const ProjectFile::SignKitReference &kit : document->GetProject().signKits)
		{
			if (std::ranges::find(ids, kit.id) == ids.end())
				ids.push_back(kit.id);
		}
		if (!m_Working.kit.empty() && !xplane && std::ranges::find(ids, m_Working.kit) == ids.end())
			ids.push_back(m_Working.kit);
		if (!ids.empty())
			ImGui::Separator();
		for (const std::string &id : ids)
		{
			ImGui::PushID(id.c_str());
			const ProjectFile::ProjectSignKit *entry = kits->Find(id);
			const bool chosen = m_Working.kit == id;
			if (ImGui::Selectable(KitName(kits, id).c_str(), chosen) && !chosen)
				ChooseKit(id, padding);
			if (!entry)
			{
				// TRANSLATORS: A sign kit choice's tooltip: {} is the id of a kit the project doesn't list
				EditorUI::ItemTooltip(TrF("'{}' isn't one of the project's sign kits: the sign is drawn as an invalid "
					"sign until the kit is imported again", id));
			}
			else if (!entry->kit)
				EditorUI::ItemTooltip(id + ": " + entry->problem);
			else
				EditorUI::ItemTooltip(id);
			ImGui::PopID();
		}
		if (document->GetProject().signKits.empty())
		{
			ImGui::Spacing();
			ImGui::TextDisabled("%s", Tr("This project has no sign kits yet."));
			if (ImGui::Button(TrL("Import a sign kit in PROJECT\xE2\x80\xA6##ImportSignKit")))
			{
				ProjectPanel::RequestShowSignKits();
				ImGui::CloseCurrentPopup();
			}
			EditorUI::ItemTooltip("Opens the PROJECT panel's SIGN KITS, where Import Sign Kit... adds a kit to the "
				"project");
		}

		// Padding: only a sign drawn with a kit has one
		if (!m_Kit.id.empty())
		{
			ImGui::Separator();
			ImGui::TextDisabled("%s", Tr("PADDING"));
			const char *start = Tr(Ctx("sign padding", "Start"));
			const char *end = Tr(Ctx("sign padding", "End"));
			const std::string kitDefault = m_Kit.kit ?
				// TRANSLATORS: A sign padding choice: the kit's own; {} is where the kit pads (Start or End)
				TrF("Kit default ({})", m_Kit.kit->shorterFace == XPlane::SignKitPadSide::Start ? start : end) :
				std::string(Tr("Kit default"));
			const std::array<std::pair<XPlane::AptSignKitPadding, std::string>, 3> paddings = { {
				{ XPlane::AptSignKitPadding::Default, kitDefault + "###PaddingDefault" },
				{ XPlane::AptSignKitPadding::Start, std::string(start) + "###PaddingStart" },
				{ XPlane::AptSignKitPadding::End, std::string(end) + "###PaddingEnd" } } };
			// A size that centres the shorter face splits the blank around it: the padding has nothing to choose
			const int size = m_Working.size;
			const bool centred = m_Kit.kit && size >= 1 && size <= 5 &&
				m_Kit.kit->sizes[static_cast<size_t>(size - 1)].present &&
				m_Kit.kit->sizes[static_cast<size_t>(size - 1)].centreShorterFace;
			ImGui::BeginDisabled(centred);
			for (const auto &[choice, label] : paddings)
			{
				if (ImGui::Selectable(label.c_str(), choice == padding) && choice != padding)
					ChooseKit(m_Working.kit, choice);
				if (centred)
					EditorUI::ItemTooltip("This size centres the shorter face: the kit splits its blank around it");
				else
				{
					EditorUI::ItemTooltip("Which end of the shorter face the kit fills with blank pieces when the two "
						"faces aren't as long as each other, in its reading order: Start puts the blank before the "
						"text, End after it");
				}
			}
			ImGui::EndDisabled();
		}

		ImGui::Separator();
		if (ImGui::Selectable(TrL("Manage sign kits\xE2\x80\xA6##ManageSignKits")))
			ProjectPanel::RequestShowSignKits();
		EditorUI::ItemTooltip("Opens the PROJECT panel's SIGN KITS: import, reload or remove the project's kits");
		ImGui::EndPopup();
	}

	// -------------------------------------------------------
	// The Kit tab

	void SignEditorPanel::UpdateKitTiles()
	{
		const std::string key = m_Kit.kit ? std::format("{}\n{}\n{}\n{}", m_Kit.id,
			reinterpret_cast<uintptr_t>(m_Kit.kit.get()), m_Working.size, static_cast<int>(m_Color)) : std::string();
		if (key == m_KitTilesKey)
			return;
		m_KitTilesKey = key;
		m_KitTiles.clear();
		if (!m_Kit.kit)
			return;
		if (m_KitPiecesFor != m_Kit.kit.get())
		{
			m_KitPieces.Clear();
			m_KitPiecesFor = m_Kit.kit.get();
		}

		// Each kit glyph in the current colour when the kit shows it there, else the first colour it shows it in
		const XPlane::SignKit &kit = *m_Kit.kit;
		for (const XPlane::SignKitGlyphName &glyph : kit.GetGlyphNames())
		{
			KitTile tile;
			tile.name = glyph.name;
			std::vector<XPlane::SignColor> colors = { XPlane::SignColor::Fixed };
			if (!glyph.fixed)
			{
				colors = { m_Color, XPlane::SignColor::Yellow, XPlane::SignColor::Red, XPlane::SignColor::Location,
					XPlane::SignColor::Distance };
			}
			for (const XPlane::SignColor color : colors)
			{
				std::string why;
				if (XPlane::CanKitShowGlyph(kit, glyph.name, color, m_Working.size, &why))
				{
					tile.color = color;
					tile.enabled = true;
					break;
				}
				if (tile.why.empty())
					tile.why = XPlane::DescribeKitLayoutError(m_Kit.id, why);
			}
			if (tile.enabled)
			{
				XPlane::SignText one;
				one.front.glyphs.push_back({ glyph.name, tile.color, 0 });
				tile.sign = SignPreview::BuildKitSign(kit, m_Kit.id, one, m_Working.size,
					XPlane::AptSignKitPadding::Default, m_KitPieces);
				LoadKitTexture(tile.sign.elevation.texture);
			}
			else
				tile.color = glyph.fixed ? XPlane::SignColor::Fixed : m_Color;
			m_KitTiles.push_back(std::move(tile));
		}
	}
}

// -------------------------------------------------------
