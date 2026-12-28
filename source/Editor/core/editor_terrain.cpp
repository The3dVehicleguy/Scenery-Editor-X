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
 * editor_terrain.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "editor_terrain.h"
#include "editor_camera.h"
#include "editor_context.h"
#include "editor_history.h"
#include "editor_project.h"
#include "editor_theme.h"
#include "selection_bounds.h"
#include "terrain_overlay_view.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string_view>
#include <system_error>
#include <utility>
#include <SceneryEditorX/core/application/application.h>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/project/project_document.h>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_base_mesh.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>
#include <SceneryEditorX/xplane/xp_terrain_scene.h>

// -------------------------------------------------------

namespace SceneryEditorX::EditorTerrain
{
	namespace fs = std::filesystem;
	using namespace ProjectFile;
	using XPlane::SceneTerrain;
	using XPlane::TerrainRing;
	using Section = ProjectDocument::Section;

	namespace
	{
		constexpr const char *LOG_TAG = "Terrain";
		constexpr double METERS_PER_FOOT = 0.3048;
		constexpr double METERS_PER_MILE = 1609.344;
		constexpr double MAX_REACH = 125.0 * METERS_PER_MILE;	// From the scene's place: farther out floats get too coarse for terrain
		constexpr double OUTLINE_STEP = 50.0;		// Meters between the points an outline follows the ground at ...
		constexpr int MAX_OUTLINE_STEPS = 400;		// ... at most so many along a side
		constexpr float CORNER_RADIUS = 5.0f;		// Pixels, before the interface's scale
		constexpr float GRAB_RADIUS = 9.0f;
		constexpr float DRAG_THRESHOLD = 3.0f;		// Nearer than that a press is a click, which moves nothing
		constexpr double NEAR_CLIP = 0.5;			// Meters in front of the eye where lines are cut

		/** @brief A tile's identity, read again when its file changes. */
		struct KnownTile
		{
			fs::file_time_type written;
			XPlane::TileIdentity identity;
		};

		/** @brief An area's outline on the ground of the terrain shown. */
		struct Outline
		{
			std::string id;
			std::string name;
			std::vector<Point3> points;			// Closed: the first one again at the end
			Point3 label;
		};

		struct State
		{
			View view;
			std::string areaId, layerId;
			std::string frameArea;				// To be framed once its terrain is there

			// What the scene was given
			bool given = false;
			std::string givenProject;
			uint64_t givenRevision = 0;
			bool givenOriginal = false;
			XPlane::GeoProjection givenFrame;
			uint64_t failedLibrary = 0;			// No terrain could be loaded for a project without an airport, with this library ...
			uint64_t failedSource = 0;			// ... SceneTerrain::GetSourceGeneration() ...
			XPlane::GeoProjection failedFrame;	// ... and place
			uint64_t loadedLibrary = 0;

			// The tiles under the areas
			uint64_t tilesGeneration = ~0ull;
			uint64_t tilesRevision = ~0ull;
			std::map<std::string, std::vector<TileChange>> changes;	// By area id
			std::map<std::string, std::vector<TerrainTileRecord>> shownTiles;	// Those of the areas without edits, which have none to remember
			std::map<fs::path, KnownTile> known;

			// Drawing and reshaping
			Mode mode = Mode::None;
			TerrainRing ring;					// What is being drawn or reshaped
			TerrainRing ringBefore;				// As it was when the drag began
			std::optional<size_t> corner;		// Under the cursor, dragged or last touched
			std::optional<std::pair<double, double>> insert;	// Where a click on a side would put a corner ...
			size_t insertAt = 0;				// ... and before which one
			bool dragging = false;
			bool dragMoved = false;				// Past DRAG_THRESHOLD
			ImVec2 pressedAt;
			ImVec2 grab;						// From the cursor to the corner it holds
			bool holding = false;				// A press taken stays taken until the button is let go
			std::string problem;				// Why the outline can't be used as it is

			std::vector<Outline> outlines;
			uint64_t outlinesGeneration = ~0ull;
			uint64_t outlinesRevision = ~0ull;

			ViewportView lastView;
			int readoutFrame = -10;
			std::optional<Readout> readout;
		};

		State &S()
		{
			static State state;
			return state;
		}

		const std::vector<TerrainEditArea> NO_AREAS;

		/** @brief The frame the terrain is drawn in: the airport's, or that of a project without one. */
		const XPlane::GeoProjection &GetFrame()
		{
			return XPlane::SceneAirports::IsLoaded() ? XPlane::SceneAirports::GetProjection() : EditorProjects::GetProjection();
		}

		bool IsSameFrame(const XPlane::GeoProjection &a, const XPlane::GeoProjection &b)
		{
			return a.GetDatumLatitude() == b.GetDatumLatitude() && a.GetDatumLongitude() == b.GetDatumLongitude();
		}

		bool IsInReach(const TerrainRing &ring, const XPlane::GeoProjection &frame)
		{
			return ring.size() >= 3 && std::ranges::all_of(ring, [&frame](const std::pair<double, double> &point)
			{
				const XPlane::Point2 local = frame.ToLocal(point.first, point.second);
				return std::hypot(local.x, local.z) <= MAX_REACH;
			});
		}

		std::string TileName(const int latitude, const int longitude)
		{
			char text[16];
			std::snprintf(text, sizeof(text), "%+03d%+04d", latitude, longitude);
			return text;
		}

		/** @brief A tile's scenery pack as projects name it: relative to X-Plane's folder. A pack elsewhere goes by its folder's name. */
		std::string PackName(const fs::path &file)
		{
			const fs::path pack = XPlane::GetTilePack(file), root = XPlane::LibraryManager::GetInstallPath();
			const fs::path relative = root.empty() ? fs::path() : pack.lexically_relative(root);
			if (relative.empty() || *relative.begin() == "..")
				return VFS::ToUtf8(pack.filename());
			return VFS::ToUtf8(fs::path(relative.generic_u8string()));
		}

		/** @brief "Global Scenery/X-Plane 12 Global Scenery" as "X-Plane 12 Global Scenery". */
		std::string ShortPackName(const std::string &pack)
		{
			const size_t slash = pack.find_last_of('/');
			return slash == std::string::npos ? pack : pack.substr(slash + 1);
		}

		// Edits ----------------------------------------------------------

		using Action = std::function<bool(ProjectDocument &document)>;

		/** @brief Makes a change to the open project and records how to take it back. False when it couldn't be made. */
		bool Run(const std::string &label, const size_t bytes, const Action &apply, const Action &revert)
		{
			ProjectDocument *document = EditorProjects::GetDocument();
			if (!document || !apply(*document))
				return false;
			const auto onProject = [uuid = document->GetProject().info.uuid](Action action)
			{
				return [uuid, action = std::move(action)]
				{
					ProjectDocument *open = EditorProjects::GetDocument();
					return open && open->GetProject().info.uuid == uuid && action(*open);
				};
			};
			EditorHistory::Push({ label, onProject(revert), onProject(apply), bytes + 128 });
			EDITOR_INFO_TAG(LOG_TAG, "{}", label);
			return true;
		}

		/** @brief An action on one area: marks the project's terrain as changed when it did something. */
		Action OnArea(const std::string &areaId, std::function<bool(TerrainEditArea &area)> action)
		{
			return [areaId, action = std::move(action)](ProjectDocument &document)
			{
				TerrainEditArea *area = document.GetProject().FindTerrainArea(areaId);
				if (!area || !action(*area))
					return false;
				document.Mark(Section::Terrain);
				return true;
			};
		}

		Action OnLayer(const std::string &areaId, const std::string &layerId, std::function<void(TerrainLayer &layer)> action)
		{
			return OnArea(areaId, [layerId, action = std::move(action)](TerrainEditArea &area)
			{
				TerrainLayer *layer = area.FindLayer(layerId);
				if (!layer)
					return false;
				action(*layer);
				return true;
			});
		}

		/** @brief Gives a layer other heights, which are kept in the undo step as they are. */
		Action SetHeights(const std::string &areaId, const std::string &layerId, std::shared_ptr<const XPlane::TerrainHeights> heights)
		{
			return [areaId, layerId, heights = std::move(heights)](ProjectDocument &document)
			{
				TerrainEditArea *area = document.GetProject().FindTerrainArea(areaId);
				TerrainLayer *layer = area ? area->FindLayer(layerId) : nullptr;
				if (!layer)
					return false;
				layer->heights = *heights;
				document.MarkTerrainLayer(layerId);
				return true;
			};
		}

		size_t SizeOf(const XPlane::TerrainHeights &heights)
		{
			return heights.size() * sizeof(XPlane::TerrainHeightBlock);
		}

		size_t SizeOf(const TerrainEditArea &area)
		{
			size_t bytes = sizeof(TerrainEditArea) + area.ring.size() * sizeof(area.ring[0]);
			for (const TerrainLayer &layer : area.layers)
				bytes += sizeof(TerrainLayer) + SizeOf(layer.heights);
			return bytes;
		}

		const TerrainEditArea *FindArea(const std::string &areaId)
		{
			const ProjectDocument *document = EditorProjects::GetDocument();
			return document && !areaId.empty() ? document->GetProject().FindTerrainArea(areaId) : nullptr;
		}

		const TerrainLayer *FindLayer(const std::string &areaId, const std::string &layerId)
		{
			const TerrainEditArea *area = FindArea(areaId);
			return area && !layerId.empty() ? area->FindLayer(layerId) : nullptr;
		}

		/** @brief "Area 3": the first number no name in the list has. */
		template <typename List, typename Format>
		std::string MakeName(const List &list, const Format &format)
		{
			for (size_t number = 1;; ++number)
			{
				std::string name = format(number);
				if (std::ranges::none_of(list, [&name](const auto &entry) { return entry.name == name; }))
					return name;
			}
		}

		TerrainLayer MakeLayer(const TerrainEditArea &area)
		{
			TerrainLayer layer;
			layer.id = MakeUuid();
			// TRANSLATORS: The name a new layer of terrain edits gets
			layer.name = MakeName(area.layers, [](const size_t number) { return TrF("Layer {}", number); });
			return layer;
		}

		/** @brief What keeps an outline from being used, or an empty string. */
		std::string CheckRing(const TerrainRing &ring)
		{
			if (ring.size() < 3)
				return Tr("The outline needs three corners");
			for (size_t i = 0; i < ring.size(); ++i)
			{
				if (std::abs(ring[i].second - ring[(i + 1) % ring.size()].second) > 180.0)
					return Tr("The outline crosses the 180 degree meridian: make one area on each side");
			}
			if (XPlane::IsTerrainRingCrossed(ring))
				return Tr("The outline crosses itself");
			if (XPlane::GetTerrainRingArea(ring) < 100.0)
				return Tr("The outline encloses nothing");
			// The first area of a project without a place gives it one
			if (CanDraw() && !IsInReach(ring, GetFrame()))
				return TrF("The outline reaches farther than {:.0f} miles from the place shown", MAX_REACH / METERS_PER_MILE);
			return {};
		}

		// The scene ------------------------------------------------------

		/** @brief Gives the scene what the project does to the terrain, when that has changed. */
		void GiveEdits(const ProjectDocument &document, const XPlane::GeoProjection &frame)
		{
			State &s = S();
			const SceneryProject &project = document.GetProject();
			if (s.given && s.givenProject == project.info.uuid && s.givenRevision == document.GetTerrainRevision() && s.givenOriginal == s.view.original &&
				IsSameFrame(s.givenFrame, frame))
				return;
			s.given = true;
			s.givenProject = project.info.uuid;
			s.givenRevision = document.GetTerrainRevision();
			s.givenOriginal = s.view.original;
			s.givenFrame = frame;

			XPlane::TerrainEdits edits;
			edits.project = project.info.uuid;
			std::vector<const XPlane::TerrainHeights *> layers;
			for (const TerrainEditArea &area : project.terrainAreas)
			{
				if (!IsInReach(area.ring, frame))
					continue;
				edits.areas.push_back(area.ring);
				for (const TerrainLayer &layer : area.layers)
				{
					if (!layer.hidden && !s.view.original && layer.kind == TerrainLayerKind::Heights)
						layers.push_back(&layer.heights);
				}
			}
			const std::shared_ptr<const XPlane::TerrainHeightStack> before = SceneTerrain::GetEdits().heights;
			if (before && before->Holds(layers))
				edits.heights = before;		// A name or another layer's lock: the ground stays as it is
			else
			{
				auto stack = std::make_shared<XPlane::TerrainHeightStack>();
				for (const XPlane::TerrainHeights *heights : layers)
					stack->Add(*heights);
				edits.heights = std::move(stack);
			}
			// Objects that were moved, but aren't in the project yet, must be before the ground moves them
			if (SceneTerrain::IsLoaded())
				EditorProjects::NotifySceneEdited();
			SceneTerrain::SetEdits(std::move(edits));
		}

		/** @brief Loads the terrain of a project without an airport in the scene, which has only its edit areas to show. */
		void LoadOwnTerrain(const ProjectDocument &document)
		{
			State &s = S();
			using XPlane::LibraryManager;
			if (XPlane::SceneAirports::IsLoaded())
			{
				s.failedLibrary = 0;		// Once the airport closes, its terrain has gone with it: tried again then
				return;
			}
			if (!SceneTerrain::IsEnabled())
			{
				if (SceneTerrain::IsLoaded() || SceneTerrain::HasFailed())
					SceneTerrain::Unload();
				s.failedLibrary = 0;
				return;
			}
			if (SceneTerrain::GetEdits().areas.empty())
				return;
			const uint64_t library = LibraryManager::GetGeneration();
			if (library == 0 || LibraryManager::GetScanState() == XPlane::ScanState::Scanning)
				return;
			if (SceneTerrain::IsLoaded() && s.loadedLibrary == library)
			{
				SceneTerrain::Update();
				return;
			}
			const XPlane::GeoProjection frame = GetFrame();
			// SceneTerrain knows which edits and settings are worth another try, and changes its source generation then
			if (SceneTerrain::HasFailed())
				SceneTerrain::Update();
			if (s.failedLibrary == library && s.failedSource == SceneTerrain::GetSourceGeneration() && IsSameFrame(s.failedFrame, frame))
				return;
			const SceneryProject &project = document.GetProject();
			const double elevation = project.datum.valid ? project.datum.elevation : 0.0;
			SceneTerrain::ApplyPlaceSeasons(project.info.name, elevation, frame);
			if (SceneTerrain::Load(frame, {}, project.info.name, elevation))
				s.loadedLibrary = library;
			else
			{
				s.failedLibrary = library;
				s.failedSource = SceneTerrain::GetSourceGeneration();
				s.failedFrame = frame;
			}
		}

		// The tiles ------------------------------------------------------

		bool ReadIdentity(const fs::path &file, XPlane::TileIdentity &identity)
		{
			State &s = S();
			std::error_code ec;
			const fs::file_time_type written = fs::last_write_time(file, ec);
			if (const auto known = s.known.find(file); !ec && known != s.known.end() && known->second.written == written)
			{
				identity = known->second.identity;
				return true;
			}
			std::string error;
			if (!XPlane::ReadTileIdentity(file, identity, &error))
			{
				EDITOR_WARN_TAG(LOG_TAG, "{}: {}", VFS::ToUtf8(file), error);
				return false;
			}
			if (!ec)
				s.known[file] = { written, identity };
			return true;
		}

		/** @brief The tiles an outline is on, as south-west corners. */
		std::vector<std::pair<int, int>> GetRingTiles(const TerrainRing &ring)
		{
			const XPlane::GeoProjection &frame = GetFrame();
			XPlane::TerrainArea area;
			area.margin = 0.0;
			std::vector<XPlane::Point2> &points = area.rings.emplace_back();
			for (const auto &[latitude, longitude] : ring)
				points.push_back(frame.ToLocal(latitude, longitude));
			std::vector<std::pair<int, int>> tiles;
			for (const XPlane::TerrainTileBox &box : area.GetTiles(frame))
				tiles.emplace_back(box.latitude, box.longitude);
			return tiles;
		}

		bool HasEdits(const TerrainEditArea &area)
		{
			return std::ranges::any_of(area.layers, [](const TerrainLayer &layer) { return !layer.heights.empty(); });
		}

		/** @brief The tiles X-Plane draws under an area now, as the project would record them. A tile no pack has is left out. */
		std::vector<TerrainTileRecord> ReadTiles(const TerrainEditArea &area)
		{
			std::vector<TerrainTileRecord> records;
			const std::vector<SceneTerrain::TileInfo> shown = SceneTerrain::GetTiles();
			for (const auto &[latitude, longitude] : GetRingTiles(area.ring))
			{
				const auto tile = std::ranges::find_if(shown, [&](const SceneTerrain::TileInfo &info) { return info.latitude == latitude && info.longitude == longitude; });
				XPlane::TileIdentity identity;
				if (tile == shown.end() || !ReadIdentity(tile->file, identity))
					continue;
				records.push_back({ latitude, longitude, PackName(tile->file), identity.size, identity.checksum });
			}
			return records;
		}

		/** @brief Notes the tiles new areas are on, and finds out what became of the ones edits were made on. */
		void CheckTiles(ProjectDocument &document)
		{
			State &s = S();
			if (!SceneTerrain::IsLoaded() || (s.tilesGeneration == SceneTerrain::GetGeneration() && s.tilesRevision == document.GetTerrainRevision()))
				return;
			s.changes.clear();
			s.shownTiles.clear();
			bool recorded = false;
			for (TerrainEditArea &area : document.GetProject().terrainAreas)
			{
				if (!IsInReach(area.ring, GetFrame()))
					continue;
				std::vector<TerrainTileRecord> now = ReadTiles(area);
				if (!HasEdits(area))
				{
					// Nothing was made on the tile yet: whichever is there is the one, and the project has nothing to note
					s.shownTiles[area.id] = std::move(now);
					continue;
				}
				std::vector<TileChange> changes;
				for (const auto &[latitude, longitude] : GetRingTiles(area.ring))
				{
					const auto isHere = [&](const TerrainTileRecord &record) { return record.latitude == latitude && record.longitude == longitude; };
					const auto was = std::ranges::find_if(area.tiles, isHere);
					const auto is = std::ranges::find_if(now, isHere);
					if (was == area.tiles.end())
					{
						// The outline reaches another tile since
						if (is != now.end())
						{
							area.tiles.push_back(*is);
							recorded = true;
						}
					}
					else if (is == now.end())
						changes.push_back({ TileChange::Kind::Missing, TileName(latitude, longitude), ShortPackName(was->pack), {} });
					else if (*was != *is)
						changes.push_back({ was->pack == is->pack ? TileChange::Kind::Updated : TileChange::Kind::OtherPack, TileName(latitude, longitude), ShortPackName(was->pack),
							ShortPackName(is->pack) });
				}
				if (!changes.empty())
				{
					for (const TileChange &change : changes)
					{
						EDITOR_WARN_TAG(LOG_TAG, "{}: tile {} {}", area.name, change.tile, change.kind == TileChange::Kind::Updated ? "of " + change.now + " has changed since it was edited" :
							change.kind == TileChange::Kind::OtherPack ? "comes from " + change.now + " now, it was edited in " + change.was : "is in no scenery pack, or can't be read; it was edited in " + change.was);
					}
					s.changes[area.id] = std::move(changes);
				}
			}
			if (recorded)
				document.Mark(Section::Terrain);
			s.tilesGeneration = SceneTerrain::GetGeneration();
			s.tilesRevision = document.GetTerrainRevision();
		}

		// The viewport ---------------------------------------------------

		/** @brief An outline on the ground, following it between the corners. @param closed The last corner is joined to the first. */
		std::vector<Point3> MakeGroundLine(const TerrainRing &ring, const bool closed)
		{
			const XPlane::GeoProjection &frame = GetFrame();
			std::vector<Point3> line;
			const size_t sides = ring.size() < 2 ? 0 : closed ? ring.size() : ring.size() - 1;
			const auto add = [&line](const double x, const double z) { line.push_back({ x, ViewportView::GroundHeight(x, z), z }); };
			for (size_t i = 0; i < sides; ++i)
			{
				const auto &[fromLatitude, fromLongitude] = ring[i];
				const auto &[toLatitude, toLongitude] = ring[(i + 1) % ring.size()];
				const XPlane::Point2 from = frame.ToLocal(fromLatitude, fromLongitude), to = frame.ToLocal(toLatitude, toLongitude);
				const int steps = std::clamp(static_cast<int>(std::hypot(to.x - from.x, to.z - from.z) / OUTLINE_STEP), 1, MAX_OUTLINE_STEPS);
				for (int step = 0; step < steps; ++step)
				{
					const double t = static_cast<double>(step) / steps;
					add(from.x + (to.x - from.x) * t, from.z + (to.z - from.z) * t);
				}
				if (i + 1 == sides)
					add(to.x, to.z);
			}
			return line;
		}

		const std::vector<Outline> &GetOutlines()
		{
			State &s = S();
			const ProjectDocument *document = EditorProjects::GetDocument();
			const uint64_t revision = document ? document->GetTerrainRevision() : 0;
			if (s.outlinesGeneration == SceneTerrain::GetGeneration() && s.outlinesRevision == revision)
				return s.outlines;
			s.outlinesGeneration = SceneTerrain::GetGeneration();
			s.outlinesRevision = revision;
			s.outlines.clear();
			for (const TerrainEditArea &area : GetAreas())
			{
				if (!IsInReach(area.ring, GetFrame()))
					continue;
				Outline &outline = s.outlines.emplace_back();
				outline.id = area.id;
				outline.name = area.name;
				outline.points = MakeGroundLine(area.ring, true);
				// The name goes to the northernmost point, above the area on a map
				outline.label = *std::ranges::min_element(outline.points, {}, &Point3::z);
			}
			return s.outlines;
		}

		/** @brief A piece of a ground line on screen, cut where it passes the camera. False when none of it can show. */
		bool ProjectPiece(const ViewportView &view, Point3 a, Point3 b, ImVec2 &from, ImVec2 &to)
		{
			if (!view.orthographic)
			{
				const auto depth = [&view](const Point3 &p)
				{
					return (p.x - view.eye.x) * view.forward.x + (p.y - view.eye.y) * view.forward.y + (p.z - view.eye.z) * view.forward.z;
				};
				const double nearest = view.nearPlane + NEAR_CLIP;
				const double da = depth(a), db = depth(b);
				if (da < nearest && db < nearest)
					return false;
				if (da < nearest || db < nearest)
				{
					const double t = (nearest - da) / (db - da);
					(da < nearest ? a : b) = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
				}
			}
			return view.WorldToScreen(a, from) && view.WorldToScreen(b, to);
		}

		void DrawLine(ImDrawList *draw, const ViewportView &view, const std::vector<Point3> &points, const ImVec4 &color, const float thickness)
		{
			// The dark casing under all of the line first: it keeps readable on snow, grass and concrete
			const float dpi = ImGui::GetStyle().FontScaleDpi;
			std::vector<std::pair<ImVec2, ImVec2>> pieces;
			for (size_t i = 0; i + 1 < points.size(); ++i)
			{
				if (ImVec2 from, to; ProjectPiece(view, points[i], points[i + 1], from, to))
					pieces.emplace_back(from, to);
			}
			for (const auto &[from, to] : pieces)
				draw->AddLine(from, to, EditorTheme::ToU32({ 0.05f, 0.05f, 0.05f, 0.75f }), (thickness + 2.0f) * dpi);
			for (const auto &[from, to] : pieces)
				draw->AddLine(from, to, EditorTheme::ToU32(color), thickness * dpi);
		}

		/** @brief Text on a dark plate, its top middle at a point. */
		void DrawPlate(ImDrawList *draw, const ImVec2 &at, const std::string &text, const ImVec4 &color)
		{
			const float dpi = ImGui::GetStyle().FontScaleDpi;
			const ImVec2 size = ImGui::CalcTextSize(text.c_str());
			const ImVec2 min(at.x - size.x * 0.5f - 6.0f * dpi, at.y);
			draw->AddRectFilled(min, ImVec2(min.x + size.x + 12.0f * dpi, min.y + size.y + 6.0f * dpi), EditorTheme::ToU32({ 0.05f, 0.05f, 0.05f, 0.80f }), 3.0f * dpi);
			draw->AddText(ImVec2(min.x + 6.0f * dpi, min.y + 3.0f * dpi), EditorTheme::ToU32(color), text.c_str());
		}

		bool ToScreen(const ViewportView &view, const std::pair<double, double> &place, ImVec2 &screen)
		{
			const XPlane::Point2 local = GetFrame().ToLocal(place.first, place.second);
			return view.WorldToScreen({ local.x, ViewportView::GroundHeight(local.x, local.z), local.z }, screen);
		}

		bool ToPlace(const ViewportView &view, const ImVec2 &screen, std::pair<double, double> &place)
		{
			Point3 hit;
			if (!view.RayToGround(screen, hit) || std::hypot(hit.x, hit.z) > MAX_REACH)
				return false;
			GetFrame().ToGeo({ hit.x, hit.z }, place.first, place.second);
			return true;
		}

		float Distance(const ImVec2 &a, const ImVec2 &b)
		{
			return std::hypot(a.x - b.x, a.y - b.y);
		}

		/** @brief Finds the corner under the cursor, or the side a click would put a new one on. */
		void FindCorner(const ViewportView &view, const ImVec2 &mouse)
		{
			State &s = S();
			const float reach = GRAB_RADIUS * ImGui::GetStyle().FontScaleDpi;
			s.corner.reset();
			s.insert.reset();
			float nearest = reach;
			for (size_t i = 0; i < s.ring.size(); ++i)
			{
				if (ImVec2 at; ToScreen(view, s.ring[i], at) && Distance(at, mouse) <= nearest)
				{
					nearest = Distance(at, mouse);
					s.corner = i;
				}
			}
			if (s.corner || s.mode != Mode::Reshape)
				return;
			for (size_t i = 0; i < s.ring.size(); ++i)
			{
				const std::vector<Point3> side = MakeGroundLine({ s.ring[i], s.ring[(i + 1) % s.ring.size()] }, false);
				for (size_t p = 0; p + 1 < side.size(); ++p)
				{
					ImVec2 a, b;
					if (!ProjectPiece(view, side[p], side[p + 1], a, b))
						continue;
					const float dx = b.x - a.x, dy = b.y - a.y, length = std::max(dx * dx + dy * dy, 1e-6f);
					const float t = std::clamp(((mouse.x - a.x) * dx + (mouse.y - a.y) * dy) / length, 0.0f, 1.0f);
					const float distance = Distance(ImVec2(a.x + dx * t, a.y + dy * t), mouse);
					// Halfway along on screen isn't halfway along on the ground: take the ground at that point of the image
					std::pair<double, double> place;
					if (distance > nearest || !ToPlace(view, ImVec2(a.x + dx * t, a.y + dy * t), place))
						continue;
					nearest = distance;
					s.insert = place;
					s.insertAt = i + 1;
				}
			}
		}

		void Stop()
		{
			State &s = S();
			s.mode = Mode::None;
			s.ring.clear();
			s.corner.reset();
			s.insert.reset();
			s.dragging = false;
			s.problem.clear();
		}

		/** @brief Closes the outline being drawn. It stays, with the reason shown, when it can't be used. */
		void FinishDrawing()
		{
			State &s = S();
			s.problem = CheckRing(s.ring);
			if (!s.problem.empty())
				return;
			TerrainRing ring = s.ring;
			Stop();
			AddArea(std::move(ring));
		}

		/** @brief Ends a drag: the outline is the area's from now on, or springs back when it can't be used. */
		void FinishDrag()
		{
			State &s = S();
			s.dragging = false;
			if (s.ring == s.ringBefore)
				return;
			s.problem = CheckRing(s.ring);
			if (!s.problem.empty() || !SetAreaRing(s.areaId, s.ring))
				s.ring = s.ringBefore;
		}

		void UpdateReadout(const ViewportView &view, const bool hovered)
		{
			State &s = S();
			s.readout.reset();
			if (!hovered || !view.valid || !SceneTerrain::IsLoaded() || ImGui::GetFrameCount() - s.readoutFrame > 1)
				return;
			Point3 origin, direction;
			view.ScreenRay(ImGui::GetIO().MousePos, origin, direction);
			const double from[3] = { origin.x, origin.y, origin.z }, along[3] = { direction.x, direction.y, direction.z };
			XPlane::TerrainHit hit;
			if (!SceneTerrain::GetSurface().Pick(from, along, view.farPlane * 4.0, hit) || hit.part >= SceneTerrain::GetParts().size())
				return;
			const XPlane::TerrainMeshPart &part = SceneTerrain::GetParts()[hit.part];
			Readout &readout = s.readout.emplace();
			GetFrame().ToGeo({ hit.x, hit.z }, readout.latitude, readout.longitude);
			readout.elevation = hit.y + SceneTerrain::GetDatumElevation() + XPlane::GetTerrainCurvatureDrop(hit.x, hit.z);
			const double up = std::clamp(static_cast<double>(hit.facetNormal[1]), 1e-6, 1.0);
			readout.slope = std::sqrt(1.0 - up * up) / up;
			readout.water = part.water;
			if (part.water)
				readout.depth = TerrainOverlayView::GetWaterDepth(part, hit.triangle, hit.x, hit.z);
			else
				readout.landClass = part.definition;
			const std::vector<SceneTerrain::TileInfo> tiles = SceneTerrain::GetTiles();
			if (const size_t tile = SceneTerrain::GetPartTile(hit.part); tile < tiles.size())
			{
				readout.tile = TileName(tiles[tile].latitude, tiles[tile].longitude);
				readout.pack = ShortPackName(PackName(tiles[tile].file));
			}
		}
	}

	// -------------------------------------------------------

	void Tick(EditorContext *context)
	{
		State &s = S();
		ProjectDocument *document = EditorProjects::GetDocument();
		if (!document)
		{
			Stop();
			TerrainOverlayView::Update(s.view, nullptr);
			return;
		}
		const std::vector<TerrainEditArea> &areas = document->GetProject().terrainAreas;
		// A project that had no place yet gets one from its first area
		if (!areas.empty())
			EditorProjects::CenterScene(context);
		GiveEdits(*document, GetFrame());
		LoadOwnTerrain(*document);
		CheckTiles(*document);

		// What was selected may be gone (undo, another project)
		if (s.mode == Mode::Reshape && !FindArea(s.areaId))
			Stop();
		if (!FindArea(s.areaId))
			s.areaId = areas.empty() ? std::string() : areas.front().id;
		if (const TerrainEditArea *area = FindArea(s.areaId); !area || !area->FindLayer(s.layerId))
			s.layerId = area && !area->layers.empty() ? area->layers.back().id : std::string();
		if (s.mode == Mode::Reshape && !s.dragging)
		{
			s.ring = FindArea(s.areaId)->ring;
		}
		if (!s.frameArea.empty() && (SceneTerrain::IsLoaded() || !SceneTerrain::IsEnabled()))
			FrameArea(std::exchange(s.frameArea, {}));
		TerrainOverlayView::Update(s.view, GetSelectedLayer());
	}

	void OnProjectLoading()
	{
		const ProjectDocument *document = EditorProjects::GetDocument();
		if (!document)
			return;
		// The place of its airport, which is about to be loaded with the terrain
		double latitude = 0.0, longitude = 0.0;
		const SceneryProject &project = document->GetProject();
		if (project.airports.empty() || !project.airports.front().airport.GetDatum(latitude, longitude))
			return;
		GiveEdits(*document, XPlane::GeoProjection(latitude, longitude));
	}

	void OnProjectUnloaded()
	{
		State &s = S();
		Stop();
		s.given = false;
		s.changes.clear();
		s.shownTiles.clear();
		s.tilesRevision = ~0ull;
		s.outlinesRevision = ~0ull;
		s.failedLibrary = 0;
		SceneTerrain::SetEdits({});
	}

	void Init()
	{
		const PlatformContext *platform = Application::Get().GetPlatformContext();
		if (!platform)
			return;
		const std::vector<std::string> &args = platform->GetCommandLineArgs();
		for (size_t i = 0; i + 1 < args.size(); ++i)
		{
			if (args[i] != "--terrain-overlay")
				continue;
			View &view = S().view;
			view.outlines = false;
			view.overlay.inCaptures = true;
			const std::pair<std::string_view, bool *> names[] = { { "outlines", &view.outlines }, { "contours", &view.overlay.contours }, { "wireframe", &view.overlay.wireframe },
				{ "elevation", &view.overlay.elevation }, { "slope", &view.overlay.slope }, { "water", &view.overlay.waterDepth }, { "changes", &view.overlay.changes },
				{ "classes", &view.overlay.landClasses }, { "before", &view.original } };
			const std::string &text = args[++i];
			for (size_t begin = 0; begin <= text.size();)
			{
				const size_t end = std::min(text.find(',', begin), text.size());
				const std::string_view name = std::string_view(text).substr(begin, end - begin);
				const auto it = std::ranges::find(names, name, [](const auto &entry) { return entry.first; });
				if (it != std::end(names))
					*it->second = true;
				else if (!name.empty())
					EDITOR_WARN_TAG(LOG_TAG, "--terrain-overlay: there is no overlay named '{}'", name);
				begin = end + 1;
			}
		}
	}

	void Shutdown()
	{
		TerrainOverlayView::Shutdown();
		S() = State();
	}

	View &GetView()
	{
		return S().view;
	}

	const std::vector<TerrainEditArea> &GetAreas()
	{
		const ProjectDocument *document = EditorProjects::GetDocument();
		return document ? document->GetProject().terrainAreas : NO_AREAS;
	}

	const TerrainEditArea *GetSelectedArea()
	{
		return FindArea(S().areaId);
	}

	const TerrainLayer *GetSelectedLayer()
	{
		return FindLayer(S().areaId, S().layerId);
	}

	void SelectArea(const std::string &areaId)
	{
		State &s = S();
		const TerrainEditArea *area = FindArea(areaId);
		if (!area || areaId == s.areaId)
			return;
		if (s.mode == Mode::Reshape)
			Stop();
		s.areaId = areaId;
		s.layerId = area->layers.empty() ? std::string() : area->layers.back().id;
	}

	void SelectLayer(const std::string &areaId, const std::string &layerId)
	{
		SelectArea(areaId);
		if (FindLayer(areaId, layerId))
			S().layerId = layerId;
	}

	// Edits ----------------------------------------------------------

	namespace
	{
		bool FailToAdd(const std::string &problem, std::string *error)
		{
			EDITOR_WARN_TAG(LOG_TAG, "No edit area added: {}", problem);
			if (error)
				*error = problem;
			return false;
		}

		bool IsPlace(const double latitude, const double longitude)
		{
			return std::abs(latitude) < 89.0 && std::abs(longitude) <= 180.0;		// Not so for one that isn't a number either
		}
	}

	bool AddArea(TerrainRing ring, std::string name, std::string *error)
	{
		if (const std::string problem = CheckRing(ring); !problem.empty())
			return FailToAdd(problem, error);
		auto area = std::make_shared<TerrainEditArea>();
		area->id = MakeUuid();
		// TRANSLATORS: The name a new terrain edit area gets
		area->name = !name.empty() ? std::move(name) : MakeName(GetAreas(), [](const size_t number) { return TrF("Area {}", number); });
		area->ring = std::move(ring);
		area->layers.push_back(MakeLayer(*area));
		const bool added = Run("Add terrain area '" + area->name + "'", SizeOf(*area), [area](ProjectDocument &document)
		{
			if (document.GetProject().FindTerrainArea(area->id))
				return false;
			document.GetProject().terrainAreas.push_back(*area);
			document.Mark(Section::Terrain);
			return true;
		}, [id = area->id](ProjectDocument &document)
		{
			if (std::erase_if(document.GetProject().terrainAreas, [&id](const TerrainEditArea &entry) { return entry.id == id; }) == 0)
				return false;
			document.Mark(Section::Terrain);
			return true;
		});
		if (added)
			SelectLayer(area->id, area->layers.front().id);
		return added;
	}

	bool AddSquareArea(const double latitude, const double longitude, const double feet, std::string *error)
	{
		if (!IsPlace(latitude, longitude))
			return FailToAdd(Tr("The latitude or longitude is out of range"), error);
		const XPlane::GeoProjection place(latitude, longitude);
		const double half = feet * METERS_PER_FOOT * 0.5;
		TerrainRing ring;
		for (const auto &[x, z] : { std::pair(-half, half), std::pair(half, half), std::pair(half, -half), std::pair(-half, -half) })
		{
			std::pair<double, double> &corner = ring.emplace_back();
			place.ToGeo({ x, z }, corner.first, corner.second);
		}
		if (!AddArea(std::move(ring), {}, error))
			return false;
		S().frameArea = S().areaId;
		return true;
	}

	bool AddTileArea(const double latitude, const double longitude, std::string *error)
	{
		if (!IsPlace(latitude, longitude))
			return FailToAdd(Tr("The latitude or longitude is out of range"), error);
		const double south = std::floor(latitude), west = longitude == 180.0 ? -180.0 : std::floor(longitude);
		// TRANSLATORS: The name of a terrain edit area that is a whole tile: {} is the tile, "+42-072"
		return AddArea({ { south, west }, { south, west + 1.0 }, { south + 1.0, west + 1.0 }, { south + 1.0, west } },
			TrF("Tile {}", TileName(static_cast<int>(south), static_cast<int>(west))), error);
	}

	bool RemoveArea(const std::string &areaId)
	{
		const TerrainEditArea *found = FindArea(areaId);
		if (!found)
			return false;
		const auto area = std::make_shared<const TerrainEditArea>(*found);
		const size_t index = static_cast<size_t>(found - GetAreas().data());
		return Run("Remove terrain area '" + area->name + "'", SizeOf(*area), [areaId](ProjectDocument &document)
		{
			if (std::erase_if(document.GetProject().terrainAreas, [&areaId](const TerrainEditArea &entry) { return entry.id == areaId; }) == 0)
				return false;
			document.Mark(Section::Terrain);
			return true;
		}, [area, index](ProjectDocument &document)
		{
			if (document.GetProject().FindTerrainArea(area->id))
				return false;
			std::vector<TerrainEditArea> &areas = document.GetProject().terrainAreas;
			areas.insert(areas.begin() + static_cast<std::ptrdiff_t>(std::min(index, areas.size())), *area);
			document.Mark(Section::Terrain);
			return true;
		});
	}

	bool RenameArea(const std::string &areaId, const std::string &name)
	{
		const TerrainEditArea *area = FindArea(areaId);
		if (!area || name.empty() || area->name == name)
			return false;
		const auto set = [&areaId](std::string value)
		{
			return OnArea(areaId, [value = std::move(value)](TerrainEditArea &changed) { changed.name = value; return true; });
		};
		return Run("Rename terrain area '" + area->name + "' to '" + name + "'", 0, set(name), set(area->name));
	}

	bool SetAreaRing(const std::string &areaId, TerrainRing ring)
	{
		const TerrainEditArea *area = FindArea(areaId);
		if (!area || area->ring == ring)
			return false;
		if (const std::string problem = CheckRing(ring); !problem.empty())
		{
			EDITOR_WARN_TAG(LOG_TAG, "{} keeps its outline: {}", area->name, problem);
			return false;
		}
		// A tile it reaches then is noted once it is loaded (CheckTiles), and forgotten again with the outline
		const auto set = [&areaId, tiles = area->tiles](TerrainRing value)
		{
			return OnArea(areaId, [tiles, value = std::move(value)](TerrainEditArea &changed)
			{
				changed.ring = value;
				changed.tiles = tiles;
				return true;
			});
		};
		const TerrainRing before = area->ring;
		return Run("Reshape terrain area '" + area->name + "'", (before.size() + ring.size()) * sizeof(before[0]), set(std::move(ring)), set(before));
	}

	bool AcceptTiles(const std::string &areaId)
	{
		const TerrainEditArea *area = FindArea(areaId);
		if (!area || GetTileChanges(areaId).empty())
			return false;
		// A tile no pack has at the moment keeps its record: the edits may still find it again
		std::vector<TerrainTileRecord> tiles = ReadTiles(*area);
		for (const TerrainTileRecord &was : area->tiles)
		{
			if (std::ranges::none_of(tiles, [&was](const TerrainTileRecord &is) { return is.latitude == was.latitude && is.longitude == was.longitude; }))
				tiles.push_back(was);
		}
		const auto set = [&areaId](std::vector<TerrainTileRecord> value)
		{
			return OnArea(areaId, [value = std::move(value)](TerrainEditArea &changed) { changed.tiles = value; return true; });
		};
		const std::vector<TerrainTileRecord> before = area->tiles;
		return tiles != before && Run("Accept the terrain under '" + area->name + "'", 0, set(std::move(tiles)), set(before));
	}

	bool AddLayer(const std::string &areaId)
	{
		const TerrainEditArea *area = FindArea(areaId);
		if (!area)
			return false;
		const TerrainLayer layer = MakeLayer(*area);
		const auto below = std::ranges::find(area->layers, areaId == S().areaId ? S().layerId : std::string(), &TerrainLayer::id);
		const size_t index = below == area->layers.end() ? area->layers.size() : static_cast<size_t>(below - area->layers.begin()) + 1;
		if (!Run("Add terrain layer '" + layer.name + "'", 0, OnArea(areaId, [layer, index](TerrainEditArea &changed)
			{
				if (changed.FindLayer(layer.id))
					return false;
				changed.layers.insert(changed.layers.begin() + static_cast<std::ptrdiff_t>(std::min(index, changed.layers.size())), layer);
				return true;
			}), OnArea(areaId, [id = layer.id](TerrainEditArea &changed)
			{
				return std::erase_if(changed.layers, [&id](const TerrainLayer &entry) { return entry.id == id; }) > 0;
			})))
			return false;
		SelectLayer(areaId, layer.id);
		return true;
	}

	bool RemoveLayer(const std::string &areaId, const std::string &layerId)
	{
		const TerrainLayer *found = FindLayer(areaId, layerId);
		if (!found || found->locked)
			return false;
		const auto layer = std::make_shared<const TerrainLayer>(*found);
		const size_t index = static_cast<size_t>(found - FindArea(areaId)->layers.data());
		return Run("Remove terrain layer '" + layer->name + "'", SizeOf(layer->heights), OnArea(areaId, [layerId](TerrainEditArea &changed)
		{
			return std::erase_if(changed.layers, [&layerId](const TerrainLayer &entry) { return entry.id == layerId; }) > 0;
		}), OnArea(areaId, [layer, index](TerrainEditArea &changed)
		{
			if (changed.FindLayer(layer->id))
				return false;
			changed.layers.insert(changed.layers.begin() + static_cast<std::ptrdiff_t>(std::min(index, changed.layers.size())), *layer);
			return true;
		}));
	}

	bool RenameLayer(const std::string &areaId, const std::string &layerId, const std::string &name)
	{
		const TerrainLayer *layer = FindLayer(areaId, layerId);
		if (!layer || name.empty() || layer->name == name)
			return false;
		const auto set = [&](std::string value)
		{
			return OnLayer(areaId, layerId, [value = std::move(value)](TerrainLayer &changed) { changed.name = value; });
		};
		return Run("Rename terrain layer '" + layer->name + "' to '" + name + "'", 0, set(name), set(layer->name));
	}

	bool SetLayerHidden(const std::string &areaId, const std::string &layerId, const bool hidden)
	{
		const TerrainLayer *layer = FindLayer(areaId, layerId);
		if (!layer || layer->hidden == hidden)
			return false;
		const auto set = [&](const bool value)
		{
			return OnLayer(areaId, layerId, [value](TerrainLayer &changed) { changed.hidden = value; });
		};
		return Run((hidden ? "Hide terrain layer '" : "Show terrain layer '") + layer->name + "'", 0, set(hidden), set(!hidden));
	}

	bool SetLayerLocked(const std::string &areaId, const std::string &layerId, const bool locked)
	{
		const TerrainLayer *layer = FindLayer(areaId, layerId);
		if (!layer || layer->locked == locked)
			return false;
		const auto set = [&](const bool value)
		{
			return OnLayer(areaId, layerId, [value](TerrainLayer &changed) { changed.locked = value; });
		};
		return Run((locked ? "Lock terrain layer '" : "Unlock terrain layer '") + layer->name + "'", 0, set(locked), set(!locked));
	}

	bool MoveLayer(const std::string &areaId, const std::string &layerId, const size_t to)
	{
		const TerrainLayer *layer = FindLayer(areaId, layerId);
		if (!layer)
			return false;
		const std::vector<TerrainLayer> &layers = FindArea(areaId)->layers;
		const size_t from = static_cast<size_t>(layer - layers.data());
		if (to >= layers.size() || to == from)
			return false;
		const auto move = [&](const size_t place)
		{
			return OnArea(areaId, [layerId, place](TerrainEditArea &changed)
			{
				const auto moved = std::ranges::find(changed.layers, layerId, &TerrainLayer::id);
				if (moved == changed.layers.end() || place >= changed.layers.size())
					return false;
				const auto target = changed.layers.begin() + static_cast<std::ptrdiff_t>(place);
				if (moved < target)
					std::rotate(moved, moved + 1, target + 1);
				else
					std::rotate(target, moved, moved + 1);
				return true;
			});
		};
		return Run("Move terrain layer '" + layer->name + "' " + (to > from ? "up" : "down"), 0, move(to), move(from));
	}

	bool FillLayer(const std::string &areaId, const std::string &layerId, const XPlane::TerrainFill &fill, std::string *error)
	{
		const auto fail = [error](std::string why)
		{
			if (error)
				*error = std::move(why);
			return false;
		};
		const TerrainEditArea *area = FindArea(areaId);
		const TerrainLayer *layer = FindLayer(areaId, layerId);
		if (!layer)
			return fail(Tr("Choose a layer"));
		if (layer->locked)
			return fail(Tr("The layer is locked"));
		if (layer->hidden)
			return fail(Tr("The layer is hidden"));
		const auto before = std::make_shared<const XPlane::TerrainHeights>(layer->heights);
		const auto after = std::make_shared<XPlane::TerrainHeights>(layer->heights);
		switch (XPlane::FillTerrainHeights(*after, area->ring, fill))
		{
			using Result = XPlane::TerrainFillResult;
			case Result::Done:			break;
			case Result::TooFewCorners:	return fail(Tr("The outline needs three corners"));
			case Result::OffGlobe:		return fail(Tr("The outline isn't on the globe"));
			case Result::OutOfRange:	return fail(Tr("The height or the blend is out of range"));
			case Result::TooLarge:		return fail(Tr("The area is too large to be filled at once: a whole tile is the most"));
		}
		if (*after == *before)
			return fail(Tr("That changes nothing"));
		char label[160];
		const double feet = fill.meters / METERS_PER_FOOT;
		if (fill.mode == XPlane::TerrainFill::Mode::Level)
			std::snprintf(label, sizeof(label), "Level '%s' at %.1f ft MSL", area->name.c_str(), feet);
		else
			std::snprintf(label, sizeof(label), "%s '%s' by %.1f ft", feet < 0.0 ? "Lower" : "Raise", area->name.c_str(), std::abs(feet));
		// The first edit is made on the tile there is now: noting that is part of the step
		const auto set = [&](std::shared_ptr<const XPlane::TerrainHeights> heights, std::vector<TerrainTileRecord> tiles) -> Action
		{
			return [areaId, setHeights = SetHeights(areaId, layerId, std::move(heights)), tiles = std::move(tiles)](ProjectDocument &document)
			{
				if (!setHeights(document))
					return false;
				if (TerrainEditArea *changed = document.GetProject().FindTerrainArea(areaId); changed->tiles != tiles)
				{
					changed->tiles = tiles;
					document.Mark(Section::Terrain);
				}
				return true;
			};
		};
		return Run(label, SizeOf(*before) + SizeOf(*after), set(after, HasEdits(*area) ? area->tiles : ReadTiles(*area)), set(before, area->tiles));
	}

	bool ClearLayer(const std::string &areaId, const std::string &layerId)
	{
		const TerrainLayer *layer = FindLayer(areaId, layerId);
		if (!layer || layer->locked || layer->heights.empty())
			return false;
		const auto before = std::make_shared<const XPlane::TerrainHeights>(layer->heights);
		return Run("Clear terrain layer '" + layer->name + "'", SizeOf(*before), SetHeights(areaId, layerId, std::make_shared<const XPlane::TerrainHeights>()),
			SetHeights(areaId, layerId, before));
	}

	// The scene ------------------------------------------------------

	std::shared_ptr<const XPlane::TerrainHeightStack> GetShownHeights()
	{
		auto stack = std::make_shared<XPlane::TerrainHeightStack>();
		for (const TerrainEditArea &area : GetAreas())
		{
			for (const TerrainLayer &layer : area.layers)
			{
				if (!layer.hidden && layer.kind == TerrainLayerKind::Heights)
					stack->Add(layer.heights);
			}
		}
		return stack;
	}

	bool IsShown(const TerrainEditArea &area)
	{
		if (!SceneTerrain::IsLoaded() || !IsInReach(area.ring, GetFrame()))
			return false;
		const std::vector<SceneTerrain::TileInfo> shown = SceneTerrain::GetTiles();
		return std::ranges::any_of(GetRingTiles(area.ring), [&shown](const std::pair<int, int> &tile)
		{
			return std::ranges::any_of(shown, [&tile](const SceneTerrain::TileInfo &info) { return info.latitude == tile.first && info.longitude == tile.second; });
		});
	}

	const std::vector<TileChange> &GetTileChanges(const std::string &areaId)
	{
		static const std::vector<TileChange> NONE;
		const auto it = S().changes.find(areaId);
		return it != S().changes.end() ? it->second : NONE;
	}

	std::vector<std::string> GetTileNames(const TerrainEditArea &area)
	{
		std::vector<std::string> names;
		const auto shown = S().shownTiles.find(area.id);
		for (const TerrainTileRecord &tile : shown != S().shownTiles.end() ? shown->second : area.tiles)
			names.push_back(TileName(tile.latitude, tile.longitude) + " (" + ShortPackName(tile.pack) + ")");
		return names;
	}

	void Reload()
	{
		State &s = S();
		s.known.clear();
		s.failedLibrary = 0;
		s.tilesGeneration = ~0ull;
		SceneTerrain::Reload();
	}

	const std::optional<Readout> &GetReadout()
	{
		return S().readout;
	}

	void RequestReadout()
	{
		S().readoutFrame = ImGui::GetFrameCount();
	}

	bool GetViewCenter(double &latitude, double &longitude)
	{
		const ViewportView &view = S().lastView;
		std::pair<double, double> place;
		if (!view.valid || !ToPlace(view, ImVec2(view.imageMin.x + view.imageSize.x * 0.5f, view.imageMin.y + view.imageSize.y * 0.5f), place))
			return false;
		latitude = place.first;
		longitude = place.second;
		return true;
	}

	namespace
	{
		bool GetRingBox(const TerrainRing &ring, ViewFraming::Box &box)
		{
			std::vector<XPlane::Point2> points;
			for (const auto &[latitude, longitude] : ring)
				points.push_back(GetFrame().ToLocal(latitude, longitude));
			return SelectionBounds::AddGroundPoints(points, box);
		}
	}

	void FrameArea(const std::string &areaId)
	{
		const TerrainEditArea *area = FindArea(areaId);
		ViewFraming::Box box;
		if (area && EditorCamera::Get() && GetRingBox(area->ring, box))
			EditorCamera::Frame(box);
	}

	bool GetFrameBox(ViewFraming::Box &box)
	{
		const State &s = S();
		return s.mode != Mode::None && !s.ring.empty() && GetRingBox(s.ring, box);
	}

	// The viewport ---------------------------------------------------

	Mode GetMode()
	{
		return S().mode;
	}

	bool CanDraw()
	{
		return EditorProjects::GetDocument() && (XPlane::SceneAirports::IsLoaded() || EditorProjects::HasPlace());
	}

	void StartDrawing()
	{
		Stop();
		if (CanDraw())
			S().mode = Mode::Draw;
	}

	void StartReshaping()
	{
		Stop();
		if (const TerrainEditArea *area = GetSelectedArea())
		{
			S().mode = Mode::Reshape;
			S().ring = area->ring;
		}
	}

	bool IsDragging()
	{
		return S().dragging;
	}

	bool HandleViewport(EditorContext *context, const ViewportView &view, const bool imageHovered)
	{
		(void)context;
		State &s = S();
		s.lastView = view;
		const ImGuiIO &io = ImGui::GetIO();
		if (s.holding && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			s.holding = false;
			if (s.dragging)
				FinishDrag();
		}
		if (s.mode == Mode::None)
			return s.holding;
		if (!EditorProjects::GetDocument())
		{
			Stop();
			return s.holding;
		}

		if (s.dragging && s.corner && *s.corner < s.ring.size())
		{
			s.dragMoved |= Distance(io.MousePos, s.pressedAt) >= DRAG_THRESHOLD * ImGui::GetStyle().FontScaleDpi;
			std::pair<double, double> place;
			if (s.dragMoved && ToPlace(view, ImVec2(io.MousePos.x + s.grab.x, io.MousePos.y + s.grab.y), place))
			{
				s.ring[*s.corner] = place;
				s.problem = CheckRing(s.ring);
			}
			return true;
		}
		if (s.holding)
			return true;
		// Alt + left orbits, and the right / middle buttons, the wheel and the keys stay the camera's
		if (!imageHovered || !view.valid || io.KeyAlt || ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle))
			return false;
		FindCorner(view, io.MousePos);
		if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			return false;
		s.holding = true;
		s.problem.clear();

		if (s.mode == Mode::Draw)
		{
			// The first corner closes the outline, and so does a double click, whose second one adds nothing
			if (s.ring.size() >= 3 && ((s.corner && *s.corner == 0) || ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)))
				FinishDrawing();
			else if (std::pair<double, double> place; !s.corner && ToPlace(view, io.MousePos, place))
				s.ring.push_back(place);
			return true;
		}
		s.ringBefore = s.ring;
		if (!s.corner && s.insert)
		{
			s.ring.insert(s.ring.begin() + static_cast<std::ptrdiff_t>(s.insertAt), *s.insert);
			s.corner = s.insertAt;
		}
		s.dragging = s.corner.has_value();
		s.dragMoved = false;
		s.pressedAt = io.MousePos;
		s.grab = ImVec2(0.0f, 0.0f);
		if (ImVec2 at; s.corner && ToScreen(view, s.ring[*s.corner], at))
			s.grab = ImVec2(at.x - io.MousePos.x, at.y - io.MousePos.y);
		return true;
	}

	void DrawViewport(const ViewportView &view, const bool imageHovered)
	{
		State &s = S();
		if (!view.valid)
			return;
		if (s.view.overlay.IsAny())
			RequestReadout();
		UpdateReadout(view, imageHovered);
		ImDrawList *draw = ImGui::GetWindowDrawList();
		const float dpi = ImGui::GetStyle().FontScaleDpi;
		const ImVec4 selected = EditorTheme::Palette::AccentHovered, other = { 0.95f, 0.95f, 0.95f, 0.85f }, wrong = EditorTheme::Palette::Error;
		draw->PushClipRect(view.imageMin, ImVec2(view.imageMin.x + view.imageSize.x, view.imageMin.y + view.imageSize.y), true);

		if (s.view.outlines || s.mode != Mode::None)
		{
			for (const Outline &outline : GetOutlines())
			{
				const bool isSelected = outline.id == s.areaId;
				if (isSelected && s.mode == Mode::Reshape)
					continue;	// Below, as it is being reshaped
				DrawLine(draw, view, outline.points, isSelected ? selected : other, isSelected ? 2.5f : 1.5f);
				if (ImVec2 at; view.WorldToScreen(outline.label, at) && view.Contains(at))
					DrawPlate(draw, ImVec2(at.x, at.y - ImGui::GetTextLineHeight() - 12.0f * dpi), outline.name, isSelected ? selected : other);
			}
		}

		if (s.mode != Mode::None)
		{
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			TerrainRing ring = s.ring;
			// The side the next click would add follows the cursor
			if (std::pair<double, double> place; s.mode == Mode::Draw && imageHovered && !ring.empty() && ToPlace(view, mouse, place))
				ring.push_back(place);
			const ImVec4 color = s.problem.empty() ? selected : wrong;
			DrawLine(draw, view, MakeGroundLine(ring, s.mode == Mode::Reshape), color, 2.5f);
			for (size_t i = 0; i < s.ring.size(); ++i)
			{
				ImVec2 at;
				if (!ToScreen(view, s.ring[i], at))
					continue;
				const bool hot = s.corner && *s.corner == i && (imageHovered || s.dragging);
				const float radius = (hot ? CORNER_RADIUS + 2.0f : CORNER_RADIUS) * dpi;
				draw->AddCircleFilled(at, radius + 1.5f * dpi, EditorTheme::ToU32({ 0.05f, 0.05f, 0.05f, 0.85f }));
				draw->AddCircleFilled(at, radius, EditorTheme::ToU32(hot ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f) : color));
			}
			if (ImVec2 at; s.insert && imageHovered && !s.dragging && ToScreen(view, *s.insert, at))
				draw->AddCircle(at, CORNER_RADIUS * dpi, IM_COL32_WHITE, 0, 2.0f * dpi);
			if (!s.problem.empty())
				DrawPlate(draw, ImVec2(mouse.x, mouse.y + 18.0f * dpi), s.problem, wrong);
		}
		draw->PopClipRect();
	}

	bool HandleShortcuts()
	{
		State &s = S();
		if (s.mode != Mode::Draw || s.dragging)
			return false;
		if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
		{
			FinishDrawing();
			return true;
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Backspace))
		{
			if (!s.ring.empty())
				s.ring.pop_back();
			s.corner.reset();
			s.problem.clear();
			return true;
		}
		return false;
	}

	bool DeleteCorner()
	{
		State &s = S();
		if (s.mode == Mode::None || s.dragging || !s.corner || *s.corner >= s.ring.size())
			return false;
		TerrainRing ring = s.ring;
		ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(*s.corner));
		if (s.mode == Mode::Draw)
			s.ring = std::move(ring);
		else
		{
			s.problem = CheckRing(ring);
			if (!s.problem.empty() || !SetAreaRing(s.areaId, std::move(ring)))
				return false;
		}
		s.corner.reset();
		return true;
	}

	void OnRightClick()
	{
		State &s = S();
		if (s.mode == Mode::Draw && s.ring.size() >= 3)
			FinishDrawing();
		else
			Cancel();
	}

	void Cancel()
	{
		State &s = S();
		if (s.dragging)
		{
			s.ring = s.ringBefore;
			s.dragging = false;
			s.problem.clear();
			return;
		}
		Stop();
	}

	std::string GetHint()
	{
		const State &s = S();
		if (s.mode == Mode::Draw)
		{
			// TRANSLATORS: The viewport's help line while a terrain edit area is drawn
			return s.ring.size() < 3 ? Tr("Edit area: click the ground for each corner  |  Backspace: take the last one back  |  Esc: cancel") :
				Tr("Edit area: click the ground for the next corner  |  Enter, right-click or the first corner: finish  |  Backspace: take the last one back  |  Esc: cancel");
		}
		if (s.mode == Mode::Reshape)
		{
			// TRANSLATORS: The viewport's help line while a terrain edit area's outline is changed
			return Tr("Edit area: drag a corner, or a side to add one  |  Del: remove the corner under the cursor  |  Esc or right-click: done");
		}
		return {};
	}
}

// -------------------------------------------------------
