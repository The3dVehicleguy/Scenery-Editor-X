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
 * terrain_selftest.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include "terrain_selftest.h"
#include "edit_changes.h"
#include "editor_history.h"
#include "editor_project.h"
#include "editor_scene.h"
#include "editor_selection.h"
#include "editor_terrain.h"
#include "editor_tools.h"
#include "editor_xplane.h"
#include "project_dialogs.h"
#include "terrain_overlay_view.h"
#include "viewport_view.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <system_error>
#include <vector>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/project/project_document.h>
#include <SceneryEditorX/renderer/gpu_scene.h>
#include <SceneryEditorX/renderer/renderer.h>
#include <SceneryEditorX/renderer/ui/ui_impl.h>
#include <SceneryEditorX/scene/components/component_sets.h>
#include <SceneryEditorX/scene/entity.h>
#include <SceneryEditorX/scene/scene.h>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_base_mesh.h>
#include <SceneryEditorX/xplane/xp_library_manager.h>
#include <SceneryEditorX/xplane/xp_terrain_scene.h>

// -------------------------------------------------------

namespace SceneryEditorX::TerrainSelfTest
{
	namespace fs = std::filesystem;
	using namespace ProjectFile;
	using XPlane::SceneTerrain;
	using XPlane::TerrainFill;

	namespace
	{
		constexpr const char *LOG_TAG = "SelfTest";
		constexpr const char *OBJECT = "lib/airport/Common_Elements/vehicles/Small_Fuel_Truck.obj";
		constexpr double METERS_PER_FOOT = 0.3048;
		constexpr double AREA_FEET = 3000.0;
		constexpr double WIDE_FEET = 6.0 * 5280.0;	// Past an airport and the mile around it
		constexpr int SETTLE_FRAMES = 120;
		constexpr int LOAD_FRAMES = 6000;			// For a tile to load, or to be written

		/** @brief Something to do, called every frame until it returns true. */
		struct Stage
		{
			std::string what;
			std::function<bool(const ViewportView &view)> run;
			int frames = 5;							// Given up after so many
		};

		/** @brief The y of every vertex of the terrain shown. */
		using Ground = std::vector<std::vector<float>>;

		struct State
		{
			bool enabled = false;
			bool done = false;
			std::vector<Stage> stages;
			size_t stage = 0;
			int frames = 0;
			int passed = 0;
			int failed = 0;

			double latitude = 0.0;					// The project's place
			double longitude = 0.0;
			std::string area, layer, second;
			std::string object;						// The project object that stands on the ground
			Vec3 objectPlace = Vec3(0.0f);			// ... and where in the scene
			uint64_t dropped = 0;					// The one placed in the scene, as from the library
			std::vector<TerrainEditArea> areasBefore;	// Of the project, and before the step tested
			std::vector<TerrainEditArea> areasThen;
			Ground original, raised, leveled;
			std::map<std::pair<int, uint32_t>, double> standing;	// The airport's signs, lights ... and how high they are over the ground
			uint64_t history = 0;
			uint64_t selection = 0;
			uint64_t generation = 0;
			int steps = 0;							// Undo steps made
			int atSea = 0;							// ... of them for an area at sea
			ImVec2 from, to, hold;					// "hold": where the mouse holds a corner, from its middle
			fs::path folder;
		};

		State &S()
		{
			static State state;
			return state;
		}

		void Check(const bool ok, const std::string &what)
		{
			State &s = S();
			++(ok ? s.passed : s.failed);
			if (ok)
				EDITOR_INFO_TAG(LOG_TAG, "PASS terrain: {}", what);
			else
				EDITOR_ERROR_TAG(LOG_TAG, "FAIL terrain: {}", what);
		}

		const XPlane::GeoProjection &GetFrame()
		{
			return XPlane::SceneAirports::IsLoaded() ? XPlane::SceneAirports::GetProjection() : EditorProjects::GetProjection();
		}

		std::vector<TerrainEditArea> &Areas()
		{
			return EditorProjects::GetDocument()->GetProject().terrainAreas;
		}

		Ground GetGround()
		{
			Ground ground;
			for (const XPlane::TerrainMeshPart &part : SceneTerrain::GetParts())
			{
				std::vector<float> &heights = ground.emplace_back();
				heights.reserve(part.vertices.size());
				for (const XPlane::TerrainVertex &vertex : part.vertices)
					heights.push_back(vertex.y);
			}
			return ground;
		}

		/** @brief How high the airport's things that stand on the ground are over it, by kind and row. */
		std::map<std::pair<int, uint32_t>, double> GetStanding()
		{
			using Kind = XPlane::AirportElementKind;
			std::map<std::pair<int, uint32_t>, double> standing;
			Scene *scene = Scene::GetActive();
			if (!scene)
				return standing;
			for (const Kind kind : { Kind::Windsock, Kind::Sign, Kind::LightFixture, Kind::Startup, Kind::Beacon })
			{
				for (uint32_t index = 0; index < 64; ++index)
				{
					const uint64_t id = XPlane::SceneAirports::FindEntity(kind, index);
					const Entity entity = id ? Scene::TryGetEntityWithUUID(UUID(id)) : Entity();
					const entt::entity handle = entity ? static_cast<entt::entity>(entity) : entt::null;
					if (!scene->GetRegistry().valid(handle))
						continue;
					if (const TransformComponent *transform = scene->GetRegistry().try_get<TransformComponent>(handle))
						standing[{ static_cast<int>(kind), index }] = transform->translation.y - ViewportView::GroundHeight(transform->translation.x, transform->translation.z);
				}
			}
			return standing;
		}

		/** @brief The most any of them is nearer to the ground or farther from it than before, feet. */
		double GetDrift(const std::map<std::pair<int, uint32_t>, double> &before)
		{
			double drift = 0.0;
			const std::map<std::pair<int, uint32_t>, double> now = GetStanding();
			for (const auto &[thing, height] : before)
			{
				const auto is = now.find(thing);
				drift = is == now.end() ? 1.0e9 : std::max(drift, std::abs(height - is->second) / METERS_PER_FOOT);
			}
			return drift;
		}

		struct Changes
		{
			size_t moved = 0;
			size_t inside = 0;						// Vertices well inside the area
			double lowest = 0.0;					// Feet, of the vertices that moved
			double highest = 0.0;
			double lowestLevel = 1.0e9;				// Feet above sea level, of the ones well inside that moved
			double highestLevel = -1.0e9;
			bool outside = false;					// One outside the area moved
			bool water = false;						// One of the water did
		};

		/** @brief What became of the ground since, seen from the test's area. */
		Changes Compare(const Ground &before)
		{
			State &s = S();
			Changes changes;
			const std::vector<XPlane::TerrainMeshPart> &parts = SceneTerrain::GetParts();
			const XPlane::Point2 center = GetFrame().ToLocal(s.latitude, s.longitude);
			const double half = AREA_FEET * METERS_PER_FOOT * 0.5;
			for (size_t p = 0; p < parts.size() && p < before.size(); ++p)
			{
				for (size_t v = 0; v < parts[p].vertices.size() && v < before[p].size(); ++v)
				{
					const XPlane::TerrainVertex &vertex = parts[p].vertices[v];
					const double from = std::max(std::abs(vertex.x - center.x), std::abs(vertex.z - center.z));
					const bool inside = from < half - 90.0;		// Past the blend and a post
					changes.inside += inside ? 1 : 0;
					if (vertex.y == before[p][v])
						continue;
					const double feet = (static_cast<double>(vertex.y) - before[p][v]) / METERS_PER_FOOT;
					changes.lowest = changes.moved ? std::min(changes.lowest, feet) : feet;
					changes.highest = changes.moved ? std::max(changes.highest, feet) : feet;
					++changes.moved;
					changes.outside |= from > half + 40.0;		// A post beyond
					changes.water |= parts[p].water;
					if (inside)
					{
						const double level = (vertex.y + SceneTerrain::GetDatumElevation() + XPlane::GetTerrainCurvatureDrop(vertex.x, vertex.z)) / METERS_PER_FOOT;
						changes.lowestLevel = std::min(changes.lowestLevel, level);
						changes.highestLevel = std::max(changes.highestLevel, level);
					}
				}
			}
			return changes;
		}

		void Add(std::string what, std::function<bool(const ViewportView &view)> run, const int frames = 5)
		{
			S().stages.push_back({ std::move(what), std::move(run), frames });
		}

		/** @brief Lets so many frames pass. */
		void Wait(const int frames)
		{
			Add("waiting", [frames](const ViewportView &) { return S().frames >= frames; }, frames + 5);
		}

		/** @brief A click with the scripted mouse at a place of the image, from its middle, in pixels. */
		void Click(const float x, const float y)
		{
			const auto at = [x, y](const ViewportView &view) { return ImVec2(view.imageMin.x + view.imageSize.x * 0.5f + x, view.imageMin.y + view.imageSize.y * 0.5f + y); };
			Add("mouse", [at](const ViewportView &view) { UI::SetScriptedMouse(at(view), false); return S().frames >= 3; });
			Add("press", [at](const ViewportView &view) { UI::SetScriptedMouse(at(view), true); return S().frames >= 2; });
			Add("release", [at](const ViewportView &view) { UI::SetScriptedMouse(at(view), false); return S().frames >= 3; });
			// Two quick clicks would be a double click
			Wait(40);
		}

		bool ToScreen(const ViewportView &view, const std::pair<double, double> &place, ImVec2 &screen)
		{
			const XPlane::Point2 local = GetFrame().ToLocal(place.first, place.second);
			return view.WorldToScreen({ local.x, ViewportView::GroundHeight(local.x, local.z), local.z }, screen) && view.Contains(screen);
		}

		/** @brief Undoes or redoes one step and checks the ground the frame after. */
		void AddUndoRedo(const std::string &what, const Ground &(*undone)(), const Ground &(*redone)())
		{
			Add(what + ": undo", [what](const ViewportView &) { Check(EditorHistory::Undo(), what + ": undoes"); return true; });
			Wait(3);
			Add(what + ": undone", [what, undone](const ViewportView &)
			{
				Check(GetGround() == undone(), what + ": the ground is as before, to the last bit");
				Check(EditorHistory::Redo(), what + ": redoes");
				return true;
			});
			Wait(3);
			Add(what + ": redone", [what, redone](const ViewportView &)
			{
				Check(GetGround() == redone(), what + ": ... and as after it again");
				return true;
			});
		}

		/** @brief Whether the test's object stands so many feet over the ground there is now, in the scene as in the project. */
		bool IsObjectUp(const double feet, std::string &found)
		{
			const SceneryItem *item = EditorProjects::GetDocument()->FindItem(S().object);
			const TransformComponent *transform = EditorScene::TryGet<TransformComponent>(EditorScene::FindHandle(EditorProjects::GetPlacedEntity(S().object)));
			if (!item || !transform)
			{
				found = "it isn't there";
				return false;
			}
			const double over = (transform->translation.y - ViewportView::GroundHeight(transform->translation.x, transform->translation.z)) / METERS_PER_FOOT;
			found = std::format("{:.3f} ft over the ground, {:.3f} ft in the project", over, item->altitude / METERS_PER_FOOT);
			return std::abs(over - feet) < 0.003 && std::abs(item->altitude / METERS_PER_FOOT - feet) < 0.003;
		}

		void CheckObject(const std::string &when, const double feet = 10.0)
		{
			std::string found;
			const bool up = IsObjectUp(feet, found);
			Check(up, when + ": " + found);
		}

		/** @brief Moves an object of the scene as the viewport tools do, with an undo step. */
		void MoveObject(const uint64_t id, const Vec3 &feet)
		{
			const entt::entity handle = EditorScene::FindHandle(id);
			TransformComponent *transform = EditorScene::TryGet<TransformComponent>(handle);
			if (!transform)
				return;
			EditChanges::ChangeSet changes = EditChanges::Begin();
			const TransformComponent before = *transform;
			transform->translation += feet * static_cast<float>(METERS_PER_FOOT);
			GpuScene::MarkTransformDirty(handle);
			changes.entities.push_back({ id, before, *transform });
			changes.syncProject = true;
			EditChanges::Publish(changes);
			EditChanges::Record("Move the self-test's object", std::move(changes));
		}

		/** @brief The Base terrain switch of the RENDERER panel. */
		void SwitchTerrain(const bool on)
		{
			RendererFeatures features = Renderer::GetFeatures();
			features.terrain = on;
			Renderer::SetFeatures(features);
		}

		const Ground &Original() { return S().original; }
		const Ground &Raised() { return S().raised; }
		const Ground &Leveled() { return S().leveled; }

		void AddOpening()
		{
			Add("the project opens", [](const ViewportView &view)
			{
				State &state = S();
				if (!view.valid || !EditorProjects::GetDocument() || XPlane::LibraryManager::GetGeneration() == 0 || !EditorProjects::GetWaitingProject().empty())
				{
					state.frames = 0;		// As long as it takes
					return false;
				}
				return state.frames >= SETTLE_FRAMES;
			}, SETTLE_FRAMES + 10);
		}

		void MakeShowcase()
		{
			AddOpening();
			Add("an area is added", [](const ViewportView &)
			{
				(void)EditorTerrain::AddSquareArea(GetFrame().GetDatumLatitude(), GetFrame().GetDatumLongitude(), 2.0 * AREA_FEET);
				return true;
			});
			Add("the area's terrain loads", [](const ViewportView &)
			{
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				return !area || (EditorTerrain::IsShown(*area) && S().frames > 10);
			}, LOAD_FRAMES);
			Add("raise", [](const ViewportView &)
			{
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				TerrainFill fill;
				fill.meters = 150.0 * METERS_PER_FOOT;
				fill.blendMeters = 1000.0 * METERS_PER_FOOT;
				if (area && EditorTerrain::FillLayer(area->id, area->layers.front().id, fill))
					EditorTerrain::FrameArea(area->id);
				return true;
			});
			Wait(120);
			Add("shown", [](const ViewportView &)
			{
				EDITOR_INFO_TAG(LOG_TAG, "terrain showcase: ready");
				return true;
			});
		}

		void MakeStages()
		{
			AddOpening();
			Add("an area is added", [](const ViewportView &)
			{
				State &state = S();
				state.areasBefore = Areas();
				state.latitude = GetFrame().GetDatumLatitude();
				state.longitude = GetFrame().GetDatumLongitude();
				Check(EditorTerrain::AddSquareArea(state.latitude, state.longitude, AREA_FEET), std::format("an area is added around {:.5f}, {:.5f}", state.latitude, state.longitude));
				++state.steps;
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				Check(area && area->layers.size() == 1 && EditorTerrain::GetSelectedLayer(), "... with a first layer, selected");
				if (!area)
					return true;
				state.area = area->id;
				state.layer = area->layers.front().id;
				Check(EditorHistory::GetUndoLabel().starts_with("Add terrain area"), "... as one undo step");
				Check(std::abs(XPlane::GetTerrainRingArea(area->ring) / (AREA_FEET * AREA_FEET * METERS_PER_FOOT * METERS_PER_FOOT) - 1.0) < 0.005, "... of the size asked for");
				return true;
			});
			Add("the area's terrain loads", [](const ViewportView &)
			{
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				return !area || (EditorTerrain::IsShown(*area) && S().frames > 10);
			}, LOAD_FRAMES);
			Wait(30);
			Add("the tile", [](const ViewportView &)
			{
				State &state = S();
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				const bool loaded = area && EditorTerrain::IsShown(*area);
				Check(loaded, "the terrain of the area is shown");
				const std::vector<std::string> names = area ? EditorTerrain::GetTileNames(*area) : std::vector<std::string>();
				Check(!names.empty(), "its tile is known: " + (names.empty() ? std::string("none") : names.front()));
				Check(area && area->tiles.empty(), "... and nothing is noted in the project before the first edit");
				Check(EditorTerrain::GetTileChanges(state.area).empty(), "nothing is said about the tile");
				state.original = GetGround();
				if (!loaded)
				{
					// Nothing to edit: the project as it was, and the summary
					for (; state.steps > 0; --state.steps)
						EditorHistory::Undo();
					state.stage = state.stages.size() - 2;
				}
				return true;
			});
			// Raise -------------------------------------------------------
			Add("raise", [](const ViewportView &)
			{
				State &state = S();
				TerrainFill fill;
				fill.meters = 50.0 * METERS_PER_FOOT;
				fill.blendMeters = 200.0 * METERS_PER_FOOT;
				std::string error;
				const bool raised = EditorTerrain::FillLayer(state.area, state.layer, fill, &error);
				Check(raised, "the area is raised by 50 ft" + error);
				++state.steps;
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				Check(area && !area->tiles.empty() && !area->tiles.front().checksum.empty(), "... and the tile that was made on is noted with it");
				return true;
			});
			Wait(3);
			Add("raised", [](const ViewportView &)
			{
				State &state = S();
				state.raised = GetGround();
				const Changes changes = Compare(state.original);
				Check(changes.moved > 0 && changes.inside > 0, std::format("{} terrain vertices moved, {} lie well inside the area", changes.moved, changes.inside));
				Check(changes.lowest > 0.0 && std::abs(changes.highest - 50.0) < 0.05, std::format("they went up by {:.2f} to {:.2f} ft", changes.lowest, changes.highest));
				Check(!changes.outside && !changes.water, "nothing outside the area moved, and no water");
				return true;
			});
			AddUndoRedo("raising", &Original, &Raised);
			// Hide, before / after ------------------------------------------
			Add("hide", [](const ViewportView &)
			{
				State &state = S();
				Check(EditorTerrain::SetLayerHidden(state.area, state.layer, true), "the layer hides");
				++state.steps;
				std::string error;
				const bool filled = EditorTerrain::FillLayer(state.area, state.layer, {}, &error);
				Check(!filled && !error.empty(), "a hidden layer can't be changed: " + error);
				return true;
			});
			Wait(3);
			Add("hidden", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.original, "the ground is as if the layer weren't there");
				Check(EditorTerrain::SetLayerHidden(state.area, state.layer, false), "the layer shows again");
				++state.steps;
				return true;
			});
			Wait(3);
			Add("before", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.raised, "... and the ground is raised again");
				state.history = EditorHistory::GetRevision();
				EditorTerrain::GetView().original = true;
				return true;
			});
			Wait(3);
			Add("after", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.original, "the terrain before the edits is shown");
				Check(EditorHistory::GetRevision() == state.history && !EditorTerrain::GetShownHeights()->IsEmpty(), "... without changing the project");
				EditorTerrain::GetView().original = false;
				return true;
			});
			Wait(3);
			// A second layer, order, lock ------------------------------------
			Add("level", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.raised, "... and the one after them again");
				Check(EditorTerrain::AddLayer(state.area), "a second layer is added");
				++state.steps;
				const TerrainLayer *layer = EditorTerrain::GetSelectedLayer();
				state.second = layer ? layer->id : std::string();
				Check(layer && Areas().size() > 0 && EditorTerrain::GetSelectedArea()->layers.back().id == state.second, "... on top, selected");
				TerrainFill fill;
				fill.mode = TerrainFill::Mode::Level;
				fill.meters = 500.0 * METERS_PER_FOOT;
				std::string error;
				const bool leveled = EditorTerrain::FillLayer(state.area, state.second, fill, &error);
				Check(leveled, "the area is leveled at 500 ft" + error);
				++state.steps;
				return true;
			});
			Wait(3);
			Add("leveled", [](const ViewportView &)
			{
				State &state = S();
				state.leveled = GetGround();
				const Changes changes = Compare(state.original);
				Check(changes.moved > 0 && std::abs(changes.lowestLevel - 500.0) < 0.05 && std::abs(changes.highestLevel - 500.0) < 0.05,
					std::format("the ground inside is between {:.2f} and {:.2f} ft MSL", changes.lowestLevel, changes.highestLevel));
				Check(EditorTerrain::MoveLayer(state.area, state.second, 0), "the leveling layer goes below the raising one");
				++state.steps;
				return true;
			});
			Wait(3);
			Add("reordered", [](const ViewportView &)
			{
				State &state = S();
				const Changes changes = Compare(state.original);
				Check(std::abs(changes.lowestLevel - 550.0) < 0.05 && std::abs(changes.highestLevel - 550.0) < 0.05,
					std::format("the ground inside is raised from there: {:.2f} to {:.2f} ft MSL", changes.lowestLevel, changes.highestLevel));
				Check(EditorHistory::Undo(), "the order undoes");
				--state.steps;
				return true;
			});
			Wait(3);
			Add("lock", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.leveled, "... and the ground is level again, to the last bit");
				state.areasThen = Areas();
				Check(EditorTerrain::SetLayerLocked(state.area, state.second, true), "the layer locks");
				std::string error;
				const bool filled = EditorTerrain::FillLayer(state.area, state.second, {}, &error);
				Check(!filled && !error.empty(), "a locked layer can't be changed: " + error);
				Check(!EditorTerrain::ClearLayer(state.area, state.second) && !EditorTerrain::RemoveLayer(state.area, state.second), "... nor cleared or removed");
				Check(EditorHistory::Undo() && Areas() == state.areasThen, "locking undoes");
				Check(EditorTerrain::RemoveLayer(state.area, state.second), "unlocked, it can be removed");
				Check(EditorHistory::Undo() && Areas() == state.areasThen, "... and comes back whole");
				Check(EditorTerrain::RenameArea(state.area, "Self-test") && EditorHistory::Undo() && Areas() == state.areasThen, "the area renames, and undoes");
				Check(EditorTerrain::ClearLayer(state.area, state.second) && EditorTerrain::ClearLayer(state.area, state.layer), "both layers clear");
				EditorTerrain::FrameArea(state.area);
				return true;
			});
			Wait(3);
			Add("cleared", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.original, "... which leaves X-Plane's own ground");
				Check(EditorHistory::Undo() && EditorHistory::Undo(), "... and undoes");
				return true;
			});
			Wait(3);
			Add("clearing undone", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.leveled && Areas() == state.areasThen, "... with the tile the edits were made on");
				// The changes of one layer, whatever the others do
				EditorTerrain::GetView().overlay.changes = EditorTerrain::GetView().changesOfLayer = true;
				EditorTerrain::SelectLayer(state.area, state.layer);
				return true;
			});
			Wait(3);
			Add("one layer's changes", [](const ViewportView &)
			{
				State &state = S();
				Check(TerrainOverlayView::GetChangeRange() == 50.0f, std::format("the raising layer's changes reach {} ft, under the leveling one", TerrainOverlayView::GetChangeRange()));
				TerrainFill fill;
				fill.meters = -50.0 * METERS_PER_FOOT;
				fill.blendMeters = 200.0 * METERS_PER_FOOT;
				Check(EditorTerrain::ClearLayer(state.area, state.second) && EditorTerrain::FillLayer(state.area, state.second, fill), "the layer above lowers what it raises");
				return true;
			});
			Wait(3);
			Add("canceled changes", [](const ViewportView &)
			{
				State &state = S();
				Check(TerrainOverlayView::GetChangeRange() == 50.0f, std::format("... and its changes still show: {} ft", TerrainOverlayView::GetChangeRange()));
				Check(EditorTerrain::SetLayerHidden(state.area, state.layer, true), "it hides");
				return true;
			});
			Wait(3);
			Add("a hidden layer's changes", [](const ViewportView &)
			{
				State &state = S();
				Check(TerrainOverlayView::GetChangeRange() == 10.0f, std::format("... and changes nothing: the colors are back at {} ft", TerrainOverlayView::GetChangeRange()));
				Check(EditorHistory::Undo() && EditorHistory::Undo() && EditorHistory::Undo() && Areas() == state.areasThen, "all of that undoes");
				EditorTerrain::GetView().overlay.changes = EditorTerrain::GetView().changesOfLayer = false;
				EditorTerrain::SelectLayer(state.area, state.second);
				return true;
			});
			Wait(3);
			// Overlays and the readout -----------------------------------------
			Add("overlays", [](const ViewportView &)
			{
				EditorTerrain::View &view = EditorTerrain::GetView();
				view.overlay.contours = view.overlay.wireframe = view.overlay.elevation = view.overlay.landClasses = view.overlay.changes = true;
				return true;
			});
			Add("mouse to the middle", [](const ViewportView &view)
			{
				UI::SetScriptedMouse(ImVec2(view.imageMin.x + view.imageSize.x * 0.5f, view.imageMin.y + view.imageSize.y * 0.5f), false);
				EditorTerrain::RequestReadout();
				return S().frames >= 60;
			}, 70);
			Add("readout", [](const ViewportView &)
			{
				const std::vector<TerrainOverlayView::LandClass> &classes = TerrainOverlayView::GetLandClasses();
				Check(!classes.empty() && classes.front().squareMeters > 0.0, std::format("the overlay knows {} land classes, the largest {}", classes.size(), classes.empty() ? "" : classes.front().definition));
				float low = 0.0f, high = 0.0f;
				TerrainOverlayView::GetElevationRange(low, high);
				Check(low < 500.0f && high >= 500.0f, std::format("... and elevations from {:.0f} to {:.0f} ft", low, high));
				const std::optional<EditorTerrain::Readout> &readout = EditorTerrain::GetReadout();
				Check(readout.has_value(), "there is ground under the cursor");
				if (readout)
				{
					Check(readout->water || std::abs(readout->elevation / METERS_PER_FOOT - 500.0) < 0.1, std::format("... at {:.2f} ft MSL, {:.2f}% steep, {} on {}", readout->elevation / METERS_PER_FOOT,
						readout->slope * 100.0, readout->water ? "water" : readout->landClass, readout->tile));
					Check(!readout->tile.empty() && !readout->pack.empty() && (readout->water || !readout->landClass.empty()), "... with its land class and tile");
				}
				EditorTerrain::View &view = EditorTerrain::GetView();
				view.overlay = TerrainOverlaySettings();
				return true;
			});
			// Drawing ---------------------------------------------------------
			Add("draw", [](const ViewportView &)
			{
				State &state = S();
				state.areasThen = Areas();
				state.history = EditorHistory::GetRevision();
				state.selection = EditorSelection::GetRevision();
				state.generation = SceneTerrain::GetGeneration();
				EditorTerrain::StartDrawing();
				Check(EditorTerrain::GetMode() == EditorTerrain::Mode::Draw && EditorTools::GetHint() == EditorTerrain::GetHint() && !EditorTerrain::GetHint().empty(), "drawing starts, with a hint");
				return true;
			});
			Click(-120.0f, 60.0f);
			Click(120.0f, 60.0f);
			Click(0.0f, -80.0f);
			Add("three corners", [](const ViewportView &)
			{
				State &state = S();
				Check(EditorTerrain::GetMode() == EditorTerrain::Mode::Draw && Areas() == state.areasThen && EditorHistory::GetRevision() == state.history, "three clicks change nothing yet");
				Check(EditorSelection::GetRevision() == state.selection, "... and select nothing");
				return true;
			});
			Click(-120.0f, 60.0f);		// The first corner again: closed
			Add("drawn", [](const ViewportView &)
			{
				State &state = S();
				const bool added = Areas().size() == state.areasThen.size() + 1;
				Check(added && Areas().back().ring.size() == 3 && EditorTerrain::GetMode() == EditorTerrain::Mode::None, "the first corner closes the outline: a new area of three corners");
				if (added)
					++state.steps;
				Check(added && EditorTerrain::GetSelectedArea() == &Areas().back(), "... selected");
				Check(SceneTerrain::GetGeneration() == state.generation, "... whose ground was there already: nothing is loaded again");
				EditorTerrain::StartReshaping();
				Check(EditorTerrain::GetMode() == EditorTerrain::Mode::Reshape, "reshaping starts");
				return true;
			});
			Wait(5);
			Add("grab", [](const ViewportView &view)
			{
				State &state = S();
				state.areasThen = Areas();
				Check(ToScreen(view, Areas().back().ring.back(), state.from), "its last corner is in view");
				state.to = ImVec2(state.from.x + 45.0f, state.from.y - 10.0f);
				state.hold = ImVec2(4.0f, -3.0f);		// Not by its very middle, as a hand would
				state.history = EditorHistory::GetRevision();
				UI::SetScriptedMouse(ImVec2(state.from.x + state.hold.x, state.from.y + state.hold.y), false);
				return true;
			});
			Wait(4);
			Add("click a corner", [](const ViewportView &)
			{
				const State &state = S();
				UI::SetScriptedMouse(ImVec2(state.from.x + state.hold.x + (state.frames > 3 ? 1.0f : 0.0f), state.from.y + state.hold.y), true);
				return state.frames >= 6;
			}, 10);
			Add("let go", [](const ViewportView &)
			{
				const State &state = S();
				UI::SetScriptedMouse(ImVec2(state.from.x + state.hold.x, state.from.y + state.hold.y), false);
				return state.frames >= 4;
			});
			Add("clicked", [](const ViewportView &)
			{
				const State &state = S();
				Check(Areas() == state.areasThen && EditorHistory::GetRevision() == state.history, "a click on a corner leaves it where it is");
				return true;
			});
			Wait(40);
			Add("mouse to a side", [](const ViewportView &view)
			{
				State &state = S();
				const XPlane::TerrainRing &ring = Areas().back().ring;
				const std::pair<double, double> place(ring[0].first + (ring[1].first - ring[0].first) * 0.3, ring[0].second + (ring[1].second - ring[0].second) * 0.3);
				ImVec2 at;
				Check(ToScreen(view, place, at), "a side is in view");
				state.to = at;
				UI::SetScriptedMouse(at, false);
				return true;
			});
			Wait(4);
			Add("click a side", [](const ViewportView &) { UI::SetScriptedMouse(S().to, true); return S().frames >= 3; });
			Add("let the side go", [](const ViewportView &) { UI::SetScriptedMouse(S().to, false); return S().frames >= 4; });
			Add("side clicked", [](const ViewportView &view)
			{
				State &state = S();
				const XPlane::TerrainRing &ring = Areas().back().ring;
				ImVec2 at;
				const bool added = ring.size() == state.areasThen.back().ring.size() + 1;
				Check(added && ToScreen(view, ring[1], at) && std::hypot(at.x - state.to.x, at.y - state.to.y) < 2.0f, "a click on a side puts a corner there");
				Check(EditorHistory::Undo() && Areas() == state.areasThen, "... and undoes");
				state.to = ImVec2(state.from.x + 45.0f, state.from.y - 10.0f);
				return true;
			});
			Wait(40);
			Add("drag", [](const ViewportView &)
			{
				const State &state = S();
				const float t = std::clamp(static_cast<float>(state.frames - 3) / 8.0f, 0.0f, 1.0f);		// Pressed on the corner first
				UI::SetScriptedMouse(ImVec2(state.from.x + state.hold.x + (state.to.x - state.from.x) * t, state.from.y + state.hold.y + (state.to.y - state.from.y) * t), true);
				return state.frames >= 15;
			}, 20);
			Add("dragging", [](const ViewportView &)
			{
				const State &state = S();
				Check(EditorTerrain::IsDragging() && EditorTools::IsBusy(), "the corner is dragged, and the camera left alone");
				Check(Areas() == state.areasThen, "... without changing the project yet");
				UI::SetScriptedMouse(ImVec2(state.to.x + state.hold.x, state.to.y + state.hold.y), false);
				return true;
			});
			Wait(4);
			Add("dropped", [](const ViewportView &view)
			{
				State &state = S();
				ImVec2 at;
				const bool moved = Areas().back().ring != state.areasThen.back().ring;
				Check(moved && ToScreen(view, Areas().back().ring.back(), at) && std::hypot(at.x - state.to.x, at.y - state.to.y) < 2.0f, "let go, the corner is where the cursor holds it");
				Check(EditorHistory::Undo() && Areas() == state.areasThen, "... as one undo step");
				UI::SetScriptedMouse(std::nullopt);
				Check(EditorTerrain::GetMode() == EditorTerrain::Mode::Reshape && EditorTerrain::RemoveArea(Areas().back().id), "the area is removed while it is reshaped");
				return true;
			});
			Wait(2);
			Add("reshaped area gone", [](const ViewportView &)
			{
				State &state = S();
				Check(EditorTerrain::GetMode() == EditorTerrain::Mode::None, "... which ends that, and no other area is taken for it");
				Check(EditorHistory::Undo() && Areas() == state.areasThen, "... and undoes");
				EditorTerrain::SelectArea(Areas().back().id);
				EditorTerrain::StartReshaping();
				EditorTerrain::Cancel();
				Check(EditorTerrain::GetMode() == EditorTerrain::Mode::None, "Esc ends reshaping");
				XPlane::TerrainRing crossed = Areas().front().ring;
				if (crossed.size() == 4)
					std::swap(crossed[1], crossed[2]);
				Check(!EditorTerrain::SetAreaRing(Areas().front().id, crossed) && Areas() == state.areasThen, "an outline that crosses itself is refused");
				std::string error;
				bool added = EditorTerrain::AddTileArea(95.0, 0.0, &error);
				Check(!added && !error.empty() && Areas() == state.areasThen, "a place that isn't on the globe is refused: " + error);
				added = EditorTerrain::AddArea({ { 10.0, 179.9 }, { 10.0, -179.9 }, { 10.2, -179.9 }, { 10.2, 179.9 } }, {}, &error);
				Check(!added && error.find("180") != std::string::npos && Areas() == state.areasThen, "an outline across the 180 degree meridian is refused: " + error);
				EditorTerrain::SelectArea(state.area);
				return true;
			});
			// Mesh pack -------------------------------------------------------
			Add("export", [](const ViewportView &)
			{
				State &state = S();
				std::error_code ec;
				state.folder = fs::temp_directory_path() / "sedx_terrain_selftest";
				fs::remove_all(state.folder, ec);
				std::string error;
				const bool exporting = ProjectDialogs::ExportTerrain(state.folder / "Mesh", &error);
				Check(exporting, "the edited tile is being written as a mesh pack" + error);
				return true;
			});
			Add("the export ends", [](const ViewportView &) { return !ProjectDialogs::GetMeshExportStatus().running; }, LOAD_FRAMES);
			Add("exported", [](const ViewportView &)
			{
				State &state = S();
				const ProjectDialogs::MeshExportStatus &status = ProjectDialogs::GetMeshExportStatus();
				Check(!status.failed && status.text.find("Mesh") != std::string::npos, "the pack is written: " + status.text);
				const std::vector<std::pair<int, int>> tiles = EditorTerrain::GetShownHeights()->GetTiles();
				XPlane::DsfFile tile;
				const fs::path file = tiles.empty() ? fs::path() : XPlane::GetDsfTilePath(state.folder / "Mesh", tiles.front().first + 0.5, tiles.front().second + 0.5);
				Check(!file.empty() && XPlane::ReadTileProperties(file, tile) && XPlane::GetTerrainProject(tile) == EditorProjects::GetDocument()->GetProject().info.uuid, "its tile names the project");
				// Without the edits the tile has to be X-Plane's again
				state.areasThen = Areas();
				Check(EditorTerrain::RemoveArea(state.area), "the area with all the edits is removed");
				// The only edits left are at sea, where there is no tile to write: the pack's own tile still is
				state.atSea = 0;
				const std::vector<XPlane::LibraryPackage> &packages = XPlane::LibraryManager::GetIndex()->GetPackages();
				for (const auto &[south, east] : { std::pair(-1, 0), { 1, 0 }, { 0, 1 }, { 0, -1 }, { -1, 1 }, { -1, -1 }, { 1, 1 }, { 1, -1 } })
				{
					const double latitude = std::floor(state.latitude) + south + 0.5, longitude = std::floor(state.longitude) + east + 0.5;
					fs::path file;
					bool missing = false;
					if (XPlane::FindBaseMesh(packages, static_cast<int>(std::floor(latitude)), static_cast<int>(std::floor(longitude)), std::vector<fs::path>(), file, nullptr, &missing) || !missing)
						continue;
					if (!EditorTerrain::AddSquareArea(latitude, longitude, AREA_FEET))
						continue;		// Too far
					TerrainFill fill;
					fill.meters = 10.0;
					const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
					state.atSea = area && EditorTerrain::FillLayer(area->id, area->layers.front().id, fill) ? 2 : 1;
					Check(state.atSea == 2, std::format("ground is raised at sea, at {:.1f}, {:.1f}", latitude, longitude));
					break;
				}
				std::string error;
				const bool exporting = ProjectDialogs::ExportTerrain(state.folder / "Mesh", &error);
				Check(exporting, "... and the pack is written again" + error);
				return true;
			});
			Add("the second export ends", [](const ViewportView &) { return !ProjectDialogs::GetMeshExportStatus().running; }, LOAD_FRAMES);
			Add("exported without edits", [](const ViewportView &)
			{
				const State &state = S();
				const ProjectDialogs::MeshExportStatus &status = ProjectDialogs::GetMeshExportStatus();
				std::string text = status.text;
				std::ranges::replace(text, '\n', ' ');
				Check(!status.failed && text.find("original") != std::string::npos, "the tile the edits are gone from is written without them: " + text);
				Check(state.atSea == 0 || text.find("Left out") != std::string::npos, state.atSea ? "... and the one at sea is named" : "... (no tile at sea near)");
				bool undone = true;
				for (int i = 0; i < state.atSea; ++i)
					undone &= EditorHistory::Undo();
				Check(undone && Areas().size() + 1 == state.areasThen.size(), "the edits at sea are gone again");
				std::string error;
				const bool exporting = ProjectDialogs::ExportTerrain(state.folder / "Other", &error);
				Check(exporting, "a pack without a tile to write is tried" + error);
				return true;
			});
			Add("the third export ends", [](const ViewportView &) { return !ProjectDialogs::GetMeshExportStatus().running; }, LOAD_FRAMES);
			Add("exported nothing", [](const ViewportView &)
			{
				const State &state = S();
				const ProjectDialogs::MeshExportStatus &status = ProjectDialogs::GetMeshExportStatus();
				std::error_code ec;
				Check(status.failed && !fs::exists(state.folder / "Other", ec), "... and refused: " + status.text);
				Check(EditorHistory::Undo() && Areas() == state.areasThen, "the area is back");
				fs::remove_all(state.folder, ec);
				return true;
			});
			// Back ------------------------------------------------------------
			Add("undo all", [](const ViewportView &)
			{
				State &state = S();
				Check(EditorTerrain::RemoveArea(state.area) && Areas().size() + 1 == state.areasThen.size(), "the area is removed");
				Check(EditorHistory::Undo() && Areas() == state.areasThen, "... and comes back with its layers, where it was");
				bool undone = true;
				for (; state.steps > 0; --state.steps)
					undone &= EditorHistory::Undo();
				Check(undone && Areas() == state.areasBefore, "every step undoes: the project's areas are as at the start");
				return true;
			});
			Wait(60);
			Add("unloaded", [](const ViewportView &)
			{
				State &state = S();
				Check(!state.areasBefore.empty() || XPlane::SceneAirports::IsLoaded() || !SceneTerrain::IsLoaded(), "a project without an airport or areas shows no terrain");
				bool redone = true;
				for (int i = 0; i < 2; ++i)		// The area and the raise
					redone &= EditorHistory::Redo();
				Check(redone, "the area and the raise are done again");
				return true;
			});
			Add("the terrain is back", [](const ViewportView &)
			{
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				return !area || (EditorTerrain::IsShown(*area) && S().frames > 10);
			}, LOAD_FRAMES);
			Wait(5);
			Add("the same ground", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.raised, "a tile read with its edits has the same ground as one edited while it was shown");
				Check(EditorHistory::Undo() && EditorHistory::Undo() && Areas() == state.areasBefore, "undone again");
				return true;
			});
			Wait(60);
			// An object on ground that changes under its undo steps -------------
			Add("raised once more", [](const ViewportView &)
			{
				Check(EditorHistory::Redo() && EditorHistory::Redo(), "the raised area is back for an object to stand on");
				return true;
			});
			Add("its terrain loads", [](const ViewportView &)
			{
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				return !area || (EditorTerrain::IsShown(*area) && S().frames > 10);
			}, LOAD_FRAMES);
			Wait(30);
			Add("an object", [](const ViewportView &)
			{
				State &state = S();
				SceneryItem item;
				item.kind = ItemKind::Object;
				item.name = "Self-test";
				item.resource = OBJECT;
				item.elevationMode = ElevationMode::Agl;
				item.altitude = 10.0 * METERS_PER_FOOT;
				item.latitude = state.latitude;
				item.longitude = state.longitude;
				state.object = EditorProjects::AddItem(std::move(item), nullptr, "Add the self-test's object");
				Check(!state.object.empty(), "an object is added to the project, 10 ft over the ground");
				return true;
			});
			Wait(5);
			Add("move it", [](const ViewportView &)
			{
				CheckObject("placed on the raised ground");
				MoveObject(EditorProjects::GetPlacedEntity(S().object), Vec3(300.0f, 0.0f, 0.0f));
				CheckObject("moved 300 ft");
				EditorTerrain::GetView().original = true;
				return true;
			});
			Wait(5);
			Add("undo the move over other ground", [](const ViewportView &)
			{
				CheckObject("with the terrain before the edits");
				Check(EditorHistory::Undo(), "the move undoes there");
				return true;
			});
			Wait(5);
			Add("the edits again", [](const ViewportView &)
			{
				CheckObject("undone, the altitude is the one it had");
				EditorTerrain::GetView().original = false;
				return true;
			});
			Wait(5);
			Add("redo the move", [](const ViewportView &)
			{
				CheckObject("back on the raised ground");
				Check(EditorHistory::Redo(), "the move is done again");
				return true;
			});
			Wait(5);
			Add("the terrain switch", [](const ViewportView &)
			{
				CheckObject("... and the altitude stays");
				SwitchTerrain(false);
				return true;
			});
			Wait(60);
			Add("switched off", [](const ViewportView &)
			{
				Check(!SceneTerrain::IsLoaded() && SceneTerrain::GetSurface().IsEmpty(), "switched off in the RENDERER panel, the terrain is gone");
				CheckObject("on the flat ground plane");
				Check(EditorHistory::Undo(), "the move undoes there");
				CheckObject("... which leaves the altitude");
				SwitchTerrain(true);
				return true;
			});
			Add("switched on", [](const ViewportView &) { return SceneTerrain::IsLoaded() && S().frames > 60; }, LOAD_FRAMES);
			Wait(5);
			Add("the terrain again", [](const ViewportView &)
			{
				State &state = S();
				Check(GetGround() == state.raised, "switched on, the raised ground is back");
				CheckObject("... with the object on it");
				Check(EditorHistory::Undo() && !EditorProjects::GetDocument()->FindItem(state.object), "the object goes with an undo");
				SceneryItem item;
				item.kind = ItemKind::Object;
				item.name = "Self-test";
				item.resource = OBJECT;
				item.latitude = state.latitude;
				item.longitude = state.longitude;
				state.object = EditorProjects::AddItem(std::move(item), nullptr, "Add the self-test's object");
				return true;
			});
			Wait(5);
			Add("lift an object off the ground", [](const ViewportView &)
			{
				State &state = S();
				CheckObject("an object on the ground", 0.0);
				const uint64_t id = EditorProjects::GetPlacedEntity(state.object);
				MoveObject(id, Vec3(0.0f, 10.0f, 0.0f));
				CheckObject("lifted off it");
				if (const TransformComponent *transform = EditorScene::TryGet<TransformComponent>(EditorScene::FindHandle(id)))
					state.objectPlace = transform->translation;
				return true;
			});
			Wait(5);
			Add("undo and redo the lift", [](const ViewportView &)
			{
				State &state = S();
				Check(EditorHistory::Undo(), "the lift undoes");
				CheckObject("on the ground again", 0.0);
				Check(EditorHistory::Redo(), "... and is done again");
				CheckObject("lifted again");
				Check(EditorHistory::Undo() && EditorHistory::Undo() && !EditorProjects::GetDocument()->FindItem(state.object), "it goes with two undos");
				return true;
			});
			Wait(5);
			Add("drop an object and lift it at once", [](const ViewportView &)
			{
				// Before the project has it: moving it brings it in
				State &state = S();
				const Vec3 &place = state.objectPlace;
				const float position[3] = { place.x, static_cast<float>(ViewportView::GroundHeight(place.x, place.z)), place.z };
				state.dropped = EditorXPlane::PlaceLibraryAsset(OBJECT, nullptr, position);
				MoveObject(state.dropped, Vec3(0.0f, 10.0f, 0.0f));
				state.object = EditorProjects::FindItemForEntity(state.dropped);
				CheckObject("an object dropped on the ground and lifted");
				Check(EditorHistory::Undo(), "the lift undoes");
				CheckObject("where it was dropped", 0.0);
				Check(EditorHistory::Redo(), "... and is done again");
				CheckObject("lifted again");
				return true;
			});
			Wait(5);
			Add("remove the dropped object", [](const ViewportView &)
			{
				State &state = S();
				Check(EditorHistory::Undo(), "the lift undoes later, too");
				CheckObject("where it was dropped", 0.0);
				EditorScene::Destroy(state.dropped);
				EditorProjects::NotifySceneEdited();
				Check(!EditorProjects::GetDocument()->FindItem(state.object), "deleted in the scene, it leaves the project");
				Check(EditorHistory::Undo() && EditorHistory::Undo() && Areas() == state.areasBefore, "the area goes with two undos");
				return true;
			});
			Wait(60);
			// An airport in a larger area --------------------------------------
			Add("a wide area", [](const ViewportView &)
			{
				State &state = S();
				if (!XPlane::SceneAirports::IsLoaded())
				{
					state.stage = state.stages.size() - 2;		// Nothing stands on the ground there
					return true;
				}
				state.original = GetGround();
				state.standing = GetStanding();
				Check(state.standing.size() > 1, std::format("the airport has {} signs, lights and windsocks to watch", state.standing.size()));
				TerrainFill fill;
				fill.meters = 100.0 * METERS_PER_FOOT;
				Check(EditorTerrain::AddSquareArea(state.latitude, state.longitude, WIDE_FEET), "an area reaches past the terrain loaded with the airport");
				const TerrainEditArea *area = EditorTerrain::GetSelectedArea();
				state.area = area ? area->id : std::string();
				Check(area && EditorTerrain::FillLayer(area->id, area->layers.front().id, fill), "... and is raised by 100 ft");
				return true;
			});
			Add("the wide area's terrain loads", [](const ViewportView &) { return SceneTerrain::IsLoaded() && S().frames > 60; }, LOAD_FRAMES);
			Add("raised with its airport", [](const ViewportView &)
			{
				State &state = S();
				const double drift = GetDrift(state.standing);
				Check(GetGround() != state.original && drift < 0.1, std::format("the airport stands on the raised ground (at most {:.3f} ft off)", drift));
				Check(EditorTerrain::RemoveArea(state.area), "the area is removed");
				return true;
			});
			Add("the airport's terrain loads", [](const ViewportView &) { return SceneTerrain::IsLoaded() && S().frames > 60; }, LOAD_FRAMES);
			Add("back with its airport", [](const ViewportView &)
			{
				State &state = S();
				const double drift = GetDrift(state.standing);
				Check(GetGround() == state.original && drift < 0.1, std::format("X-Plane's ground is back, and the airport down on it (at most {:.3f} ft off)", drift));
				Check(EditorHistory::Undo() && EditorHistory::Undo() && EditorHistory::Undo() && Areas() == state.areasBefore, "all three steps undo");
				return true;
			});
			Add("summary", [](const ViewportView &)
			{
				const State &state = S();
				EDITOR_INFO_TAG(LOG_TAG, "terrain self-test done: {} passed, {} failed", state.passed, state.failed);
				return true;
			});
		}
	}

	void Enable()
	{
		State &s = S();
		if (s.enabled)
			return;
		s.enabled = true;
		MakeStages();
	}

	void EnableShowcase()
	{
		State &s = S();
		if (s.enabled)
			return;
		s.enabled = true;
		MakeShowcase();
	}

	bool IsEnabled()
	{
		return S().enabled;
	}

	void Tick(EditorContext *context, const ViewportView &view)
	{
		(void)context;
		State &s = S();
		if (!s.enabled || s.done)
			return;
		Stage &stage = s.stages[s.stage];
		++s.frames;
		const bool finished = stage.run(view);
		if (!finished && s.frames <= stage.frames)
			return;
		if (!finished)
			Check(false, stage.what + ": took too long");
		s.frames = 0;
		s.done = ++s.stage >= s.stages.size();
	}
}

// -------------------------------------------------------
