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
 * project_dialogs.cpp
 * -------------------------------------------------------
 * Created: 19/10/2026
 * -------------------------------------------------------
 */
#include "project_dialogs.h"
#include "editor_project.h"
#include "editor_terrain.h"
#include "editor_theme.h"
#include "editor_tools.h"
#include "editor_ui.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include <portable-file-dialogs.h>
#include <SceneryEditorX/core/application/application.h>
#include <SceneryEditorX/core/platform/platform_context.h>
#include <SceneryEditorX/filesystem/file_system.h>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/project/mesh_pack.h>
#include <SceneryEditorX/project/scenery_pack.h>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/renderer/font/font_awesome.h>
#include <SceneryEditorX/renderer/ui/i18n_imgui.h>
#include <SceneryEditorX/renderer/ui/source/imgui/misc/cpp/imgui_stdlib.h>
#include <SceneryEditorX/xplane/xp_airport_document.h>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_base_mesh.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectDialogs
{
	namespace fs = std::filesystem;
	using namespace ProjectFile;

	namespace
	{
		constexpr const char *LOG_TAG = "Project";
		constexpr const char *NEW_MODAL = "New Project";
		constexpr int FORM_SCENERY = 0;		// NewForm::kind
		constexpr int FORM_AIRPORT = 1;
		constexpr int FORM_LIBRARY = 2;
		constexpr const char *EXPORT_MODAL = "Export Scenery Pack";
		constexpr const char *LOCATION_FILE = "user:/new_project_location.txt";	// The folder the last project was created in
		constexpr double METERS_PER_FOOT = 0.3048;

		constexpr XPlane::AirportType AIRPORT_TYPES[] = { XPlane::AirportType::Land, XPlane::AirportType::Seaplane, XPlane::AirportType::Heliport };
		constexpr const char *AIRPORT_TYPE_NAMES[] = { "Land airport", "Seaplane base", "Heliport" };

		/* @brief The New Project form, as typed. */
		struct NewForm
		{
			int kind = FORM_SCENERY;		// FORM_SCENERY, FORM_AIRPORT or FORM_LIBRARY
			bool addAirport = false;		// Only the airport fields: a new airport in the open project
			bool hasReference = true;		// Scenery and libraries: the reference point is optional
			std::string description;
			std::string icao;
			std::string name;
			std::string country;
			std::string state;
			std::string city;
			std::string latitude;
			std::string longitude;
			double elevation = 0.0;			// In the unit shown
			bool meters = false;
			int type = 0;
			bool starterLayout = true;
			std::string projectName;		// Empty: "<ICAO> - <Name>"
			std::string location;
			std::string author;
			bool attempted = false;			// Create was pressed: every problem shows, not only those of fields typed in
			std::string error;
		};

		struct ExportForm
		{
			std::string folder;
			std::string project;			// The project file the folder was chosen for
			ExportOptions options;
			bool registerPack = true;
			std::optional<ExportReport> report;
			std::string error;
		};

		/** @brief The terrain of one or more tiles, written as a scenery pack on a job thread: --export-mesh and the TERRAIN panel. */
		struct MeshExport
		{
			struct Result
			{
				std::vector<MeshPackReport> tiles;	// Those written, one after the other
				size_t restored = 0;		// The last ones of them, from an earlier export: the edits no longer reach them
				std::vector<std::string> missing;	// Tiles without any terrain to edit
				std::vector<std::string> kept;		// Why tiles of an earlier export stayed as they were
				bool nothing = false;		// The edits reach no tile, and the pack has none of an earlier export
				XPlane::TileKinds kinds;	// The tiles it shares with other packs, for its place in scenery_packs.ini
				std::string error;			// Why it stopped; the tiles written before that are whole and stay
			};

			std::vector<std::pair<int, int>> tiles;		// Latitude and longitude of their south-west corners
			bool wholePack = false;			// The tiles are all the edits reach: the pack's others are written without them
			std::string project;			// Uuid of the project whose edits go in; empty: the tiles as they are
			std::shared_ptr<const XPlane::TerrainHeightStack> heights;
			fs::path folder;
			fs::path xplaneRoot;			// Empty when the folder isn't in Custom Scenery: the pack isn't listed then
			std::atomic<bool> cancel = false;
			std::future<Result> job;		// Not valid until the library index is there
		};

		struct State
		{
			bool openNew = false;
			bool openExport = false;
			NewForm form;
			ExportForm exporter;

			std::string showOnStartup;		// --show-dialog new|export (screenshots without input)
			int showFrames = 0;
			bool exportOnStartup = false;	// --export-scenery
			std::string startupExportFolder;
			int startupExportFrames = 0;
			std::unique_ptr<MeshExport> mesh;
			MeshExportStatus meshStatus;
			bool projectAsked = false;		// --project

			fs::path mountedXPlane;
			fs::path mountedProject;
		};

		State &S()
		{
			static State state;
			return state;
		}

		ImVec4 Color(const ImVec4 &palette)
		{
			return EditorTheme::ToStyle(palette);
		}

		fs::path XPlaneRoot()
		{
			return XPlane::LibraryManager::GetInstallPath();
		}

		/* @brief Where the form suggests creating the project: the last folder used, else Custom Scenery, else Documents. */
		std::string DefaultLocation()
		{
			std::string saved;
			std::error_code ec;
			if (VFS::Get().Read(LOCATION_FILE, saved))
			{
				while (!saved.empty() && (saved.back() == '\n' || saved.back() == '\r' || saved.back() == ' '))
					saved.pop_back();
				if (!saved.empty() && fs::is_directory(VFS::FromUtf8(saved), ec))
					return saved;
			}
			if (const fs::path root = XPlaneRoot(); !root.empty())
				return VFS::ToUtf8(VFS::GetCustomSceneryFolder(root));
			const fs::path documents = VFS::GetFolder(VFS::Folder::Documents);
			return VFS::ToUtf8(documents.empty() ? fs::current_path(ec) : documents);
		}

		/* @brief The form as the spec CreateAirportProject takes, and every problem with it (coordinates first). */
		NewAirportProject ToSpec(const NewForm &form, std::vector<FieldProblem> &problems)
		{
			NewAirportProject spec;
			spec.icao = form.icao;
			spec.name = form.name;
			spec.country = form.country;
			spec.state = form.state;
			spec.city = form.city;
			spec.elevationFeet = form.meters ? form.elevation / METERS_PER_FOOT : form.elevation;
			spec.type = AIRPORT_TYPES[std::clamp(form.type, 0, 2)];
			spec.starterLayout = form.starterLayout;
			spec.projectName = form.projectName;
			spec.location = VFS::FromUtf8(form.location);
			spec.author = form.author;

			problems.clear();
			std::string reason;
			if (!ParseCoordinate(form.latitude, true, spec.latitude, &reason))
				problems.push_back({ "latitude", reason });
			if (!ParseCoordinate(form.longitude, false, spec.longitude, &reason))
				problems.push_back({ "longitude", reason });
			const bool coordinatesBad = !problems.empty();
			for (FieldProblem &problem : ValidateNewAirportProject(spec))
			{
				const bool coordinate = problem.field == "latitude" || problem.field == "longitude";
				if (!(coordinate && coordinatesBad))
					problems.push_back(std::move(problem));
			}
			return spec;
		}

		/* @brief The first problem of a field, shown under it once the field has something in it (or Create was pressed). */
		void DrawProblem(const std::vector<FieldProblem> &problems, const char *field, const bool touched)
		{
			if (!touched)
				return;
			for (const FieldProblem &problem : problems)
			{
				if (problem.field != field)
					continue;
				ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
				ImGui::TextColored(Color(EditorTheme::Palette::Error), "%s", problem.message.c_str());
				ImGui::PopTextWrapPos();
				return;
			}
		}

		/* @brief Lets through what a decimal-degree coordinate can hold: digits, sign, point, spaces and N S E W. */
		int CoordinateCharFilter(ImGuiInputTextCallbackData *data)
		{
			const ImWchar c = data->EventChar;
			if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == ' ')
				return 0;
			switch (c)
			{
				case 'N': case 'S': case 'E': case 'W':
				case 'n': case 's': case 'e': case 'w':
					return 0;
				default:
					return 1;
			}
		}

		/** @brief True for a folder X-Plane loads as a scenery pack: directly in Custom Scenery. */
		bool IsInCustomScenery(const fs::path &folder)
		{
			const fs::path root = XPlaneRoot();
			const fs::path customScenery = root.empty() ? fs::path() : VFS::GetCustomSceneryFolder(root), parent = VFS::NormalizeFolder(folder).parent_path();
			return !customScenery.empty() && VFS::IsInside(parent, customScenery) && VFS::IsInside(customScenery, parent);
		}

		/** @brief A folder from the command line. The process may have moved to the install folder since it started: a relative one is the launcher's. */
		fs::path FolderFromCommandLine(const std::string &text)
		{
			const PlatformContext *platform = Application::Get().GetPlatformContext();
			return VFS::NormalizeFolder(VFS::FromUtf8(text), platform ? platform->GetLaunchDirectory() : fs::path());
		}

		/** @brief X-Plane's own scenery folders, which exports never write into. */
		std::vector<fs::path> GetProtectedFolders()
		{
			const fs::path root = XPlaneRoot();
			return root.empty() ? std::vector<fs::path>() : std::vector<fs::path>{ root / "Global Scenery", root / "Resources" };
		}

		/** @brief Tells library paths from a pack's own; empty when there is no library index to tell by. */
		std::function<bool(std::string_view)> MakeLibraryTest(const std::shared_ptr<const XPlane::LibraryIndex> &index)
		{
			if (!index || index->GetAssets().empty())
				return {};
			return [index](const std::string_view path) { return index->Find(path) != nullptr; };
		}

		/** @brief --export-mesh "latitude;longitude;folder". */
		std::unique_ptr<MeshExport> ParseMeshExport(const std::string &text, std::string &error)
		{
			const size_t first = text.find(';'), second = first == std::string::npos ? first : text.find(';', first + 1);
			if (second == std::string::npos || second + 1 == text.size())
			{
				error = "wants \"latitude;longitude;folder\", the folder being the new scenery pack's";
				return nullptr;
			}
			auto mesh = std::make_unique<MeshExport>();
			double latitude = 0.0, longitude = 0.0;
			if (!ParseCoordinate(text.substr(0, first), true, latitude, &error) || !ParseCoordinate(text.substr(first + 1, second - first - 1), false, longitude, &error))
				return nullptr;
			// A tile is named after its south-west corner: none starts at the pole, or where longitude goes on at -180
			if (latitude >= 90.0 || longitude >= 180.0)
			{
				error = "no tile starts at latitude 90 or longitude 180; name a place inside of the tile (longitude 180 is -180 as well)";
				return nullptr;
			}
			mesh->tiles = { { static_cast<int>(std::floor(latitude)), static_cast<int>(std::floor(longitude)) } };
			mesh->folder = FolderFromCommandLine(text.substr(second + 1));
			return mesh;
		}

		/** @brief Waits for a mesh export's job, logs what came of it and lists the pack in scenery_packs.ini. On the main thread, as every change of that file. */
		void FinishMeshExport(const std::unique_ptr<MeshExport> done)
		{
			MeshExport::Result result = done->job.get();
			MeshExportStatus &status = S().meshStatus;
			status = MeshExportStatus();
			const auto add = [&status](const std::string &text) { status.text += (status.text.empty() ? "" : "\n") + text; };
			const auto warn = [&status, &add](const std::string &text)
			{
				status.failed = true;
				add(text);
			};
			if (result.nothing)
			{
				EDITOR_WARN_TAG(LOG_TAG, "Mesh export to {}: the project's shown layers don't change the terrain", VFS::ToUtf8(done->folder));
				warn(Tr("The project's shown layers don't change the terrain"));
				return;
			}
			if (!result.error.empty())
			{
				if (done->cancel)
					EDITOR_INFO_TAG(LOG_TAG, "Mesh export to {} stopped as the editor closes: {}", VFS::ToUtf8(done->folder), result.error);
				else
					EDITOR_ERROR_TAG(LOG_TAG, "Mesh export to {} failed: {}", VFS::ToUtf8(done->folder), result.error);
				warn(result.error);
				if (!result.tiles.empty())
					add(TrNF("{} tile was written before that", "{} tiles were written before that", static_cast<std::int64_t>(result.tiles.size())));
			}
			for (const std::string &tile : result.missing)
				EDITOR_WARN_TAG(LOG_TAG, "Mesh export: the project's edits reach the tile {}, which no scenery pack has terrain for: left out", tile);
			for (const std::string &reason : result.kept)
				EDITOR_WARN_TAG(LOG_TAG, "Mesh export: a tile the edits no longer reach stays as it was exported before: {}", reason);
			if (result.restored > 0)
				EDITOR_INFO_TAG(LOG_TAG, "Mesh export: the last {} tile(s) below were exported before and are written without edits now: no shown layer reaches them any more", result.restored);
			for (const MeshPackReport &report : result.tiles)
			{
				EDITOR_INFO_TAG(LOG_TAG, "Exported the terrain of {} to {}: {} patches, {} triangles, {} rasters, {} objects, {} polygons, {} roads ({:.1f} MB), {} art files, {} files written{}",
					VFS::ToUtf8(report.source), VFS::ToUtf8(report.tile), report.patches, report.triangles, report.rasters, report.objects, report.polygons, report.roads,
					static_cast<double>(report.tileBytes) / (1024.0 * 1024.0), report.art, report.written.size(), report.replaced ? ", in place of the last export" : "");
				if (!done->project.empty())
				{
					EDITOR_INFO_TAG(LOG_TAG, "Mesh export: the project's edits moved {} corners by {:+.1f} to {:+.1f} ft and {} posts of the elevation raster; {} corners at the water's edge kept their height",
						report.heights.corners, report.heights.lowestChange / METERS_PER_FOOT, report.heights.highestChange / METERS_PER_FOOT, report.heights.posts, report.heights.shoreCorners);
				}
				for (const std::string &warning : report.warnings)
					EDITOR_WARN_TAG(LOG_TAG, "Mesh export: {}", warning);
			}
			if (result.tiles.empty())
			{
				for (const std::string &reason : result.kept)
					warn(reason);
				return;
			}
			if (done->heights)
			{
				// --export-mesh writes the one tile it is given: the ground of the next one ends in a step at its edge
				for (const auto &[south, west] : done->heights->GetTiles())
				{
					if (std::ranges::find(done->tiles, std::pair(south, west)) == done->tiles.end() &&
						!VFS::FindCaseInsensitive(XPlane::GetDsfTilePath(done->folder, south + 0.5, west + 0.5)))
						EDITOR_WARN_TAG(LOG_TAG, "Mesh export: the project's edits reach the tile {:+03d}{:+04d} too, which isn't in the pack: export it to the same folder", south, west);
				}
			}
			if (!status.failed)
				add(TrNF("{} tile written to {}", "{} tiles written to {}", static_cast<std::int64_t>(result.tiles.size()), VFS::ToUtf8(done->folder.filename())));
			if (result.restored > 0)
				add(TrNF("{} tile has the original terrain again, since no shown layer reaches it any more", "{} tiles have the original terrain again, since no shown layer reaches them any more",
					static_cast<std::int64_t>(result.restored)));
			if (!result.missing.empty())
			{
				std::string names;
				for (const std::string &tile : result.missing)
					names += (names.empty() ? "" : ", ") + tile;
				// TRANSLATORS: {} is one or more tiles, "+40-072, +40-071"
				add(TrF("Left out, since X-Plane has no terrain there: {}", names));
			}
			for (const std::string &reason : result.kept)
				warn(reason);

			// X-Plane would put a new pack above the airports, and leave out everything below a tile's terrain
			if (done->xplaneRoot.empty())
			{
				EDITOR_INFO_TAG(LOG_TAG, "Mesh export: to fly it, move the folder into Custom Scenery and list it in scenery_packs.ini below the airports");
				return;
			}
			std::string error;
			XPlane::MeshPackListing listing;
			bool listed = false;
			try
			{
				listed = XPlane::RegisterMeshPack(done->xplaneRoot, done->folder, &error, &listing, std::move(result.kinds));
			}
			catch (const std::exception &exception)
			{
				error = exception.what();	// Out of memory for a tile the job couldn't read either, for one
			}
			if (!listed)
			{
				EDITOR_WARN_TAG(LOG_TAG, "Mesh export: not listed in scenery_packs.ini ({}); X-Plane would put it above the airports and hide them", error);
				warn(TrF("The pack couldn't be listed in scenery_packs.ini ({}). X-Plane would put it above the airports and hide them.", error));
			}
			else if (!listing.enabled)
			{
				EDITOR_WARN_TAG(LOG_TAG, "Mesh export: the pack is listed in scenery_packs.ini already, and switched off there");
				warn(Tr("The pack is switched off in scenery_packs.ini"));
			}
			else
			{
				if (listing.hides.pack.empty() && listing.hiddenBy.pack.empty())
					EDITOR_INFO_TAG(LOG_TAG, "Mesh export: {}", listing.added ? "listed in scenery_packs.ini, below the airports" : "the pack is listed in scenery_packs.ini already");
				if (!listing.hiddenBy.pack.empty())
					warn(TrF("X-Plane draws the terrain of {} for the tile {}: move the new pack above it in scenery_packs.ini.", listing.hiddenBy.pack, listing.hiddenBy.tile));
				if (!listing.hides.pack.empty())
					warn(TrF("The pack is above {} in scenery_packs.ini and hides its scenery in the tile {}: move the pack below the airports.", listing.hides.pack, listing.hides.tile));
				if (!listing.hiddenBy.pack.empty())
					EDITOR_WARN_TAG(LOG_TAG, "Mesh export: X-Plane draws the terrain of {} for the tile {}, not the new pack's: move the new pack above it in scenery_packs.ini", listing.hiddenBy.pack, listing.hiddenBy.tile);
				if (!listing.hides.pack.empty())
					EDITOR_WARN_TAG(LOG_TAG, "Mesh export: the pack is listed in scenery_packs.ini above {}, whose scenery in the tile {} it hides: move the terrain below the airports", listing.hides.pack, listing.hides.tile);
			}
		}

		/** @brief Once per frame: starts the mesh export when the library index is there, and ends it once its job is done. */
		void TickMeshExport()
		{
			std::unique_ptr<MeshExport> &mesh = S().mesh;
			if (!mesh)
				return;
			if (!mesh->job.valid())
			{
				if (XPlane::LibraryManager::GetGeneration() == 0 && XPlane::LibraryManager::GetScanState() != XPlane::ScanState::Failed && !XPlaneRoot().empty())
					return;
				// --project: its edits belong in the tile, so it has to be open
				if (!EditorProjects::GetWaitingProject().empty())
					return;
				if (S().projectAsked && mesh->project.empty() && !EditorProjects::GetDocument())
				{
					// The tile without them would be taken for someone else's by the next export
					EDITOR_ERROR_TAG(LOG_TAG, "Mesh export to {} failed: the project whose edits belong in it couldn't be opened", VFS::ToUtf8(mesh->folder));
					S().meshStatus = { false, true, Tr("No project is open") };
					mesh.reset();
					return;
				}
				if (ProjectDocument *document = EditorProjects::GetDocument(); document && mesh->project.empty())
				{
					mesh->project = document->GetProject().info.uuid;
					mesh->heights = EditorTerrain::GetShownHeights();
				}
				const std::shared_ptr<const XPlane::LibraryIndex> index = XPlane::LibraryManager::GetIndex();	// One for the packs and their art: a rescan may bring another
				MeshPackOptions options;
				options.protectedFolders = GetProtectedFolders();
				options.isLibraryPath = MakeLibraryTest(index);
				options.cancel = &mesh->cancel;
				options.project = mesh->project;
				if (IsInCustomScenery(mesh->folder))
					mesh->xplaneRoot = XPlaneRoot();
				mesh->job = std::async(std::launch::async, [index, options, tiles = mesh->tiles, wholePack = mesh->wholePack, heights = mesh->heights, folder = mesh->folder,
					root = mesh->xplaneRoot]() mutable
				{
					MeshExport::Result result;
					if (!index)
					{
						result.error = "X-Plane's scenery packs haven't been read";
						return result;
					}
					try
					{
						const size_t reached = tiles.size();
						if (wholePack)
						{
							for (const std::pair<int, int> &tile : FindExportedTiles(folder, options.project))
							{
								if (std::find(tiles.begin(), tiles.begin() + static_cast<std::ptrdiff_t>(reached), tile) == tiles.begin() + static_cast<std::ptrdiff_t>(reached))
									tiles.push_back(tile);
							}
						}
						result.nothing = tiles.empty();
						for (size_t i = 0; i < tiles.size(); ++i)
						{
							const auto &[south, west] = tiles[i];
							MeshPackReport report;
							fs::path source;
							std::string error;
							const bool exported = !options.project.empty() && heights ?
								ExportEditedTile(index->GetPackages(), south, west, *heights, folder, options, report, &error) :
								XPlane::FindBaseMesh(index->GetPackages(), south, west, folder, source, &error) && ExportMeshPack(source, folder, options, report, &error);
							if (exported)
							{
								result.restored += i >= reached ? 1 : 0;
								result.tiles.push_back(std::move(report));
								continue;
							}
							const bool cancelled = options.cancel->load(std::memory_order_relaxed);
							if (!cancelled && i >= reached)
								result.kept.push_back(error);
							else if (!cancelled && report.missing && tiles.size() > 1)
								result.missing.push_back(XPlane::GetDsfTileName(south + 0.5, west + 0.5));
							else
							{
								result.error = error.empty() ? "The export failed" : error;
								break;
							}
						}
						if (result.tiles.empty() && result.error.empty() && !result.missing.empty())
							result.error = "No scenery pack has terrain for the tiles the project's edits reach";
					}
					catch (const std::exception &exception)
					{
						result.error = exception.what();
					}
					try
					{
						// Here, not in FinishMeshExport: reading the other packs' tiles would hold up the editor
						if (!result.tiles.empty() && !root.empty())
							result.kinds = XPlane::ReadTileKinds(root, folder);
					}
					catch (const std::exception &)
					{
						result.kinds.clear();	// Read when the pack is listed
					}
					return result;
				});
			}
			if (mesh->job.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
				FinishMeshExport(std::move(mesh));
		}

		/* @brief Exports the open project; logs and keeps the report. */
		bool RunExport(const fs::path &folder, ExportOptions options, const bool registerPack, ExportReport &report, std::string &error)
		{
			ProjectDocument *document = EditorProjects::GetDocument();
			if (!document)
			{
				error = "No project is open";
				return false;
			}
			EditorProjects::NotifySceneEdited();	// What was moved in the scene belongs in the export

			options.protectedFolders = GetProtectedFolders();
			options.isLibraryPath = MakeLibraryTest(XPlane::LibraryManager::GetIndex());
			if (!ExportSceneryPack(document->GetProject(), EditorProjects::GetProjectFolder(), folder, options, report, &error))
			{
				EDITOR_ERROR_TAG(LOG_TAG, "Export to {} failed: {}", VFS::ToUtf8(folder), error);
				return false;
			}

			// Listed in scenery_packs.ini so X-Plane (and the airport index) order it first
			if (registerPack && IsInCustomScenery(folder))
			{
				std::string reason;
				if (!XPlane::RegisterSceneryPack(XPlaneRoot(), folder, &reason))
					report.warnings.push_back("Not listed in scenery_packs.ini: " + reason);
			}

			EDITOR_INFO_TAG(LOG_TAG, "Exported {} to {}: {} airports, {} DSF tiles ({} objects, {} polygons), {} art files copied, {} files written",
				document->GetProject().info.name, VFS::ToUtf8(folder), report.airports, report.tiles, report.objects, report.polygons, report.assets, report.written.size());
			if (report.kitSigns > 0 || report.kitSignsAsXPlaneSigns > 0)
			{
				EDITOR_INFO_TAG(LOG_TAG, "Export: {} kit sign(s) placed as objects ({} sign object(s) generated, {} support(s), "
					"{} kit file(s) copied), {} written to apt.dat as X-Plane's own signs", report.kitSigns,
					report.kitSignObjects, report.kitSignSupports, report.kitFiles, report.kitSignsAsXPlaneSigns);
			}
			for (const std::string &warning : report.warnings)
				EDITOR_WARN_TAG(LOG_TAG, "Export: {}", warning);
			if (!report.problems.empty())
				EDITOR_WARN_TAG(LOG_TAG, "Export: the project has {} problems X-Plane may reject (see the PROJECT panel)", report.problems.size());
			return true;
		}

		/* @brief The project's own folder for a new project, else the folder its last export went to. */
		void PrepareExportFolder()
		{
			ExportForm &exporter = S().exporter;
			ProjectDocument *document = EditorProjects::GetDocument();
			const std::string project = document && document->HasFile() ? VFS::ToUtf8(document->GetPath()) : std::string();
			if (exporter.folder.empty() || exporter.project != project)
			{
				exporter.folder = VFS::ToUtf8(EditorProjects::GetProjectFolder());
				exporter.project = project;
			}
		}

		/* @brief "ICAO;Name;Country;lat;lon;elevation ft[;folder]" from the command line. */
		std::optional<NewAirportProject> ParseCommandLineSpec(const std::string &text, std::string &error)
		{
			std::vector<std::string> parts;
			size_t start = 0;
			while (start <= text.size())
			{
				const size_t end = std::min(text.find(';', start), text.size());
				parts.push_back(text.substr(start, end - start));
				start = end + 1;
			}
			if (parts.size() < 6)
			{
				error = "--new-airport-project wants \"ICAO;Name;Country;latitude;longitude;elevation ft[;folder]\"";
				return std::nullopt;
			}
			NewAirportProject spec;
			spec.icao = parts[0];
			spec.name = parts[1];
			spec.country = parts[2];
			if (!ParseCoordinate(parts[3], true, spec.latitude, &error) || !ParseCoordinate(parts[4], false, spec.longitude, &error))
				return std::nullopt;
			spec.elevationFeet = std::atof(parts[5].c_str());
			spec.location = VFS::FromUtf8(parts.size() > 6 && !parts[6].empty() ? parts[6] : DefaultLocation());
			return spec;
		}

		/* @brief A scenery or library project as the form describes it, and every problem with it (coordinates first). */
		NewSceneryProject ToScenerySpec(const NewForm &form, std::vector<FieldProblem> &problems)
		{
			NewSceneryProject spec;
			spec.kind = form.kind == FORM_LIBRARY ? ProjectKind::Library : ProjectKind::Scenery;
			spec.name = form.projectName.empty() ? std::string(form.kind == FORM_LIBRARY ? "New Library" : "New Scenery") : form.projectName;	// The placeholder
			spec.location = VFS::FromUtf8(form.location);
			spec.author = form.author;
			spec.description = form.description;
			spec.hasReferencePoint = form.hasReference;
			spec.elevationMeters = form.meters ? form.elevation : form.elevation * METERS_PER_FOOT;

			problems.clear();
			std::string reason;
			if (spec.hasReferencePoint)
			{
				if (!ParseCoordinate(form.latitude, true, spec.latitude, &reason))
					problems.push_back({ "latitude", reason });
				if (!ParseCoordinate(form.longitude, false, spec.longitude, &reason))
					problems.push_back({ "longitude", reason });
			}
			const bool coordinatesBad = !problems.empty();
			for (FieldProblem &problem : ValidateNewSceneryProject(spec))
			{
				const bool coordinate = problem.field == "latitude" || problem.field == "longitude";
				if (!(coordinate && coordinatesBad))
					problems.push_back(std::move(problem));
			}
			return spec;
		}

		/* @brief Where the camera looks in the open airport or project, as a reference point for a new project there. */
		bool GetViewLocation(double &latitude, double &longitude)
		{
			float ground[3] = {};
			if (!EditorTools::GetViewCenterOnGround(ground))
				return false;
			const XPlane::Point2 local{ ground[0], ground[2] };
			if (EditorProjects::GetDocument())
				EditorProjects::GetProjection().ToGeo(local, latitude, longitude);
			else if (XPlane::SceneAirports::IsLoaded())
				XPlane::SceneAirports::GetProjection().ToGeo(local, latitude, longitude);
			else
				return false;
			return true;
		}

		/* @brief The reference point fields (latitude, longitude, elevation in feet or meters) with their problems. */
		void DrawReferencePoint(NewForm &form, const std::vector<FieldProblem> &problems, const float labelWidth, const bool airport)
		{
			const float dpi = ImGui::GetStyle().FontScaleDpi;
			const auto touched = [&form](const std::string &text) { return form.attempted || !text.empty(); };
			if (!EditorUI::BeginPropertyGrid("##newLocation", labelWidth))
				return;
			EditorUI::PropertyLabel("Latitude");
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::InputTextWithHint("##latitude", "47.44898333", &form.latitude, ImGuiInputTextFlags_CallbackCharFilter, CoordinateCharFilter);
			DrawProblem(problems, "latitude", touched(form.latitude));

			EditorUI::PropertyLabel("Longitude");
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::InputTextWithHint("##longitude", "-122.30916667", &form.longitude, ImGuiInputTextFlags_CallbackCharFilter, CoordinateCharFilter);
			DrawProblem(problems, "longitude", touched(form.longitude));

			EditorUI::PropertyLabel("Elevation (MSL)");
			ImGui::SetNextItemWidth(160.0f * dpi);
			ImGui::InputDouble("##elevation", &form.elevation, form.meters ? 1.0 : 10.0, form.meters ? 10.0 : 100.0, "%.0f");
			ImGui::SameLine();
			if (ImGui::RadioButton("ft", !form.meters) && form.meters)
			{
				form.meters = false;
				form.elevation = std::round(form.elevation / METERS_PER_FOOT);
			}
			ImGui::SameLine();
			if (ImGui::RadioButton("m", form.meters) && !form.meters)
			{
				form.meters = true;
				form.elevation = std::round(form.elevation * METERS_PER_FOOT);
			}
			DrawProblem(problems, "elevation", true);

			// The place the camera looks at, when an airport or project is open
			double latitude = 0.0, longitude = 0.0;
			if (GetViewLocation(latitude, longitude))
			{
				EditorUI::PropertyLabel("");
				if (ImGui::SmallButton(EditorUI::IconLabel(SEDX_ICON_CROSSHAIRS, "Where the viewport looks").c_str()))
				{
					form.latitude = FormatCoordinate(latitude);
					form.longitude = FormatCoordinate(longitude);
				}
				EditorUI::ItemTooltip(airport ? Text("The ground in the middle of the viewport (the open airport or project)") : Text("The ground in the middle of the viewport: the new scenery lines up with what is open now"));
			}
			EditorUI::EndPropertyGrid();
		}

		/**
		 * @brief The New Project form's fields and buttons in the current window. Embedded (the Project Hub's New page) it
		 * has no Cancel button and no Escape key, and opening the new project asks about the open one's unsaved changes
		 * (the hub didn't ask before it opened); the modal's caller asked already.
		 */
		FormResult DrawNewForm(EditorContext *context, const bool embedded)
		{
			State &s = S();
			NewForm &form = s.form;
			const float dpi = ImGui::GetStyle().FontScaleDpi;
			FormResult result = FormResult::None;

			const float labelWidth = 170.0f;
			const auto touched = [&form](const std::string &text) { return form.attempted || !text.empty(); };

			// What kind of project (adding an airport to the open project skips this and the project fields)
			if (form.addAirport)
			{
				const ProjectDocument *document = EditorProjects::GetDocument();
				ImGui::TextColored(Color(EditorTheme::Palette::TextLabel), "A new airport in %s", document ? document->GetProject().info.name.c_str() : "the project");
			}
			else
			{
				struct KindInfo
				{
					int kind;
					const char *icon;
					const char *name;
					const char *description;
				};
				static constexpr KindInfo KINDS[] = {
					{ FORM_SCENERY, SEDX_ICON_MAP_O, "Scenery", "Objects, polygons, lines, facades, forests and roads, anywhere in the world. Airports can be added to it later." },
					{ FORM_AIRPORT, SEDX_ICON_PLANE, "Airport", "An airport with its ICAO code and reference point, ready to lay out (runways, taxiways, objects around it)." },
					{ FORM_LIBRARY, SEDX_ICON_BOOK, "Library", "A library of your own objects, facades and textures that other scenery packs use through library.txt." },
				};
				ImGui::SeparatorText("Project");
				for (const KindInfo &kind : KINDS)
				{
					if (kind.kind != FORM_SCENERY)
						ImGui::SameLine(0.0f, 16.0f * dpi);
					if (ImGui::RadioButton(EditorUI::IconLabel(kind.icon, kind.name).c_str(), form.kind == kind.kind))
					{
						form.kind = kind.kind;
						form.attempted = false;
						form.error.clear();
						if (kind.kind == FORM_LIBRARY)
							form.hasReference = false;	// A library isn't anywhere in particular
					}
				}
				ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 540.0f * dpi);
				for (const KindInfo &kind : KINDS)
					if (kind.kind == form.kind)
						ImGui::TextColored(Color(EditorTheme::Palette::TextLabel), "%s", kind.description);
				ImGui::PopTextWrapPos();
			}

			const bool airport = form.addAirport || form.kind == FORM_AIRPORT;
			std::vector<FieldProblem> problems;
			NewAirportProject airportSpec;
			NewSceneryProject scenerySpec;
			if (airport)
			{
				airportSpec = ToSpec(form, problems);
				if (form.addAirport)	// The project exists: its name and folder aren't asked for
					std::erase_if(problems, [](const FieldProblem &problem) { return problem.field == "projectName" || problem.field == "location"; });
			}
			else
				scenerySpec = ToScenerySpec(form, problems);

			if (airport)
			{
				ImGui::SeparatorText("Airport");
				if (EditorUI::BeginPropertyGrid("##newAirport", labelWidth))
				{
					EditorUI::PropertyLabel("ICAO code");
					ImGui::SetNextItemWidth(-FLT_MIN);
					if (ImGui::InputTextWithHint("##icao", "KSEA", &form.icao, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank) && form.icao.size() > 7)
						form.icao.resize(7);
					EditorUI::ItemTooltip("The airport's identifier in apt.dat: its ICAO code, or 3 to 7 letters and digits when it has none");
					DrawProblem(problems, "icao", touched(form.icao));

					EditorUI::PropertyLabel("Airport name");
					ImGui::SetNextItemWidth(-FLT_MIN);
					ImGui::InputTextWithHint("##name", "Seattle Tacoma Intl", &form.name);
					DrawProblem(problems, "name", touched(form.name));

					EditorUI::PropertyLabel("Type");
					ImGui::SetNextItemWidth(-FLT_MIN);
					ImGui::Combo("##type", &form.type, AIRPORT_TYPE_NAMES, IM_ARRAYSIZE(AIRPORT_TYPE_NAMES));

					EditorUI::PropertyLabel("Starter layout");
					ImGui::Checkbox(form.type == 2 ? "A helipad, windsock and beacon##starter" : (form.type == 1 ? "A water runway, windsock and beacon##starter" : "A runway, windsock and beacon##starter"), &form.starterLayout);
					EditorUI::ItemTooltip("Something to start shaping: X-Plane needs at least one runway, water runway or helipad");
					EditorUI::EndPropertyGrid();
				}

				ImGui::SeparatorText("Reference point");
				DrawReferencePoint(form, problems, labelWidth, true);
				ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 540.0f * dpi);
				ImGui::TextColored(Color(EditorTheme::Palette::TextLabel), "Decimal degrees with up to 8 places. North and east are positive, south and west negative: 50 degrees 30 minutes south is -50.50000000. Headings in the project are true, not magnetic.");
				ImGui::PopTextWrapPos();

				ImGui::SeparatorText("Region");
				if (EditorUI::BeginPropertyGrid("##newRegion", labelWidth))
				{
					EditorUI::PropertyLabel("Country");
					ImGui::SetNextItemWidth(-FLT_MIN);
					ImGui::InputTextWithHint("##country", "USA United States", &form.country);
					DrawProblem(problems, "country", touched(form.country));

					EditorUI::PropertyLabel("State / county");
					ImGui::SetNextItemWidth(-FLT_MIN);
					ImGui::InputTextWithHint("##state", "Optional: state, province or county", &form.state);
					DrawProblem(problems, "state", true);

					EditorUI::PropertyLabel("City");
					ImGui::SetNextItemWidth(-FLT_MIN);
					ImGui::InputTextWithHint("##city", "Optional", &form.city);
					DrawProblem(problems, "city", true);
					EditorUI::EndPropertyGrid();
				}
			}
			else
			{
				// Scenery and libraries: a reference point is optional (the scene then centers on what gets placed)
				ImGui::SeparatorText("Location");
				ImGui::Checkbox("Reference point##hasReference", &form.hasReference);
				EditorUI::ItemTooltip("Where the scenery is: the viewport centers there and new placements start around it.\n"
									  "Leave it out and the project centers on what you place (or import)");
				if (form.hasReference)
					DrawReferencePoint(form, problems, labelWidth, false);
			}

			if (!form.addAirport)
			{
				ImGui::SeparatorText(airport ? "Pack" : "Pack and project file");
				const std::string defaultName = airport ? MakeDefaultProjectName(form.icao, form.name) : std::string(form.kind == FORM_LIBRARY ? "New Library" : "New Scenery");
				if (EditorUI::BeginPropertyGrid("##newProject", labelWidth))
				{
					EditorUI::PropertyLabel("Project name");
					ImGui::SetNextItemWidth(-FLT_MIN);
					ImGui::InputTextWithHint("##projectName", defaultName.c_str(), &form.projectName);
					EditorUI::ItemTooltip(airport ? Text("The scenery pack's folder and the project file are named after it (empty: \"ICAO - Name\")") : Text("The scenery pack's folder and the project file are named after it"));
					DrawProblem(problems, airport ? "projectName" : "name", airport || form.attempted || !form.projectName.empty());

					EditorUI::PropertyLabel("Create in");
					const float browseWidth = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
					ImGui::SetNextItemWidth(-(browseWidth + ImGui::GetStyle().ItemSpacing.x));
					ImGui::InputText("##location", &form.location);
					ImGui::SameLine();
					if (ImGui::Button("Browse...##location"))
					{
						const std::string chosen = pfd::select_folder("Choose the folder the project is created in", form.location).result();
						if (!chosen.empty())
							form.location = chosen;
					}
					if (const fs::path root = XPlaneRoot(); !root.empty())
					{
						if (ImGui::SmallButton("Custom Scenery"))
							form.location = VFS::ToUtf8(VFS::GetCustomSceneryFolder(root));
						EditorUI::ItemTooltip("X-Plane 12's Custom Scenery folder: the pack loads in X-Plane where it's made");
					}
					DrawProblem(problems, "location", true);

					EditorUI::PropertyLabel("Author");
					ImGui::SetNextItemWidth(-FLT_MIN);
					ImGui::InputTextWithHint("##author", "Optional", &form.author);
					if (!airport)
					{
						EditorUI::PropertyLabel("Description");
						ImGui::SetNextItemWidth(-FLT_MIN);
						ImGui::InputTextWithHint("##description", "Optional", &form.description);
					}
					EditorUI::EndPropertyGrid();
				}

				if (!form.location.empty())
				{
					const std::string folder = VFS::ToUtf8(airport ? GetNewProjectFolder(airportSpec) : GetNewProjectFolder(scenerySpec));
					const std::string name = form.projectName.empty() ? defaultName : form.projectName;
					ImGui::TextColored(Color(EditorTheme::Palette::TextLabel), "%s  %s", SEDX_ICON_FOLDER_O, folder.c_str());
					ImGui::TextColored(Color(EditorTheme::Palette::TextDisabled), form.kind == FORM_LIBRARY ? "objects and textures folders, and %s.edX inside it"
						: "Earth nav data, objects and textures folders, and %s.edX inside it", name.c_str());
				}
			}
			if (!form.error.empty())
				ImGui::TextColored(Color(EditorTheme::Palette::Error), "%s  %s", SEDX_ICON_EXCLAMATION_TRIANGLE, form.error.c_str());

			ImGui::Spacing();
			const float buttonWidth = 130.0f * dpi;
			if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_PLUS, form.addAirport ? Text("Add") : Text("Create")).c_str(), ImVec2(buttonWidth, 0.0f)))
			{
				form.attempted = true;
				form.error.clear();
				fs::path projectFile;
				bool done = false;
				if (problems.empty())
				{
					if (form.addAirport)
						done = EditorProjects::AddNewAirport(airportSpec, context, &form.error);
					else if (airport && CreateAirportProject(airportSpec, projectFile, &form.error))
					{
						EDITOR_INFO_TAG(LOG_TAG, "Created the airport project {}", VFS::ToUtf8(projectFile));
						done = true;
					}
					else if (!airport && CreateSceneryProject(scenerySpec, projectFile, &form.error))
					{
						EDITOR_INFO_TAG(LOG_TAG, "Created the {} project {}", form.kind == FORM_LIBRARY ? "library" : "scenery", VFS::ToUtf8(projectFile));
						done = true;
					}
				}
				if (done)
				{
					if (!form.addAirport)
					{
						VFS::Get().Write(LOCATION_FILE, form.location);
						if (embedded)
							EditorProjects::RequestOpen(projectFile, context);	// Asks about the open project's unsaved changes
						else
							EditorProjects::Open(projectFile, context, true);	// The caller asked already
					}
					result = FormResult::Created;
					const NewForm previous = form;
					form = NewForm();
					form.location = previous.location;
					form.author = previous.author;
					form.kind = previous.kind;
				}
			}
			if (!embedded)
			{
				ImGui::SameLine();
				if (ImGui::Button(TrL("Cancel"), ImVec2(buttonWidth, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
				{
					form.addAirport = false;
					result = FormResult::Cancelled;
				}
			}
			if (form.attempted && !problems.empty())
			{
				ImGui::SameLine();
				ImGui::TextColored(Color(EditorTheme::Palette::Warning), "%s  %s", SEDX_ICON_EXCLAMATION_TRIANGLE,
					TrNF("{} field to fix", "{} fields to fix", static_cast<std::int64_t>(problems.size()), problems.size()).c_str());
			}
			return result;
		}

		void DrawNewProject(EditorContext *context)
		{
			const float dpi = ImGui::GetStyle().FontScaleDpi;
			ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
			ImGui::SetNextWindowSizeConstraints(ImVec2(560.0f * dpi, 0.0f), ImVec2(720.0f * dpi, FLT_MAX));
			if (!ImGui::BeginPopupModal(NEW_MODAL, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
				return;
			if (DrawNewForm(context, false) != FormResult::None)
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}

		void DrawExport()
		{
			State &s = S();
			ExportForm &exporter = s.exporter;
			const float dpi = ImGui::GetStyle().FontScaleDpi;

			ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
			ImGui::SetNextWindowSizeConstraints(ImVec2(560.0f * dpi, 0.0f), ImVec2(760.0f * dpi, FLT_MAX));
			if (!ImGui::BeginPopupModal(EXPORT_MODAL, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
				return;

			ProjectDocument *document = EditorProjects::GetDocument();
			if (!document)
			{
				ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
				return;
			}
			const SceneryProject &project = document->GetProject();
			ImGui::Text("%s  Export %s as an X-Plane 12 scenery pack", SEDX_ICON_PLANE, project.info.name.c_str());
			ImGui::Spacing();

			// Where: the project's own folder by default (it is laid out as a pack)
			const float browseWidth = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
			ImGui::SetNextItemWidth(-(browseWidth + ImGui::GetStyle().ItemSpacing.x));
			ImGui::InputText("##exportFolder", &exporter.folder);
			ImGui::SameLine();
			if (ImGui::Button("Browse...##export"))
			{
				const std::string chosen = pfd::select_folder("Choose the scenery pack folder to export to", exporter.folder).result();
				if (!chosen.empty())
					exporter.folder = chosen;
			}
			const fs::path folder = VFS::FromUtf8(exporter.folder);
			const fs::path projectFolder = EditorProjects::GetProjectFolder();
			const bool sameFolder = !projectFolder.empty() && VFS::IsInside(folder, projectFolder) && VFS::IsInside(projectFolder, folder);
			const bool inCustomScenery = IsInCustomScenery(folder);
			const char *where = sameFolder ? (inCustomScenery ? "The project's own folder, in Custom Scenery: X-Plane loads it from here" : "The project's own folder")
				: (inCustomScenery ? "A pack in Custom Scenery" : "Outside Custom Scenery: move the folder there to fly it");
			ImGui::TextColored(Color(EditorTheme::Palette::TextLabel), "%s", where);

			ImGui::SeparatorText("Write");
			ImGui::Checkbox("Airports  (Earth nav data/apt.dat)", &exporter.options.aptDat);
			ImGui::Checkbox("Overlay placements  (Earth nav data DSF tiles)", &exporter.options.dsf);
			ImGui::BeginDisabled(sameFolder);
			ImGui::Checkbox(sameFolder ? "Copy the pack's own objects and textures  (they're here already)###copyAssets" : "Copy the pack's own objects and textures###copyAssets", &exporter.options.copyAssets);
			ImGui::EndDisabled();
			EditorUI::ItemTooltip("Art the project places from its own folder (objects/..., textures/...), with the textures it names. Library art stays in its library.");
			if (project.library)
				ImGui::Checkbox("library.txt", &exporter.options.library);
			ImGui::Checkbox("earth.wed.xml  (open the pack in WorldEditor)", &exporter.options.wed);
			ImGui::Checkbox("Include hidden items", &exporter.options.includeHidden);
			ImGui::Checkbox(TrL("Remove DSF tiles and sign objects the project no longer uses"),
				&exporter.options.removeStaleTiles);
			EditorUI::ItemTooltip("Deletes the DSF tiles in Earth nav data the project no longer places anything in, "
				"and the sign objects an earlier export generated for kit signs (objects/signs/<kit id>/sign-*.obj) "
				"that no sign uses now. Left unticked, the export lists them as warnings");
			ImGui::BeginDisabled(!inCustomScenery);
			ImGui::Checkbox("List the pack in scenery_packs.ini", &exporter.registerPack);
			ImGui::EndDisabled();

			const std::vector<std::string> &problems = EditorProjects::GetValidationProblems();
			if (problems.empty())
				ImGui::TextColored(Color(EditorTheme::Palette::Accent), "%s  No problems found", SEDX_ICON_CHECK);
			else if (ImGui::TreeNode("##problems", "%s  %zu problems X-Plane may reject", SEDX_ICON_EXCLAMATION_TRIANGLE, problems.size()))
			{
				for (size_t i = 0; i < problems.size() && i < 50; ++i)
					ImGui::TextColored(Color(EditorTheme::Palette::Warning), "%s", problems[i].c_str());
				ImGui::TreePop();
			}

			if (exporter.report)
			{
				const ExportReport &report = *exporter.report;
				ImGui::SeparatorText("Exported");
				ImGui::TextColored(Color(EditorTheme::Palette::Accent), "%s  %zu airports, %zu DSF tiles (%zu objects, %zu polygons), %zu art files copied, %zu files written",
					SEDX_ICON_CHECK, report.airports, report.tiles, report.objects, report.polygons, report.assets, report.written.size());
				if (report.kitSigns > 0)
				{
					// TRANSLATORS: {0} signs drawn with sign kits, {1} sign objects written for them, {2} sign posts
					ImGui::Text("%s", TrNF("{0} kit sign placed as objects ({1} generated, {2} supports)",
						"{0} kit signs placed as objects ({1} generated, {2} supports)",
						static_cast<std::int64_t>(report.kitSigns), report.kitSignObjects, report.kitSignSupports).c_str());
				}
				if (!report.removed.empty())
				{
					// TRANSLATORS: DSF tiles and sign objects an earlier export wrote that the project no longer uses
					ImGui::Text("%s", TrNF("Removed {} stale file", "Removed {} stale files",
						static_cast<std::int64_t>(report.removed.size())).c_str());
				}
				if (!report.warnings.empty() && ImGui::BeginChild("##exportWarnings", ImVec2(0.0f, std::min(160.0f, 22.0f * static_cast<float>(report.warnings.size()) + 8.0f) * dpi), ImGuiChildFlags_Borders))
				{
					for (const std::string &warning : report.warnings)
						ImGui::TextColored(Color(EditorTheme::Palette::Warning), "%s  %s", SEDX_ICON_EXCLAMATION_TRIANGLE, warning.c_str());
				}
				if (!report.warnings.empty())
					ImGui::EndChild();
			}
			if (!exporter.error.empty())
				ImGui::TextColored(Color(EditorTheme::Palette::Error), "%s  %s", SEDX_ICON_EXCLAMATION_TRIANGLE, exporter.error.c_str());

			ImGui::Spacing();
			const float buttonWidth = 130.0f * dpi;
			ImGui::BeginDisabled(exporter.folder.empty());
			if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_UPLOAD, "Export").c_str(), ImVec2(buttonWidth, 0.0f)))
			{
				exporter.error.clear();
				ExportReport report;
				if (RunExport(folder, exporter.options, exporter.registerPack && inCustomScenery, report, exporter.error))
					exporter.report = std::move(report);
				else
					exporter.report.reset();
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button(EditorUI::IconLabel(SEDX_ICON_FOLDER_OPEN, "Show Folder").c_str(), ImVec2(buttonWidth, 0.0f)))
				IO::FileSystem::OpenDirectoryInExplorer(folder);
			ImGui::SameLine();
			if (ImGui::Button("Close", ImVec2(buttonWidth, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}

		/* @brief The mounts follow the X-Plane install and the open project. */
		void UpdateMounts()
		{
			State &s = S();
			VFS::FileSystem &vfs = VFS::Get();
			const fs::path root = XPlaneRoot();
			if (root != s.mountedXPlane)
			{
				s.mountedXPlane = root;
				if (root.empty())
				{
					vfs.Unmount(VFS::MOUNT_XPLANE);
					vfs.Unmount(VFS::MOUNT_SCENERY);
				}
				else
				{
					vfs.Mount(VFS::MOUNT_XPLANE, root, true);
					vfs.Mount(VFS::MOUNT_SCENERY, VFS::GetCustomSceneryFolder(root));
					EDITOR_INFO_TAG(LOG_TAG, "VFS: xplane:/ -> {} (read-only), scenery:/ -> {}", VFS::ToUtf8(root), VFS::ToUtf8(VFS::GetCustomSceneryFolder(root)));
				}
			}

			const fs::path project = EditorProjects::GetDocument() ? EditorProjects::GetProjectFolder() : fs::path();
			if (project != s.mountedProject)
			{
				s.mountedProject = project;
				if (project.empty())
					vfs.Unmount(VFS::MOUNT_PROJECT);
				else
					vfs.Mount(VFS::MOUNT_PROJECT, project);
			}
		}
	}

	void Init()
	{
		S().form.location = DefaultLocation();	// user:/, data:/, cache:/... were mounted at startup (InitAppLocations)

		const PlatformContext *platform = Application::Get().GetPlatformContext();
		if (!platform)
			return;
		const std::vector<std::string> &args = platform->GetCommandLineArgs();
		for (size_t i = 0; i < args.size(); ++i)
		{
			if (args[i] == "--new-airport-project" && i + 1 < args.size())
			{
				std::string error;
				const std::optional<NewAirportProject> spec = ParseCommandLineSpec(args[++i], error);
				if (!spec)
				{
					EDITOR_ERROR_TAG(LOG_TAG, "{}", error);
					continue;
				}
				fs::path projectFile;
				if (CreateAirportProject(*spec, projectFile, &error))
					EDITOR_INFO_TAG(LOG_TAG, "Created the airport project {}", VFS::ToUtf8(projectFile));
				else
				{
					// Run again: open what the first run made
					const fs::path folder = GetNewProjectFolder(*spec);
					fs::path name = folder.filename();
					name += EDX_EXTENSION;
					projectFile = folder / name;
					std::error_code ec;
					if (!fs::is_regular_file(projectFile, ec))
					{
						EDITOR_ERROR_TAG(LOG_TAG, "Could not create the airport project: {}", error);
						continue;
					}
					EDITOR_INFO_TAG(LOG_TAG, "{} exists already: opening it", VFS::ToUtf8(projectFile));
				}
				EditorProjects::OpenWhenReady(projectFile);
			}
			else if (args[i] == "--new-scenery-project" && i + 1 < args.size())
			{
				// "Name;latitude;longitude[;folder]": a scenery pack without an airport (empty coordinates: no reference point)
				const std::string text = args[++i];
				std::vector<std::string> parts;
				for (size_t start = 0; start <= text.size();)
				{
					const size_t end = std::min(text.find(';', start), text.size());
					parts.push_back(text.substr(start, end - start));
					start = end + 1;
				}
				NewSceneryProject spec;
				spec.name = parts[0];
				spec.location = VFS::FromUtf8(parts.size() > 3 && !parts[3].empty() ? parts[3] : DefaultLocation());
				std::string error;
				spec.hasReferencePoint = parts.size() > 2 && !parts[1].empty() && !parts[2].empty();
				if (spec.hasReferencePoint && (!ParseCoordinate(parts[1], true, spec.latitude, &error) || !ParseCoordinate(parts[2], false, spec.longitude, &error)))
				{
					EDITOR_ERROR_TAG(LOG_TAG, "--new-scenery-project: {}", error);
					continue;
				}
				fs::path projectFile;
				if (CreateSceneryProject(spec, projectFile, &error))
					EDITOR_INFO_TAG(LOG_TAG, "Created the scenery project {}", VFS::ToUtf8(projectFile));
				else
				{
					const fs::path folder = GetNewProjectFolder(spec);
					projectFile = folder / VFS::FromUtf8(VFS::ToUtf8(folder.filename()) + EDX_EXTENSION);
					std::error_code ec;
					if (!fs::is_regular_file(projectFile, ec))
					{
						EDITOR_ERROR_TAG(LOG_TAG, "Could not create the scenery project: {}", error);
						continue;
					}
					EDITOR_INFO_TAG(LOG_TAG, "{} exists already: opening it", VFS::ToUtf8(projectFile));
				}
				EditorProjects::OpenWhenReady(projectFile);
			}
			else if (args[i] == "--show-dialog" && i + 1 < args.size())
				S().showOnStartup = args[++i];
			else if (args[i] == "--export-scenery")
			{
				S().exportOnStartup = true;
				if (i + 1 < args.size() && !args[i + 1].starts_with("--"))
					S().startupExportFolder = args[++i];
			}
			else if (args[i] == "--project")
				S().projectAsked = true;
			else if (args[i] == "--export-mesh" && i + 1 < args.size())
			{
				std::string error;
				S().mesh = ParseMeshExport(args[++i], error);
				if (!S().mesh)
					EDITOR_ERROR_TAG(LOG_TAG, "--export-mesh: {}", error);
			}
		}
	}

	void Shutdown()
	{
		if (std::unique_ptr<MeshExport> &mesh = S().mesh)
		{
			mesh->cancel.store(true, std::memory_order_relaxed);	// It stops at its next step or file and takes back what it wrote
			if (mesh->job.valid())
				FinishMeshExport(std::move(mesh));		// Waits for that. An export that was through already is still listed: X-Plane would put it above the airports
			mesh.reset();
		}
	}

	void Tick(EditorContext *context)
	{
		(void)context;
		UpdateMounts();
		TickMeshExport();

		// --show-dialog: once the editor is up (the export dialog once a project is open)
		State &s = S();
		if (!s.showOnStartup.empty() && ++s.showFrames > 30)
		{
			if (s.showOnStartup == "new")
			{
				OpenNewProject();
				s.showOnStartup.clear();
			}
			else if (s.showOnStartup == "export" && EditorProjects::GetDocument())
			{
				OpenExport();
				s.showOnStartup.clear();
			}
		}

		// --export-scenery: once the project is open and its scene has settled
		if (!s.exportOnStartup || !EditorProjects::GetDocument())
			return;
		if (++s.startupExportFrames < 120)
			return;
		s.exportOnStartup = false;
		ExportReport report;
		std::string error;
		const fs::path folder = s.startupExportFolder.empty() ? EditorProjects::GetProjectFolder() : FolderFromCommandLine(s.startupExportFolder);
		RunExport(folder, ExportOptions(), false, report, error);
	}

	bool ExportTerrain(const fs::path &folder, std::string *error)
	{
		const auto fail = [error](std::string why)
		{
			if (error)
				*error = std::move(why);
			return false;
		};
		State &s = S();
		const ProjectDocument *document = EditorProjects::GetDocument();
		if (!document)
			return fail(Tr("No project is open"));
		if (s.mesh)
			return fail(Tr("An export is still running"));
		auto mesh = std::make_unique<MeshExport>();
		mesh->project = document->GetProject().info.uuid;
		mesh->heights = EditorTerrain::GetShownHeights();
		mesh->tiles = mesh->heights->GetTiles();
		mesh->wholePack = true;
		mesh->folder = VFS::NormalizeFolder(folder);
		s.mesh = std::move(mesh);
		s.meshStatus = MeshExportStatus();
		s.meshStatus.running = true;
		return true;
	}

	const MeshExportStatus &GetMeshExportStatus()
	{
		return S().meshStatus;
	}

	void OpenNewProject()
	{
		State &s = S();
		s.form.addAirport = false;
		if (s.form.location.empty())
			s.form.location = DefaultLocation();
		s.form.attempted = false;
		s.form.error.clear();
		s.openNew = true;
	}

	void PrepareNewProjectForm(const bool airport)
	{
		State &s = S();
		const NewForm previous = s.form;
		s.form = NewForm();
		s.form.location = previous.location.empty() ? DefaultLocation() : previous.location;
		s.form.author = previous.author;
		s.form.kind = airport ? FORM_AIRPORT : (previous.kind == FORM_AIRPORT ? FORM_SCENERY : previous.kind);
		s.form.hasReference = s.form.kind != FORM_LIBRARY;
	}

	FormResult DrawNewProjectForm(EditorContext *context)
	{
		S().form.addAirport = false;
		return DrawNewForm(context, true);
	}

	void OpenAddAirport()
	{
		if (!EditorProjects::GetDocument())
			return;
		State &s = S();
		s.form.addAirport = true;
		s.form.attempted = false;
		s.form.error.clear();
		s.openNew = true;
	}

	void OpenExport()
	{
		if (!EditorProjects::GetDocument())
			return;
		State &s = S();
		PrepareExportFolder();
		s.exporter.report.reset();
		s.exporter.error.clear();
		s.openExport = true;
	}

	bool QuickExport()
	{
		if (!EditorProjects::GetDocument())
			return false;
		State &s = S();
		PrepareExportFolder();
		ExportReport report;
		std::string error;
		const fs::path folder = VFS::FromUtf8(s.exporter.folder);
		if (!RunExport(folder, s.exporter.options, s.exporter.registerPack && IsInCustomScenery(folder), report, error))
			return false;
		s.exporter.report = std::move(report);
		return true;
	}

	void Draw(EditorContext *context)
	{
		State &s = S();
		if (s.openNew)
		{
			ImGui::OpenPopup(NEW_MODAL);
			s.openNew = false;
		}
		if (s.openExport)
		{
			ImGui::OpenPopup(EXPORT_MODAL);
			s.openExport = false;
		}
		DrawNewProject(context);
		DrawExport();
	}
}

// -------------------------------------------------------
