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
 * project_panel.cpp
 * -------------------------------------------------------
 * Created: 19/10/2026
 * -------------------------------------------------------
 */
#include "project_panel.h"
#include <algorithm>
#include <chrono>
#include <future>
#include <memory>
#include <set>
#include <portable-file-dialogs.h>
#include <Editor/core/editor_project.h>
#include <Editor/core/editor_selection.h>
#include <Editor/core/editor_tools.h>
#include <Editor/core/project_dialogs.h>
#include <Editor/core/editor_theme.h>
#include <Editor/core/editor_ui.h>
#include <Editor/core/editor_visibility.h>
#include <SceneryEditorX/filesystem/file_system.h>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/source/imgui/misc/cpp/imgui_stdlib.h>
#include <SceneryEditorX/xplane/xp_text.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	namespace fs = std::filesystem;
	using namespace ProjectFile;
	using Section = ProjectDocument::Section;

	namespace
	{
		ImVec4 Color(const ImVec4 &palette)
		{
			return EditorTheme::ToStyle(palette);
		}

		const char *KindIcon(const ItemKind kind)
		{
			switch (kind)
			{
				case ItemKind::Group:				return SEDX_ICON_FOLDER;
				case ItemKind::Airport:				return SEDX_ICON_PLANE;
				case ItemKind::Object:				return SEDX_ICON_CUBE;
				case ItemKind::Polygon:				return SEDX_ICON_MAP;
				case ItemKind::Orthophoto:			return SEDX_ICON_PICTURE_O;
				case ItemKind::Line:				return SEDX_ICON_PENCIL;
				case ItemKind::String:				return SEDX_ICON_LINK;
				case ItemKind::Forest:				return SEDX_ICON_TREE;
				case ItemKind::Facade:				return SEDX_ICON_BUILDING;
				case ItemKind::Autogen:				return SEDX_ICON_ROAD;
				case ItemKind::ExclusionZone:
				case ItemKind::ExclusionPolygon:	return SEDX_ICON_BAN;
				case ItemKind::Raw:					return SEDX_ICON_CODE;
				case ItemKind::RoadNode:			return SEDX_ICON_DOT_CIRCLE_O;
				case ItemKind::Road:				return SEDX_ICON_ROAD;
			}
			return SEDX_ICON_CUBE;
		}

		/* @brief Text input that records an edit when the user finishes typing. */
		void EditText(const char *label, std::string &value, const Section section, const ImGuiInputTextFlags flags = 0)
		{
			EditorUI::PropertyLabel(label);
			ImGui::PushID(label);
			ImGui::InputText("##Value", &value, flags);
			if (ImGui::IsItemDeactivatedAfterEdit())
				EditorProjects::MarkEdited(section);
			ImGui::PopID();
		}

		using VFS::ToUtf8;

		const char *ExportKindName(const XPlane::ExportKind kind)
		{
			return XPlane::GetExportKindName(kind);
		}

		float s_FloatWidth = 0.0f;					// --project-float <width>
		bool s_ShowPanel = false;					// RequestShowSignKits: the panel opened and in front ...
		bool s_ShowSignKits = false;				// ... its SIGN KITS open and scrolled into view
		constexpr int FLOAT_SETTLE_FRAMES = 120;	// Held this long once the main window keeps its size

		// -------------------------------------------------------
		// Sign kits

		constexpr const char *LOG_TAG = "Project";

		/* @brief Import sign kit...: the folder chosen, what importing it would do, and its copy while that runs. */
		struct KitImport
		{
			bool openModal = false;					// Opened on the next frame, at the panel's level
			bool close = false;						// Done: the modal closes
			fs::path folder;						// The kit folder chosen
			fs::path lastFolder;					// Where the folder picker starts next time
			bool copy = false;						// "Copy into project"
			SignKitImport check;					// CheckSignKitImport of folder and copy

			// Copy into project, on a worker thread
			std::shared_ptr<SignKitCopyProgress> progress;
			std::future<std::string> job;			// Its error, "" when it worked
			SignKitReference reference;				// Listed once the copy is there ...
			fs::path copyTo;
			std::string projectUuid;				// ... when this project is still open ...
			fs::path projectFolder;					// ... in this folder
			std::string error;						// Why the last copy failed

			~KitImport()
			{
				if (progress)
					progress->cancel = true;		// A copy still running stops (the future waits for it)
			}
		};

		KitImport &Import()
		{
			static KitImport import;
			return import;
		}

		/* @brief Removing a kit something still names waits for an answer. */
		struct KitRemoval
		{
			bool openModal = false;
			std::string id;
			std::string name;
			EditorProjects::SignKitUse use;
		};

		KitRemoval &Removal()
		{
			static KitRemoval removal;
			return removal;
		}

		// TRANSLATORS: Short names of the five sign sizes, as a sign kit lists the ones it offers
		constexpr Msg KIT_SIZES[] = { Ctx("sign kit size", "Small"), Ctx("sign kit size", "Medium"),
			Ctx("sign kit size", "Large"), Ctx("sign kit size", "Large distance"),
			Ctx("sign kit size", "Small distance") };

		/* @brief The sign sizes (apt.dat codes 1-5) a kit offers, by short name, joined with middle dots. */
		std::string KitSizes(const XPlane::SignKit &kit)
		{
			std::string text;
			for (size_t i = 0; i < kit.sizes.size() && i < std::size(KIT_SIZES); ++i)
			{
				if (kit.sizes[i].present)
					text += (text.empty() ? "" : " \xC2\xB7 ") + std::string(Tr(KIT_SIZES[i]));
			}
			return text;
		}

		/* @brief What each size of a kit offers, a line each: "Small: Yellow, Red, Location, Symbols". */
		std::string KitSizeColors(const XPlane::SignKit &kit)
		{
			static constexpr Msg COLORS[] = { Ctx("sign colour", "Yellow"), Ctx("sign colour", "Red"),
				Ctx("sign colour", "Location"), Ctx("sign colour", "Distance"), Ctx("sign glyphs", "Symbols") };
			std::string text;
			for (size_t i = 0; i < kit.sizes.size() && i < std::size(KIT_SIZES); ++i)
			{
				if (!kit.sizes[i].present)
					continue;
				std::string colors;
				for (size_t c = 0; c < std::size(COLORS); ++c)
				{
					if (kit.OffersColor(static_cast<int>(i) + 1, static_cast<XPlane::SignColor>(c)))
						colors += (colors.empty() ? "" : ", ") + std::string(Tr(COLORS[c]));
				}
				// TRANSLATORS: A sign kit's size and the sign colours it has pieces of at that size
				text += (text.empty() ? "" : "\n") + TrF("{0}: {1}", Tr(KIT_SIZES[i]), colors);
			}
			return text;
		}

		/* @brief The name a kit goes by: the kit's own, else the name the project keeps, else its id. */
		std::string KitName(const ProjectSignKit *kit, const SignKitReference &reference)
		{
			if (kit && kit->kit && !kit->kit->name.empty())
				return kit->kit->name;
			return reference.name.empty() ? reference.id : reference.name;
		}

		/* @brief What importing the chosen folder (copied or not) would do, read again from disk. */
		void CheckImport(KitImport &import)
		{
			const ProjectDocument *document = EditorProjects::GetDocument();
			if (!document)
			{
				import.check = SignKitImport();
				return;
			}
			const fs::path folder = document->HasFile() ? EditorProjects::GetProjectFolder() : fs::path();
			import.check = CheckSignKitImport(document->GetProject(), folder, import.folder, import.copy);
		}

		/* @brief Asks for a kit folder, then opens Import Sign Kit on it. */
		void ChooseKitFolder()
		{
			KitImport &import = Import();
			const fs::path start = !import.lastFolder.empty() ? import.lastFolder : EditorProjects::GetProjectFolder();
			const std::string chosen = pfd::select_folder(Tr("Choose a sign kit: the folder holding its signkit.json"),
				ToUtf8(start)).result();
			if (chosen.empty())
				return;
			import.folder = VFS::FromUtf8(chosen);
			import.lastFolder = import.folder.parent_path();
			import.copy = false;
			import.error.clear();
			import.close = false;
			CheckImport(import);
			import.openModal = true;
		}

		/* @brief Import: lists the kit where it is, or starts copying it into the project (listed once it is there). */
		void StartImport(KitImport &import)
		{
			CheckImport(import);	// As the disk is now
			if (!import.check.CanImport())
				return;
			if (import.check.copyTo.empty())
			{
				if (EditorProjects::AddSignKit(import.check.reference))
					import.close = true;
				return;
			}
			const ProjectDocument *document = EditorProjects::GetDocument();
			import.reference = import.check.reference;
			import.copyTo = import.check.copyTo;
			import.projectUuid = document ? document->GetProject().info.uuid : std::string();
			import.projectFolder = EditorProjects::GetProjectFolder();
			import.error.clear();
			import.progress = std::make_shared<SignKitCopyProgress>();
			EDITOR_INFO_TAG(LOG_TAG, "Copying sign kit '{}' from {} into {}", import.reference.id,
				ToUtf8(import.check.folder), ToUtf8(import.copyTo));
			import.job = std::async(std::launch::async,
				[from = import.check.folder, to = import.copyTo, progress = import.progress]
				{
					std::string error;
					if (CopySignKitFolder(from, to, progress.get(), &error))
						return std::string();
					return error.empty() ? std::string("the copy failed") : error;
				});
		}

		/* @brief A copy that finished: its kit is listed (the same project still open), or why it failed is kept. */
		void FinishCopy(KitImport &import)
		{
			if (!import.job.valid() || import.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
				return;
			const std::string error = import.job.get();
			const bool cancelled = import.progress && import.progress->cancel;
			import.progress.reset();
			if (!error.empty())
			{
				import.error = cancelled ? std::string(Tr("The copy was cancelled: nothing was imported")) : error;
				EDITOR_WARN_TAG(LOG_TAG, "Sign kit '{}' not copied into the project: {}", import.reference.id, error);
				CheckImport(import);
				return;
			}
			const ProjectDocument *document = EditorProjects::GetDocument();
			if (!document || document->GetProject().info.uuid != import.projectUuid ||
				EditorProjects::GetProjectFolder() != import.projectFolder)
			{
				EDITOR_WARN_TAG(LOG_TAG, "Sign kit '{}' was copied to {}, but the project it was for is closed: it "
					"wasn't added to a project", import.reference.id, ToUtf8(import.copyTo));
				import.close = true;
				return;
			}
			EDITOR_INFO_TAG(LOG_TAG, "Sign kit '{}' copied into {}", import.reference.id, ToUtf8(import.copyTo));
			EditorProjects::AddSignKit(import.reference);
			import.close = true;
		}

		/* @brief Removes a kit, asking first when signs or an airport default still name it. */
		void AskRemoveKit(const std::string &id, const std::string &name)
		{
			EditorProjects::SignKitUse use = EditorProjects::GetSignKitUse(id);
			if (use.signs == 0 && use.defaults.empty())
			{
				EditorProjects::RemoveSignKit(id);
				return;
			}
			KitRemoval &removal = Removal();
			removal.id = id;
			removal.name = name;
			removal.use = std::move(use);
			removal.openModal = true;
		}

		/* @brief Wrapped text in a palette colour. */
		void ColoredWrapped(const ImVec4 &palette, const std::string &text)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, Color(palette));
			ImGui::TextWrapped("%s", text.c_str());
			ImGui::PopStyleColor();
		}

		/* @brief Import Sign Kit's contents: the kit, why it can't be imported, the copy choice, the buttons. */
		void DrawImportBody(KitImport &import, const float dpi)
		{
			const SignKitImport &check = import.check;
			const bool copying = import.job.valid();
			ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 560.0f * dpi);

			if (EditorUI::BeginPropertyGrid("##ImportSignKit", 90.0f))
			{
				EditorUI::PropertyLabel("Folder");
				ImGui::TextWrapped("%s", ToUtf8(check.folder).c_str());
				if (check.kit)
				{
					EditorUI::PropertyLabel("Name");
					ImGui::TextWrapped("%s", check.kit->name.c_str());
					EditorUI::PropertyLabel("Id");
					ImGui::TextUnformatted(check.kit->id.c_str());
					EditorUI::PropertyLabel("Kind");
					ImGui::TextUnformatted(check.kit->kind.c_str());
					if (!check.kit->author.empty())
					{
						EditorUI::PropertyLabel("Author");
						ImGui::TextWrapped("%s", check.kit->author.c_str());
					}
					EditorUI::PropertyLabel("Sizes");
					const std::string sizes = KitSizes(*check.kit);
					ImGui::TextWrapped("%s", sizes.empty() ? Tr("None") : sizes.c_str());
					if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
						EditorUI::ItemTooltip(KitSizeColors(*check.kit));
				}
				EditorUI::EndPropertyGrid();
			}

			// What keeps it out
			if (!check.kit)
			{
				ColoredWrapped(EditorTheme::Palette::Error, std::string(SEDX_ICON_EXCLAMATION_TRIANGLE) + "  " +
					Tr("This folder holds no sign kit that can be read:"));
				constexpr size_t SHOWN = 8;
				for (size_t i = 0; i < check.kitErrors.size() && i < SHOWN; ++i)
					ImGui::BulletText("%s", check.kitErrors[i].c_str());
				if (check.kitErrors.size() > SHOWN)
				{
					const size_t more = check.kitErrors.size() - SHOWN;
					ImGui::TextDisabled("%s", TrNF("... and {} more problem", "... and {} more problems",
						static_cast<std::int64_t>(more)).c_str());
				}
			}
			bool listed = false;
			const std::string id = check.kit ? check.kit->id : std::string();
			for (const SignKitImportIssue issue : check.issues)
			{
				std::string text;
				switch (issue)
				{
					case SignKitImportIssue::NoProjectFolder:
						text = Tr("Save the project first: kit folders are kept relative to the project file.");
						break;
					case SignKitImportIssue::BadId:
						// TRANSLATORS: {0} is the kit's id, {1} says (in English) why it can't name a folder
						text = TrF("Its id, '{0}', can't name a folder in a scenery pack: {1}.", id, check.badIdReason);
						break;
					case SignKitImportIssue::Listed:
						// TRANSLATORS: {0} is a sign kit's id, {1} the folder the project keeps for it
						text = TrF("The project has the sign kit '{0}' already ({1}). Reload it to read its files "
							"again.", check.listedId, check.listedFolder);
						listed = true;
						break;
					case SignKitImportIssue::ListedOtherCase:
						// TRANSLATORS: {0} is the id of a sign kit the project lists, {1} the id of the one chosen
						text = TrF("The project has the sign kit '{0}', an id only letter case tells apart from "
							"'{1}': a scenery pack export can't keep both.", check.listedId, id);
						break;
					case SignKitImportIssue::CopyExists:
						text = TrF("{} exists already: rename or remove it, or link the kit where it is.",
							ToUtf8(check.copyTo));
						break;
					case SignKitImportIssue::CopyIntoItself:
						text = Tr("The project folder is inside this kit's folder: the kit can't be copied into it.");
						break;
				}
				ColoredWrapped(EditorTheme::Palette::Warning,
					std::string(SEDX_ICON_EXCLAMATION_TRIANGLE) + "  " + text);
			}

			// Linked where it is, or copied first
			ImGui::Spacing();
			const bool canCopy = check.kit && !check.insideProject &&
				std::ranges::find(check.issues, SignKitImportIssue::NoProjectFolder) == check.issues.end();
			ImGui::BeginDisabled(copying || !canCopy);
			if (ImGui::Checkbox(TrL("Copy into project"), &import.copy))
				CheckImport(import);
			ImGui::EndDisabled();
			EditorUI::ItemTooltip("Copies the kit's folder into the project folder (sign kits/<kit id>) and links the "
				"copy, so the project folder holds everything it needs");
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			if (check.insideProject)
				ImGui::TextWrapped("%s", Tr("The kit is in the project folder already: the project links it there."));
			else if (!check.copyTo.empty())
			{
				ImGui::TextWrapped("%s", TrF("Copied into {} first; the project links the copy.",
					ToUtf8(check.copyTo)).c_str());
			}
			else if (check.kit && !check.reference.folder.empty())
			{
				// TRANSLATORS: {} is the kit's folder as the project keeps it (relative to the project folder)
				ImGui::TextWrapped("%s", TrF("Linked where it is: the project keeps its folder as {}. Moving or "
					"sharing the project needs the kit too; an export copies what its signs use into the pack.",
					check.reference.folder).c_str());
			}
			ImGui::PopStyleColor();

			ImGui::Spacing();
			const float buttonWidth = 130.0f * dpi;
			if (copying)
			{
				const SignKitCopyProgress *progress = import.progress.get();
				const uint64_t done = progress ? progress->files.load() : 0;
				const uint64_t total = progress ? progress->totalFiles.load() : 0;
				const double megabytes = progress ? static_cast<double>(progress->bytes.load()) / 1048576.0 : 0.0;
				const float fraction = total > 0 ? static_cast<float>(static_cast<double>(done) / total) : 0.0f;
				// TRANSLATORS: Progress of a sign kit copy: {0} files of {1} copied, {2} megabytes so far
				const std::string label =
					TrF("{0} of {1} files ({2} MB)", done, total, std::format("{:.1f}", megabytes));
				ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 0.0f), label.c_str());
				const bool cancelling = progress && progress->cancel;
				ImGui::BeginDisabled(cancelling);
				if (ImGui::Button(TrL("Cancel##CancelKitCopy"), ImVec2(buttonWidth, 0.0f)) && import.progress)
					import.progress->cancel = true;
				ImGui::EndDisabled();
				ImGui::SameLine();
				ImGui::TextDisabled("%s", cancelling ? Tr("Cancelling...") : Tr("Copying the kit..."));
			}
			else
			{
				if (!import.error.empty())
				{
					ColoredWrapped(EditorTheme::Palette::Error,
						std::string(SEDX_ICON_EXCLAMATION_TRIANGLE) + "  " + import.error);
				}
				ImGui::BeginDisabled(!check.CanImport());
				if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_DOWNLOAD, "Import").c_str(), ImVec2(buttonWidth, 0.0f)))
					StartImport(import);
				ImGui::EndDisabled();
				if (listed)
				{
					ImGui::SameLine();
					if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_REFRESH, "Reload Sign Kits").c_str()))
					{
						EditorProjects::ReloadSignKits();
						import.close = true;
					}
					EditorUI::ItemTooltip("Read the project's sign kits again from their folders");
				}
				ImGui::SameLine();
				if (ImGui::Button(TrL("Cancel"), ImVec2(buttonWidth, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
					import.close = true;
			}
			ImGui::PopTextWrapPos();
		}
	}

	// -------------------------------------------------------

	ProjectPanel::ProjectPanel(EditorContext *context) : m_Context(context)
	{
		m_Title = "PROJECT";
	}

	void ProjectPanel::RequestShowSignKits()
	{
		s_ShowPanel = true;
		s_ShowSignKits = true;
	}

	bool ProjectPanel::ConsumeShowRequest()
	{
		const bool show = s_ShowPanel;
		s_ShowPanel = false;
		return show;
	}

	void ProjectPanel::RequestFloat(const float width)
	{
		s_FloatWidth = std::max(0.0f, width);
	}

	void ProjectPanel::ApplyFloatRequest()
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
		const float height = std::max(200.0f, work.y - 60.0f);
		ImGui::SetNextWindowDockID(0, ImGuiCond_Always);
		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + (work.x - width) * 0.5f,
			viewport->WorkPos.y + (work.y - height) * 0.5f), ImGuiCond_Always);
		ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
	}

	void ProjectPanel::OnUIRender(bool &isOpen)
	{
		FinishCopy(Import());	// A kit copied into the project is listed even while the panel is hidden
		ApplyFloatRequest();
		// Floated for a capture: kept out of editor.ini, so the next start finds the panel docked where it was
		const ImGuiWindowFlags flags = s_FloatWidth > 0.0f ? ImGuiWindowFlags_NoSavedSettings : 0;
		if (EditorUI::BeginPanel("PROJECT###Project", &isOpen, flags))
		{
			DrawToolbar();
			ProjectDocument *document = EditorProjects::GetDocument();
			if (!document)
				EditorUI::EmptyState("No project open.\nFile > New Project (Ctrl+N) for scenery, an airport or a library,\nor open a .edX / .sex project or a WorldEditor earth.wed.xml.");
			else if (ImGui::BeginChild("##ProjectBody"))
			{
				SceneryProject &project = document->GetProject();
				DrawInfo(project);
				DrawAirports(project);
				DrawHierarchy(project);
				DrawLibraries(project);
				DrawSignKits(project);
				DrawLibraryExports(project);
				DrawValidation();
				ImGui::EndChild();
			}
			else
				ImGui::EndChild();
			DrawSignKitModals();

			if (!m_PendingRemove.empty())
			{
				EditorProjects::RemoveItem(m_PendingRemove, m_Context);
				if (m_SelectedItem == m_PendingRemove)
					m_SelectedItem.clear();
				m_PendingRemove.clear();
			}
		}
		EditorUI::EndPanel();
	}

	void ProjectPanel::DrawToolbar()
	{
		ProjectDocument *document = EditorProjects::GetDocument();
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_FILE, "New").c_str()))
			EditorProjects::NewProject(m_Context);
		EditorUI::ItemTooltip("New project (Ctrl+N): scenery anywhere, an airport or an asset library");
		ImGui::SameLine();
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_FOLDER_OPEN, "Open").c_str()))
			EditorProjects::BrowseOpen(m_Context);
		ImGui::BeginDisabled(!document);
		ImGui::SameLine();
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_FLOPPY_O, "Save").c_str()))
			EditorProjects::Save();
		EditorUI::ItemTooltip("Save the project (Ctrl+S); its airport's edits go in with it");
		ImGui::SameLine();
		if (ImGui::Button("Save As..."))
			EditorProjects::SaveAs();
		ImGui::SameLine();
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_UPLOAD, "Export").c_str()))
			ProjectDialogs::OpenExport();
		EditorUI::ItemTooltip("Export the X-Plane scenery pack (Ctrl+E): apt.dat, DSF tiles and the pack's own art");
		ImGui::SameLine();
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_TIMES, "Close").c_str()))
			EditorProjects::Close(m_Context);
		ImGui::SameLine();
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_FOLDER, "Reveal").c_str()))
			EditorProjects::RevealFolder();
		ImGui::EndDisabled();

		if (document)
		{
			ImGui::TextUnformatted(EditorProjects::GetTitle().c_str());
			ImGui::SameLine();
			ImGui::TextDisabled("%s", document->HasFile() ? GetProjectFormatName(document->GetFormat()) : "not saved yet");
			if (document->HasFile())
				EditorUI::ItemTooltip(ToUtf8(document->GetPath()).c_str());
			if (document->WasLoadedFromSnapshot())
			{
				ImGui::SameLine();
				ImGui::TextDisabled("(cached)");
				EditorUI::ItemTooltip("Opened from the project cache: the file hasn't changed since it was last read");
			}
		}
		ImGui::Separator();
	}

	void ProjectPanel::DrawInfo(SceneryProject &project)
	{
		if (!EditorUI::SectionHeader("PROJECT"))
			return;
		if (EditorUI::BeginPropertyGrid("##ProjectInfo"))
		{
			EditText("Name", project.info.name, Section::Info);
			EditorUI::PropertyLabel("Kind");
			int kind = static_cast<int>(project.info.kind);
			if (ImGui::Combo("##Kind", &kind, "Scenery pack\0Asset library\0"))
			{
				project.info.kind = static_cast<ProjectKind>(kind);
				if (project.info.kind == ProjectKind::Library && !project.library)
				{
					project.library.emplace();
					project.library->version = 800;
					EditorProjects::MarkEdited(Section::Library);
				}
				EditorProjects::MarkEdited(Section::Info);
			}
			EditorUI::ItemTooltip("An asset library authors a library.txt (see LIBRARY below)");
			EditText("Author", project.info.author, Section::Info);
			EditText("Description", project.info.description, Section::Info);
			EditText("X-Plane", project.info.xplaneVersion, Section::Info);
			EditorUI::ItemTooltip("The X-Plane version the scenery targets (\"12.1.4-r3\")");
			EditText("Pack folder", project.info.packageName, Section::Info);
			EditorUI::ItemTooltip("The scenery pack folder name the project exports to");

			EditorUI::PropertyLabel("Datum");
			bool datum = project.datum.valid;
			if (ImGui::Checkbox("##HasDatum", &datum))
			{
				project.datum.valid = datum;
				if (datum)
					GetProjectCenter(project, project.datum.latitude, project.datum.longitude);
				EditorProjects::MarkEdited(Section::Info);
			}
			EditorUI::ItemTooltip("The project's reference point (WGS84). Unset: the first airport's datum is used");
			if (project.datum.valid)
			{
				ImGui::SameLine();
				ImGui::SetNextItemWidth(-FLT_MIN);
				double values[2] = { project.datum.latitude, project.datum.longitude };
				ImGui::InputScalarN("##Datum", ImGuiDataType_Double, values, 2, nullptr, nullptr, "%.8f");
				if (ImGui::IsItemDeactivatedAfterEdit())
				{
					project.datum.latitude = std::clamp(values[0], -90.0, 90.0);
					project.datum.longitude = std::clamp(values[1], -180.0, 180.0);
					EditorProjects::MarkEdited(Section::Info);
				}
				EditorUI::PropertyLabel("Elevation (m)");
				ImGui::InputDouble("##Elevation", &project.datum.elevation, 0.0, 0.0, "%.2f");
				if (ImGui::IsItemDeactivatedAfterEdit())
					EditorProjects::MarkEdited(Section::Info);
			}

			EditorUI::PropertyLabel("Created");
			ImGui::TextDisabled("%s", project.info.created.c_str());
			EditorUI::PropertyLabel("Edited");
			ImGui::TextDisabled("%s", project.info.modified.c_str());
			EditorUI::ItemTooltip("Moves only when a save changes the content, so unchanged saves leave git clean");
			EditorUI::EndPropertyGrid();
		}
	}

	void ProjectPanel::DrawAirports(SceneryProject &project)
	{
		if (!EditorUI::SectionHeader("AIRPORTS"))
			return;
		if (ImGui::SmallButton(EditorUI::IconLabel(SEDX_ICON_PLUS, "New airport").c_str()))
			ProjectDialogs::OpenAddAirport();
		EditorUI::ItemTooltip("Add a new airport to the project: ICAO code, name and reference point");
		ImGui::SameLine();
		if (ImGui::SmallButton(EditorUI::IconLabel(SEDX_ICON_DOWNLOAD, "From apt.dat").c_str()))
			EditorProjects::ImportAptDat(m_Context);
		EditorUI::ItemTooltip("Add the airports of an apt.dat file");
		if (project.airports.empty())
			ImGui::TextDisabled("None: a project doesn't need an airport. Add one when the scenery has one.");
		const std::string &shown = EditorProjects::GetShownAirport();
		for (const ProjectAirport &airport : project.airports)
		{
			ImGui::PushID(airport.airport.id.c_str());
			const bool isShown = airport.airport.id == shown;
			const std::string label = airport.airport.id + "  " + airport.airport.name;
			if (ImGui::Selectable(label.c_str(), isShown) && !isShown)
				EditorProjects::ShowAirport(airport.airport.id, m_Context);
			EditorUI::ItemTooltip(isShown ? Text("Shown in the airport editor (AIRPORTS > Airport)\nRight-click to remove it from the project") : Text("Show in the airport editor\nRight-click to remove it from the project"));
			if (ImGui::BeginPopupContextItem("##AirportMenu"))
			{
				if (ImGui::MenuItem("Remove from project"))
				{
					// Its hierarchy item: removing it removes the airport (undo puts it back with the item)
					project.ForEachItem([&](const SceneryItem &item, int)
					{
						if (item.kind == ItemKind::Airport && item.airportId == airport.airport.id)
						{
							m_PendingRemove = item.id;
							return false;
						}
						return true;
					});
				}
				ImGui::EndPopup();
			}
			ImGui::SameLine(ImGui::GetContentRegionAvail().x - 80.0f * ImGui::GetStyle().FontScaleDpi);
			ImGui::TextDisabled("%zu elements", airport.airport.GetElementCount());
			ImGui::PopID();
		}
	}

	void ProjectPanel::DrawItem(SceneryItem &item)
	{
		ImGui::PushID(item.id.c_str());
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (!item.IsContainer() || item.children.empty())
			flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		if (m_SelectedItem == item.id)
			flags |= ImGuiTreeNodeFlags_Selected;

		std::string label = EditorUI::IconLabel(KindIcon(item.kind), item.name.empty() ? GetItemKindName(item.kind) : item.name.c_str());
		const EditorSelection::Target itemTarget = EditorSelection::Target::ForItem(item.id);
		const bool viewHidden = EditorVisibility::IsHidden(itemTarget);
		if (item.hidden)
			label += std::string("  ") + Tr("(excluded from export)");
		else if (viewHidden)
			label += std::string("  ") + Tr("(hidden)");
		if (item.locked)
			label += std::string("  ") + SEDX_ICON_LOCK;
		ImGui::PushStyleColor(ImGuiCol_Text, item.hidden || viewHidden ? Color(EditorTheme::Palette::TextDisabled) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
		const bool open = ImGui::TreeNodeEx("##Item", flags, "%s", label.c_str());
		ImGui::PopStyleColor();
		// A double-click's second press is a click too: it frames instead of selecting again (a Ctrl toggle would take
		// the item back out, and an airport would be shown twice)
		const bool doubleClicked = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen();
		const EditorSelection::Target target = EditorSelection::Target::ForItem(item.id, EditorProjects::GetPlacedEntity(item.id));
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen() && !doubleClicked)
		{
			m_SelectedItem = item.id;
			if (item.kind == ItemKind::Airport)
				EditorProjects::ShowAirport(item.airportId, m_Context);
			// The item itself, drawn or not: an object, a shape, a folder, a road junction (the Nodes tool moves it), a
			// hidden item. Ctrl toggles, Shift adds, as in the OUTLINER; F frames it from here or the viewport.
			const ImGuiIO &io = ImGui::GetIO();
			const EditorSelection::Mode mode = io.KeyCtrl ? EditorSelection::Mode::Toggle : io.KeyShift ? EditorSelection::Mode::Add : EditorSelection::Mode::Replace;
			EditorSelection::Select(m_Context, target, mode);
		}
		if (doubleClicked)
		{
			// Double-click: frame it, as in the OUTLINER (back in the selection if its first click was a Ctrl one that took it out)
			if (!EditorSelection::IsSelected(target))
				EditorSelection::Select(m_Context, target, EditorSelection::Mode::Add);
			EditorTools::FrameSelection();
		}
		if (ImGui::IsItemHovered() && !item.resource.empty())
			EditorUI::ItemTooltip(item.resource.c_str());

		if (ImGui::BeginPopupContextItem("##ItemMenu"))
		{
			// An airport draws through the airport scene: its row in the OUTLINER hides it
			if (item.kind != ItemKind::Airport)
			{
				if (ImGui::MenuItem(EditorUI::IconLabel(viewHidden ? SEDX_ICON_EYE : SEDX_ICON_EYE_SLASH, viewHidden ? Text("Show") : Text("Hide")).c_str()))
					EditorVisibility::SetHidden(m_Context, { itemTarget }, !viewHidden);
				EditorUI::ItemTooltip("Hidden in the view only: it is still exported");
			}
			if (ImGui::MenuItem(EditorUI::IconLabel(item.locked ? SEDX_ICON_UNLOCK : SEDX_ICON_LOCK, item.locked ? Text("Unlock") : Text("Lock")).c_str()))
				EditorVisibility::SetLocked(m_Context, { itemTarget }, !item.locked);
			EditorUI::ItemTooltip("Locked items can't be picked in the viewport, moved or edited");
			ImGui::Separator();
			if (ImGui::MenuItem(EditorUI::IconLabel(item.hidden ? SEDX_ICON_UPLOAD : SEDX_ICON_BAN, item.hidden ? Text("Include in Export") : Text("Exclude from Export")).c_str()))
			{
				item.hidden = !item.hidden;
				EditorProjects::MarkEdited(Section::Items);
			}
			EditorUI::ItemTooltip("Excluded items stay in the project but aren't drawn or exported to X-Plane (WorldEditor's hidden items)");
			ImGui::Separator();
			if (ImGui::MenuItem(EditorUI::IconLabel(SEDX_ICON_TRASH, "Remove from project").c_str()))
				m_PendingRemove = item.id;
			ImGui::EndPopup();
		}

		if (open && item.IsContainer() && !item.children.empty())
		{
			for (SceneryItem &child : item.children)
				DrawItem(child);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}

	void ProjectPanel::DrawHierarchy(SceneryProject &project)
	{
		const std::string header = "HIERARCHY (" + std::to_string(project.CountItems()) + ")";
		if (!EditorUI::SectionHeader(header.c_str()))
			return;

		// Keep the tree's selection in step with the scene's (the active item, a folder or a junction included)
		const EditorSelection::Target *active = EditorSelection::GetActive();
		if (active && active->type == EditorSelection::TargetType::ProjectItem)
			m_SelectedItem = active->itemId;
		else if (m_Context && m_Context->selectedEntity != 0)
		{
			if (std::string item = EditorProjects::FindItemForEntity(m_Context->selectedEntity); !item.empty())
				m_SelectedItem = std::move(item);
		}

		if (project.items.empty())
			ImGui::TextDisabled("Empty. Place objects from the X-PLANE LIBRARY panel: they join the project.");
		for (SceneryItem &item : project.items)
			DrawItem(item);

		if (const SceneryItem *selected = m_SelectedItem.empty() ? nullptr : project.FindItem(m_SelectedItem))
		{
			ImGui::Spacing();
			ImGui::TextDisabled("%s  %s", GetItemKindName(selected->kind), selected->id.c_str());
			if (selected->kind == ItemKind::Object)
				ImGui::TextDisabled("%.8f, %.8f  heading %.2f", selected->latitude, selected->longitude, selected->heading);
		}
	}

	void ProjectPanel::DrawLibraries(SceneryProject &project)
	{
		const std::string header = "LIBRARIES (" + std::to_string(project.libraries.size()) + ")";
		if (!EditorUI::SectionHeader(header.c_str(), false))
			return;
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_BOOK, "Find Used Libraries").c_str()))
		{
			const size_t assigned = EditorProjects::AssignLibraries();
			EDITOR_INFO_TAG("Project", "{} items linked to their library", assigned);
		}
		EditorUI::ItemTooltip("Record which X-Plane library each placed asset comes from (\"associated-library\")");

		int remove = -1;
		if (!project.libraries.empty() && ImGui::BeginTable("##Libraries", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupColumn("Library");
			ImGui::TableSetupColumn("Id", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn("Exports", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn("##Remove", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableHeadersRow();
			for (size_t i = 0; i < project.libraries.size(); ++i)
			{
				const LibraryReference &library = project.libraries[i];
				ImGui::PushID(static_cast<int>(i));
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(library.name.c_str());
				EditorUI::ItemTooltip(library.localPath.c_str());
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", library.shortId.c_str());
				ImGui::TableNextColumn();
				ImGui::Text("%u", library.entryCount);
				ImGui::TableNextColumn();
				if (ImGui::SmallButton(SEDX_ICON_TRASH))
					remove = static_cast<int>(i);
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if (remove >= 0)
		{
			project.libraries.erase(project.libraries.begin() + remove);
			EditorProjects::MarkEdited(Section::Libraries);
		}
	}

	void ProjectPanel::DrawSignKits(const SceneryProject &project)
	{
		const ProjectSignKits *kits = EditorProjects::GetSignKits();
		std::set<std::string> ids;
		for (const SignKitReference &listed : project.signKits)
			ids.insert(listed.id);
		// TRANSLATORS: A section header of the PROJECT panel, in capitals; {} is how many sign kits the project has
		const std::string header = TrF("SIGN KITS ({})", ids.size()) + "###SignKits";
		const bool show = s_ShowSignKits;		// The SIGN EDITOR asked for this section
		s_ShowSignKits = false;
		if (show)
			ImGui::SetNextItemOpen(true);
		if (!EditorUI::SectionHeader(header))
			return;
		if (show)
			ImGui::SetScrollHereY(0.0f);

		const ProjectDocument *document = EditorProjects::GetDocument();
		const bool saved = document && document->HasFile();
		ImGui::BeginDisabled(!saved || Import().job.valid());
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_PLUS, "Import Sign Kit...").c_str()))
			ChooseKitFolder();
		ImGui::EndDisabled();
		EditorUI::ItemTooltip(saved ? Text("Add a sign kit: choose the folder holding its signkit.json. The project "
			"links it where it is, or copies it into the project folder first") :
			Text("Save the project first: kit folders are kept relative to the project file"));
		if (!project.signKits.empty())
		{
			ImGui::SameLine();
			if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_REFRESH, "Reload").c_str()))
				EditorProjects::ReloadSignKits();
			EditorUI::ItemTooltip("Read every sign kit again from its folder (after their files changed) and draw "
				"their signs again");
		}
		if (!saved)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("%s", Tr("Save the project first"));
		}

		if (project.signKits.empty())
		{
			ImGui::PushTextWrapPos(0.0f);
			EditorUI::EmptyState("No sign kits. A sign kit draws airport signs with modular OBJ pieces of its own (a "
				"folder holding a signkit.json) instead of X-Plane's sign art. Import one, then choose it as the "
				"airport's default kit or for single signs in PROPERTIES.");
			ImGui::PopTextWrapPos();
			return;
		}

		const ProjectAirport *shown = EditorProjects::GetShownProjectAirport();
		std::string remove, removeName;
		constexpr ImGuiTableFlags TABLE =
			ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;
		if (ImGui::BeginTable("##SignKits", 4, TABLE))
		{
			ImGui::TableSetupColumn(TrL("Kit"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
			ImGui::TableSetupColumn(TrL("Sizes"), ImGuiTableColumnFlags_WidthStretch, 1.6f);
			ImGui::TableSetupColumn(TrL("Folder"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
			ImGui::TableSetupColumn("##Actions", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableHeadersRow();

			std::set<std::string> seen;
			for (const SignKitReference &listed : project.signKits)
			{
				if (!seen.insert(listed.id).second)
					continue;		// Listed twice: one row, the entry its signs use
				const ProjectSignKit *kit = kits ? kits->Find(listed.id) : nullptr;
				const SignKitReference &reference = kit ? kit->reference : listed;
				const bool usable = kit && kit->kit;
				const std::string name = KitName(kit, reference);
				const bool isDefault = shown && shown->defaultSignKit == listed.id;
				ImGui::PushID(listed.id.c_str());
				ImGui::TableNextRow();

				// The kit: whether it can be used, its name and id
				ImGui::TableNextColumn();
				ImGui::TextColored(Color(usable ? EditorTheme::Palette::Accent : EditorTheme::Palette::Warning), "%s",
					usable ? SEDX_ICON_CHECK_CIRCLE : SEDX_ICON_EXCLAMATION_TRIANGLE);
				if (usable)
					EditorUI::ItemTooltip(TrF("Read from {}", ToUtf8(kit->folder)));
				ImGui::SameLine();
				ImGui::TextUnformatted(name.c_str());
				if (isDefault)
				{
					ImGui::SameLine();
					ImGui::TextColored(Color(EditorTheme::Palette::Accent), "%s", SEDX_ICON_STAR);
					EditorUI::ItemTooltip(TrF("The default sign kit of {}", shown->airport.id));
				}
				ImGui::TextDisabled("%s", listed.id.c_str());
				if (!usable)
				{
					// Why its signs can't use it: a kit that can't be read in short (its errors name the folder at
					// length), every error in the tooltip; the other reasons as the loader words them
					std::string why = kit ? kit->problem : std::string(Tr("Not read yet"));
					if (kit && kit->issue == SignKitIssue::Unreadable)
					{
						std::error_code ec;
						why = !fs::is_directory(kit->folder, ec) ? std::string(Tr("Can't be read: its folder isn't "
							"there")) : TrNF("Can't be read: {} problem", "Can't be read: {} problems",
							static_cast<std::int64_t>(std::max<size_t>(kit->errors.size(), 1)));
					}
					ColoredWrapped(EditorTheme::Palette::Warning, why);
					if (kit && !kit->errors.empty())
					{
						std::string all = ToUtf8(kit->folder);
						for (const std::string &error : kit->errors)
							all += "\n" + error;
						EditorUI::ItemTooltip(all);
					}
				}
				if (kit && kit->listed > 1)
				{
					ImGui::TextDisabled("%s", TrNF("Listed {} times: its signs use the last",
						"Listed {} times: its signs use the last", static_cast<std::int64_t>(kit->listed)).c_str());
				}

				// What it offers
				ImGui::TableNextColumn();
				if (usable)
				{
					const std::string sizes = KitSizes(*kit->kit);
					ImGui::TextWrapped("%s", sizes.empty() ? Tr("None") : sizes.c_str());
					if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
						EditorUI::ItemTooltip(KitSizeColors(*kit->kit));
				}
				else
					ImGui::TextDisabled("-");

				// Its folder, as the project keeps it
				ImGui::TableNextColumn();
				ImGui::TextWrapped("%s", reference.folder.c_str());
				if (kit && !kit->folder.empty())
					EditorUI::ItemTooltip(ToUtf8(kit->folder));
				if (kit && kit->outsideProject)
				{
					ImGui::TextDisabled("%s  %s", SEDX_ICON_LINK, Tr("Linked from outside the project"));
					EditorUI::ItemTooltip("Linked from outside the project: moving or sharing the project needs the "
						"kit too. An export copies what the kit's signs use into the scenery pack");
				}

				// Reload, show its folder, make it the shown airport's default, remove
				ImGui::TableNextColumn();
				if (ImGui::SmallButton(SEDX_ICON_REFRESH))
					EditorProjects::ReloadSignKit(listed.id);
				EditorUI::ItemTooltip("Reload: read this kit again from its folder (after its files changed) and draw "
					"its signs again; the other kits aren't read again");
				ImGui::SameLine();
				if (ImGui::SmallButton(SEDX_ICON_FOLDER_OPEN) &&
					(!kit || kit->folder.empty() || !IO::FileSystem::OpenDirectoryInExplorer(kit->folder)))
				{
					EDITOR_WARN_TAG(LOG_TAG, "Sign kit '{}': its folder {} can't be shown (is it there?)", listed.id,
						kit ? ToUtf8(kit->folder) : reference.folder);
				}
				EditorUI::ItemTooltip("Show in folder");
				ImGui::SameLine();
				ImGui::BeginDisabled(!shown || isDefault);
				if (ImGui::SmallButton(isDefault ? SEDX_ICON_STAR : SEDX_ICON_STAR_O) && shown)
					EditorProjects::SetDefaultSignKit(shown->airport.id, listed.id);
				ImGui::EndDisabled();
				if (!shown)
					EditorUI::ItemTooltip("Make it an airport's default kit: show the airport first (AIRPORTS above)");
				else if (isDefault)
					EditorUI::ItemTooltip(TrF("The default sign kit of {}", shown->airport.id));
				else
				{
					// TRANSLATORS: {} is an airport's id
					EditorUI::ItemTooltip(TrF("Make it the default sign kit of {}: its signs whose kit is \"Airport "
						"default\" are drawn with it", shown->airport.id));
				}
				ImGui::SameLine();
				if (ImGui::SmallButton(SEDX_ICON_TRASH))
				{
					remove = listed.id;
					removeName = name;
				}
				EditorUI::ItemTooltip("Remove from project");
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if (!remove.empty())
			AskRemoveKit(remove, removeName);
	}

	void ProjectPanel::DrawSignKitModals()
	{
		const float dpi = ImGui::GetStyle().FontScaleDpi;
		const ImVec2 center = ImGui::GetMainViewport()->GetCenter();

		KitImport &import = Import();
		if (import.openModal)
		{
			ImGui::OpenPopup("Import Sign Kit###ImportSignKit");
			import.openModal = false;
			import.close = false;
		}
		ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		if (ImGui::BeginPopupModal(TrL("Import Sign Kit###ImportSignKit"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			DrawImportBody(import, dpi);
			if (import.close)
			{
				import.close = false;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		KitRemoval &removal = Removal();
		if (removal.openModal)
		{
			ImGui::OpenPopup("Remove Sign Kit###RemoveSignKit");
			removal.openModal = false;
		}
		ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		if (ImGui::BeginPopupModal(TrL("Remove Sign Kit###RemoveSignKit"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 480.0f * dpi);
			// TRANSLATORS: {0} is a sign kit's name, {1} its id
			ImGui::TextWrapped("%s", TrF("Remove the sign kit {0} ({1}) from the project?", removal.name,
				removal.id).c_str());
			if (removal.use.signs > 0)
			{
				ImGui::TextWrapped("%s", TrNF("{} sign is drawn with it. Without the kit it is exported as X-Plane's "
					"own sign with the same text, and the viewport shows it as an invalid sign.", "{} signs are drawn "
					"with it. Without the kit they are exported as X-Plane's own signs with the same text, and the "
					"viewport shows them as invalid signs.", static_cast<std::int64_t>(removal.use.signs)).c_str());
			}
			if (!removal.use.defaults.empty())
			{
				std::string airports;
				for (const std::string &airport : removal.use.defaults)
					airports += (airports.empty() ? "" : ", ") + airport;
				// TRANSLATORS: {} lists airport ids
				ImGui::TextWrapped("%s", TrF("It is the default sign kit of {}.", airports).c_str());
			}
			ImGui::TextDisabled("%s", Tr("Signs and airports keep naming it: importing the kit again, or Undo, brings "
				"them back."));
			ImGui::PopTextWrapPos();
			ImGui::Spacing();
			const float buttonWidth = 130.0f * dpi;
			if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_TRASH, "Remove").c_str(), ImVec2(buttonWidth, 0.0f)))
			{
				EditorProjects::RemoveSignKit(removal.id);
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button(TrL("Cancel"), ImVec2(buttonWidth, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}

	void ProjectPanel::DrawLibraryExports(SceneryProject &project)
	{
		if (!project.library)
			return;
		XPlane::LibraryFile &library = *project.library;
		const std::string header = "LIBRARY (" + std::to_string(library.exports.size()) + " exports)";
		if (!EditorUI::SectionHeader(header.c_str()))
			return;

		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_PLUS, "Add Files...").c_str()))
		{
			// Export art files of the project folder under a virtual path derived from the pack name
			const fs::path folder = EditorProjects::GetProjectFolder();
			const std::vector<std::string> files = pfd::open_file("Export files from the library", ToUtf8(folder),
				{ "X-Plane art", "*.obj *.fac *.for *.lin *.pol *.str *.agp *.agb *.ags *.net *.ter *.bch *.dcl", "All files", "*" }, pfd::opt::multiselect).result();
			const std::string prefix = "lib/" + (project.info.packageName.empty() ? project.info.name : project.info.packageName) + "/";
			for (const std::string &file : files)
			{
				std::error_code ec;
				const fs::path path(std::u8string(file.begin(), file.end()));
				const fs::path relative = folder.empty() ? path.filename() : fs::relative(path, folder, ec);
				XPlane::LibraryExport entry;
				entry.realPath = ToUtf8(fs::path(relative.generic_u8string()));
				entry.virtualPath = prefix + entry.realPath;
				for (char &c : entry.virtualPath)
					c = c == ' ' ? '_' : c;		// Virtual paths can't hold spaces
				library.exports.push_back(std::move(entry));
			}
			if (!files.empty())
				EditorProjects::MarkEdited(Section::Library);
		}
		EditorUI::ItemTooltip("Export art from the project folder (real paths stay relative to it)");
		ImGui::SameLine();
		if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_PLUS, "Add Export").c_str()))
		{
			library.exports.emplace_back();
			library.exports.back().virtualPath = "lib/new/asset.obj";
			library.exports.back().realPath = "objects/asset.obj";
			EditorProjects::MarkEdited(Section::Library);
		}
		ImGui::SameLine();
		if (ImGui::Button("Export library.txt..."))
			EditorProjects::ExportLibrary();
		EditorUI::SearchFilter("##ExportFilter", m_ExportFilter);

		const fs::path folder = EditorProjects::GetProjectFolder();
		int remove = -1;
		constexpr ImGuiTableFlags TABLE = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
		const float height = std::min(14.0f, static_cast<float>(library.exports.size()) + 1.5f) * ImGui::GetFrameHeightWithSpacing();
		if (!library.exports.empty() && ImGui::BeginTable("##Exports", 5, TABLE, ImVec2(0.0f, height)))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Virtual path", ImGuiTableColumnFlags_WidthStretch, 3.0f);
			ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch, 3.0f);
			ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthStretch, 1.2f);
			ImGui::TableSetupColumn("Region", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("##Remove", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableHeadersRow();
			for (size_t i = 0; i < library.exports.size(); ++i)
			{
				XPlane::LibraryExport &entry = library.exports[i];
				if (!m_ExportFilter.PassFilter(entry.virtualPath.c_str()) && !m_ExportFilter.PassFilter(entry.realPath.c_str()))
					continue;
				ImGui::PushID(static_cast<int>(i));
				ImGui::TableNextRow();

				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::InputText("##Virtual", &entry.virtualPath, ImGuiInputTextFlags_CharsNoBlank);
				if (ImGui::IsItemDeactivatedAfterEdit())
					EditorProjects::MarkEdited(Section::Library);

				ImGui::TableNextColumn();
				std::error_code ec;
				const bool missing = !folder.empty() && !fs::exists(folder / XPlane::ToNativeRelativePath(entry.realPath), ec);
				if (missing)
					ImGui::PushStyleColor(ImGuiCol_Text, Color(EditorTheme::Palette::Error));
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::InputText("##File", &entry.realPath);
				if (ImGui::IsItemDeactivatedAfterEdit())
					EditorProjects::MarkEdited(Section::Library);
				if (missing)
				{
					ImGui::PopStyleColor();
					EditorUI::ItemTooltip("This file isn't in the project folder");
				}

				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::BeginCombo("##Kind", entry.ratio != 1.0f ? "EXPORT_RATIO" : ExportKindName(entry.kind)))
				{
					for (const XPlane::ExportKind kind : { XPlane::ExportKind::Export, XPlane::ExportKind::Extend, XPlane::ExportKind::Exclude, XPlane::ExportKind::Backup })
					{
						if (ImGui::Selectable(ExportKindName(kind), entry.kind == kind))
						{
							entry.kind = kind;
							EditorProjects::MarkEdited(Section::Library);
						}
					}
					ImGui::EndCombo();
				}

				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::InputText("##Region", &entry.region, ImGuiInputTextFlags_CharsNoBlank);
				if (ImGui::IsItemDeactivatedAfterEdit())
					EditorProjects::MarkEdited(Section::Library);

				ImGui::TableNextColumn();
				if (ImGui::SmallButton(SEDX_ICON_TRASH))
					remove = static_cast<int>(i);
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if (remove >= 0)
		{
			library.exports.erase(library.exports.begin() + remove);
			EditorProjects::MarkEdited(Section::Library);
		}
	}

	void ProjectPanel::DrawValidation()
	{
		const std::vector<std::string> &problems = EditorProjects::GetValidationProblems();
		const std::string header = "VALIDATION (" + std::to_string(problems.size()) + ")";
		if (!EditorUI::SectionHeader(header.c_str(), !problems.empty()))
			return;
		if (problems.empty())
		{
			ImGui::TextColored(Color(EditorTheme::Palette::Accent), "%s  No problems found", SEDX_ICON_CHECK);
			return;
		}
		for (size_t i = 0; i < problems.size() && i < 200; ++i)
			ImGui::TextColored(Color(EditorTheme::Palette::Warning), "%s  %s", SEDX_ICON_EXCLAMATION_TRIANGLE, problems[i].c_str());
	}
}

// -------------------------------------------------------
